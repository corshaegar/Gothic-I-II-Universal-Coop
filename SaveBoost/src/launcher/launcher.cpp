// SaveBoostLauncher - starts Gothic2.exe and loads SaveBoost.dll into it before any game code runs.
//
//   SaveBoostLauncher.exe [arguments]                     starts ..\..\System\Gothic2.exe (relative to this file)
//   SaveBoostLauncher.exe "<path>\Gothic2.exe" [arguments] starts the given executable (Steam: "<launcher>" %command%)
//
// The game is created suspended and runs until it reaches its entry point (all system DLLs are loaded then),
// SaveBoost.dll is loaded with a remote LoadLibraryW, and the game continues. Nothing is copied into the game folder.
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <string>
#include <vector>

typedef LONG NTSTATUS;
struct BasicInfo { // PROCESS_BASIC_INFORMATION
    NTSTATUS ExitStatus;
    PVOID PebBaseAddress;
    ULONG_PTR AffinityMask;
    LONG BasePriority;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR InheritedFromUniqueProcessId;
};
typedef NTSTATUS(NTAPI* NtQueryInformationProcess_t)(HANDLE, ULONG, PVOID, ULONG, PULONG);

static void ShowError(const std::wstring& text) { MessageBoxW(nullptr, text.c_str(), L"SaveBoost", MB_ICONERROR | MB_OK); }

static std::wstring DirOf(const std::wstring& p) {
    size_t k = p.find_last_of(L"\\/");
    return k == std::wstring::npos ? std::wstring(L".") : p.substr(0, k);
}

static std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[2048];
    DWORD n = GetFullPathNameW(p.c_str(), 2048, buf, nullptr);
    return (n && n < 2048) ? std::wstring(buf, n) : p;
}

// Quotes one argument the way CommandLineToArgvW / the C runtime splits it again.
static std::wstring Quote(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t slashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            slashes++;
        } else if (c == L'"') {
            r.append(slashes * 2 + 1, L'\\');
            r += c;
            slashes = 0;
            continue;
        } else {
            slashes = 0;
        }
        r += c;
    }
    r.append(slashes, L'\\');
    r += L'"';
    return r;
}

static std::wstring ErrorText(const wchar_t* what) {
    wchar_t buf[512];
    swprintf_s(buf, L"%s (Fehler %lu)", what, GetLastError());
    return buf;
}

// Lets the main thread run until the entry point of the executable and keeps it suspended there.
static bool RunToEntryPoint(const PROCESS_INFORMATION& pi, std::wstring& err) {
    auto query = (NtQueryInformationProcess_t)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    BasicInfo bi = {};
    if (!query || query(pi.hProcess, 0, &bi, sizeof(bi), nullptr) < 0) {
        err = L"Prozessinformationen nicht lesbar";
        return false;
    }
    uintptr_t base = 0;
    IMAGE_DOS_HEADER dos = {};
    IMAGE_NT_HEADERS32 nt = {};
    if (!ReadProcessMemory(pi.hProcess, (BYTE*)bi.PebBaseAddress + 8, &base, sizeof(base), nullptr) ||
        !ReadProcessMemory(pi.hProcess, (void*)base, &dos, sizeof(dos), nullptr) ||
        !ReadProcessMemory(pi.hProcess, (void*)(base + dos.e_lfanew), &nt, sizeof(nt), nullptr) ||
        nt.Signature != IMAGE_NT_SIGNATURE) {
        err = ErrorText(L"Programmkopf nicht lesbar");
        return false;
    }
    BYTE* ep = (BYTE*)(base + nt.OptionalHeader.AddressOfEntryPoint);
    BYTE orig[2], loop[2] = { 0xEB, 0xFE }; // jmp $
    DWORD oldProt = 0;
    if (!ReadProcessMemory(pi.hProcess, ep, orig, 2, nullptr) ||
        !VirtualProtectEx(pi.hProcess, ep, 2, PAGE_EXECUTE_READWRITE, &oldProt) ||
        !WriteProcessMemory(pi.hProcess, ep, loop, 2, nullptr)) {
        err = ErrorText(L"Einstiegspunkt nicht beschreibbar");
        return false;
    }
    FlushInstructionCache(pi.hProcess, ep, 2);
    ResumeThread(pi.hThread);
    bool reached = false;
    for (int i = 0; i < 3000 && !reached; i++) {
        Sleep(5);
        SuspendThread(pi.hThread);
        CONTEXT ctx = {};
        ctx.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(pi.hThread, &ctx) && ctx.Eip == (DWORD)(uintptr_t)ep) reached = true;
        else ResumeThread(pi.hThread);
    }
    if (!reached) SuspendThread(pi.hThread);
    WriteProcessMemory(pi.hProcess, ep, orig, 2, nullptr);
    VirtualProtectEx(pi.hProcess, ep, 2, oldProt, &oldProt);
    FlushInstructionCache(pi.hProcess, ep, 2);
    if (!reached) err = L"Das Spiel hat seinen Einstiegspunkt nicht erreicht";
    return reached;
}

static bool LoadDll(const PROCESS_INFORMATION& pi, const std::wstring& dll, std::wstring& err) {
    size_t size = (dll.size() + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(pi.hProcess, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem || !WriteProcessMemory(pi.hProcess, mem, dll.c_str(), size, nullptr)) {
        err = ErrorText(L"Speicher im Spielprozess nicht verfuegbar");
        return false;
    }
    // kernel32.dll has the same address in every 32-bit process of this Windows session
    auto loadLibrary = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HANDLE t = CreateRemoteThread(pi.hProcess, nullptr, 0, loadLibrary, mem, 0, nullptr);
    if (!t) {
        err = ErrorText(L"Ladethread nicht erstellt");
        return false;
    }
    DWORD module = 0;
    bool done = WaitForSingleObject(t, 30000) == WAIT_OBJECT_0;
    if (done) GetExitCodeThread(t, &module);
    CloseHandle(t);
    if (done) VirtualFreeEx(pi.hProcess, mem, 0, MEM_RELEASE);
    if (!module) {
        err = done ? L"LoadLibrary ist fehlgeschlagen" : L"LoadLibrary antwortet nicht";
        return false;
    }
    return true;
}

// Savegame clones (option 1) that still run after the game ended may finish their savegame, but not forever.
static void WaitForClones(DWORD gamePid, const std::wstring& exeName, DWORD timeoutMs) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    std::vector<HANDLE> clones;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (pe.th32ParentProcessID == gamePid && !_wcsicmp(pe.szExeFile, exeName.c_str())) {
            HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
            if (h) clones.push_back(h);
        }
    }
    CloseHandle(snap);
    for (HANDLE h : clones) {
        if (WaitForSingleObject(h, timeoutMs) == WAIT_TIMEOUT) TerminateProcess(h, 0x5B0000DD);
        CloseHandle(h);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring dir = DirOf(self);
    std::wstring dll = dir + L"\\SaveBoost.dll";
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ShowError(L"SaveBoost.dll wurde nicht gefunden:\n" + dll);
        return 1;
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring exe;
    int first = 1;
    bool exeGiven = false;
    if (argv && argc > 1) {
        std::wstring a = argv[1];
        if (a.size() > 4 && !_wcsicmp(a.c_str() + a.size() - 4, L".exe")) {
            exe = a;
            first = 2;
            exeGiven = true;
        }
    }
    if (exe.empty()) {
        // the launcher lies in the game's System folder, in a folder next to it, or in SaveBoost\bin (development)
        for (const wchar_t* rel : { L"\\Gothic2.exe", L"\\..\\System\\Gothic2.exe", L"\\..\\..\\System\\Gothic2.exe" }) {
            std::wstring cand = FullPath(dir + rel);
            if (GetFileAttributesW(cand.c_str()) != INVALID_FILE_ATTRIBUTES) {
                exe = cand;
                break;
            }
        }
        if (exe.empty()) exe = dir + L"\\Gothic2.exe";
    }
    exe = FullPath(exe);
    std::wstring cmd = Quote(exe);
    bool hasGame = false;
    for (int i = first; argv && i < argc; i++) {
        if (!_wcsnicmp(argv[i], L"-game:", 6)) hasGame = true;
        cmd += L" " + Quote(argv[i]);
    }
    if (argv) LocalFree(argv);
    // like GothicStarter.exe: without "-game:" the game would not load GothicGame.mod and its settings
    if (!hasGame && GetFileAttributesW((DirOf(exe) + L"\\GothicGame.ini").c_str()) != INVALID_FILE_ATTRIBUTES)
        cmd += L" -game:GothicGame.ini";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ShowError(L"Spiel nicht gefunden:\n" + exe);
        return 1;
    }

    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(0);
    std::wstring workDir = DirOf(exe);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    // started from Steam (exe given): keep Steam's working directory, otherwise the game's System folder
    if (!CreateProcessW(exe.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        exeGiven ? nullptr : workDir.c_str(), &si, &pi)) {
        ShowError(ErrorText((L"Spiel konnte nicht gestartet werden:\n" + exe).c_str()));
        return 1;
    }

    std::wstring err;
    if (!RunToEntryPoint(pi, err) || !LoadDll(pi, dll, err))
        ShowError(L"SaveBoost konnte nicht geladen werden: " + err + L"\nDas Spiel startet ohne SaveBoost.");
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);

    std::wstring ini = dir + L"\\SaveBoost.ini";
    UINT timeoutSec = GetPrivateProfileIntW(L"Option1", L"ChildTimeoutSec", 120, ini.c_str());
    WaitForClones(pi.dwProcessId, exe.substr(exe.find_last_of(L"\\/") + 1), timeoutSec * 1000);
    return (int)code;
}
