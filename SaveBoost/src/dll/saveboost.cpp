// SaveBoost - faster saving for Gothic II: Night of the Raven (Gothic2.exe 2.6 "fix").
//
// Mode 0 "Vanilla":     the game saves as usual; SaveBoost only measures.
// Mode 1 "Live-Abbild": at the moment of saving the running game is cloned (copy-on-write). The clone writes a
//                       completely normal savegame while the game continues.
// Mode 2 "Effizient":   the engine writes its save files into memory instead of making hundreds of thousands of
//                       small file calls; a background thread writes the finished files to disk.
// In modes 1 and 2 a savegame is first written into "<slot>.sbtmp" and replaces the old one only when complete.
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>
#include <atomic>
#include <algorithm>
#include <intrin.h>
#include "engine.h"
#include "hook.h"
#include "util.h"
#include "saveio.h"
#include "clone.h"
#include "loadfast.h"

#define SAVEBOOST_VERSION "0.2"

extern int g_cloneViewsRestored; // clone.cpp
extern unsigned g_cloneViewsKB;

using eng::zSTRING;

// ====================================================================== helpers
static std::string Fmt(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    return buf;
}

// ====================================================================== state
static bool g_isChild = false;      // this process is a clone that writes one savegame (option 1)
static bool g_hooksOk = false;      // everything needed for option 2 is installed
static bool g_mode1Ok = false;      // additionally everything needed for option 1
static bool g_inSave = false;
static bool g_skipSaveScreen = false;
static int g_modeOverride = -1;     // comparison test
static bool g_benchNoRender = false;
static std::atomic<bool> g_benchActive{ false };
static std::atomic<int> g_bgDoneMs[3]; // per mode: time until the savegame was complete (comparison test)
static std::atomic<int64_t> g_deferredAt{ 0 }; // ticks when an option 2 commit was deferred (0: none waiting)
static void FlushCommit();
static int g_keyHeld = 0;           // a SaveBoost key that is still held down: no repetition (main thread)
static int g_saveCalls = 0, g_loadCalls = 0; // savegames written / loaded in this game (main thread; key test)

struct Prof { // main thread time of the current save, per step
    double game = 0, world = 0, copy = 0, thumb = 0, info = 0, clone = 0;
};
static Prof g_prof;

static void LogProfile(int slot, int mode, double stall) {
    Log("save slot %d [%s]: game blocked %.1f ms | oCGame::WriteSavegame %.1f (world %.1f, copy of current %.1f), "
        "thumbnail %.1f, SAVEINFO %.1f, clone %.1f",
        slot, ModeName(mode), stall, g_prof.game, g_prof.world, g_prof.copy, g_prof.thumb, g_prof.info, g_prof.clone);
}

// ---------------------------------------------------------------- hang diagnosis
// The main thread passes the message loop (sysEvent) and the game loop regularly. If it does not for a long
// time, the watchdog writes where it is (instruction pointer and return addresses on its stack) into the log.
static DWORD g_mainTid = 0;
static uintptr_t g_mainStackTop = 0; // upper end of the main thread's stack (TEB)
static std::atomic<uint32_t> g_heartbeat{ 0 };

static inline void Heartbeat() {
    if (GetCurrentThreadId() == g_mainTid) g_heartbeat++;
}

static std::string ModuleOffset(uint32_t addr) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)(uintptr_t)addr, &mod) || !mod)
        return Fmt("%08X", addr);
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    const char* name = strrchr(path, '\\');
    name = name ? name + 1 : path;
    if (mod == GetModuleHandleA(nullptr)) return Fmt("%08X", addr); // Gothic2.exe: absolute address (symbols)
    return Fmt("%s+%X", name, addr - (uint32_t)(uintptr_t)mod);
}

static bool IsCodeAddress(uint32_t a) {
    if (a < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)(uintptr_t)a, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE) return false;
    return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

// Copying the stack of a stopped thread (watchdog, profiler). Only committed pages without PAGE_GUARD are read:
// a thread that has just moved ESP down into its guard page ("sub esp,N") has not touched that page yet. Reading
// it from another thread uses up the guard page and raises STATUS_GUARD_PAGE_VIOLATION here - with the main
// thread still stopped, Gothic's crash handler then waits for the stopped game window: the game hangs.
static int CopyNoFault(void* dst, const void* src, size_t bytes) { // no C++ objects here (__try)
    __try {
        memcpy(dst, src, bytes);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
static size_t CopyStoppedStack(uint32_t* dst, size_t maxWords, uintptr_t esp, uintptr_t top) {
    uintptr_t a = esp & ~(uintptr_t)3;
    while (a < top) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void*)a, &mbi, sizeof(mbi))) return 0;
        uintptr_t end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                        (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                        PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
        if (!readable) { // the guard page (or something else): the frames above it are still worth reading
            a = end;
            continue;
        }
        if (end > top) end = top;
        size_t words = std::min<size_t>((end - a) / 4, maxWords);
        return CopyNoFault(dst, (const void*)a, words * 4) ? words : 0;
    }
    return 0;
}

static void DumpMainThread(DWORD stalledMs) {
    static uint32_t stack[8192];
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, g_mainTid);
    if (!t) return;
    CONTEXT ctx = {};
    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    size_t n = 0;
    if (SuspendThread(t) != (DWORD)-1) { // nothing that could need a lock while the thread is stopped
        if (GetThreadContext(t, &ctx) && ctx.Esp < g_mainStackTop)
            n = CopyStoppedStack(stack, sizeof(stack) / 4, ctx.Esp, g_mainStackTop);
        ResumeThread(t);
    }
    CloseHandle(t);
    Log("WATCHDOG: main thread outside the game loop for %lu ms - EIP %s, ESP %08lX", stalledMs,
        ModuleOffset(ctx.Eip).c_str(), ctx.Esp);
    std::string line;
    int found = 0;
    for (size_t i = 0; i < n && found < 48; i++) {
        if (!IsCodeAddress(stack[i])) continue;
        line += " " + ModuleOffset(stack[i]);
        found++;
        if (line.size() > 600) {
            Log("  stack:%s", line.c_str());
            line.clear();
        }
    }
    if (!line.empty()) Log("  stack:%s", line.c_str());
}

static DWORD WINAPI WatchdogMain(void*) {
    uint32_t last = 0;
    DWORD lastChange = GetTickCount();
    bool reported = false;
    for (;;) {
        Sleep(1000);
        if (!g_mainTid) continue;
        uint32_t hb = g_heartbeat;
        DWORD now = GetTickCount();
        if (hb != last) {
            if (reported) Log("WATCHDOG: main thread back in the game loop after %lu ms", now - lastChange);
            last = hb;
            lastChange = now;
            reported = false;
        } else if (!reported && now - lastChange >= 15000) {
            reported = true;
            DumpMainThread(now - lastChange);
        }
        // a deferred commit (option 2) waits for the next frame: not longer than 2 s
        int64_t at = g_deferredAt.load();
        if (at && MsSince(at) >= 2000) {
            Log("commit of the last save queued by the watchdog (no frame for 2 s)");
            FlushCommit();
        }
    }
}

// ---------------------------------------------------------------- sampling profiler (Test.Profile=1, -sbprofile)
// While a save runs, a second thread looks every 0.25 ms where the main thread is: its instruction pointer and
// the return addresses into Gothic2.exe on its stack. "G2Dis prof SaveBoost_profile.txt" sums this up per
// engine function (self time and time including everything called from it).
static std::atomic<bool> g_profRun{ false };
static HANDLE g_profThread = nullptr;
static DWORD g_profTid = 0;
static uintptr_t g_profStackTop = 0;
static std::vector<uint32_t> g_profData; // per sample: count n, frame, then n addresses (instruction pointer first)
static int g_profSamples = 0;
static bool g_profFileStarted = false;
static std::atomic<uint32_t> g_profFrame{ 0 }; // frames after loading: the samples are labelled with it
static bool g_profTag = false;
static int g_profIntervalUs = 250; // the game start: 2000 (every sample stops the main thread; a video slows down)

static inline bool AfterCall(const uint8_t* p) {
    return p[-5] == 0xE8 ||                             // call rel32
           (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || // call [disp32] / [reg+disp32]
           (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) || // call [reg+disp8]
           (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10);   // call reg / [reg]
}
static bool IsGothicReturn(uint32_t a) {
    if (a < eng::CODE_LO + 0x10 || a >= eng::CODE_HI) return false;
    return AfterCall((const uint8_t*)(uintptr_t)a);
}

// Return addresses into other modules (Union, its plugins, the renderer; not Windows' own): with -sbprofile also
// written per sample to SaveBoost_profile_dll.txt - those between the instruction pointer and the first
// Gothic2.exe frame, so that time in a library can be traced to the plugin that called it.
struct ProfMod {
    uint32_t lo, hi;
    std::string name;
};
static std::vector<ProfMod> g_profMods; // sorted; built by ProfilerStart (main thread), then only read
static std::vector<uint32_t> g_profDll; // per sample: count, then the addresses
static void ProfBuildModules() {
    g_profMods.clear();
    wchar_t win[MAX_PATH] = {};
    const size_t wl = GetWindowsDirectoryW(win, MAX_PATH);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32W me = {};
    me.dwSize = sizeof me;
    const HMODULE exe = GetModuleHandleA(nullptr);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
        if (me.hModule == exe || (wl && _wcsnicmp(me.szExePath, win, wl) == 0)) continue;
        char name[MAX_PATH] = {};
        WideCharToMultiByte(CP_ACP, 0, me.szModule, -1, name, MAX_PATH, nullptr, nullptr);
        const uint32_t lo = (uint32_t)(uintptr_t)me.modBaseAddr;
        g_profMods.push_back({ lo, lo + me.modBaseSize, name });
    }
    CloseHandle(snap);
    std::sort(g_profMods.begin(), g_profMods.end(), [](const ProfMod& x, const ProfMod& y) { return x.lo < y.lo; });
}
static const ProfMod* ProfModOf(uint32_t a) {
    size_t lo = 0, hi = g_profMods.size();
    while (lo < hi) {
        const size_t m = (lo + hi) / 2;
        if (g_profMods[m].hi <= a) lo = m + 1;
        else hi = m;
    }
    return lo < g_profMods.size() && a >= g_profMods[lo].lo ? &g_profMods[lo] : nullptr;
}
static int DllReturnNoFault(const uint8_t* p) { // a module could have been unloaded meanwhile
    __try {
        return AfterCall(p) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
static bool IsDllReturn(uint32_t a) {
    const ProfMod* m = ProfModOf(a);
    return m && a >= m->lo + 0x1000 && DllReturnNoFault((const uint8_t*)(uintptr_t)a);
}

static DWORD WINAPI ProfilerMain(void*) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, g_profTid);
    if (!t) return 0;
    static uint32_t stack[16384];
    uint32_t sample[128], dll[32];
    LARGE_INTEGER fq, t0, now;
    QueryPerformanceFrequency(&fq);
    const LONGLONG interval = fq.QuadPart * g_profIntervalUs / 1000000;
    while (g_profRun) {
        QueryPerformanceCounter(&t0);
        CONTEXT ctx = {};
        ctx.ContextFlags = CONTEXT_CONTROL;
        size_t words = 0;
        if (SuspendThread(t) != (DWORD)-1) {
            // nothing in here may take a lock: the stopped main thread could hold it (VirtualQuery takes none)
            if (GetThreadContext(t, &ctx) && ctx.Esp < g_profStackTop)
                words = CopyStoppedStack(stack, sizeof(stack) / 4, ctx.Esp, g_profStackTop);
            ResumeThread(t);
        }
        if (ctx.Eip) {
            int n = 0, m = 0;
            sample[n++] = ctx.Eip;
            for (size_t i = 0; i < words && n < 128; i++) {
                if (IsGothicReturn(stack[i])) sample[n++] = stack[i];
                else if (n == 1 && m < 32 && IsDllReturn(stack[i])) dll[m++] = stack[i];
            }
            g_profData.push_back((uint32_t)n);
            g_profData.push_back(g_profFrame.load());
            g_profData.insert(g_profData.end(), sample, sample + n);
            g_profDll.push_back((uint32_t)m);
            g_profDll.insert(g_profDll.end(), dll, dll + m);
            g_profSamples++;
        }
        do {
            QueryPerformanceCounter(&now);
            if (interval - (now.QuadPart - t0.QuadPart) > fq.QuadPart / 1000) Sleep(1); // more than 1 ms left
            else YieldProcessor();
        } while (g_profRun && now.QuadPart - t0.QuadPart < interval);
    }
    CloseHandle(t);
    return 0;
}

static void ProfilerStart(int intervalUs = 250) { // on the main thread, right before saving
    if (!g_cfg.profile || g_profThread || g_isChild) return;
    g_profIntervalUs = intervalUs;
    g_profTid = GetCurrentThreadId();
    g_profStackTop = __readfsdword(4); // TEB: upper end of this thread's stack
    g_profData.clear();
    g_profData.reserve(1 << 20);
    g_profDll.clear();
    g_profDll.reserve(1 << 18);
    if (intervalUs == 2000) g_profMods.clear(); // the game start runs in DllMain: no module list (loader lock)
    else ProfBuildModules();
    g_profSamples = 0;
    g_profRun = true;
    g_profThread = CreateThread(nullptr, 0, ProfilerMain, nullptr, 0, nullptr);
    if (!g_profThread) g_profRun = false;
    else SetThreadPriority(g_profThread, THREAD_PRIORITY_HIGHEST);
}

static bool ProfilerHalt() { // the sampling thread ends; false: none was running
    if (!g_profThread) return false;
    g_profRun = false;
    WaitForSingleObject(g_profThread, 5000);
    CloseHandle(g_profThread);
    g_profThread = nullptr;
    return true;
}

static void ProfilerStop(int slot, const char* label, double ms) { // label: the mode of a save, "Laden", "Start"
    if (!ProfilerHalt()) return;
    std::string path = g_moduleDir + "SaveBoost_profile.txt";
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), g_profFileStarted ? "ab" : "wb") != 0 || !f) return;
    g_profFileStarted = true;
    fprintf(f, "# slot %d mode %s %.1f ms, %d samples\n", slot, label, ms, g_profSamples);
    for (size_t i = 0; i < g_profData.size();) {
        uint32_t n = g_profData[i++];
        uint32_t frame = g_profData[i++];
        if (g_profTag) fprintf(f, "%s%u", label, frame);
        else fputs(label, f);
        for (uint32_t k = 0; k < n; k++, i++) {
            uint32_t a = g_profData[i];
            if (k == 0 && (a < eng::CODE_LO || a >= eng::CODE_HI)) fprintf(f, " %s", ModuleOffset(a).c_str());
            else fprintf(f, " %X", a);
        }
        fputc('\n', f);
    }
    fclose(f);
    Log("profile: %d samples written to SaveBoost_profile.txt", g_profSamples);
    // the same samples with their frames in other modules: "label leaf | module+offset ... | first exe frame"
    static bool dllStarted = false;
    if (g_profMods.empty() || g_profDll.empty()) return;
    path = g_moduleDir + "SaveBoost_profile_dll.txt";
    f = nullptr;
    if (fopen_s(&f, path.c_str(), dllStarted ? "ab" : "wb") != 0 || !f) return;
    dllStarted = true;
    fprintf(f, "# slot %d mode %s %.1f ms, %d samples\n", slot, label, ms, g_profSamples);
    for (size_t i = 0, j = 0; i < g_profData.size() && j < g_profDll.size();) {
        const uint32_t n = g_profData[i++];
        const uint32_t frame = g_profData[i++];
        const uint32_t leaf = g_profData[i], exe1 = n > 1 ? g_profData[i + 1] : 0;
        i += n;
        const uint32_t m = g_profDll[j++];
        if (g_profTag) fprintf(f, "%s%u", label, frame);
        else fputs(label, f);
        fprintf(f, " %s |", leaf < eng::CODE_LO || leaf >= eng::CODE_HI ? ModuleOffset(leaf).c_str() : Fmt("%X", leaf).c_str());
        for (uint32_t k = 0; k < m && j < g_profDll.size(); k++, j++) {
            const ProfMod* pm = ProfModOf(g_profDll[j]);
            if (pm) fprintf(f, " %s+%X", pm->name.c_str(), g_profDll[j] - pm->lo);
            else fprintf(f, " %08X", g_profDll[j]);
        }
        fprintf(f, " | %X\n", exe1);
    }
    fclose(f);
}

// The game start: how long since Windows created the process (for the log). With -sbprofile the start is profiled
// from SaveBoost's DllMain up to the main menu ("Start" in SaveBoost_profile.txt) - if DllMain runs in the game's
// main thread, as with Union.
static bool g_profStartup = false;
static double MsSinceProcessStart() {
    FILETIME c, e, k, u, now;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1;
    GetSystemTimeAsFileTime(&now);
    const uint64_t a = (uint64_t)c.dwHighDateTime << 32 | c.dwLowDateTime;
    const uint64_t b = (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime;
    return b > a ? (double)(b - a) / 10000.0 : 0.0;
}

// ---------------------------------------------------------------- messages at the top left of the screen
// Like the message lines of the coop: each line fades in (0.3 s), stays and fades out (1.5 s) through the opacity of
// its font; at most 4 lines, the oldest goes first. Lines are queued from any thread; the main thread draws them in
// oCGame::ShowDebugInfos (every frame after the world, before the HUD), because zCView::Print draws immediately.
// A line's time starts when it is drawn the first time (a save from the menu shows its line back in the game).
struct Note {
    std::string text;
    uint32_t color;   // 0xAARRGGBB
    int stayMs;
    int64_t shownAt;  // GetTickCount64 of the first frame with this line, 0 = not drawn yet
};
enum : uint32_t { NOTE_WHITE = 0xFFFFFFFF, NOTE_RED = 0xFFFF7878 };
static const int64_t NOTE_IN_MS = 300, NOTE_OUT_MS = 1500;
static const size_t NOTE_MAX = 4;
static CRITICAL_SECTION g_msgCs;
static std::vector<Note> g_noteQueue; // guarded by g_msgCs
static std::vector<Note> g_notes;     // main thread
static std::atomic<bool> g_pendingReinit{ false };

static void QueueNote(const std::string& text, uint32_t color = NOTE_WHITE, int stayMs = 3000) {
    Log("message: %s", text.c_str());
    if (g_benchActive || g_isChild) return;
    if (g_cfg.showTest) stayMs = 30000; // -sbshow: long enough for a screenshot
    EnterCriticalSection(&g_msgCs);
    g_noteQueue.push_back({ text, color, stayMs, 0 });
    LeaveCriticalSection(&g_msgCs);
}

// After a save, depending on the setting "message": nothing, "Spiel gespeichert" or that with the measured times.
static void NoteSaved(int mode, double stallMs, double totalMs) {
    std::string text = "Spiel gespeichert";
    if (g_cfg.message >= 2) {
        if (mode == 0) text += Fmt(" - Vanilla, %d ms", (int)stallMs);
        else if (mode == 2) text += Fmt(" - Effizient, Spiel %d ms angehalten", (int)stallMs);
        else text += Fmt(" - Live-Abbild, Spiel %d ms angehalten, fertig nach %d ms", (int)stallMs, (int)totalMs);
    }
    if (g_cfg.message <= 0) {
        Log("message (switched off): %s", text.c_str());
        return;
    }
    QueueNote(text, NOTE_WHITE, g_cfg.message >= 2 ? 5000 : 3000);
}

// Errors are always shown.
static void NoteFailed(const std::string& detail) {
    QueueNote("Speichern fehlgeschlagen - " + detail, NOTE_RED, 8000);
}

static void DrawNotes() { // main thread, while the frame is drawn
    EnterCriticalSection(&g_msgCs);
    if (!g_noteQueue.empty()) {
        g_notes.insert(g_notes.end(), g_noteQueue.begin(), g_noteQueue.end());
        g_noteQueue.clear();
    }
    LeaveCriticalSection(&g_msgCs);
    if (g_notes.empty()) return;
    const int64_t now = (int64_t)GetTickCount64();
    while (g_notes.size() > NOTE_MAX) g_notes.erase(g_notes.begin());
    for (size_t i = 0; i < g_notes.size();) {
        const Note& n = g_notes[i];
        if (n.shownAt && now - n.shownAt > NOTE_IN_MS + n.stayMs + NOTE_OUT_MS) g_notes.erase(g_notes.begin() + i);
        else i++;
    }
    void* scr = eng::Screen();
    if (g_notes.empty() || !scr) return;
    std::string font = eng::ViewFontName(scr);
    eng::ViewSetFont(scr, "FONT_OLD_10_WHITE_HI.TGA");
    int y = 150;
    for (Note& n : g_notes) {
        if (!n.shownAt) n.shownAt = now;
        int64_t age = now - n.shownAt;
        int64_t a = 255;
        if (age < NOTE_IN_MS) a = 255 * age / NOTE_IN_MS;
        else if (age > NOTE_IN_MS + n.stayMs) a = 255 - 255 * (age - NOTE_IN_MS - n.stayMs) / NOTE_OUT_MS;
        a = std::max<int64_t>(0, std::min<int64_t>(255, a));
        uint32_t alpha = (uint32_t)(((n.color >> 24) * a) / 255);
        eng::ViewSetFontColor(scr, (n.color & 0x00FFFFFF) | (alpha << 24));
        eng::ViewPrint(scr, 50, y, n.text.c_str());
        y += 150;
    }
    eng::ViewSetFontColor(scr, NOTE_WHITE);
    if (!font.empty()) eng::ViewSetFont(scr, font.c_str());
}

// ---------------------------------------------------------------- settings in the game menu (with Union)
// SaveBoost's menu script (in SaveBoost.vdf, compiled by Union's zParserExtender) adds "SaveBoost" to Union's menu in
// the settings. Gothic keeps menu settings in Gothic.ini, these in the section [SAVEBOOST]:
//   saveBar     0 = no saving screen, 1 = the engine's saving screen with its progress bar (Effizient)
//   saveMessage 0 = no message, 1 = "Spiel gespeichert", 2 = with the measured times
//   keys        0 = SaveBoost reacts to no key, 1 = the keys below are active
//   keySave, keyLoad   quicksave, load the quicksave - index into the menu's list:
//               0 = aus, 1..12 = F1..F12, 13..24 = Umschalt+F1..F12, 25..36 = Strg+F1..F12, 37 = as SaveBoost.ini
// Missing entries are created from SaveBoost.ini; after that the menu decides. Without SaveBoost's menu (no Union)
// only SaveBoost.ini counts and nothing is written to Gothic.ini. The saving mode is no setting any more (always
// Effizient): saveMode and keyMode of older versions stay in Gothic.ini untouched and are not read.
static const char* const OPT_SEC = "SAVEBOOST";
static int g_menuState = -1; // -1 not known yet, 0 no SaveBoost menu, 1 SaveBoost menu available

static const int MENU_KEY_INI = 37;
static const int kFKeys[12] = { 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58 };
static int MenuIndexOfKey(const KeyCombo& k) {
    if (!k.dik) return 0;
    for (int f = 0; f < 12; f++) {
        if (kFKeys[f] != k.dik) continue;
        if (k.mods == 0) return 1 + f;
        if (k.mods == KM_SHIFT) return 13 + f;
        if (k.mods == KM_CTRL) return 25 + f;
    }
    return MENU_KEY_INI; // a key the list does not have (SaveBoost.ini)
}
static KeyCombo KeyOfMenuIndex(int i, const KeyCombo& ini) {
    KeyCombo k;
    if (i <= 0) return k;
    if (i >= MENU_KEY_INI) return ini;
    k.dik = kFKeys[(i - 1) % 12];
    int group = (i - 1) / 12;
    k.mods = group == 1 ? KM_SHIFT : group == 2 ? KM_CTRL : 0;
    return k;
}

static void ReadMenuSettings() { // main thread
    if (g_menuState != 1) return;
    g_cfg.saveBar = eng::OptReadInt(OPT_SEC, "saveBar", g_cfg.saveBar ? 1 : 0) != 0;
    g_cfg.message = std::max(0, std::min(2, eng::OptReadInt(OPT_SEC, "saveMessage", g_cfg.message)));
    g_cfg.keysOn = eng::OptReadInt(OPT_SEC, "keys", g_cfg.keysOn ? 1 : 0) != 0;
    g_cfg.keySave = KeyOfMenuIndex(eng::OptReadInt(OPT_SEC, "keySave", MenuIndexOfKey(g_cfg.keySave)), g_cfg.iniKeySave);
    g_cfg.keyLoad = KeyOfMenuIndex(eng::OptReadInt(OPT_SEC, "keyLoad", MenuIndexOfKey(g_cfg.keyLoad)), g_cfg.iniKeyLoad);
}

static std::string KeysText() {
    if (!g_cfg.keysOn) return "keys off";
    return Fmt("keys: quicksave %s, quickload %s", KeyName(g_cfg.keySave).c_str(), KeyName(g_cfg.keyLoad).c_str());
}

static void InitMenuSettings() { // main thread, as soon as the menu scripts are loaded
    if (g_menuState >= 0 || g_isChild) return;
    int state = eng::MenuSymbolState("MENU_OPT_SAVEBOOST");
    if (state < 0) return; // menu scripts not loaded yet: ask again later
    g_menuState = state;
    if (!state) {
        Log("settings: SaveBoost.ini - the game menu has no SaveBoost entry (%s)",
            eng::MenuSymbolState("C_MENU_ITEM_UNION_DEF") == 1
                ? "Union's menu is there, but SaveBoost's menu script was not compiled"
                : "no Union menu: Union or its zParserExtender is not active");
        return;
    }
    if (eng::OptExists(OPT_SEC, "saveMode") && eng::OptReadInt(OPT_SEC, "saveMode", 1) != 1)
        Log("settings: Gothic.ini [SAVEBOOST] saveMode=%d from an older SaveBoost is no longer used - SaveBoost always "
            "saves with Effizient", eng::OptReadInt(OPT_SEC, "saveMode", 1));
    if (!eng::OptExists(OPT_SEC, "saveBar")) eng::OptWriteInt(OPT_SEC, "saveBar", g_cfg.saveBar ? 1 : 0);
    if (!eng::OptExists(OPT_SEC, "saveMessage")) eng::OptWriteInt(OPT_SEC, "saveMessage", g_cfg.message);
    if (!eng::OptExists(OPT_SEC, "keys")) eng::OptWriteInt(OPT_SEC, "keys", g_cfg.keysOn ? 1 : 0);
    if (!eng::OptExists(OPT_SEC, "keySave")) eng::OptWriteInt(OPT_SEC, "keySave", MenuIndexOfKey(g_cfg.iniKeySave));
    if (!eng::OptExists(OPT_SEC, "keyLoad")) eng::OptWriteInt(OPT_SEC, "keyLoad", MenuIndexOfKey(g_cfg.iniKeyLoad));
    ReadMenuSettings();
    Log("settings: game menu (Gothic.ini [SAVEBOOST]) - mode %s, saving screen %s, message %d, %s", ModeName(g_cfg.mode),
        g_cfg.saveBar ? "on" : "off", g_cfg.message, KeysText().c_str());
}

// ---------------------------------------------------------------- clone processes (option 1)
struct ChildRec {
    HANDLE proc = nullptr, watcher = nullptr;
    DWORD pid = 0;
    SessionPtr s;
    double cloneMs = 0;
    bool retry = true; // save again with option 2 if the clone fails (not in measuring runs)
    std::atomic<int> stallUs{ -1 };
    std::atomic<bool> done{ false };
};
static CRITICAL_SECTION g_childCs;
static std::vector<ChildRec*> g_children;
// A clone that fails (for example because another mod's code cannot run in it) makes option 1 unusable for the rest
// of this game: the savegame is written again with option 2 as soon as the game allows saving, and later saves use
// option 2 right away.
static std::atomic<bool> g_mode1Broken{ false };
static std::atomic<int> g_retrySlot{ -1 };

static DWORD WINAPI ChildWatcher(void* p) {
    ChildRec* c = (ChildRec*)p;
    if (WaitForSingleObject(c->proc, (DWORD)g_cfg.childTimeoutSec * 1000) != WAIT_OBJECT_0) {
        Log("clone %lu did not finish within %d s - stopping it", c->pid, g_cfg.childTimeoutSec);
        TerminateProcess(c->proc, CHILD_TIMEOUT);
        WaitForSingleObject(c->proc, 10000);
    }
    DWORD code = 0;
    GetExitCodeProcess(c->proc, &code);
    double total = MsSince(c->s->tStart);
    bool ok = code == CHILD_OK;
    const char* what = ok ? "ok" : code == CHILD_FAIL ? "write error" : code == CHILD_CRASH ? "crash"
                     : code == CHILD_TIMEOUT ? "timeout" : "unexpected exit";
    if (!ok) {
        RecoverSlotDir(c->s->slotDir); // completes an interrupted replacement or removes the incomplete copy
        g_pendingReinit = true;        // the game's savegame list must be read from disk again
    }
    for (int i = 0; i < 200 && c->stallUs < 0; i++) Sleep(5);
    int stall = c->stallUs < 0 ? -1 : c->stallUs / 1000;
    Log("clone %lu finished: %s (exit code 0x%08lX), savegame slot %d complete after %.1f ms", c->pid, what,
        code, c->s->slot, total);
    if (ok) {
        g_bgDoneMs[1] = (int)total;
        NoteSaved(1, stall, total);
    } else if (c->retry) {
        bool first = !g_mode1Broken.exchange(true);
        g_retrySlot = c->s->slot;
        Log("live image failed - slot %d is saved again with option 2, later saves use option 2%s", c->s->slot,
            first ? "" : " (it failed before)");
        QueueNote("Live-Abbild geht hier nicht - SaveBoost speichert mit Effizient", NOTE_WHITE, 4000);
    } else {
        NoteFailed(Fmt("Live-Abbild: %s, der alte Spielstand bleibt erhalten (SaveBoost.log)", what));
    }
    c->done = true;
    return 0;
}

static ChildRec* StartWatcher(HANDLE proc, DWORD pid, const SessionPtr& s, double cloneMs) {
    ChildRec* c = new ChildRec;
    c->proc = proc;
    c->pid = pid;
    c->s = s;
    c->cloneMs = cloneMs;
    c->retry = !g_benchActive;
    EnterCriticalSection(&g_childCs);
    g_children.push_back(c);
    LeaveCriticalSection(&g_childCs);
    c->watcher = CreateThread(nullptr, 0, ChildWatcher, c, 0, nullptr);
    if (!c->watcher) ChildWatcher(c); // no thread: wait right here
    return c;
}

static void ReapChildren() {
    EnterCriticalSection(&g_childCs);
    for (size_t i = 0; i < g_children.size();) {
        ChildRec* c = g_children[i];
        if (c->done && (!c->watcher || WaitForSingleObject(c->watcher, 0) == WAIT_OBJECT_0)) {
            if (c->watcher) CloseHandle(c->watcher);
            CloseHandle(c->proc);
            delete c;
            g_children.erase(g_children.begin() + i);
        } else {
            i++;
        }
    }
    LeaveCriticalSection(&g_childCs);
}

static bool HaveChildren() {
    EnterCriticalSection(&g_childCs);
    bool r = !g_children.empty();
    LeaveCriticalSection(&g_childCs);
    return r;
}

static bool WaitChildren(DWORD timeoutMs) {
    std::vector<HANDLE> hs;
    EnterCriticalSection(&g_childCs);
    for (ChildRec* c : g_children)
        if (c->watcher && !c->done) hs.push_back(c->watcher);
    LeaveCriticalSection(&g_childCs);
    bool ok = true;
    if (!hs.empty()) ok = WaitForMultipleObjects((DWORD)hs.size(), hs.data(), TRUE, timeoutMs) != WAIT_TIMEOUT;
    ReapChildren();
    return ok;
}

// ---------------------------------------------------------------- deferred commit (option 2)
// The new savegame replaces the slot directory only after the game has left the code that saved: other mods may
// still write files when CGameManager::Write_Savegame has returned (for example their own quicksave function
// after calling it), and files they write directly into the slot directory are taken into the savegame by the
// commit. It is queued at the next frame or message loop pass, before anything that reads savegames (barriers),
// at exit, and by the watchdog after 2 s at the latest.
static void OnEfficientDone(const SessionPtr& s, bool ok);
static CRITICAL_SECTION g_commitCs;
static SessionPtr g_deferred;

static void DeferCommit(const SessionPtr& s) {
    EnterCriticalSection(&g_commitCs);
    SessionPtr old;
    old.swap(g_deferred);
    g_deferred = s;
    g_deferredAt = NowTicks();
    LeaveCriticalSection(&g_commitCs);
    if (old) SessionCommit(old, true, OnEfficientDone); // cannot happen (saves start with a barrier), but never lose one
}

static void FlushCommit() {
    if (!g_deferredAt.load()) return;
    SessionPtr s;
    EnterCriticalSection(&g_commitCs);
    s.swap(g_deferred);
    g_deferredAt = 0;
    LeaveCriticalSection(&g_commitCs);
    if (s) SessionCommit(s, true, OnEfficientDone);
}

// ---------------------------------------------------------------- barriers
// Before anything that reads savegames or changes "current", background saving has to be finished.
static void WaitBackground(const char* why) {
    if (g_isChild) return;
    FlushCommit();
    bool writer = !WriterIdle(), children = HaveChildren();
    if (!writer && !children) return;
    int64_t t = NowTicks();
    if (writer && !WriterWaitIdle(300000)) Log("barrier %s: background writer still busy after 300 s", why);
    if (children && !WaitChildren((DWORD)g_cfg.childTimeoutSec * 1000 + 20000)) Log("barrier %s: clone still running", why);
    double ms = MsSince(t);
    if (ms >= 1.0) Log("barrier %s: waited %.1f ms for background saving", why, ms);
}

static bool BackgroundBusy() { return g_deferredAt.load() != 0 || !WriterIdle() || HaveChildren(); }

static bool CanSaveNow(void* gm);
static void __fastcall h_GM_Write_Savegame(void* gm, void*, int slot);

// A savegame whose live image failed is written again (option 2) as soon as the game allows saving - before the
// savegame list is read again, so that a name typed in the save menu is kept. Loading, a level change or a new game
// before that drop it: then the old savegame stays.
static void DropRetry(const char* why) {
    int slot = g_retrySlot.exchange(-1);
    if (slot < 0) return;
    Log("slot %d is not saved again: %s came first", slot, why);
    NoteFailed("Live-Abbild ging nicht, der alte Spielstand bleibt erhalten (SaveBoost.log)");
}

static bool g_inPending = false;
static void ProcessPending() { // main thread only
    if (g_isChild || g_inPending) return;
    g_inPending = true;
    ReapChildren();
    int retry = g_retrySlot.load();
    if (retry >= 0 && !g_inSave && !HaveChildren() && eng::GameMan() && CanSaveNow(eng::GameMan())) {
        g_retrySlot = -1;
        Log("saving slot %d again with option 2 (the live image failed)", retry);
        h_GM_Write_Savegame(eng::GameMan(), nullptr, retry);
    }
    // the savegame list is reloaded only when no savegame is being written any more
    if (g_pendingReinit.load() && !BackgroundBusy() && eng::SavegameManager()) {
        g_pendingReinit = false;
        Log("reloading the savegame list from disk");
        eng::ReinitSavegameManager();
    }
    g_inPending = false;
}

static void Barrier(const char* why) {
    WaitBackground(why);
    ProcessPending();
}

// ====================================================================== original functions
static void (__thiscall* o_GM_Write_Savegame)(void*, int);
static void (__thiscall* o_GM_Read_Savegame)(void*, int);
static void (__thiscall* o_GM_Menu)(void*, int);
static int  (__thiscall* o_GM_HandleEvent)(void*, int);
static void (__thiscall* o_G_WriteSavegame)(void*, int, int);
static void (__thiscall* o_G_LoadSavegame)(void*, int, int);
static void (__thiscall* o_G_ChangeLevel)(void*, const zSTRING*, const zSTRING*);
static void (__thiscall* o_G_OpenSavescreen)(void*, int);
static void (__thiscall* o_G_CloseSavescreen)(void*);
static void (__thiscall* o_G_Render)(void*);
static void (__thiscall* o_G_ShowDebugInfos)(void*);
static void (__thiscall* o_SI_UpdateThumbPic)(void*, void*);
static void (__thiscall* o_SM_Init)(void*);
static void (__thiscall* o_SM_SetAndWriteSavegame)(void*, int, void*);
static void (__thiscall* o_SM_CopyToCurrent)(void*, int);
static void (__thiscall* o_SM_CopyFromCurrent)(void*, int);
static void (__thiscall* o_SM_ClearCurrent)(void*);
static void (__thiscall* o_MS_ScreenInit)(void*);
static int  (__thiscall* o_zERR_Report)(void*, int, int, const zSTRING*, int, unsigned, int, const char*, const char*);
static int  (__thiscall* o_W_SaveWorld)(void*, const zSTRING*, int, int, int);
static void (__cdecl* o_SysEvent)();
static void (__cdecl* o_Input_GetInput)();
static VOID (WINAPI* o_ExitProcess)(UINT);
static BOOL (WINAPI* o_TerminateProcess)(HANDLE, UINT);
static BOOL (WINAPI* o_GetUserNameA)(LPSTR, LPDWORD);

// GetUserNameA asks a Windows service (an RPC call). The clone has no connection to it and is stopped by
// Windows when it tries, so the name is asked once in the game and remembered.
static char g_userName[257];
static DWORD g_userNameLen = 0; // with the terminating zero; 0 = not known yet

static BOOL WINAPI h_GetUserNameA(LPSTR buf, LPDWORD size) {
    if (!g_userNameLen) {
        DWORD n = sizeof(g_userName);
        if (!g_isChild && o_GetUserNameA(g_userName, &n)) {
            g_userNameLen = n;
        } else if (g_isChild) {
            n = GetEnvironmentVariableA("USERNAME", g_userName, sizeof(g_userName));
            if (!n || n >= sizeof(g_userName)) strcpy_s(g_userName, "Player");
            g_userNameLen = (DWORD)strlen(g_userName) + 1;
        } else {
            return FALSE; // error code from the original
        }
    }
    if (!size) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!buf || *size < g_userNameLen) {
        *size = g_userNameLen;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buf, g_userName, g_userNameLen);
    *size = g_userNameLen;
    return TRUE;
}

static void PrimeUserName() { // before cloning: the clone gets the remembered name
    char buf[257];
    DWORD n = sizeof(buf);
    if (o_GetUserNameA) h_GetUserNameA(buf, &n);
}

// ---------------------------------------------------------------- item and NPC visuals while saving (modes 1, 2)
// oCItem::Archive and oCNpc::Archive take the object's visual away while the object is written (visuals are not
// stored in savegames) and put it back afterwards - both times through SetVisual, which takes the object out of
// the world and inserts it again: movement, collision, BSP tree and the renderer (with the D3D11 renderer this was
// half of the whole saving time). The archiver only looks at the visual pointer and the "show visual" bit, so
// while SaveBoost saves, only these two are switched: the file is the same and the world is not touched.
static void (__thiscall* o_IT_SetVisual)(void*, void*);
static void (__thiscall* o_NPC_SetVisual)(void*, void*);
static bool g_fastVisuals = false; // active for this thread
static DWORD g_fastVisualsTid = 0;
struct HiddenVisual { void* obj; void* visual; uint8_t bits; };
static HiddenVisual g_hidden[16];
static int g_hiddenN = 0;
static unsigned g_hiddenTotal = 0, g_hiddenNotShown = 0, g_hiddenPassed = 0;

static bool SwitchVisual(void* obj, void* vis, uintptr_t ret, uintptr_t raHide, uintptr_t raShow) {
    if (!g_fastVisuals || GetCurrentThreadId() != g_fastVisualsTid) return false;
    if (ret == raHide) {
        void* cur = eng::Field<void*>(obj, eng::VOB_visual);
        if (vis || !cur || g_hiddenN >= 16) {
            g_hiddenPassed++;
            return false;
        }
        uint8_t bits = eng::Field<uint8_t>(obj, eng::VOB_bits);
        g_hidden[g_hiddenN++] = { obj, cur, bits };
        eng::SetField<void*>(obj, eng::VOB_visual, nullptr); // what zCVob::SetVisual(NULL) changes
        eng::SetField<uint8_t>(obj, eng::VOB_bits, (uint8_t)(bits & ~1));
        g_hiddenTotal++;
        if (!(bits & 1)) g_hiddenNotShown++;
        return true;
    }
    if (ret == raShow && g_hiddenN > 0) {
        HiddenVisual& h = g_hidden[g_hiddenN - 1];
        if (h.obj != obj || h.visual != vis || eng::Field<void*>(obj, eng::VOB_visual)) {
            g_hiddenPassed++;
            return false;
        }
        eng::SetField<void*>(obj, eng::VOB_visual, vis);
        eng::SetField<uint8_t>(obj, eng::VOB_bits, h.bits);
        g_hiddenN--;
        return true;
    }
    return false;
}

static void __fastcall h_IT_SetVisual(void* item, void*, void* vis) {
    if (!SwitchVisual(item, vis, (uintptr_t)_ReturnAddress(), eng::RA_IT_Archive_Hide, eng::RA_IT_Archive_Show))
        o_IT_SetVisual(item, vis);
}
static void __fastcall h_NPC_SetVisual(void* npc, void*, void* vis) {
    if (!SwitchVisual(npc, vis, (uintptr_t)_ReturnAddress(), eng::RA_NPC_Archive_Hide, eng::RA_NPC_Archive_Show))
        o_NPC_SetVisual(npc, vis);
}

static bool g_fastVisualsOk = false; // both hooks installed
static void BeginFastVisuals() {
    if (!g_cfg.fastVisuals || !g_fastVisualsOk) return;
    g_hiddenN = 0;
    g_hiddenTotal = g_hiddenNotShown = g_hiddenPassed = 0;
    g_fastVisualsTid = GetCurrentThreadId();
    g_fastVisuals = true;
}
static void EndFastVisuals() {
    if (!g_fastVisuals) return;
    g_fastVisuals = false;
    while (g_hiddenN > 0) { // only if the engine did not put a visual back: never leave an object without it
        HiddenVisual& h = g_hidden[--g_hiddenN];
        eng::SetField<void*>(h.obj, eng::VOB_visual, h.visual);
        eng::SetField<uint8_t>(h.obj, eng::VOB_bits, h.bits);
        Log("WARNING: visual of object %p was not put back by the engine - restored", h.obj);
    }
    Log("  %u item/NPC visuals switched directly (%u of them hidden before, %u calls left to the engine)",
        g_hiddenTotal, g_hiddenNotShown, g_hiddenPassed);
}

// ---------------------------------------------------------------- comparison test: deterministic savegames
// zCVob::ArchivePacked never sets bit 7 of the second byte of its packed flags: the bit is whatever was on the
// stack (loading ignores it). Different call paths leave different stack contents, so savegames of the same game
// state can differ in that bit. During the comparison test the stack area is cleared before, in every mode.
static void (__fastcall* o_VOB_ArchivePacked)(void*, void*);
static bool g_testDeterministic = false; // set by the comparison test (inherited by the clone)
static __declspec(noinline) void ClearStackBelow() {
    volatile uint8_t area[1024];
    SecureZeroMemory((void*)area, sizeof(area));
}
static void __fastcall h_VOB_ArchivePacked(void* vob, void* arc) {
    if (g_testDeterministic) ClearStackBelow();
    o_VOB_ArchivePacked(vob, arc);
}

static void SetRedirect(const SessionPtr& s, Disp d) {
    g_redir.session = s;
    g_redir.disp = d;
    g_redir.tid = GetCurrentThreadId();
}
static void ClearRedirect() { g_redir.session.reset(); }

// The engine's saving screen with its progress bar (setting "Ladebalken beim Speichern", modes 0 and 2).
static int g_barOverride = -1; // measuring run / comparison test: 0 or 1 instead of the setting
static bool ShowSaveBar() { return g_barOverride >= 0 ? g_barOverride != 0 : g_cfg.saveBar; }

// The progress bar draws the whole screen for every percent it moves and waits for the monitor each time (about two
// thirds of a save with the bar). While SaveBoost saves (option 2, direct saves) it is drawn at most every 120 ms;
// the steps in between only remember the value. Vanilla (option 0) stays as the game does it.
static void (__thiscall* o_PB_SetPercent)(void*, int, zSTRING);
static bool g_barThrottle = false;
static double g_barIntervalMs = 120.0; // saving: at most every 120 ms; loading: every 50 ms
static int64_t g_barDrawnAt = 0;
static int g_barDrawn = 0, g_barSkipped = 0;
static bool g_barMeasure = false; // loading with profiling: time spent in the progress bar
static double g_barMs = 0;
static int g_barCalls = 0;
static void __fastcall h_PB_SetPercent(void* bar, void*, int percent, zSTRING text) {
    if (g_barThrottle && !g_isChild && percent < 100) {
        if (g_barDrawnAt && MsSince(g_barDrawnAt) < g_barIntervalMs) {
            g_barSkipped++;
            eng::ZFree(&text); // the argument belongs to the called function
            return;
        }
        g_barDrawnAt = NowTicks();
        g_barDrawn++;
    }
    if (g_barMeasure && !g_isChild) {
        int64_t t = NowTicks();
        o_PB_SetPercent(bar, percent, text);
        g_barMs += MsSince(t);
        g_barCalls++;
        return;
    }
    o_PB_SetPercent(bar, percent, text);
}
static void BarThrottleBegin() {
    g_barThrottle = ShowSaveBar() && o_PB_SetPercent;
    g_barIntervalMs = 120.0;
    g_barDrawnAt = 0;
    g_barDrawn = g_barSkipped = 0;
}
// Loading: the game redraws the loading bar several hundred times per load (each time the whole loading screen) -
// with the D3D11 renderer about 5 % of a load. 20 times per second still looks the same.
static void BarThrottleLoadBegin() {
    g_barThrottle = o_PB_SetPercent != nullptr;
    g_barIntervalMs = 50.0;
    g_barDrawnAt = 0;
    g_barDrawn = g_barSkipped = 0;
}
static void BarThrottleLoadEnd() {
    if (g_barThrottle && (g_barDrawn || g_barSkipped))
        Log("  loading bar drawn %d times, %d steps in between skipped", g_barDrawn, g_barSkipped);
    g_barThrottle = false;
}
static void BarThrottleEnd() {
    if (g_barThrottle && (g_barDrawn || g_barSkipped))
        Log("  saving screen: progress bar drawn %d times, %d steps in between skipped", g_barDrawn, g_barSkipped);
    g_barThrottle = false;
}

// ---------------------------------------------------------------- fast name table of the BinSafe archiver
// SAVEDAT.SAV is written by zCArchiverBinSafe. It keeps the name of every entry in a GETStringMap with only 97
// buckets and, for every new name, walks the whole chain twice comparing strings (GetElement, then SetAt). The
// script variables are written as "symValue<symbol>_<element>": New Balance has about 70 000 of them, which made
// SAVEDAT.SAV cost about 0.3 s. While SaveBoost saves, a side index finds the entries directly. The table itself is
// still built by the game's own SetAt - same entries, same chains, same order - so the file stays byte for byte
// the same (the comparison test checks it against option 0, which does not use the index).
namespace sm {
struct Entry { Entry* next; uint32_t bucket; uint32_t index; char** name; uint32_t* value; };
struct Map { void* unknown; Entry** buckets; uint32_t bucketCount; int32_t count; };
static_assert(sizeof(Entry) == 0x14, "GETStringMap entry");

inline uint32_t Hash(const char* s) { // as GETStringMap: h = h * 33 + (signed char)c
    uint32_t h = 0;
    for (; *s; s++) h = h * 33 + (uint32_t)(int32_t)(signed char)*s;
    return h;
}
inline uint32_t Mix(uint32_t h) {
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h;
}

struct Index {
    struct Slot { uint32_t h; Entry* e; };
    Map* map = nullptr;
    Entry** buckets = nullptr;
    uint32_t bucketCount = 0;
    int32_t count = 0;
    uint64_t lastUse = 0;
    std::vector<Slot> slots; // open addressing, size a power of two, at most half full
    uint32_t used = 0;

    Entry* Find(uint32_t h, const char* key) const {
        if (slots.empty()) return nullptr;
        uint32_t mask = (uint32_t)slots.size() - 1;
        for (uint32_t i = Mix(h) & mask;; i = (i + 1) & mask) {
            const Slot& s = slots[i];
            if (!s.e) return nullptr;
            if (s.h == h && strcmp(*s.e->name, key) == 0) return s.e;
        }
    }
    void Add(uint32_t h, Entry* e) { // the name of e is not in the index yet
        if ((used + 1) * 2 > slots.size()) {
            std::vector<Slot> old;
            old.swap(slots);
            slots.assign(old.empty() ? 1024 : old.size() * 2, Slot{ 0, nullptr });
            used = 0;
            for (const Slot& s : old)
                if (s.e) Add(s.h, s.e);
        }
        uint32_t mask = (uint32_t)slots.size() - 1;
        uint32_t i = Mix(h) & mask;
        while (slots[i].e) i = (i + 1) & mask;
        slots[i] = { h, e };
        used++;
    }
    // Reads the table as GETStringMap finds names in it: in the bucket of their hash, the first one of a chain.
    bool Rebuild(Map* m) {
        slots.clear();
        used = 0;
        map = m;
        buckets = m->buckets;
        bucketCount = m->bucketCount;
        count = m->count;
        uint32_t limit = (uint32_t)(m->count > 0 ? m->count : 0) + 4096, seen = 0; // broken chains: give up
        for (uint32_t b = 0; b < bucketCount; b++)
            for (Entry* e = buckets[b]; e; e = e->next) {
                if (++seen > limit) return false;
                const char* n = e->name ? *e->name : nullptr;
                if (!n) continue;
                uint32_t h = Hash(n);
                if (h % bucketCount == b && !Find(h, n)) Add(h, e);
            }
        return true;
    }
};
} // namespace sm

static sm::Entry* (__thiscall* o_SM_GetElement)(sm::Map*, const char*, uint32_t*, uint32_t);
static uint32_t (__thiscall* o_SM_SetAt)(sm::Map*, const char*, uint32_t*);
static void (__thiscall* o_BS_Close)(void*);
static bool g_fastArcOk = false; // all three hooks in place
static bool g_fastArc = false;
static DWORD g_fastArcTid = 0;
static sm::Index g_smIdx[4];
static uint64_t g_smUse = 0;
static uint32_t g_smFinds = 0, g_smInserts = 0, g_smRebuilds = 0;

static bool FastArcActive() { return g_fastArc && GetCurrentThreadId() == g_fastArcTid; }
static void SmDrop(sm::Map* m) {
    for (sm::Index& x : g_smIdx)
        if (x.map == m) x = sm::Index();
}
static sm::Index* SmIndexFor(sm::Map* m) {
    if (!m->buckets || !m->bucketCount) return nullptr; // empty: the game's code is just as fast
    sm::Index* idx = nullptr;
    for (sm::Index& x : g_smIdx)
        if (x.map == m) idx = &x;
    if (!idx) {
        idx = &g_smIdx[0];
        for (sm::Index& x : g_smIdx)
            if (x.lastUse < idx->lastUse) idx = &x;
        *idx = sm::Index();
    }
    idx->lastUse = ++g_smUse;
    if (idx->map != m || idx->buckets != m->buckets || idx->bucketCount != m->bucketCount || idx->count != m->count) {
        g_smRebuilds++;
        if (!idx->Rebuild(m)) {
            *idx = sm::Index();
            return nullptr;
        }
    }
    return idx;
}

static sm::Entry* __fastcall h_SM_GetElement(sm::Map* m, void*, const char* key, uint32_t* bucket, uint32_t value) {
    if (value != 0xFFFFFFFFu || !key || !FastArcActive()) return o_SM_GetElement(m, key, bucket, value);
    sm::Index* idx = SmIndexFor(m);
    if (!idx) return o_SM_GetElement(m, key, bucket, value);
    uint32_t h = sm::Hash(key);
    *bucket = h % m->bucketCount;
    g_smFinds++;
    return idx->Find(h, key);
}

static uint32_t __fastcall h_SM_SetAt(sm::Map* m, void*, const char* key, uint32_t* value) {
    if (!key || !FastArcActive()) return o_SM_SetAt(m, key, value);
    sm::Index* idx = SmIndexFor(m);
    if (!idx) {
        SmDrop(m); // a new table (its first name): nothing of an older one may stay
        return o_SM_SetAt(m, key, value);
    }
    uint32_t h = sm::Hash(key);
    if (sm::Entry* e = idx->Find(h, key)) return e->index; // as SetAt: the name is there - its number
    uint32_t b = h % m->bucketCount;
    sm::Entry* head = m->buckets[b];
    m->buckets[b] = nullptr; // SetAt walks the chain only to look for the name, which is not in it
    uint32_t r = o_SM_SetAt(m, key, value);
    if (sm::Entry* e = m->buckets[b]) {
        e->next = head; // the new entry in front of the chain, as SetAt puts it
        idx->Add(h, e);
        g_smInserts++;
    } else {
        m->buckets[b] = head;
    }
    idx->count = m->count;
    return r;
}

// Reading SAVEDAT.SAV: zCArchiverBinSafe::ReadHeader puts the names of the file into the table (SetAtForce, into
// the bucket stored in the file), then every entry the scripts read is looked up by name - the same long chains.
// With -sbloadbench the last load also asks the game's own Lookup and compares (g_smVerify).
static uint32_t (__thiscall* o_SM_Lookup)(sm::Map*, const char*, uint32_t**, uint32_t);
static bool g_smVerify = false;
static uint32_t g_smChecked = 0, g_smMismatch = 0;
static uint32_t __fastcall h_SM_Lookup(sm::Map* m, void*, const char* key, uint32_t** value, uint32_t index) {
    if (index != 0xFFFFFFFFu || !key || !FastArcActive()) return o_SM_Lookup(m, key, value, index);
    sm::Index* idx = SmIndexFor(m);
    if (!idx) return o_SM_Lookup(m, key, value, index);
    g_smFinds++;
    sm::Entry* e = idx->Find(sm::Hash(key), key);
    if (g_smVerify) {
        uint32_t* v = nullptr;
        uint32_t r = o_SM_Lookup(m, key, &v, index);
        g_smChecked++;
        if (r != (e ? e->index : 0xFFFFFFFFu) || (e && v != e->value)) {
            if (++g_smMismatch <= 5) Log("NAME INDEX MISMATCH for \"%s\": game %u, index %u", key, r, e ? e->index : 0xFFFFFFFFu);
        }
    }
    if (!e) return 0xFFFFFFFFu; // as Lookup: not found, the value pointer stays as it was
    *value = e->value;
    return e->index;
}

static void __fastcall h_BS_Close(void* arc, void*) {
    if (FastArcActive()) SmDrop(eng::Field<sm::Map*>(arc, 0x98)); // Close frees the table's entries
    o_BS_Close(arc);
#ifdef SB_G1
    LoadFastArcClosed();
#endif
}

// Saving and loading switch the index on for their thread; nested calls (a load through two hooked functions)
// share it, the outermost one ends it.
static int g_fastArcDepth = 0;
static void FastArcBegin() {
    if (g_fastArcDepth++ > 0) return;
    for (sm::Index& x : g_smIdx) x = sm::Index();
    g_smFinds = g_smInserts = g_smRebuilds = 0;
    g_fastArcTid = GetCurrentThreadId();
    g_fastArc = g_fastArcOk;
}
static void FastArcEnd() {
    if (g_fastArcDepth <= 0 || --g_fastArcDepth > 0) return;
    if (g_fastArc && (g_smFinds || g_smInserts))
        Log("  name table (SAVEDAT.SAV): %u names added, %u looked up through the index", g_smInserts, g_smFinds);
    g_fastArc = false;
    for (sm::Index& x : g_smIdx) x = sm::Index();
}

// oCGame::PostSaveGameProcessing puts the NPCs' items back into their hands, lights the fires again and restarts
// visual effects - for the game that goes on. The clone only writes the savegame and ends; there these steps would
// reach the graphics driver (for example GD3D11 creates buffers for the items), which the clone does not have.
// The savegame does not change: the world is already written, and SAVEDAT.SAV does not contain these objects.
static void (__thiscall* o_G_PostSaveGameProcessing)(void*);
static void __fastcall h_G_PostSaveGameProcessing(void* game, void*) {
    if (g_isChild) return;
    o_G_PostSaveGameProcessing(game);
}

// ====================================================================== mode 0: vanilla (the game's own saving)
static void SaveVanilla(void* gm, int slot) {
    g_io = IoStats();
    g_io.active = true;
    int64_t t = NowTicks();
    g_skipSaveScreen = !ShowSaveBar();
    o_GM_Write_Savegame(gm, slot);
    g_skipSaveScreen = false;
    double ms = MsSince(t);
    g_io.active = false;
    LogProfile(slot, 0, ms);
    Log("  real file I/O: %llu write calls (%.2f MB), %llu seeks, %llu position queries, %llu files created",
        g_io.writeCalls, g_io.writeBytes / 1048576.0, g_io.seekCalls, g_io.posCalls, g_io.creates);
    g_bgDoneMs[0] = (int)ms;
    NoteSaved(0, ms, ms);
}

// ====================================================================== mode 2: efficient saving
static void OnEfficientDone(const SessionPtr& s, bool ok) { // background thread
    double total = MsSince(s->tStart);
    if (s->nothingSaved) return; // logged by the commit; no message: the game did not save
    Log("save slot %d [Effizient]: %s after %.1f ms (background: copy %.1f ms, write %.1f ms, %d files, %.2f MB)",
        s->slot, ok ? "savegame complete" : "FAILED", total, s->copyMs, s->writeMs, (int)s->files, s->bytes / 1048576.0);
    if (ok) {
        g_bgDoneMs[2] = (int)total;
        NoteSaved(2, s->stallMs, total);
    } else {
        g_pendingReinit = true;
        NoteFailed("der alte Spielstand bleibt erhalten (SaveBoost.log)");
    }
}

static void SaveEfficient(void* gm, int slot) {
    SessionPtr s = NewSession(slot, 2);
    if (s->savesDir.empty()) {
        Log("savegame directory unknown - saving normally");
        SaveVanilla(gm, slot);
        return;
    }
    SessionSnapshotSlot(s);
    SessionPrepare(s, true);
    SetRedirect(s, Disp::Async);
    g_skipSaveScreen = !ShowSaveBar();
    BarThrottleBegin();
    FastArcBegin();
    BeginFastVisuals();
    o_GM_Write_Savegame(gm, slot);
    EndFastVisuals();
    FastArcEnd();
    BarThrottleEnd();
    g_skipSaveScreen = false;
    SessionFinishOpenFiles(s);
    ClearRedirect();
    s->stallMs = MsSince(s->tStart);
    LogProfile(slot, 2, s->stallMs);
    Log("  %d engine files written in memory", (int)s->redirected);
    DeferCommit(s);
}

// oCGame::WriteSavegame called directly for a savegame slot - not by CGameManager::Write_Savegame: the console
// ("save game") or another mod. Saved like option 2, but files of the slot that are not rewritten stay, as with
// vanilla (the savegame's SAVEINFO.SAV and thumbnail are written only by CGameManager::Write_Savegame).
static void SaveDirect(void* game, int slot, int saveGlobals) {
    SessionPtr s = NewSession(slot, 2);
    if (s->savesDir.empty()) {
        o_G_WriteSavegame(game, slot, saveGlobals);
        return;
    }
    s->keepOld = true;
    SessionSnapshotSlot(s);
    SessionPrepare(s, true);
    SetRedirect(s, Disp::Async);
    g_skipSaveScreen = !ShowSaveBar();
    BarThrottleBegin();
    FastArcBegin();
    BeginFastVisuals();
    o_G_WriteSavegame(game, slot, saveGlobals);
    EndFastVisuals();
    FastArcEnd();
    BarThrottleEnd();
    g_skipSaveScreen = false;
    SessionFinishOpenFiles(s);
    ClearRedirect();
    s->stallMs = MsSince(s->tStart);
    Log("save slot %d [direct]: game blocked %.1f ms, %d engine files written in memory", slot, s->stallMs,
        (int)s->redirected);
    DeferCommit(s);
}

// ====================================================================== mode 1: live image (process clone)
enum class CloneState { Idle, Deferred, Cloned, Fallback, Child };
struct CloneCtx {
    bool armed = false;
    CloneState state = CloneState::Idle;
    int slot = -1, gameSlot = -1, saveGlobals = 1;
    void* game = nullptr;
    SessionPtr session;
    ChildRec* rec = nullptr;
    int64_t t0 = 0;
};
static CloneCtx g_clone;

// Where the clone crashed: the instruction (module+offset), for an access violation the address and what it is in
// the clone and in the game, and the return addresses on the stack.
static void LogChildCrash(EXCEPTION_POINTERS* ep, const char* kind) {
    EXCEPTION_RECORD* er = ep->ExceptionRecord;
    std::string what;
    if ((er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || er->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        er->NumberParameters >= 2) {
        uintptr_t data = er->ExceptionInformation[1];
        ULONG_PTR op = er->ExceptionInformation[0];
        MEMORY_BASIC_INFORMATION m = {};
        VirtualQuery((void*)data, &m, sizeof(m));
        if (g_isChild)
            what = Fmt(" - %s %08X | in the clone: state %lX type %lX protect %lX, allocation %08X | in the game: %s",
                       op == 0 ? "reading" : op == 1 ? "writing" : "executing", (unsigned)data, m.State, m.Type,
                       m.Protect, (unsigned)(uintptr_t)m.AllocationBase, DescribeGameMemory(data).c_str());
        else
            what = Fmt(" - %s %08X | memory: state %lX type %lX protect %lX, allocation %08X",
                       op == 0 ? "reading" : op == 1 ? "writing" : "executing", (unsigned)data, m.State, m.Type,
                       m.Protect, (unsigned)(uintptr_t)m.AllocationBase);
    }
    Log("crash: %sexception 0x%08lX at %s%s", kind, er->ExceptionCode,
        ModuleOffset((uint32_t)(uintptr_t)er->ExceptionAddress).c_str(), what.c_str());
    const uint32_t* sp = (const uint32_t*)(uintptr_t)ep->ContextRecord->Esp;
    MEMORY_BASIC_INFORMATION st = {};
    if (!VirtualQuery(sp, &st, sizeof(st))) return;
    size_t n = std::min<size_t>(((uintptr_t)st.BaseAddress + st.RegionSize - (uintptr_t)sp) / 4, 8192);
    std::string line;
    int found = 0;
    for (size_t i = 0; i < n && found < 40; i++) {
        if (!IsCodeAddress(sp[i])) continue;
        line += " " + ModuleOffset(sp[i]);
        if (++found % 12 == 0) {
            Log("  stack:%s", line.c_str());
            line.clear();
        }
    }
    if (!line.empty()) Log("  stack:%s", line.c_str());
}

// The name of one of the game's objects (zCObject: table in the game's .rdata, name zSTRING at +0x10), if p is one
static bool CrashObjectName(uintptr_t p, char* out, size_t cap) {
    __try {
        out[0] = 0;
        if (p < 0x10000) return false;
        const uint32_t vt = *(const uint32_t*)p;
        if (vt < eng::RDATA_LO || vt >= eng::RDATA_HI) return false;
        const char* s = *(const char* const*)(p + 0x18);
        const uint32_t len = *(const uint32_t*)(p + 0x1C);
        if (!s || len == 0 || len >= cap) return false;
        memcpy(out, s, len);
        out[len] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
static uint32_t CrashReadDword(uintptr_t p) {
    __try {
        return *(const uint32_t*)p;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
// named objects in the registers and in the first 0x80 bytes of the objects ecx, esi and edi point to
static void LogCrashObjects(const CONTEXT* c) {
    std::string s;
    char name[104];
    const struct { const char* reg; uint32_t v; } regs[] = { { "eax", c->Eax }, { "ebx", c->Ebx }, { "ecx", c->Ecx },
        { "edx", c->Edx }, { "esi", c->Esi }, { "edi", c->Edi }, { "ebp", c->Ebp } };
    for (const auto& r : regs)
        if (CrashObjectName(r.v, name, sizeof name)) s += Fmt("%s%s %08X %s", s.empty() ? "" : ", ", r.reg, r.v, name);
    for (const auto& r : regs) {
        if (strcmp(r.reg, "ecx") && strcmp(r.reg, "esi") && strcmp(r.reg, "edi")) continue;
        for (uint32_t off = 0; off < 0x80 && r.v >= 0x10000; off += 4) {
            const uint32_t p = CrashReadDword(r.v + off);
            if (p && CrashObjectName(p, name, sizeof name))
                s += Fmt("%s[%s+%X] %08X %s", s.empty() ? "" : ", ", r.reg, off, p, name);
        }
    }
    if (!s.empty()) Log("  objects: %s", s.c_str());
}

// The game itself (not the clone): the first serious exceptions are logged where they happen - Gothic's crash
// dialog does not say in which module or SaveBoost function it was. Only logged, everything else goes on as before
// (a module's own __try, the game's crash dialog).
static LONG CALLBACK MainVectoredHandler(EXCEPTION_POINTERS* ep) {
    static LONG s_logged = 0;
    switch (ep->ExceptionRecord->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        if (g_isChild || InterlockedIncrement(&s_logged) > 3) break;
        {
            const CONTEXT* c = ep->ContextRecord;
            Log("exception in thread %lu%s (a module may handle it itself; if not, the game's crash dialog follows)",
                GetCurrentThreadId(), GetCurrentThreadId() == g_mainTid ? " (main thread)" : "");
            Log("  eax %08lX ebx %08lX ecx %08lX edx %08lX esi %08lX edi %08lX ebp %08lX esp %08lX", c->Eax, c->Ebx,
                c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
            LogCrashObjects(c);
            LogChildCrash(ep, "");
        }
        break;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG CALLBACK ChildVectoredHandler(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        LogChildCrash(ep, "");
        TerminateSelf(CHILD_CRASH);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
static LONG WINAPI ChildUnhandledFilter(EXCEPTION_POINTERS* ep) {
    LogChildCrash(ep, "unhandled ");
    TerminateSelf(CHILD_CRASH);
}

// First thing in the clone: no window, sound or Direct3D calls are allowed from here on.
static void ChildSetup() {
    g_isChild = true;
    LogReopenInChild();
    SaveIoChildReset();
    AddVectoredExceptionHandler(1, ChildVectoredHandler);
    SetUnhandledExceptionFilter(ChildUnhandledFilter);
    if (void* game = eng::Game()) {
        eng::SetField<void*>(game, eng::G_progressBar, nullptr);
        if (void* world = eng::GameWorld(game)) eng::SetField<void*>(world, eng::W_progressBar, nullptr);
    }
    Log("clone process %lu started, writing slot %d (%d views of the game copied, %u KB)", GetCurrentProcessId(),
        g_clone.slot, g_cloneViewsRestored, g_cloneViewsKB);
    LogCloneSkippedViews();
}

// Called instead of oCSavegameInfo::UpdateThumbPic while saving in mode 1 (oCGame::WriteSavegame was skipped).
static void LiveImageClone(void* info, void* tex) {
    SessionPtr s = g_clone.session ? g_clone.session : NewSession(g_clone.slot, 1);
    g_clone.session = s;
    // 1. the thumbnail needs Direct3D: make it here and keep THUMB.SAV in memory
    int64_t t = NowTicks();
    SetRedirect(s, Disp::Capture);
    o_SI_UpdateThumbPic(info, tex);
    SessionFinishOpenFiles(s);
    ClearRedirect();
    g_prof.thumb += MsSince(t);

    // 2. clone the process
    PrimeUserName();
    HANDLE proc = nullptr;
    DWORD pid = 0;
    double cloneMs = 0;
    CloneResult r = s->savesDir.empty() ? CloneResult::Failed : CloneProcess(&proc, &pid, &cloneMs);
    if (r == CloneResult::Child) {
        ChildSetup();
        g_clone.state = CloneState::Child;
        SessionPrepare(s, false);
        SetRedirect(s, Disp::Sync);
        int64_t tw = NowTicks();
        FastArcBegin();
        BeginFastVisuals();
        o_G_WriteSavegame(g_clone.game, g_clone.gameSlot, g_clone.saveGlobals);
        EndFastVisuals();
        FastArcEnd();
        SessionWriteCaptured(s);
        Log("oCGame::WriteSavegame took %.1f ms in the clone (world %.1f ms, copy of current %.1f ms)", MsSince(tw),
            g_prof.world, g_prof.copy);
        return; // the engine continues with SAVEINFO.SAV (still redirected); SaveLiveImage then commits
    }
    if (r == CloneResult::Parent) {
        g_clone.state = CloneState::Cloned;
        g_prof.clone = cloneMs;
        Log("clone process %lu created in %.1f ms", pid, cloneMs);
        g_clone.rec = StartWatcher(proc, pid, s, cloneMs);
        SetRedirect(s, Disp::Discard); // SAVEINFO.SAV is written by the clone
        return;
    }

    // 3. cloning is not possible right now: save normally in this process
    Log("live image not possible - saving synchronously");
    g_clone.state = CloneState::Fallback;
    SessionPrepare(s, false);
    SetRedirect(s, Disp::Sync);
    int64_t tw = NowTicks();
    FastArcBegin();
    BeginFastVisuals();
    o_G_WriteSavegame(g_clone.game, g_clone.gameSlot, g_clone.saveGlobals);
    EndFastVisuals();
    FastArcEnd();
    g_prof.game += MsSince(tw);
    SessionWriteCaptured(s);
}

static void SaveLiveImage(void* gm, int slot) {
    g_clone = CloneCtx();
    g_clone.armed = true;
    g_clone.slot = slot;
    g_clone.t0 = NowTicks();
    // Files that other modules write into the slot directory before the clone is made stay in memory, like the
    // thumbnail, and the clone (or the fallback) writes them with the savegame - for example Union's zParserExtender
    // writes Triggers.sav in Game_SaveEnd, which Union calls around oCGame::WriteSavegame. So their hooks run once,
    // here in the game, and the old savegame stays untouched until the new one is complete.
    g_clone.session = NewSession(slot, 1);
    if (!g_clone.session->savesDir.empty()) SetRedirect(g_clone.session, Disp::Capture);
    o_GM_Write_Savegame(gm, slot);

    if (g_isChild) {
        // ---- inside the clone: everything is in the temporary directory, now replace the slot directory
        SessionPtr s = g_clone.session;
        if (s) SessionFinishOpenFiles(s);
        ClearRedirect();
        bool ok = s && !s->failed && SessionCommit(s, false, nullptr);
        Log("savegame slot %d %s: %d files, %.2f MB (copy %.1f ms, write %.1f ms), %.1f ms after the save started", slot,
            ok ? "written" : "NOT written", s ? (int)s->files : 0, s ? s->bytes / 1048576.0 : 0.0, s ? s->copyMs : 0.0,
            s ? s->writeMs : 0.0, MsSince(g_clone.t0));
        TerminateSelf(ok ? CHILD_OK : CHILD_FAIL);
    }

    if (g_clone.session) SessionFinishOpenFiles(g_clone.session);
    ClearRedirect();
    g_clone.armed = false;
    double stall = MsSince(g_clone.t0);
    switch (g_clone.state) {
    case CloneState::Cloned:
        if (g_clone.rec) g_clone.rec->stallUs = (int)(stall * 1000);
        LogProfile(slot, 1, stall);
        break;
    case CloneState::Fallback: {
        bool ok = SessionCommit(g_clone.session, false, nullptr);
        stall = MsSince(g_clone.t0);
        LogProfile(slot, 1, stall);
        if (!ok) {
            g_pendingReinit = true;
            NoteFailed("der alte Spielstand bleibt erhalten (SaveBoost.log)");
        } else if (g_cfg.message >= 2) {
            QueueNote(Fmt("Spiel gespeichert - Live-Abbild ging nicht, normal gespeichert in %d ms", (int)stall), NOTE_WHITE, 5000);
        } else {
            NoteSaved(1, stall, stall);
        }
        break;
    }
    case CloneState::Deferred:
        // oCSavegameInfo::UpdateThumbPic was not called: save the normal way after all - through the function's
        // address, so that the hooks of other modules on it (Union: Game_SaveBegin/End) write their files again
        Log("WARNING: thumbnail step missing - saving normally");
        ((void(__thiscall*)(void*, int, int))eng::A_G_WriteSavegame)(g_clone.game, g_clone.gameSlot, g_clone.saveGlobals);
        LogProfile(slot, 1, MsSince(g_clone.t0));
        break;
    default:
        break;
    }
    g_clone = CloneCtx();
}

// ====================================================================== hooks: saving
// -sblevelbench: while it runs, saving into a savegame slot is refused (a mod might save on a level change; the
// player's savegames stay untouched). A level change itself writes only the directory "current" (SLOT_CURRENT).
static bool g_levelBenchRunning = false;
static int g_levelBenchLeft = 0, g_levelBenchTotal = 0;
static bool LevelBenchRefusesSave(int slot) {
    if (!g_levelBenchRunning || g_isChild || slot < 0) return false;
    Log("level change measuring run: saving into slot %d refused (savegames stay untouched)", slot);
    return true;
}
// a level change: the time oCGame::WriteSavegame(SLOT_CURRENT) takes to write the old world
static bool g_inLevel = false;
static double g_lvWrite = 0;
static int g_lvLoadSlot = 0x7FFFFFFF; // the slot oCGame::ChangeLevel gave oCGame::LoadWorld
static bool g_lvFastWrite = false;   // that oCGame::WriteSavegame runs: its zCWorld::SaveWorld through memory
static bool g_lvWriteCheck = false;  // ... in check mode: compared with the game's own write

static void __fastcall h_GM_Write_Savegame(void* gm, void*, int slot) {
    if (LevelBenchRefusesSave(slot)) return;
    if (g_isChild || g_inSave || slot < 0) {
        o_GM_Write_Savegame(gm, slot);
        return;
    }
    Barrier("save");
    g_saveCalls++;
    InitMenuSettings();
    ReadMenuSettings(); // the player may have changed them in the menu
    int mode = g_modeOverride >= 0 ? g_modeOverride : g_cfg.mode;
    if (!g_hooksOk) mode = 0;
    else if (mode == 1 && (!g_mode1Ok || (g_mode1Broken && g_modeOverride < 0))) mode = 2;
    if (slot < eng::SlotQuick() || slot > eng::SlotMax()) mode = 0;
    g_inSave = true;
    g_prof = Prof();
    Log("---- saving slot %d in mode %d (%s)", slot, mode, ModeName(mode));
    ProfilerStart();
    int64_t tp = NowTicks();
#ifdef SB_G1
    g_fastWriteObjects = mode != 0 && g_fastArcOk && g_cfg.fastLoad;
#endif
    if (mode == 1) SaveLiveImage(gm, slot);
    else if (mode == 2) SaveEfficient(gm, slot);
    else SaveVanilla(gm, slot);
#ifdef SB_G1
    g_fastWriteObjects = false;
    if (std::string lf = LoadFastReport(); !lf.empty()) Log("  %s", lf.c_str());
#endif
    ProfilerStop(slot, mode == 2 && !g_cfg.fastVisuals ? "Effizient-alt" : ModeName(mode), MsSince(tp));
    g_inSave = false;
}

static void __fastcall h_G_WriteSavegame(void* game, void*, int slot, int saveGlobals) {
    if (LevelBenchRefusesSave(slot)) return;
    if (!g_isChild && g_clone.armed && g_clone.state == CloneState::Idle) {
        // mode 1: the game state is saved later by the clone
        g_clone.state = CloneState::Deferred;
        g_clone.game = game;
        g_clone.gameSlot = slot;
        g_clone.saveGlobals = saveGlobals;
        eng::OptChangeDir(2); // the engine continues in this directory, as after a real save
        return;
    }
    if (!g_isChild && !g_inSave && g_hooksOk && slot >= eng::SlotQuick() && slot <= eng::SlotMax() &&
        GetCurrentThreadId() == g_mainTid) {
        Barrier("save");
        g_saveCalls++;
        InitMenuSettings();
        ReadMenuSettings();
        int mode = g_modeOverride >= 0 ? g_modeOverride : g_cfg.mode;
        Log("---- saving slot %d directly through oCGame::WriteSavegame (console or another mod) - %s", slot,
            mode == 0 ? "Vanilla" : "Effizient");
        g_inSave = true;
        g_prof = Prof();
        int64_t t = NowTicks();
        if (mode == 0) o_G_WriteSavegame(game, slot, saveGlobals);
        else SaveDirect(game, slot, saveGlobals);
        if (mode == 0) Log("save slot %d [direct, Vanilla]: %.1f ms", slot, MsSince(t));
        g_inSave = false;
        return;
    }
    int64_t t = NowTicks();
    // a level change writes the old world into "current": with Effizient through memory (LevelSaveWorld)
    g_lvFastWrite = g_inLevel && slot == eng::SlotCurrent() && !g_isChild && GetCurrentThreadId() == g_mainTid &&
                    (g_modeOverride >= 0 ? g_modeOverride : g_cfg.mode) != 0;
#ifdef SB_G1
    if (g_lvFastWrite) g_fastWriteObjects = g_fastArcOk && g_cfg.fastLoad;
#endif
    o_G_WriteSavegame(game, slot, saveGlobals);
#ifdef SB_G1
    if (g_lvFastWrite) g_fastWriteObjects = false;
#endif
    g_lvFastWrite = false;
    if (g_inSave) g_prof.game += MsSince(t);
    if (g_inLevel) g_lvWrite += MsSince(t);
}

static void __fastcall h_SI_UpdateThumbPic(void* info, void*, void* tex) {
    if (!g_isChild && g_clone.armed && g_clone.state == CloneState::Deferred) {
        LiveImageClone(info, tex);
        return;
    }
    int64_t t = NowTicks();
    o_SI_UpdateThumbPic(info, tex);
    if (g_inSave) g_prof.thumb += MsSince(t);
}

static void __fastcall h_SM_SetAndWriteSavegame(void* sm, void*, int slot, void* info) {
    int64_t t = NowTicks();
    o_SM_SetAndWriteSavegame(sm, slot, info);
    if (g_inSave) g_prof.info += MsSince(t);
}

static void __fastcall h_SM_CopyFromCurrent(void* sm, void*, int slot) {
    int64_t t = NowTicks();
    const SessionPtr& s = g_redir.session;
    if (s && slot == s->slot && GetCurrentThreadId() == g_redir.tid &&
        (g_redir.disp == Disp::Async || g_redir.disp == Disp::Sync)) {
        eng::OptChangeDir(2); // like the original
        SessionCreateSlotDir(s); // as well
        SessionCopyCurrent(s, g_redir.disp == Disp::Async);
    } else {
        o_SM_CopyFromCurrent(sm, slot);
    }
    if (g_inSave) g_prof.copy += MsSince(t);
}

// ---------------------------------------------------------------- level change: the old world written through memory
// oCGame::ChangeLevel writes the world it leaves into "current" (oCGame::WriteSavegame(SLOT_CURRENT) -> zCWorld::
// SaveWorld). The archiver writes that file in hundreds of thousands of small pieces and seeks back to every chunk
// start to write its size - each time through the C library and its lock (New Balance: 0.6-1.0 s per change, about
// 90 % of it inside the C library). With Effizient the file is built in memory instead (the in-memory zFILE of
// option 2) and written into its own path in one piece when the engine closes it, before SaveWorld returns - where
// and when the game's own file is complete. If that fails, the game writes the world once more itself.
// Check mode (the last change of -sblevelbench): the game writes its file as usual, and every call on it is done in
// memory as well and compared, at the end the whole content (Disp::Check, saveio.cpp). Writing the world twice and
// comparing does not work: writing changes objects of the world (oCItem::Archive and oCNpc::Archive take the visual
// away and put it back, which inserts the object again), so a second write differs anyway. The check shows that too:
// afterwards the world is written once more, into memory only, and compared with the first write.
static int LevelSaveWorld(void* world, const zSTRING* name, int mode, int a3, int a4) {
    SessionPtr s = NewSession(eng::SlotCurrent(), 2);
    if (s->savesDir.empty()) return o_W_SaveWorld(world, name, mode, a3, a4);
    std::string file = eng::ZStd(name);
    file = file.substr(file.find_last_of("\\/") + 1); // (npos + 1 = 0: the whole name)
    if (!g_lvWriteCheck) {
        int64_t t = NowTicks();
        SetRedirect(s, Disp::InPlace);
        int r = o_W_SaveWorld(world, name, mode, a3, a4);
        SessionFinishOpenFiles(s);
        ClearRedirect();
        if (s->failed) {
            Log("WARNING: the old world %s could not be written through memory - the game writes it itself",
                file.c_str());
            r = o_W_SaveWorld(world, name, mode, a3, a4);
        } else if (!s->redirected) {
            Log("  old world %s: the game wrote no file in \"current\" (nothing built in memory)", file.c_str());
        } else {
            Log("  old world %s built in memory: %.2f MB in %.1f ms, of that %.1f ms writing the file in one piece",
                file.c_str(), s->bytes / 1048576.0, MsSince(t), s->writeMs);
        }
        return r;
    }
    // check mode; the stack area of zCVob::ArchivePacked cleared for both writes (the one bit the game leaves to chance)
    const bool det = g_testDeterministic;
    g_testDeterministic = true;
    int64_t t = NowTicks();
    SetRedirect(s, Disp::Check);
    const int r = o_W_SaveWorld(world, name, mode, a3, a4);
    SessionFinishOpenFiles(s);
    ClearRedirect();
    const double ms = MsSince(t);
    const uint32_t different = s->chkOpDiff + s->chkByteDiff + s->chkLost;
    Log("level change write check: %u file%s (%.2f MB) written by the game and in memory at the same time, %u calls "
        "compared, %u different%s (%.1f ms)", s->chkFiles, s->chkFiles == 1 ? "" : "s", s->chkBytes / 1048576.0,
        s->chkOps, different, different ? " - ERROR" : s->chkFiles ? "" : " - NOTHING COMPARED", ms);
    // the same world written once more (into memory only): what a second write changes
    SessionPtr s2 = NewSession(eng::SlotCurrent(), 2);
    SetRedirect(s2, Disp::Capture);
    o_W_SaveWorld(world, name, mode, a3, a4);
    SessionFinishOpenFiles(s2);
    ClearRedirect();
    g_testDeterministic = det;
    for (auto& c : s2->captured) {
        uint32_t first = 0;
        int64_t size = 0;
        const uint32_t d = CompareBufWithFile(c->data, s2->slotDir + "\\" + c->rel, &first, &size);
        Log("  %s written a second time (into memory only): %u of %u bytes different from the first write%s", c->rel.c_str(),
            d, c->data.Size(), d ? Fmt(", the first at offset %u (writing changed objects of the world; not part of "
                                       "the check)", first).c_str() : "");
    }
    return r;
}

static int __fastcall h_W_SaveWorld(void* world, void*, const zSTRING* name, int mode, int a3, int a4) {
    if (g_lvFastWrite && !g_redir.session) {
        g_lvFastWrite = false; // the one world of this level change; any other SaveWorld inside it as the game does
        return LevelSaveWorld(world, name, mode, a3, a4);
    }
    int64_t t = NowTicks();
    int r = o_W_SaveWorld(world, name, mode, a3, a4);
    if (g_inSave) g_prof.world += MsSince(t);
    return r;
}

static void __fastcall h_G_OpenSavescreen(void* game, void*, int showImage) {
    if (g_isChild || g_skipSaveScreen) return;
    o_G_OpenSavescreen(game, showImage);
    if (g_cfg.showTest && !g_benchActive) { // -sbshow: long enough for a screenshot of the saving screen
        Log("show test: saving screen open - holding it for 6 s");
        Sleep(6000);
    }
}

static void __fastcall h_G_CloseSavescreen(void* game, void*) {
    if (g_isChild || g_skipSaveScreen) return;
    o_G_CloseSavescreen(game);
}

// ====================================================================== hooks: clone safety
static int __fastcall h_zERR_Report(void* err, void*, int type, int id, const zSTRING* msg, int level, unsigned flag,
                                    int line, const char* file, const char* func) {
    if (g_isChild) {
        // the engine's log goes to zSpy (window messages) and its log file: not from the clone
        if (type >= 3) Log("engine %s: %s", type >= 4 ? "FATAL" : "fault", eng::ZStd(msg).c_str());
        if (type >= 4) TerminateSelf(CHILD_FAIL);
        return 0;
    }
    if (g_inSave && type >= 3) Log("engine fault while saving: %s", eng::ZStd(msg).c_str());
    return o_zERR_Report(err, type, id, msg, level, flag, line, file, func);
}

static void __cdecl h_SysEvent() {
    if (g_isChild) return; // Windows message loop: not in the clone
    if (!g_mainTid) {
        g_mainStackTop = __readfsdword(4);
        g_mainTid = GetCurrentThreadId(); // the window's message loop runs in the game's main thread
        Log("main thread %lu", g_mainTid);
        if (g_profStartup && g_profTid != g_mainTid) { // SaveBoost was loaded in another thread: nothing to learn
            g_profStartup = false;
            ProfilerHalt();
            Log("profile of the game start: SaveBoost was loaded in thread %lu, not the main thread - no profile",
                g_profTid);
        }
    }
    Heartbeat();
    if (!g_inSave) FlushCommit(); // the menu's loop also passes here
    o_SysEvent();
}

// ====================================================================== loading: times per step
// CGameManager::Read_Savegame is the shared way of every load (menu, quickload keys, other mods). Its time is
// logged; with profiling on (-sbprofile, -sbloadbench) also its steps and a profile labelled "Laden".
struct LoadProf { double clear = 0, copy = 0, world = 0, vars = 0, init = 0; int varsCalls = 0; };
static LoadProf g_lp;
static bool g_inLoad = false;
static bool g_loadBenchRunning = false; // -sbloadbench
static int g_loadBenchLeft = 0, g_loadBenchFrames = 0;
static std::vector<double> g_loadTimes;

static void LogReadMem(const ReadMemStats& r) {
    if (!r.files) return;
    Log("  files read from memory: %u files (%.2f MB), %u reads, %u seeks, %u switched back to the file", r.files,
        r.bytes / 1048576.0, r.reads, r.seeks, r.demoted);
    if (r.checked)
        Log("read check: %u file operations compared with the real file, %u different%s", r.checked, r.mismatches,
            r.mismatches ? " - ERROR" : "");
}

static void (__thiscall* o_G_ClearGameState)(void*);
static void __fastcall h_G_ClearGameState(void* game, void*) {
    int64_t t = NowTicks();
    o_G_ClearGameState(game);
    if (g_inLoad) g_lp.clear += MsSince(t);
}
static void (__thiscall* o_G_LoadWorld)(void*, int, const zSTRING*);
static void __fastcall h_G_LoadWorld(void* game, void*, int slot, const zSTRING* world) {
    int64_t t = NowTicks();
    if (g_inLevel) g_lvLoadSlot = slot;
    o_G_LoadWorld(game, slot, world);
    if (g_inLoad) g_lp.world += MsSince(t);
}
static int (__thiscall* o_P_LoadGlobalVars)(void*, void*);
static int __fastcall h_P_LoadGlobalVars(void* parser, void*, void* arc) {
    int64_t t = NowTicks();
    int r = o_P_LoadGlobalVars(parser, arc);
    if (g_inLoad) {
        g_lp.vars += MsSince(t);
        g_lp.varsCalls++;
    }
    return r;
}
static void (__thiscall* o_G_CallScriptInit)(void*);
static void __fastcall h_G_CallScriptInit(void* game, void*) {
    int64_t t = NowTicks();
    o_G_CallScriptInit(game);
    if (g_inLoad) g_lp.init += MsSince(t);
}

// ====================================================================== hooks: barriers
// ---------------------------------------------------------------- frames after loading
// The first seconds after a load (until the next load): each frame's time, between two calls of oCGame::Render. The
// slowest frames are logged; with profiling the profiler keeps running and marks each sample with its frame
// ("Danach<frame>" in SaveBoost_profile.txt).
static double Median(std::vector<double> v);
struct AfterLoadFrame { int frame; double atMs, ms; };
static std::vector<AfterLoadFrame> g_alList;
static int g_alFrames = -1; // frames since the end of the last load, -1 = not measuring
static int64_t g_alStart = 0, g_alLast = 0;
static int g_alSlot = 0;
static std::string g_alWhat; // "loading slot 19", "the level change to OLDWORLD"
static double g_alLoadMs = 0; // the load itself (CGameManager::Read_Savegame) or the level change

static void AfterLoadEnd() {
    if (g_alFrames < 0) return;
    g_alFrames = -1;
    double total = TicksToMs(g_alLast - g_alStart);
    std::vector<AfterLoadFrame> v = g_alList;
    std::sort(v.begin(), v.end(), [](const AfterLoadFrame& a, const AfterLoadFrame& b) { return a.ms > b.ms; });
    std::vector<double> all;
    for (const AfterLoadFrame& x : g_alList) all.push_back(x.ms);
    std::string top;
    for (size_t i = 0; i < v.size() && i < 6; i++)
        top += Fmt("%s#%d at %.0f ms: %.1f ms", i ? ", " : "", v[i].frame, v[i].atMs - v[i].ms, v[i].ms);
    Log("after %s: %d frames in %.0f ms, median %.1f ms | slowest: %s", g_alWhat.c_str(), (int)g_alList.size(),
        total, Median(all), top.c_str());
    // The loading screen stays on screen until the first frame of the game is finished: the slowest of the first ones
    // (each entry is the time since the previous oCGame::Render, so it ends where it is measured).
    size_t k = 0;
    for (size_t i = 1; i < g_alList.size() && i < 4; i++)
        if (g_alList[i].ms > g_alList[k].ms) k = i;
    if (!g_alList.empty())
        Log("  loading screen shown about %.0f ms: load %.0f ms + %.0f ms until the first frame was finished (#%d, "
            "%.0f ms)", g_alLoadMs + g_alList[k].atMs, g_alLoadMs, g_alList[k].atMs, g_alList[k].frame, g_alList[k].ms);
    std::string abi = LoadFastAbiReport();
    if (!abi.empty()) Log("  %s", abi.c_str());
    if (g_profTag) {
        ProfilerStop(g_alSlot, "Danach", total);
        g_profTag = false;
    }
}
static void AfterLoadBegin(int slot, const std::string& what) {
    g_alList.clear();
    g_alList.reserve(1024);
    g_alStart = g_alLast = NowTicks();
    g_alSlot = slot;
    g_alWhat = what;
    g_alFrames = 0;
    if (g_cfg.profile) {
        g_profFrame = 0;
        g_profTag = true;
        ProfilerStart();
        if (!g_profThread) g_profTag = false;
    }
}
static void AfterLoadTick() { // oCGame::Render, once per frame
    int64_t now = NowTicks();
    g_alList.push_back({ g_alFrames, TicksToMs(now - g_alStart), TicksToMs(now - g_alLast) });
    g_alLast = now;
    g_alFrames++;
    g_profFrame++;
    if (TicksToMs(now - g_alStart) >= 6000 || g_alList.size() >= 1000) AfterLoadEnd();
}

// Where a function of the game goes first - a hook's jump (jmp rel32, jmp [ptr], push+ret) - for the log
static uintptr_t NextJump(uintptr_t fn) {
    __try {
        const uint8_t* p = (const uint8_t*)fn;
        if (p[0] == 0xE9) return fn + 5 + *(const int32_t*)(p + 1);
        if (p[0] == 0xFF && p[1] == 0x25) return **(const uintptr_t* const*)(p + 2);
        if (p[0] == 0x68 && p[5] == 0xC3) return *(const uint32_t*)(p + 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return 0;
}
static std::string JumpChain(uintptr_t fn) {
    std::string s = ModuleOffset((uint32_t)fn);
    for (int depth = 0; depth < 6 && IsCodeAddress((uint32_t)fn); depth++) {
        const uintptr_t next = NextJump(fn);
        if (!next) break;
        s += " -> " + ModuleOffset((uint32_t)next);
        fn = next;
    }
    return s;
}

static void __fastcall h_GM_Read_Savegame(void* gm, void*, int slot) {
    Barrier("load");
    if (g_isChild) {
        o_GM_Read_Savegame(gm, slot);
        return;
    }
    static bool chainLogged = false;
    if (!chainLogged) { // oCGame::EnterWorld runs at the end of every load (plugins and the renderer hook it)
        chainLogged = true;
        const uintptr_t vte = ((const uintptr_t*)eng::A_G_Vtbl)[0x58 / 4]; // oCGame's table
        Log("oCGame::EnterWorld: table +0x58 %s, function %s", JumpChain(vte).c_str(), JumpChain(eng::A_G_EnterWorld).c_str());
    }
    AfterLoadEnd(); // the frames after the previous load
    if (g_cfg.fastLoad) LoadFastModules();
    DropRetry("loading a savegame");
    g_loadCalls++;
    const bool checkThis = g_cfg.checkLoad > 0 && (int)g_loadCalls == g_cfg.checkLoad && !g_smVerify; // -sbcheckload
    if (checkThis) {
        g_smVerify = true;
        g_smChecked = g_smMismatch = 0;
    }
    Log("---- loading slot %d%s", slot, checkThis ? " (in check mode)" : "");
    g_lp = LoadProf();
    g_inLoad = true;
    g_barMeasure = g_cfg.profile;
    g_barMs = 0;
    g_barCalls = 0;
    ProfilerStart();
    int64_t t = NowTicks();
    const bool fast = g_cfg.fastLoad;
    if (fast) {
        FastArcBegin();
        ReadMemBegin(g_smVerify);
        LoadFastVerify(g_smVerify);
        LoadFastListsBegin();
        BarThrottleLoadBegin();
    }
    o_GM_Read_Savegame(gm, slot);
    if (fast) {
        LoadFastListsEnd();
        LoadFastKeepEnd();
    }
    ReadMemStats rs;
    bool rsOuter = fast && ReadMemEnd(&rs);
    if (fast) FastArcEnd();
    double ms = MsSince(t);
    ProfilerStop(slot, "Laden", ms);
    g_inLoad = false;
    g_barMeasure = false;
    if (fast) {
        LoadFastVerify(false);
        BarThrottleLoadEnd();
    }
    if (rsOuter) LogReadMem(rs);
    std::string lf = LoadFastReport();
    if (!lf.empty()) Log("  %s", lf.c_str());
    if (checkThis) {
        Log("name index check: %u lookups compared with the game's own, %u different%s", g_smChecked, g_smMismatch,
            g_smMismatch ? " - ERROR" : "");
        g_smVerify = false;
    }
    if (g_cfg.profile)
        Log("load slot %d: %.1f ms | old world removed %.1f, copy to current %.1f, world %.1f, script variables %.1f "
            "(%d calls), script init %.1f, progress bar %.1f (%d calls)", slot, ms, g_lp.clear, g_lp.copy, g_lp.world,
            g_lp.vars, g_lp.varsCalls, g_lp.init, g_barMs, g_barCalls);
    else
        Log("load slot %d: %.1f ms", slot, ms);
    if (g_loadBenchRunning) g_loadTimes.push_back(ms);
    g_alLoadMs = ms;
    AfterLoadBegin(slot, Fmt("loading slot %d", slot));
}
static void __fastcall h_G_LoadSavegame(void* game, void*, int slot, int a2) {
    Barrier("load");
    if (g_isChild) {
        o_G_LoadSavegame(game, slot, a2);
        return;
    }
    DropRetry("loading a savegame");
    if (!g_cfg.fastLoad) {
        o_G_LoadSavegame(game, slot, a2);
        return;
    }
    FastArcBegin(); // also when another mod loads directly, without CGameManager::Read_Savegame
    ReadMemBegin(false);
    LoadFastListsBegin();
    o_G_LoadSavegame(game, slot, a2);
    LoadFastListsEnd();
    LoadFastKeepEnd();
    ReadMemStats rs;
    if (ReadMemEnd(&rs)) LogReadMem(rs);
    FastArcEnd();
}
// A level change (oCGame::ChangeLevel, called by oCGame::Render after a change-level trigger): the old world is
// written into the savegame directory "current" (oCGame::WriteSavegame(SLOT_CURRENT)), the new one is loaded - from
// "current" if it was visited before, else from its .zen file - and its scripts' INIT functions run. Its time is
// logged with these steps; the frames after it are measured like after a load.
static bool g_levelVerifyNext = false; // -sblevelbench: the last change compares (check mode)
static std::vector<double> g_levelTimes;
static std::vector<std::string> g_levelNames;
static std::string WorldFile(void* world) { // oCWorld::GetWorldFilename
    return world ? eng::ZStd((const zSTRING*)((const uint8_t*)world + eng::W_worldFilename)) : std::string();
}
static std::string WorldBase(const std::string& path) { // "NEWWORLD\NEWWORLD.ZEN" -> "NEWWORLD"
    const size_t s = path.find_last_of("\\/");
    std::string n = s == std::string::npos ? path : path.substr(s + 1);
    const size_t d = n.rfind('.');
    if (d != std::string::npos) n.resize(d);
    for (char& c : n) c = (char)toupper((unsigned char)c);
    return n;
}
static void __fastcall h_G_ChangeLevel(void* game, void*, const zSTRING* a, const zSTRING* b) {
    Barrier("level change");
    if (g_isChild) {
        o_G_ChangeLevel(game, a, b);
        return;
    }
    AfterLoadEnd(); // the frames after the previous load or level change
    if (g_cfg.fastLoad) LoadFastModules();
    DropRetry("a level change");
    const std::string from = WorldBase(WorldFile(eng::GameWorld(game))), to = WorldBase(eng::ZStd(a));
    const std::string start = eng::ZStd(b);
    const bool checkRun = g_levelVerifyNext;
    const bool fast = g_cfg.fastLoad, verify = checkRun && fast;
    g_levelVerifyNext = false;
    g_lvWriteCheck = checkRun; // the old world's write (LevelSaveWorld)
    Log("---- level change %s -> %s (%s, start point %s)%s", from.c_str(), to.c_str(), eng::ZStd(a).c_str(),
        start.c_str(), checkRun ? " in check mode" : "");
    g_lp = LoadProf();
    g_lvWrite = 0;
    g_lvLoadSlot = 0x7FFFFFFF;
    g_inLoad = g_inLevel = true;
    g_barMeasure = g_cfg.profile;
    g_barMs = 0;
    g_barCalls = 0;
    ProfilerStart();
    const int64_t t = NowTicks();
    bool bar = false;
    if (fast) {
        g_smVerify = verify;
        g_smChecked = g_smMismatch = 0;
        FastArcBegin();
        ReadMemBegin(verify);
        LoadFastVerify(verify);
        bar = !g_barThrottle;
        if (bar) BarThrottleLoadBegin();
        LoadFastListsBegin();
    }
    o_G_ChangeLevel(game, a, b);
    g_lvWriteCheck = false;
    ReadMemStats rs;
    bool rsOuter = false;
    if (fast) {
        LoadFastListsEnd();
        if (bar) BarThrottleLoadEnd();
        LoadFastKeepEnd();
        rsOuter = ReadMemEnd(&rs);
        FastArcEnd();
    }
    const double ms = MsSince(t);
    ProfilerStop(-1, "Levelwechsel", ms);
    g_inLoad = g_inLevel = false;
    g_barMeasure = false;
    if (fast) LoadFastVerify(false);
    if (rsOuter) LogReadMem(rs);
    if (verify)
        Log("name index check: %u lookups compared with the game's own, %u different%s", g_smChecked, g_smMismatch,
            g_smMismatch ? " - ERROR" : "");
    g_smVerify = false;
    std::string lf = LoadFastReport();
    if (!lf.empty()) Log("  %s", lf.c_str());
    const bool fromSave = g_lvLoadSlot == eng::SlotCurrent();
    if (g_cfg.profile || g_cfg.levelBench) // oCGame::LoadWorld and CallScriptInit are hooked
        Log("level change %s -> %s: %.1f ms | old world written %.1f, new world loaded %s %.1f, script init %.1f, the "
            "rest %.1f%s", from.c_str(), to.c_str(), ms, g_lvWrite,
            fromSave ? "from the savegame" : "from its .zen file", g_lp.world, g_lp.init,
            ms - g_lvWrite - g_lp.world - g_lp.init,
            g_cfg.profile ? Fmt(", progress bar %.1f (%d calls)", g_barMs, g_barCalls).c_str() : "");
    else
        Log("level change %s -> %s: %.1f ms (old world written %.1f)", from.c_str(), to.c_str(), ms, g_lvWrite);
    if (g_levelBenchRunning) {
        g_levelTimes.push_back(ms);
        g_levelNames.push_back(from + "->" + to + (fromSave ? "" : "(zen)") + (verify ? "(check)" : ""));
    }
    g_alLoadMs = ms;
    AfterLoadBegin(-1, "the level change to " + to);
}
static void __fastcall h_SM_CopyToCurrent(void* sm, void*, int slot) {
    Barrier("copy to current");
    int64_t t = NowTicks();
    o_SM_CopyToCurrent(sm, slot);
    if (g_inLoad) g_lp.copy += MsSince(t);
}
static void __fastcall h_SM_ClearCurrent(void* sm, void*) {
    Barrier("clear current");
    if (!g_isChild) DropRetry("a new game");
    o_SM_ClearCurrent(sm);
}
static void __fastcall h_MS_ScreenInit(void* menu, void*) {
    Barrier("savegame menu");
    o_MS_ScreenInit(menu);
}
static void __fastcall h_SM_Init(void* sm, void*) {
    if (!g_isChild && g_hooksOk) {
        if (BackgroundBusy() && !g_inPending && GetCurrentThreadId() == g_mainTid) {
            // Read while the last savegame is still being written (some mods reload the list right after their
            // quicksave): read it now - that slot shows its previous state for a moment - and again when the save
            // is complete, instead of making the game wait for it.
            Log("savegame list read while saving in the background - it is read again when the savegame is complete");
            g_pendingReinit = true;
        } else {
            WaitBackground("savegame list");
            std::string dir = SavesDirAbs();
            if (!dir.empty()) RecoverSaves(dir);
        }
    }
    o_SM_Init(sm);
}

// ====================================================================== measuring run (-sbbench[:N], -sbload:N)
// Only from the command line. Instead of the main menu (and the intro of a new game) the game loads a savegame,
// lets the world run for a moment, saves several times per mode into the test slots with the profiler running,
// writes a summary into the log and ends itself. The player's own savegames are not touched.
struct BenchStep { int mode, slot; bool fastVisuals, bar; }; // mode -1: comparison test
static bool CanSaveNow(void* gm);
static void RunComparisonTest(void* gm);
static int g_loadSaveWait = -1; // -sbloadsave: frames until the save after the last load (-1: none)
static int g_loadSaveTries = 0;
static void LoadSaveFrame(void* gm);
static bool g_autoLoaded = false;
static bool g_benchRunning = false;
static bool g_showRunning = false; // -sbshow
static bool g_keyTestArmed = false; // -sbkeys: the key test starts with the next pass of the main loop
static std::vector<BenchStep> g_benchPlan;
static size_t g_benchPos = 0;
static int g_benchFrames = 0, g_benchWait = 0;
// modes 0..2, 3 = Effizient without FastVisuals, 4 = Effizient with the saving screen (progress bar)
static std::vector<double> g_benchStall[5], g_benchDone[5];
static const char* BenchName(int i) {
    return i == 3 ? "Effizient (ohne FastVisuals)" : i == 4 ? "Effizient mit Speicherbalken" : ModeName(i);
}
static int BenchIndex(const BenchStep& s) { return s.mode == 2 && !s.fastVisuals ? 3 : s.mode == 2 && s.bar ? 4 : s.mode; }

static void __fastcall h_GM_Menu(void* gm, void*, int saveGame) {
    static bool menuSeen = false;
    if (!menuSeen && !saveGame && !g_isChild) { // the game start ends here
        menuSeen = true;
        const double ms = MsSinceProcessStart();
        if (g_profStartup) {
            g_profStartup = false;
            ProfilerStop(-1, "Start", ms);
        }
        Log("game start: main menu %.0f ms after the process was created", ms);
    }
    InitMenuSettings(); // the menu scripts are loaded now
    if (!g_cfg.menuTest.empty() && !g_isChild && !saveGame) {
        static bool shown = false;
        if (!shown) {
            shown = true;
            Log("menu test: Union menu entry MENUITEM_UNION_AUTO_SAVEBOOST %s",
                eng::MenuSymbolState("MENUITEM_UNION_AUTO_SAVEBOOST") == 1 ? "found" : "NOT found");
            const char* name = g_cfg.menuTest.c_str();
            Log("menu test: opening %s (symbol %s)", name, eng::MenuSymbolState(name) == 1 ? "found" : "NOT found");
            if (eng::MenuSymbolState(name) == 1) eng::RunMenu(name);
            ReadMenuSettings();
            Log("menu test: menu closed - mode %s, saving screen %s, message %d", ModeName(g_cfg.mode),
                g_cfg.saveBar ? "on" : "off", g_cfg.message);
        }
    }
    if (!g_autoLoaded && !g_isChild && !saveGame && (g_cfg.autoBench || g_cfg.autoLoadSlot >= 0)) {
        g_autoLoaded = true;
        int slot = g_cfg.autoLoadSlot >= 0 ? g_cfg.autoLoadSlot : 0;
        std::string dir = SavesDirAbs();
        std::string info = dir.empty() ? std::string() : dir + "\\" + eng::SlotDirName(slot) + "SAVEINFO.SAV";
        if (!info.empty() && FileExistsA(info)) {
            Log("auto: loading savegame slot %d instead of showing the main menu%s", slot,
                g_cfg.checkFirst ? " (in check mode)" : "");
            g_smVerify = g_cfg.checkFirst; // -sbcheckfirst: this load (with the static world) compares as well
            h_GM_Read_Savegame(gm, nullptr, slot);
            g_smVerify = false;
            void* game = eng::Field<void*>(gm, eng::GM_game);
            if (game && eng::GameCamera(game)) {
                g_levelBenchRunning = g_cfg.levelBench > 0 && g_hooksOk && o_Input_GetInput;
                g_levelBenchLeft = g_levelBenchTotal = g_cfg.levelBench;
                if (g_levelBenchRunning)
                    Log("==== level change measuring run: %d level changes from slot %d (first to %s)", g_levelBenchLeft,
                        slot, g_cfg.levelTo.c_str());
                g_loadBenchRunning = g_cfg.loadBench > 0 && g_hooksOk && o_Input_GetInput && !g_levelBenchRunning;
                g_loadBenchLeft = g_cfg.loadBench;
                if (g_loadBenchRunning)
                    Log("==== load measuring run: slot %d is loaded %d more times in the game", slot, g_loadBenchLeft);
                const bool measuring = g_loadBenchRunning || g_levelBenchRunning;
                g_benchRunning = g_cfg.autoBench > 0 && g_hooksOk && !measuring;
                g_showRunning = g_cfg.showTest && !g_benchRunning && !measuring && g_hooksOk;
                g_keyTestArmed = g_cfg.keyTest && !g_benchRunning && !measuring && g_hooksOk && o_Input_GetInput;
                if (g_cfg.keyTest && !g_keyTestArmed) Log("key test not possible (measuring run, or hooks missing)");
                return;
            }
            Log("auto: savegame slot %d did not load - showing the main menu", slot);
        } else {
            Log("auto: savegame slot %d not found (%s) - showing the main menu", slot, info.c_str());
        }
    }
    const bool measuring = !g_isChild && (g_loadBenchRunning || g_levelBenchRunning);
    const int64_t tm = NowTicks();
    if (measuring) Log("main menu opened during a measuring run (a key reached the game)");
    o_GM_Menu(gm, saveGame);
    if (measuring) Log("main menu closed after %.0f ms (Gothic saves Gothic.ini when its menu closes)", MsSince(tm));
    if (!g_isChild && g_menuState == 1) { // the player may have changed the settings: keys count right away
        std::string before = KeysText();
        ReadMenuSettings();
        if (KeysText() != before) Log("settings changed in the menu - %s", KeysText().c_str());
    }
}

static double Median(std::vector<double> v) {
    if (v.empty()) return -1;
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
}

static void BenchFinish(const char* why) {
    WaitBackground("measuring run");
    g_benchRunning = false;
    Log("==== measuring run %s", why);
    for (int m : { 0, 3, 2, 4, 1 }) {
        auto& s = g_benchStall[m];
        if (s.empty()) continue;
        std::string all;
        for (double x : s) all += Fmt(" %.0f", x);
        Log("  %-28s %d saves, game blocked: median %.1f ms, min %.1f, max %.1f (all:%s) | complete after: median %.0f ms",
            BenchName(m), (int)s.size(), Median(s), *std::min_element(s.begin(), s.end()),
            *std::max_element(s.begin(), s.end()), all.c_str(), Median(g_benchDone[m]));
    }
    Log("game ends itself (measuring run)");
    TerminateProcess(GetCurrentProcess(), 0);
}

static void BenchFrame(void* gm) { // main thread, once per rendered frame
    if (!g_benchRunning) return;
    if (g_benchPlan.empty()) {
        for (int r = 0; r < g_cfg.autoBench; r++) {
            g_benchPlan.push_back({ 2, g_cfg.testSlots[1], true, false });
            g_benchPlan.push_back({ 2, g_cfg.testSlots[1], false, false });
            g_benchPlan.push_back({ 2, g_cfg.testSlots[1], true, true });
            g_benchPlan.push_back({ 0, g_cfg.testSlots[0], false, true }); // like the original game: with its screen
        }
        if (g_mode1Ok)
            for (int r = 0; r < 2; r++) g_benchPlan.push_back({ 1, g_cfg.testSlots[2], true, false });
        g_benchPlan.push_back({ -1, 0, true, false });
        Log("==== measuring run: %d saves into slots %d/%d/%d, profile %s", (int)g_benchPlan.size(), g_cfg.testSlots[0],
            g_cfg.testSlots[1], g_cfg.testSlots[2], g_cfg.profile ? "on" : "off");
    }
    g_benchFrames++;
    if (g_benchFrames < 240 || --g_benchWait > 0) return; // let the world run first, then pause between saves
    if (!CanSaveNow(gm)) {
        if (g_benchFrames > 20000) BenchFinish("aborted: saving was never possible");
        return;
    }
    WaitBackground("measuring run");
    if (g_benchPos > 0) { // the previous save's background part is finished now
        const BenchStep& p = g_benchPlan[g_benchPos - 1];
        if (p.mode > 0 && g_bgDoneMs[p.mode] >= 0) g_benchDone[BenchIndex(p)].push_back(g_bgDoneMs[p.mode]);
    }
    if (g_benchPos >= g_benchPlan.size()) {
        BenchFinish("finished");
        return;
    }
    BenchStep st = g_benchPlan[g_benchPos++];
    g_benchWait = 45;
    if (st.mode < 0) {
        RunComparisonTest(gm);
        return;
    }
    for (int i = 0; i < 3; i++) g_bgDoneMs[i] = -1;
    bool fastBefore = g_cfg.fastVisuals;
    g_cfg.fastVisuals = st.fastVisuals;
    g_benchActive = true; // no on-screen messages
    g_modeOverride = st.mode;
    g_barOverride = st.bar ? 1 : 0;
    int64_t t = NowTicks();
    h_GM_Write_Savegame(gm, nullptr, st.slot);
    double ms = MsSince(t);
    g_modeOverride = -1;
    g_barOverride = -1;
    g_benchActive = false;
    g_cfg.fastVisuals = fastBefore;
    g_benchStall[BenchIndex(st)].push_back(ms);
    if (st.mode == 1) WaitBackground("measuring run"); // the clone reports when it is done
}

// -sbshow: after loading, save once into the middle test slot with the normal settings and messages (they stay 30 s),
// then keep running - for looking at the message and the saving screen.
static void ShowTestFrame(void* gm) {
    if (!g_showRunning || ++g_benchFrames < 240 || !CanSaveNow(gm)) return;
    g_showRunning = false;
    Log("show test: saving into slot %d with the normal settings", g_cfg.testSlots[1]);
    h_GM_Write_Savegame(gm, nullptr, g_cfg.testSlots[1]);
}

static VOID WINAPI h_ExitProcess(UINT code) {
    if (!g_isChild) {
        Log("game exits (code %u)", code);
        WaitBackground("exit");
    }
    o_ExitProcess(code);
}
static BOOL WINAPI h_TerminateProcess(HANDLE h, UINT code) {
    if (!g_isChild && (h == GetCurrentProcess() || GetProcessId(h) == GetCurrentProcessId())) {
        Log("game terminates itself (code %u)", code);
        WaitBackground("exit");
    }
    return o_TerminateProcess(h, code);
}

// ====================================================================== per frame, keys, comparison test
// Other modules (Union, its plugins, the D3D11 renderer) may hook the same functions after SaveBoost: then the
// function starts with a jump into that module instead of SaveBoost. Logged once - Union for example calls the
// Game_SaveBegin/End of its plugins there.
static void LogForeignHooks() {
    static const struct { const char* name; uint32_t addr; } fns[] = {
        { "oCGameManager::Write_Savegame", eng::A_GM_Write_Savegame },
        { "oCGame::WriteSavegame", eng::A_G_WriteSavegame },
        { "oCSavegameInfo::UpdateThumbPic", eng::A_SI_UpdateThumbPic },
        { "oCSavegameManager::SetAndWriteSavegame", eng::A_SM_SetAndWriteSavegame },
        { "oCSavegameManager::CopyFromCurrent", eng::A_SM_CopyFromCurrent },
    };
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&LogForeignHooks, &self);
    for (auto& f : fns) {
        const uint8_t* p = (const uint8_t*)(uintptr_t)f.addr;
        if (p[0] != 0xE9) continue;
        uint32_t target = f.addr + 5 + *(const int32_t*)(p + 1);
        HMODULE mod = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(uintptr_t)target, &mod);
        if (mod != self) Log("hook check: %s is also hooked by another module (%s)", f.name, ModuleOffset(target).c_str());
    }
}

// Once, on the first frame of the running game: a problem is always shown, the active mode only with the detailed
// message setting ("mit Zeiten").
static void ShowStartHint() {
    Log("first game frame");
    LogForeignHooks();
    InitMenuSettings();
    ReadMenuSettings();
    if (!g_hooksOk) {
        QueueNote("SaveBoost ist NICHT aktiv - siehe SaveBoost.log", NOTE_RED, 8000);
        return;
    }
    if (g_cfg.message >= 2)
        QueueNote(g_cfg.testEnable ? Fmt("SaveBoost aktiv: %s (F10 = Vergleichstest)", ModeName(g_cfg.mode))
                                   : Fmt("SaveBoost aktiv: %s", ModeName(g_cfg.mode)), NOTE_WHITE, 5000);
}

static void __fastcall h_G_Render(void* game, void*) {
    if (g_benchNoRender) return; // comparison test: all three saves see the identical game state
    if (g_alFrames >= 0 && !g_isChild) AfterLoadTick();
    if (g_cfg.fastLoad && !g_isChild) {
        LoadFastKeepEnd(); // (a load through a way without a SaveBoost hook)
        LoadFastModules();
        LoadFastFrame();
    }
    if (g_loadSaveWait >= 0 && !g_isChild && --g_loadSaveWait < 0) LoadSaveFrame(eng::GameMan());
    Heartbeat();
    if (!g_inSave) FlushCommit();
    if (g_keyHeld && !eng::KeyPressed(g_keyHeld)) g_keyHeld = 0;
    static bool hintShown = false;
    if (!hintShown && !g_isChild) {
        hintShown = true;
        ShowStartHint();
    }
    ProcessPending();
    if (g_benchRunning) BenchFrame(eng::GameMan());
    if (g_showRunning) ShowTestFrame(eng::GameMan());
    o_G_Render(game);
}

// Inside oCGame::Render after the world and before the HUD - where the engine prints its own debug texts.
static void __fastcall h_G_ShowDebugInfos(void* game, void*) {
    o_G_ShowDebugInfos(game);
    if (!g_isChild) DrawNotes();
}

static void StripArchiveDate(std::vector<uint8_t>& d) {
    // ZenGin archives begin with a text header that contains the time of writing ("date ...")
    static const char sig[] = "ZenGin Archive";
    if (d.size() < 32 || memcmp(d.data(), sig, sizeof(sig) - 1) != 0) return;
    size_t lim = std::min<size_t>(d.size(), 1024);
    for (size_t i = 1; i + 5 < lim; i++) {
        if (d[i - 1] == '\n' && memcmp(&d[i], "date ", 5) == 0) {
            size_t e = i;
            while (e < d.size() && d[e] != '\n') e++;
            d.erase(d.begin() + i, d.begin() + e);
            return;
        }
    }
}

static bool LooksLikeText(const std::vector<uint8_t>& d) {
    size_t n = std::min<size_t>(d.size(), 4096);
    for (size_t i = 0; i < n; i++)
        if (d[i] == 0) return false;
    return true;
}

static std::vector<std::string> SplitLines(const std::vector<uint8_t>& d) {
    std::vector<std::string> r;
    std::string cur;
    for (uint8_t c : d) {
        if (c == '\n') {
            r.push_back(cur);
            cur.clear();
        } else if (c != '\r') {
            cur += (char)c;
        }
    }
    r.push_back(cur);
    return r;
}

static bool HasName(const std::vector<std::string>& v, const std::string& n) {
    for (auto& x : v)
        if (!_stricmp(x.c_str(), n.c_str())) return true;
    return false;
}

static std::string CompareSaveDirs(const std::string& a, const std::string& b, int* differences) {
    std::vector<std::string> fa = ListFiles(a), fb = ListFiles(b);
    int same = 0, diff = 0;
    for (auto& f : fa) {
        if (!HasName(fb, f)) {
            diff++;
            Log("  %s: missing in %s", f.c_str(), b.c_str());
            continue;
        }
        std::vector<uint8_t> x, y;
        ReadWholeFile(a + "\\" + f, x);
        ReadWholeFile(b + "\\" + f, y);
        StripArchiveDate(x);
        StripArchiveDate(y);
        if (x == y) {
            same++;
            continue;
        }
        // THUMB.SAV is a screenshot (and its header has a field the engine leaves uninitialized): not compared
        bool picture = !_stricmp(f.c_str(), "THUMB.SAV") && x.size() == y.size();
        if (picture) same++;
        else diff++;
        size_t n = std::min(x.size(), y.size()), first = n, count = 0, regions = 0;
        std::string where;
        for (size_t i = 0; i < n;) {
            if (x[i] == y[i]) {
                i++;
                continue;
            }
            if (first == n) first = i;
            size_t s = i;
            while (i < n && (x[i] != y[i] || (i + 1 < n && x[i + 1] != y[i + 1]))) i++;
            count += i - s;
            if (regions++ < 6) {
                where += Fmt(" @%zu+%zu:", s, i - s);
                for (size_t k = s; k < std::min(i, s + 8); k++) where += Fmt("%02X", x[k]);
                where += "/";
                for (size_t k = s; k < std::min(i, s + 8); k++) where += Fmt("%02X", y[k]);
            }
        }
        Log("  %s: %s (sizes %zu / %zu, %zu differing bytes in %zu places, first at offset %zu)", f.c_str(),
            picture ? "screenshot differs slightly - not counted" : "DIFFERENT", x.size(), y.size(), count, regions, first);
        if (!where.empty()) Log("    %s", where.c_str());
        if (LooksLikeText(x) && LooksLikeText(y) && x.size() < (1u << 20)) {
            std::vector<std::string> lx = SplitLines(x), ly = SplitLines(y);
            int shown = 0;
            for (size_t i = 0; i < std::max(lx.size(), ly.size()) && shown < 8; i++) {
                const std::string& p = i < lx.size() ? lx[i] : std::string();
                const std::string& q = i < ly.size() ? ly[i] : std::string();
                if (p != q) {
                    Log("    line %zu: \"%s\" / \"%s\"", i + 1, p.c_str(), q.c_str());
                    shown++;
                }
            }
        }
    }
    for (auto& f : fb) {
        if (!HasName(fa, f)) {
            diff++;
            Log("  %s: only in %s", f.c_str(), b.c_str());
        }
    }
    Log("  %s <-> %s: %d identical, %d different", a.c_str(), b.c_str(), same, diff);
    if (differences) *differences = diff;
    if (diff == 0) return Fmt("identisch (%d Dateien)", same);
    return Fmt("%d von %d Dateien anders", diff, same + diff);
}

static bool CanSaveNow(void* gm) { // the same conditions as the engine's quicksave
    void* game = eng::Field<void*>(gm, eng::GM_game);
    if (!game || !eng::GameCamera(game)) return false;
    // right after a load, until the first picture is drawn, no camera is active: the savegame's picture would crash
    // (the D3D11 renderer draws it through that camera)
    if (!*(void**)eng::A_zCCamera_activeCam) return false;
    return eng::MenuEnabled();
}

static void RunComparisonTest(void* gm) {
    // Vanilla saves last: the engine's own way of saving takes every item out of the world and puts it back,
    // which changes tiny details (recomputed bounding boxes) that the saves after it would contain.
    static const int order[3] = { 1, 2, 0 };    // index into slots[]: Effizient, Live-Abbild, Vanilla
#ifdef SB_G1 // no live image there: Effizient a second time instead, to see what changes in the game between two saves
    static const int modes[3] = { 0, 2, 2 };    // mode per slot index
    LoadFastVerify(true);
#else
    static const int modes[3] = { 0, 2, 1 };    // mode per slot index
#endif
    const int* slots = g_cfg.testSlots;
    Barrier("test");
    Log("==== comparison test: Effizient -> slot %d, Live-Abbild -> slot %d, then Vanilla -> slot %d", slots[1],
        slots[2], slots[0]);
    double stall[3] = {};
    for (int i = 0; i < 3; i++) g_bgDoneMs[i] = -1;
    g_benchActive = true;
    g_benchNoRender = true;
    g_testDeterministic = true;
    g_barOverride = 0;
    for (int k = 0; k < 3; k++) {
        int i = order[k];
        if (modes[i] == 1 && !g_mode1Ok) continue;
        WaitBackground("test");
        g_modeOverride = modes[i];
        int64_t t = NowTicks();
        h_GM_Write_Savegame(gm, nullptr, slots[i]);
        stall[i] = MsSince(t);
    }
    g_modeOverride = -1;
    g_barOverride = -1;
    g_benchNoRender = false;
    WaitBackground("test");
    g_testDeterministic = false;
    g_benchActive = false;

    std::string dir = SavesDirAbs(), d[3];
    for (int i = 0; i < 3; i++) d[i] = dir + "\\" + StripSlash(eng::SlotDirName(slots[i]));
    Log("compare Vanilla <-> Effizient:");
    std::string r2 = CompareSaveDirs(d[0], d[1], nullptr);
    std::string r1 = "nicht verfuegbar";
#ifdef SB_G1
    LoadFastVerify(false);
    Log("compare Effizient <-> Effizient once more:");
    CompareSaveDirs(d[1], d[2], nullptr);
#endif
    if (g_mode1Ok) {
        Log("compare Vanilla <-> Live-Abbild:");
        r1 = CompareSaveDirs(d[0], d[2], nullptr);
    }
    Log("==== result: Vanilla %.1f ms | Effizient %.1f ms blocked, complete after %d ms, %s | "
        "Live-Abbild %.1f ms blocked, complete after %d ms, %s",
        stall[0], stall[1], (int)g_bgDoneMs[2], r2.c_str(), stall[2], (int)g_bgDoneMs[1], r1.c_str());
    QueueNote(Fmt("Test: Vanilla %d ms | Effizient %d ms, %s | Live-Abbild %d ms, %s", (int)stall[0], (int)stall[1],
                  r2.c_str(), (int)stall[2], r1.c_str()), NOTE_WHITE, 10000);
    ProcessPending();
}

// ---------------------------------------------------------------- SaveBoost's own keys
// Quicksave, quickload and the saving mode, on keys the player chooses (menu or SaveBoost.ini), or none at all.
// SaveBoost's hook runs before the game's key handling and before other mods' hooks on it (some mods replace it
// with their own and never let the game see F5/F9): a SaveBoost key is handled here and not passed on.
// Saving and loading go through the normal functions of the game, with everything other mods do there.
enum { KEY_F10 = 0x44 };
static int g_testMods = -1;        // key test: the modifier keys it holds down (-1: the real keyboard)
static bool g_keyInject = false;   // key test: the key being handled was sent by the test
static void KeyTestUserKey(int key);

static int CurrentMods() {
    if (g_testMods >= 0) return g_testMods;
    int m = 0;
    if (eng::KeyPressed(0x2A) || eng::KeyPressed(0x36)) m |= KM_SHIFT; // left/right Shift
    if (eng::KeyPressed(0x1D) || eng::KeyPressed(0x9D)) m |= KM_CTRL;  // left/right Ctrl
    if (eng::KeyPressed(0x38) || eng::KeyPressed(0xB8)) m |= KM_ALT;   // left/right Alt
    return m;
}
static bool KeyHit(const KeyCombo& k, int key, int mods) { return k.dik && key == k.dik && mods == k.mods; }

static void KeyQuickSave(void* gm) {
    std::string name = KeyName(g_cfg.keySave);
    if (!CanSaveNow(gm)) { // the game's own conditions for its quicksave
        Log("key %s: no quicksave right now (no game running, menu or dialog open)", name.c_str());
        return;
    }
    Log("key %s: quicksave", name.c_str());
    ((void(__thiscall*)(void*, int))eng::A_GM_Write_Savegame)(gm, eng::SlotQuick()); // through all hooks on it
}

static void KeyQuickLoad(void* gm) {
    std::string name = KeyName(g_cfg.keyLoad);
    if (!eng::Field<void*>(gm, eng::GM_game)) return;
    Barrier("quickload"); // a quicksave still being written is completed first
    std::string dir = SavesDirAbs();
    std::string slotDir = dir.empty() ? std::string() : dir + "\\" + eng::SlotDirName(eng::SlotQuick());
    if (slotDir.empty() || !FileExistsA(slotDir + "SAVEINFO.SAV") || !FileExistsA(slotDir + "SAVEDAT.SAV")) {
        Log("key %s: no quicksave to load (%s)", name.c_str(), slotDir.c_str());
        QueueNote("Kein Schnellspeicherstand vorhanden", NOTE_WHITE, 2500);
        return;
    }
    Log("key %s: loading the quicksave", name.c_str());
    ((void(__thiscall*)(void*, int))eng::A_GM_Read_Savegame)(gm, eng::SlotQuick()); // through all hooks on it
}

static int __fastcall h_GM_HandleEvent(void* gm, void*, int key) {
    Heartbeat();
    if (g_isChild || !g_hooksOk) return o_GM_HandleEvent(gm, key);
    static bool first = true;
    if (first) {
        first = false;
        Log("key handler active - %s", KeysText().c_str());
    }
    if (!g_keyInject) KeyTestUserKey(key); // a real key press ends a running key test
    if (g_keyHeld && !eng::KeyPressed(g_keyHeld)) g_keyHeld = 0;
    if (g_cfg.keysOn) {
        int mods = CurrentMods();
        int action = KeyHit(g_cfg.keySave, key, mods) ? 1 : KeyHit(g_cfg.keyLoad, key, mods) ? 2 : 0;
        if (action) {
            if (g_keyHeld == key) return 1; // still held down
            g_keyHeld = key;
            if (action == 1) KeyQuickSave(gm);
            else KeyQuickLoad(gm);
            return 1;
        }
    }
    if (key == KEY_F10 && g_cfg.testEnable && CurrentMods() == 0) { // developer test (SaveBoost.ini [Test] Enable)
        if (g_keyHeld == key) return 1;
        g_keyHeld = key;
        if (CanSaveNow(gm)) {
            RunComparisonTest(gm);
        } else {
            Log("F10: comparison test not possible right now (no game running, menu or dialog open)");
            QueueNote("SaveBoost: Test ist gerade nicht erlaubt", NOTE_WHITE, 2000);
        }
        return 1;
    }
    return o_GM_HandleEvent(gm, key);
}

// ---------------------------------------------------------------- key test (-sbkeys)
// Only from the command line. After loading, SaveBoost's keys are handed to the game one after another where the
// game hands over real key presses (zCInputCallback::GetInput in the main loop, through zCInputCallback::DoEvents
// and so through every input handler, other mods' included); every step is checked by its result and logged. Then
// the game ends itself - unless a real key was pressed in it: then the test stops and the game keeps running.
// It writes the quicksave slot and the middle test slot ([Test] Slots), and changes the key settings only in memory.
struct KeyTest {
    bool running = false, user = false;
    int step = 0, frames = 0, wait = 0, stuck = 0, ok = 0, failed = 0;
    int saves = 0, loads = 0, keysIdx = -1, keySaveIdx = -1;
    DWORD lastInput = 0; // GetLastInputInfo when the test began
    uint64_t since = 0;
    bool slotInfo = false;
    KeyCombo save, load, custom;
    std::string quickDir, testDir;
};
static KeyTest g_kt;

static uint64_t FileMTime(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}
static bool WrittenSince(const std::string& file, uint64_t since) { return FileMTime(file) >= since && since; }

static void KeyTestCheck(bool ok, const std::string& what) {
    (ok ? g_kt.ok : g_kt.failed)++;
    Log("key test %s %s", ok ? "OK  " : "FAIL", what.c_str());
}

static void KeyTestPress(const KeyCombo& k, const char* why) {
    Log("key test: pressing %s (%s)", KeyName(k).c_str(), why);
    g_testMods = k.mods;
    g_keyInject = true;
    int taken = eng::InputDoEvents(k.dik);
    g_keyInject = false;
    g_testMods = -1;
    if (!taken) Log("key test: no input handler took the key");
}

static void KeyTestRestore() {
    g_testMods = -1;
    g_keyInject = false;
    g_modeOverride = -1;
    if (g_menuState == 1) {
        if (g_kt.keysIdx >= 0) eng::OptWriteInt(OPT_SEC, "keys", g_kt.keysIdx);
        if (g_kt.keySaveIdx >= 0) eng::OptWriteInt(OPT_SEC, "keySave", g_kt.keySaveIdx);
        ReadMenuSettings();
    }
}

static void KeyTestFinish(const char* why) {
    g_kt.running = false;
    KeyTestRestore();
    WaitBackground("key test");
    Log("==== key test %s: %d checks OK, %d FAILED", why, g_kt.ok, g_kt.failed);
    if (g_kt.user) return;
    Log("game ends itself (key test)");
    TerminateProcess(GetCurrentProcess(), 0);
}

static void KeyTestUserKey(int key) {
    if (!g_kt.running) return;
    g_kt.user = true;
    Log("key test stopped: key 0x%02X was pressed in the game - the game keeps running", key);
    KeyTestFinish("stopped by a key press");
}

static bool GameWindowInFront() {
    DWORD pid = 0;
    HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}

static void KeyTestFrame() { // main loop, where the game hands over key presses
    void* gm = eng::GameMan();
    if (!g_kt.running || !gm) return;
    // someone uses the game (keyboard or mouse while its window is in front): stop, the game keeps running
    LASTINPUTINFO li = { sizeof(li) };
    if (GetLastInputInfo(&li)) {
        if (!g_kt.lastInput) g_kt.lastInput = li.dwTime;
        else if (li.dwTime != g_kt.lastInput && GameWindowInFront()) {
            g_kt.user = true;
            Log("key test stopped: keyboard or mouse used while the game is in front - the game keeps running");
            KeyTestFinish("stopped by the player");
            return;
        }
        if (!GameWindowInFront()) g_kt.lastInput = li.dwTime; // input in other programs does not count
    }
    if (++g_kt.frames < 240) return; // let the world run first
    if (g_kt.wait > 0) {
        g_kt.wait--;
        return;
    }
    if (BackgroundBusy() || !CanSaveNow(gm)) { // a save still completing, or the game not ready (loading, menu)
        if (++g_kt.stuck > 3000) KeyTestFinish("aborted (the game never got ready)");
        return;
    }
    g_kt.stuck = 0;
    g_kt.wait = 30;
    const std::string quickInfo = g_kt.quickDir + "SAVEINFO.SAV", quickDat = g_kt.quickDir + "SAVEDAT.SAV";
    switch (g_kt.step++) {
    case 0: {
        InitMenuSettings();
        ReadMenuSettings();
        Log("==== key test: %s, mode %s, saving screen %s", KeysText().c_str(), ModeName(g_cfg.mode),
            g_cfg.saveBar ? "on" : "off");
        if (!g_cfg.keysOn || !g_cfg.keySave.dik || !g_cfg.keyLoad.dik) {
            KeyTestFinish("not possible: SaveBoost's keys are switched off or not all set");
            return;
        }
        g_kt.save = g_cfg.keySave;
        g_kt.load = g_cfg.keyLoad;
        std::string dir = SavesDirAbs();
        g_kt.quickDir = dir + "\\" + eng::SlotDirName(eng::SlotQuick());
        g_kt.testDir = dir + "\\" + eng::SlotDirName(g_cfg.testSlots[1]);
        g_kt.saves = g_saveCalls;
        g_kt.since = FileTimeNow();
        KeyTestPress(g_kt.save, Fmt("quicksave, mode %s", ModeName(g_cfg.mode)).c_str());
        break;
    }
    case 1:
        KeyTestCheck(g_saveCalls == g_kt.saves + 1 && WrittenSince(quickInfo, g_kt.since) && WrittenSince(quickDat, g_kt.since),
                     Fmt("%s writes the quicksave (mode %s)", KeyName(g_kt.save).c_str(), ModeName(g_cfg.mode)));
        if (g_mode1Ok) {
            g_kt.saves = g_saveCalls;
            g_kt.since = FileTimeNow();
            g_modeOverride = 1;
            KeyTestPress(g_kt.save, "quicksave, mode Live-Abbild");
            g_modeOverride = -1;
        }
        break;
    case 2:
        if (g_mode1Ok)
            KeyTestCheck(g_saveCalls == g_kt.saves + 1 && WrittenSince(quickInfo, g_kt.since) && WrittenSince(quickDat, g_kt.since),
                         Fmt("%s writes the quicksave (mode Live-Abbild)", KeyName(g_kt.save).c_str()));
        g_kt.saves = g_saveCalls;
        g_kt.since = FileTimeNow();
        g_modeOverride = 0;
        KeyTestPress(g_kt.save, "quicksave, mode Vanilla");
        g_modeOverride = -1;
        break;
    case 3: {
        KeyTestCheck(g_saveCalls == g_kt.saves + 1 && WrittenSince(quickInfo, g_kt.since) && WrittenSince(quickDat, g_kt.since),
                     Fmt("%s writes the quicksave (mode Vanilla)", KeyName(g_kt.save).c_str()));
        // the same key with another modifier: nothing
        KeyCombo other = g_kt.save;
        other.mods ^= KM_CTRL;
        if (other == g_kt.load) other.mods ^= KM_CTRL | KM_ALT;
        g_kt.saves = g_saveCalls;
        KeyTestPress(other, "another modifier: must not save");
        KeyTestCheck(g_saveCalls == g_kt.saves, Fmt("%s does not save", KeyName(other).c_str()));
        // keys switched off in the menu: the quicksave key does nothing
        if (g_menuState == 1) {
            g_kt.keysIdx = eng::OptReadInt(OPT_SEC, "keys", 1);
            eng::OptWriteInt(OPT_SEC, "keys", 0);
            ReadMenuSettings();
        } else {
            g_cfg.keysOn = false;
        }
        g_kt.saves = g_saveCalls;
        KeyTestPress(g_kt.save, "keys switched off: must not save");
        KeyTestCheck(g_saveCalls == g_kt.saves && !g_cfg.keysOn, Fmt("keys off: %s does nothing", KeyName(g_kt.save).c_str()));
        if (g_menuState == 1) eng::OptWriteInt(OPT_SEC, "keys", g_kt.keysIdx);
        else g_cfg.keysOn = true;
        ReadMenuSettings();
        // another key chosen in the menu (Strg+F6, or Strg+F7 if that one is taken)
        if (g_menuState != 1) {
            Log("key test: no SaveBoost menu (no Union) - choosing another key in the menu is not tested");
            g_kt.step = 5; // straight to the console save
            break;
        }
        g_kt.custom = KeyCombo{ 0x40, KM_CTRL };
        if (g_kt.custom == g_kt.load || g_kt.custom == g_kt.save) g_kt.custom = KeyCombo{ 0x41, KM_CTRL };
        g_kt.keySaveIdx = eng::OptReadInt(OPT_SEC, "keySave", MENU_KEY_INI);
        eng::OptWriteInt(OPT_SEC, "keySave", MenuIndexOfKey(g_kt.custom));
        ReadMenuSettings();
        g_kt.saves = g_saveCalls;
        if (!(g_kt.save == g_kt.custom)) {
            KeyTestPress(g_kt.save, "the old quicksave key after choosing another one: must not save");
            KeyTestCheck(g_saveCalls == g_kt.saves, Fmt("%s does nothing after choosing %s", KeyName(g_kt.save).c_str(),
                                                        KeyName(g_kt.custom).c_str()));
        }
        g_kt.since = FileTimeNow();
        KeyTestPress(g_kt.custom, "the newly chosen quicksave key");
        break;
    }
    case 4:
        KeyTestCheck(g_saveCalls == g_kt.saves + 1 && WrittenSince(quickInfo, g_kt.since) && g_cfg.keySave == g_kt.custom,
                     Fmt("the key chosen in the menu (%s) writes the quicksave", KeyName(g_kt.custom).c_str()));
        eng::OptWriteInt(OPT_SEC, "keySave", g_kt.keySaveIdx);
        ReadMenuSettings();
        g_kt.keySaveIdx = -1;
        [[fallthrough]]; // the console save
    case 5: {
        g_kt.step = 6;
        g_kt.slotInfo = FileExistsA(g_kt.testDir + "SAVEINFO.SAV");
        g_kt.saves = g_saveCalls;
        g_kt.since = FileTimeNow();
        void* game = eng::Field<void*>(gm, eng::GM_game);
        Log("key test: saving slot %d through oCGame::WriteSavegame, as the console's \"save game\" does",
            g_cfg.testSlots[1]);
        ((void(__thiscall*)(void*, int, int))eng::A_G_WriteSavegame)(game, g_cfg.testSlots[1], 1); // through all hooks
        break;
    }
    case 6: {
        KeyTestCheck(g_saveCalls == g_kt.saves + 1 && WrittenSince(g_kt.testDir + "SAVEDAT.SAV", g_kt.since) &&
                         (!g_kt.slotInfo || FileExistsA(g_kt.testDir + "SAVEINFO.SAV")),
                     Fmt("a direct save (console, other mods) writes slot %d%s", g_cfg.testSlots[1],
                         g_kt.slotInfo ? " and keeps its SAVEINFO.SAV" : ""));
        g_kt.loads = g_loadCalls;
        int64_t t = NowTicks();
        KeyTestPress(g_kt.load, "load the quicksave");
        double ms = MsSince(t);
        KeyTestCheck(g_loadCalls == g_kt.loads + 1, Fmt("%s loads the quicksave (%.0f ms)", KeyName(g_kt.load).c_str(), ms));
        break;
    }
    case 7:
        KeyTestCheck(true, "the game runs again after loading");
        KeyTestFinish("finished");
        break;
    }
}

// -sbloadbench[:N]: after the first load (instead of the main menu) the same slot is loaded N more times in the
// running game - like a quickload key, through all hooks on CGameManager::Read_Savegame - then the game ends.
static void LoadBenchFrame() {
    if (++g_loadBenchFrames < 240) return; // let the world run first
    g_loadBenchFrames = 0;
    if (g_loadBenchLeft <= 0) {
        g_loadBenchRunning = false;
        std::string all;
        for (double x : g_loadTimes) all += Fmt(" %.0f", x);
        Log("==== load measuring run finished: %d loads in the game, median %.1f ms (all:%s)", (int)g_loadTimes.size(),
            Median(g_loadTimes), all.c_str());
        Log("game ends itself (load measuring run)");
        TerminateProcess(GetCurrentProcess(), 0);
        return;
    }
    g_loadBenchLeft--;
    g_smVerify = g_loadBenchLeft == 0; // the last load: the name index also asks the game's own lookup
    g_smChecked = g_smMismatch = 0;
    ((void(__thiscall*)(void*, int))eng::A_GM_Read_Savegame)(eng::GameMan(), g_cfg.autoLoadSlot);
    if (g_smVerify)
        Log("name index check: %u lookups compared with the game's own, %u different%s", g_smChecked, g_smMismatch,
            g_smMismatch ? " - ERROR" : "");
    g_smVerify = false;
    // -sbloadsave: 30 frames after the last load the game is saved into this slot (vanilla) - saving works after
    // the fast loads, and the slot can be loaded again. Not right after the load: before the first picture is drawn
    // there is no active camera, and the savegame's picture (D3D11 renderer) would crash.
    if (g_loadBenchLeft == 0 && g_cfg.loadSaveSlot >= 0) {
        g_loadSaveWait = 30;
        g_loadSaveTries = 0;
    }
}

// -sblevelbench[:N]: after the first load (instead of the main menu) N level changes through the change-level
// triggers of the worlds - to the world -sblevelto names (default OLDWORLD), back, there again - each started the way
// the player's trigger starts it (oCNpc::KillActiveSpells, oCGame::TriggerChangeLevel; the next oCGame::Render
// changes the level), the world running 240 frames between them; the last change runs in check mode; then the game
// ends.
struct VobArray { void** array; int numAlloc; int num; }; // zCArray<zCVob*>
static int g_levelBenchFrames = 0, g_levelBenchWaits = 0;
static std::string g_levelBack; // the world the next change goes back to

static void LevelBenchEnd(const char* why) {
    AfterLoadEnd(); // the frames after the last change
    g_levelBenchRunning = false;
    std::string all;
    for (size_t i = 0; i < g_levelTimes.size(); i++)
        all += Fmt("%s%s %.0f", i ? ", " : "", g_levelNames[i].c_str(), g_levelTimes[i]);
    Log("==== level change measuring run %s: %d level changes (%s)", why, (int)g_levelTimes.size(), all.c_str());
    Log("game ends itself (level change measuring run)");
    TerminateProcess(GetCurrentProcess(), 0);
}

static void LevelBenchFrame() {
    if (++g_levelBenchFrames < 240) return; // let the world run first
    g_levelBenchFrames = 0;
    void* game = eng::Game();
    void* world = eng::GameWorld(game);
    if (!game || !world) return;
    if (eng::Field<int>(game, eng::G_changeLevel)) { // a change is still waiting for oCGame::Render
        if (++g_levelBenchWaits >= 5) LevelBenchEnd("stopped (the level change did not happen)");
        return;
    }
    if (g_levelBenchLeft <= 0) {
        LevelBenchEnd("finished");
        return;
    }
    const std::string here = WorldBase(WorldFile(world));
    VobArray list = {};
    ((void(__thiscall*)(void*, void*, VobArray*, void*))eng::A_W_SearchVobListByClass)(
        world, (void*)eng::A_CD_TriggerChangeLevel, &list, nullptr);
    std::vector<uint8_t*> trig; // oCTriggerChangeLevel: level name, start point (zSTRING)
    for (int i = 0; i < list.num; i++)
        if (list.array[i]) trig.push_back((uint8_t*)list.array[i]);
    if (list.array) ((void(__cdecl*)(void*))eng::A_op_delete)(list.array);
    auto level = [](uint8_t* v) { return eng::ZStd((const zSTRING*)(v + eng::TCL_level)); };
    auto startVob = [](uint8_t* v) { return eng::ZStd((const zSTRING*)(v + eng::TCL_start)); };
    std::string s;
    for (uint8_t* v : trig) s += Fmt("%s%s (%s)", s.empty() ? "" : ", ", level(v).c_str(), startVob(v).c_str());
    Log("level change triggers in %s: %d - %s", here.c_str(), (int)trig.size(), s.c_str());
    const std::string want = g_levelBack.empty() ? g_cfg.levelTo : g_levelBack;
    uint8_t* pick = nullptr;
    for (uint8_t* v : trig)
        if (WorldBase(level(v)) == want) {
            pick = v;
            break;
        }
    for (size_t i = 0; !pick && i < trig.size(); i++)
        if (!level(trig[i]).empty() && WorldBase(level(trig[i])) != here) pick = trig[i];
    if (!pick) {
        LevelBenchEnd(Fmt("stopped (no change-level trigger in %s)", here.c_str()).c_str());
        return;
    }
    g_levelBack = here;
    g_levelBenchLeft--;
    g_levelBenchWaits = 0;
    g_levelVerifyNext = g_levelBenchLeft == 0 && !g_cfg.profile && !g_cfg.levelNoCheck; // (no profile in check mode)
    Log("level change measuring run: change %d of %d, %s -> %s (start point %s)", g_levelBenchTotal - g_levelBenchLeft,
        g_levelBenchTotal, here.c_str(), level(pick).c_str(), startVob(pick).c_str());
    void* player = eng::Read<void*>(eng::V_player); // oCNpc::player
    if (player) ((void(__thiscall*)(void*))eng::A_NPC_KillActiveSpells)(player); // oCNpc::KillActiveSpells
    ((void(__thiscall*)(void*, const zSTRING*, const zSTRING*))eng::VFunc(game, 0x88))( // oCGame::TriggerChangeLevel
        game, (const zSTRING*)(pick + eng::TCL_level), (const zSTRING*)(pick + eng::TCL_start));
}

static void LoadSaveFrame(void* gm) { // from oCGame::Render, before the world is updated
    if (!gm || !CanSaveNow(gm)) {
        if (++g_loadSaveTries < 50) {
            g_loadSaveWait = 5; // a menu or dialog may still be open: again a little later
            return;
        }
        Log("saving after loading into slot %d: not possible now", g_cfg.loadSaveSlot);
        return;
    }
    Log("saving the loaded state into slot %d (vanilla)", g_cfg.loadSaveSlot);
    g_benchActive = true;
    g_testDeterministic = true;
    g_modeOverride = 0;
    g_barOverride = 0;
    h_GM_Write_Savegame(gm, nullptr, g_cfg.loadSaveSlot);
    g_modeOverride = -1;
    g_barOverride = -1;
    g_testDeterministic = false;
    g_benchActive = false;
}

static void __cdecl h_Input_GetInput() {
    if (!g_isChild && g_keyTestArmed) {
        g_keyTestArmed = false;
        g_kt.running = true;
    }
    if (!g_isChild && g_kt.running) KeyTestFrame();
    if (!g_isChild && g_loadBenchRunning) LoadBenchFrame();
    if (!g_isChild && g_levelBenchRunning) LevelBenchFrame();
    o_Input_GetInput();
}

// ====================================================================== installation
static bool CheckGameVersion() {
    uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    bool ok = (uintptr_t)base == 0x400000 && nt->FileHeader.TimeDateStamp == eng::EXE_TIMESTAMP &&
              nt->OptionalHeader.SizeOfImage == eng::EXE_IMAGESIZE;
    if (!ok)
        Log("unsupported game executable (base %p, timestamp %08lX, size %08lX) - SaveBoost stays inactive", base,
            nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
    return ok;
}

#define HOOK(fn, pattern) HookFunction(#fn, eng::A_##fn, pattern, (void*)&h_##fn, (void**)&o_##fn)

static void InstallHooks() {
    bool core = true, opt1 = true, extra = true;
    AddVectoredExceptionHandler(1, MainVectoredHandler); // only logs (see there)
    core &= HOOK(GM_Write_Savegame, PROLOGUE_A);
    core &= HOOK(GM_Read_Savegame, PROLOGUE_A);
    core &= HOOK(G_LoadSavegame, PROLOGUE_A);
    core &= HOOK(G_ChangeLevel, PROLOGUE_A);
    core &= HOOK(SM_CopyFromCurrent, PROLOGUE_A);
    core &= HOOK(SM_CopyToCurrent, PROLOGUE_A);
    core &= HOOK(SM_ClearCurrent, PROLOGUE_A);
    core &= HOOK(MS_ScreenInit, PROLOGUE_A);
    core &= PatchPointer("ExitProcess (import)", eng::A_IAT_ExitProcess, (void*)&h_ExitProcess, (void**)&o_ExitProcess);
    core &= PatchPointer("TerminateProcess (import)", eng::A_IAT_TerminateProcess, (void*)&h_TerminateProcess,
                         (void**)&o_TerminateProcess);
    core &= SaveIoInit();
    opt1 &= HOOK(G_OpenSavescreen, PROLOGUE_A);
    opt1 &= HOOK(G_CloseSavescreen, PAT_CloseSavescreen);
    opt1 &= HOOK(G_WriteSavegame, PROLOGUE_B);
    opt1 &= HOOK(SI_UpdateThumbPic, PROLOGUE_B);
    opt1 &= HOOK(zERR_Report, PAT_zERR_Report);
    opt1 &= HOOK(SysEvent, PAT_SysEvent);
    opt1 &= PatchPointer("GetUserNameA (import)", eng::A_IAT_GetUserNameA, (void*)&h_GetUserNameA, (void**)&o_GetUserNameA);
#ifdef SB_G1
    opt1 = false; // the live image (option 1, tests only) was never made for Gothic I
#endif
    extra &= HOOK(GM_HandleEvent, PAT_GM_HandleEvent);
    extra &= HOOK(G_Render, PROLOGUE_A);
    extra &= HOOK(G_ShowDebugInfos, PROLOGUE_B); // messages at the top left
    extra &= HOOK(GM_Menu, PROLOGUE_A);          // settings of the game menu; measuring runs
    extra &= HOOK(SM_Init, PROLOGUE_A);
    extra &= HOOK(SM_SetAndWriteSavegame, PROLOGUE_B);
    extra &= HOOK(W_SaveWorld, PROLOGUE_A);
    HOOK(PB_SetPercent, PROLOGUE_A); // optional: without it the progress bar is drawn as often as the game does
    // optional: without them SAVEDAT.SAV is written at the game's speed
    g_fastArcOk = HOOK(SM_GetElement, "53 56 57 8B 7C 24 10");   // push ebx; push esi; push edi; mov edi,[esp+10]
    g_fastArcOk &= HOOK(SM_SetAt, PROLOGUE_B);
    g_fastArcOk &= HOOK(BS_Close, PROLOGUE_B);
    g_fastArcOk &= HOOK(SM_Lookup, "53 56 57 8B 7C 24 10");     // push ebx; push esi; push edi; mov edi,[esp+10]
    // optional: without it option 1 can fail where the graphics renderer reacts to objects (then option 2 saves)
    HOOK(G_PostSaveGameProcessing, "56 57 8B F9 8B 07");       // push esi; push edi; mov edi,ecx; mov eax,[edi]
    g_fastVisualsOk = HOOK(IT_SetVisual, "8B 44 24 04 56 50 8B F1");
    g_fastVisualsOk &= HOOK(NPC_SetVisual, "8B 44 24 04 56 50 8B F1");
    if (g_cfg.testEnable || g_cfg.autoBench || g_cfg.levelBench) // comparison test, level change write check only
        extra &= HOOK(VOB_ArchivePacked, PROLOGUE_A);
    if (g_cfg.keyTest || g_cfg.loadBench || g_cfg.levelBench) // key test, measuring runs: mov ecx,[zinput]; mov eax,[ecx]
        HOOK(Input_GetInput, PAT_Input_GetInput);
    if (g_cfg.profile || g_cfg.levelBench) { // times of the load steps (profiling, level change measuring run)
        HOOK(G_ClearGameState, PROLOGUE_A);
        HOOK(G_LoadWorld, PROLOGUE_A);
        HOOK(P_LoadGlobalVars, PROLOGUE_A);
        HOOK(G_CallScriptInit, PROLOGUE_A);
    }
    // optional: engine code that gets slow with many objects (NPC caches, light cache); -sbnofastload: as the game
    if (g_cfg.fastLoad) Log("load fixes: %s", LoadFastInit() ? "active" : "NOT AVAILABLE");
    g_hooksOk = core;
    g_mode1Ok = core && opt1;
    if (!g_hooksOk) g_cfg.mode = 0;
    else if (g_cfg.mode == 1 && !g_mode1Ok) g_cfg.mode = 2;
    Log("hooks: option 2 %s, option 1 %s, keys/messages/profiling %s - active mode %d (%s)",
        g_hooksOk ? "ready" : "NOT AVAILABLE", g_mode1Ok ? "ready" : "NOT AVAILABLE", extra ? "ready" : "incomplete",
        g_cfg.mode, ModeName(g_cfg.mode));
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(module);
    // loaded twice (for example as Union plugin and by the launcher): only the first copy works
    char mutexName[64];
    sprintf_s(mutexName, "Local\\SaveBoost.%lu", GetCurrentProcessId());
    HANDLE once = CreateMutexA(nullptr, FALSE, mutexName);
    if (!once || GetLastError() == ERROR_ALREADY_EXISTS) return TRUE;
    // SaveBoost.ini and SaveBoost.log: next to SaveBoost.dll if a SaveBoost.ini is there (launcher), otherwise in
    // the game's System folder (Union plugin, which may be loaded straight out of a VDF archive)
    char path[MAX_PATH] = {};
    if (GetModuleFileNameA(module, path, MAX_PATH)) {
        g_moduleDir = path;
        g_moduleDir.erase(g_moduleDir.find_last_of('\\') + 1);
    }
    if (g_moduleDir.empty() || !FileExistsA(g_moduleDir + "SaveBoost.ini")) {
        char exe[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        g_moduleDir = exe;
        g_moduleDir.erase(g_moduleDir.find_last_of('\\') + 1);
    }
    LoadConfig();
    LogInit(g_moduleDir + "SaveBoost.log");
    InitializeCriticalSection(&g_msgCs);
    InitializeCriticalSection(&g_childCs);
    InitializeCriticalSection(&g_commitCs);
    Log("==== SaveBoost " SAVEBOOST_VERSION " loaded into process %lu: mode %d (%s), %s, test key %s",
        GetCurrentProcessId(), g_cfg.mode, ModeName(g_cfg.mode), KeysText().c_str(), g_cfg.testEnable ? "on" : "off");
    Log("DLL: %s | settings: %sSaveBoost.ini", path[0] ? path : "(no file name)", g_moduleDir.c_str());
    for (const std::string& n : g_cfg.notes) Log("%s", n.c_str());
    Log("game start: SaveBoost loaded %.0f ms after the process was created", MsSinceProcessStart());
    if (g_cfg.profile) { // -sbprofile: the game start up to the main menu, a sample every 2 ms
        g_profStartup = true;
        ProfilerStart(2000);
    }
    if (CheckGameVersion()) {
        InstallHooks();
        HANDLE w = CreateThread(nullptr, 0, WatchdogMain, nullptr, 0, nullptr);
        if (w) CloseHandle(w);
    }
    return TRUE;
}
