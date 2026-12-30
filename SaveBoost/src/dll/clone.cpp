// SaveBoost - copy-on-write cloning of the running game process (option 1, "Live-Abbild").
#include "clone.h"
#include "engine.h"
#include "util.h"
#include <intrin.h>

typedef LONG NTSTATUS;

struct CloneInfo {            // RTL_USER_PROCESS_INFORMATION (x86), with spare room for the image information
    ULONG Length;
    HANDLE Process;
    HANDLE Thread;
    HANDLE UniqueProcess;
    HANDLE UniqueThread;
    BYTE ImageInformation[0x40];
};

typedef NTSTATUS(NTAPI* RtlCloneUserProcess_t)(ULONG, PVOID, PVOID, HANDLE, CloneInfo*);
typedef NTSTATUS(NTAPI* LdrLockLoaderLock_t)(ULONG, ULONG*, ULONG_PTR*);
typedef NTSTATUS(NTAPI* LdrUnlockLoaderLock_t)(ULONG, ULONG_PTR);
typedef VOID(NTAPI* RtlPebLock_t)(VOID);
typedef NTSTATUS(NTAPI* NtTerminateProcess_t)(HANDLE, NTSTATUS);

static const NTSTATUS STATUS_PROCESS_CLONED = 0x00000129;
static const ULONG RTL_CLONE_PROCESS_FLAGS_INHERIT_HANDLES = 0x00000002;
static const ULONG LDR_LOCK_TRY_ONLY = 0x2, LDR_LOCK_ACQUIRED = 1;
static const int kCrtLocks = 48; // _TOTAL_LOCKS of the MSVC6 runtime

int g_cloneViewsRestored = 0;
unsigned g_cloneViewsKB = 0;
DWORD g_cloneParentPid = 0; // in the clone: the game process it was copied from

// Views of the game the clone did not get (logged by the clone once its log is open)
struct SkippedView { uintptr_t base, size; const char* why; char file[160]; };
static SkippedView g_skipped[16];
static int g_nskipped = 0;

static void FileOfView(HANDLE hp, uintptr_t addr, char* out, DWORD size) {
    out[0] = 0;
    typedef DWORD(WINAPI * GetMappedFileNameA_t)(HANDLE, LPVOID, LPSTR, DWORD);
    static auto fn = (GetMappedFileNameA_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetMappedFileNameA");
    if (fn && !fn(hp, (void*)addr, out, size)) out[0] = 0;
}

static void NoteSkipped(HANDLE hp, uintptr_t base, uintptr_t size, const char* why) {
    if (g_nskipped >= 16) return;
    SkippedView& v = g_skipped[g_nskipped++];
    v.base = base;
    v.size = size;
    v.why = why;
    FileOfView(hp, base, v.file, sizeof(v.file));
}

void LogCloneSkippedViews() {
    for (int i = 0; i < g_nskipped; i++)
        Log("view %08X (%u KB) of the game NOT copied into the clone: %s%s%s", (unsigned)g_skipped[i].base,
            (unsigned)(g_skipped[i].size >> 10), g_skipped[i].why, g_skipped[i].file[0] ? " - " : "", g_skipped[i].file);
}

std::string DescribeGameMemory(uintptr_t addr) {
    // where an address lies in the game process (the clone's parent): state, type and the file of a mapped view
    HANDLE hp = g_cloneParentPid ? OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, g_cloneParentPid) : nullptr;
    if (!hp) return "game process not readable";
    MEMORY_BASIC_INFORMATION m = {};
    char r[400] = "?";
    if (VirtualQueryEx(hp, (void*)addr, &m, sizeof(m)) == sizeof(m)) {
        char file[200];
        FileOfView(hp, addr, file, sizeof(file));
        sprintf_s(r, "state %lX type %lX protect %lX, allocation %08X%s%s", m.State, m.Type, m.Protect,
                  (unsigned)(uintptr_t)m.AllocationBase, file[0] ? ", file " : "", file);
    }
    CloseHandle(hp);
    return r;
}

// The clone lacks some mapped views of the game (Windows' shared data for kernel32 and user32, desktop heap):
// time zone, locale and directory functions would crash there. Copy them from the game into private memory.
static DWORD CopyProtect(DWORD p) {
    p &= ~(DWORD)(PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE);
    if (p == PAGE_WRITECOPY) return PAGE_READWRITE;
    if (p == PAGE_EXECUTE_WRITECOPY) return PAGE_EXECUTE_READWRITE;
    return p ? p : PAGE_READONLY;
}

static void RestoreView(HANDLE hp, uintptr_t base, uintptr_t end) {
    if ((uintptr_t)VirtualAlloc((void*)base, end - base, MEM_RESERVE, PAGE_NOACCESS) != base) return;
    uintptr_t a = base;
    MEMORY_BASIC_INFORMATION q;
    while (a < end && VirtualQueryEx(hp, (void*)a, &q, sizeof(q)) == sizeof(q)) {
        SIZE_T n = q.RegionSize;
        if (a + n > end) n = end - a;
        if (q.State == MEM_COMMIT) {
            VirtualAlloc((void*)a, n, MEM_COMMIT, PAGE_READWRITE);
            SIZE_T got = 0;
            if (!(q.Protect & (PAGE_NOACCESS | PAGE_GUARD))) ReadProcessMemory(hp, (void*)a, (void*)a, n, &got);
            DWORD old;
            VirtualProtect((void*)a, n, CopyProtect(q.Protect), &old);
        }
        a += n;
    }
    g_cloneViewsRestored++;
    g_cloneViewsKB += (unsigned)((end - base) >> 10);
}

static void RestoreParentViews(DWORD parentPid) { // in the clone, before anything else
    HANDLE hp = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, parentPid);
    if (!hp) return;
    uintptr_t a = 0x10000;
    MEMORY_BASIC_INFORMATION pm, cm, q;
    while (a < 0xFFFE0000u && VirtualQueryEx(hp, (void*)a, &pm, sizeof(pm)) == sizeof(pm)) {
        uintptr_t next = (uintptr_t)pm.BaseAddress + pm.RegionSize;
        if (next <= a) break;
        if (pm.State != MEM_FREE && pm.Type == MEM_MAPPED) {
            uintptr_t base = (uintptr_t)pm.AllocationBase, end = next;
            while (VirtualQueryEx(hp, (void*)end, &q, sizeof(q)) == sizeof(q) && q.AllocationBase == pm.AllocationBase &&
                   q.State != MEM_FREE)
                end = (uintptr_t)q.BaseAddress + q.RegionSize;
            next = end;
            bool freeHere = VirtualQuery((void*)base, &cm, sizeof(cm)) && cm.State == MEM_FREE;
            if (!freeHere) {
                // the clone has this view (or something else at its place): nothing to do
            } else if (end - base > (256u << 20)) {
                NoteSkipped(hp, base, end - base, "larger than 256 MB");
            } else {
                RestoreView(hp, base, end);
            }
        }
        a = next;
    }
    CloseHandle(hp);
}

CloneResult CloneProcess(HANDLE* process, DWORD* pid, double* ms) {
    DWORD parentPid = GetCurrentProcessId();
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    auto cloneFn = (RtlCloneUserProcess_t)GetProcAddress(nt, "RtlCloneUserProcess");
    auto ldrLock = (LdrLockLoaderLock_t)GetProcAddress(nt, "LdrLockLoaderLock");
    auto ldrUnlock = (LdrUnlockLoaderLock_t)GetProcAddress(nt, "LdrUnlockLoaderLock");
    auto pebLock = (RtlPebLock_t)GetProcAddress(nt, "RtlAcquirePebLock");
    auto pebUnlock = (RtlPebLock_t)GetProcAddress(nt, "RtlReleasePebLock");
    if (!cloneFn) {
        Log("clone: RtlCloneUserProcess not available");
        return CloneResult::Failed;
    }
    int64_t t0 = NowTicks();

    // 1. loader lock (only try: never block the game on it)
    ULONG_PTR cookie = 0;
    bool loader = false;
    if (ldrLock && ldrUnlock) {
        for (int i = 0; i < 50 && !loader; i++) {
            ULONG disp = 0;
            if (ldrLock(LDR_LOCK_TRY_ONLY, &disp, &cookie) >= 0 && disp == LDR_LOCK_ACQUIRED) loader = true;
            else Sleep(1);
        }
        if (!loader) {
            Log("clone: loader lock is busy");
            return CloneResult::Failed;
        }
    }

    // 2. our log (the clone keeps logging)
    EnterCriticalSection(LogLock());

    // 3. locks of the game's C runtime (file streams, heap, ...) - another thread could hold one
    CRITICAL_SECTION* crt[kCrtLocks];
    int ncrt = 0;
    bool crtOk = true;
    CRITICAL_SECTION** table = (CRITICAL_SECTION**)eng::A_crt_locktable;
    for (int i = 0; i < kCrtLocks && crtOk; i++) {
        CRITICAL_SECTION* cs = table[i];
        if (!cs) continue;
        bool got = false;
        for (int k = 0; k < 50 && !got; k++) {
            got = TryEnterCriticalSection(cs) != 0;
            if (!got) Sleep(1);
        }
        if (got) crt[ncrt++] = cs;
        else crtOk = false;
    }
    if (!crtOk) {
        while (ncrt > 0) LeaveCriticalSection(crt[--ncrt]);
        LeaveCriticalSection(LogLock());
        if (loader) ldrUnlock(0, cookie);
        Log("clone: a runtime lock is busy");
        return CloneResult::Failed;
    }

    // 4. PEB lock and all heaps (lowest level last)
    if (pebLock) pebLock();
    HANDLE heaps[256];
    DWORD nh = GetProcessHeaps(256, heaps);
    if (nh > 256) nh = 256;
    for (DWORD i = 0; i < nh; i++) HeapLock(heaps[i]);

    CloneInfo info = {};
    info.Length = sizeof(info);
    NTSTATUS st = cloneFn(RTL_CLONE_PROCESS_FLAGS_INHERIT_HANDLES, nullptr, nullptr, nullptr, &info);

    // unlock in both processes, reverse order
    bool child = st == STATUS_PROCESS_CLONED;
    for (DWORD i = nh; i-- > 0;) HeapUnlock(heaps[i]);
    if (pebUnlock) pebUnlock();
    while (ncrt > 0) LeaveCriticalSection(crt[--ncrt]);
    LeaveCriticalSection(LogLock());
    if (loader) {
        if (child) {
            // the cookie contains the thread id of the game thread, which differs in the clone:
            // leave the loader lock (PEB->LoaderLock) directly
            uintptr_t peb = __readfsdword(0x30);
            LeaveCriticalSection(*(CRITICAL_SECTION**)(peb + 0xA0));
        } else {
            ldrUnlock(0, cookie);
        }
    }

    if (child) {
        g_cloneParentPid = parentPid;
        RestoreParentViews(parentPid);
        return CloneResult::Child;
    }
    *ms = MsSince(t0);
    if (st != 0) {
        Log("clone: RtlCloneUserProcess failed with 0x%08X", (unsigned)st);
        return CloneResult::Failed;
    }
    if (info.Thread) CloseHandle(info.Thread);
    *process = info.Process;
    *pid = (DWORD)(uintptr_t)info.UniqueProcess;
    return CloneResult::Parent;
}

void TerminateSelf(DWORD code) {
    auto term = (NtTerminateProcess_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtTerminateProcess");
    if (term) term((HANDLE)-1, (NTSTATUS)code);
    TerminateProcess(GetCurrentProcess(), code);
    for (;;) Sleep(1000);
}
