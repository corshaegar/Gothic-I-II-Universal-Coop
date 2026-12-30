// SaveBoost - logging, timing, configuration and file helpers.
// Only kernel32 functionality is used here, so all of it also works inside the cloned process.
#include "util.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <ctype.h>
#include <algorithm>

Config g_cfg;
std::string g_moduleDir;

// ------------------------------------------------------------------ logging
static CRITICAL_SECTION g_logCs;
static HANDLE g_logFile = INVALID_HANDLE_VALUE;
static std::string g_logPath;
static bool g_isChild = false;

static HANDLE OpenLog(const std::string& path) {
    return CreateFileA(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void LogInit(const std::string& path) {
    InitializeCriticalSection(&g_logCs);
    g_logPath = path;
    // keep the log from growing without bounds: start fresh when it gets larger than 4 MB
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 4u * 1024 * 1024) {
        std::string old = path + ".old";
        MoveFileExA(path.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    g_logFile = OpenLog(path);
}

void LogReopenInChild() {
    // Handles of the parent are not usable in the clone: open our own one.
    g_isChild = true;
    g_logFile = OpenLog(g_logPath);
}

CRITICAL_SECTION* LogLock() { return &g_logCs; }

void Log(const char* fmt, ...) {
    char buf[2048];
    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%02u:%02u:%02u.%03u %s", st.wHour, st.wMinute, st.wSecond,
                        st.wMilliseconds, g_isChild ? "[clone] " : "");
    if (n < 0) n = 0;
    va_list ap;
    va_start(ap, fmt);
    int m = _vsnprintf_s(buf + n, sizeof(buf) - n - 2, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (m < 0) m = (int)strlen(buf + n);
    n += m;
    buf[n++] = '\r';
    buf[n++] = '\n';
    EnterCriticalSection(&g_logCs);
    if (g_logFile != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(g_logFile, buf, (DWORD)n, &w, nullptr);
    }
    LeaveCriticalSection(&g_logCs);
}

// ------------------------------------------------------------------ timing
static int64_t QpcFreq() {
    static int64_t f = 0;
    if (!f) {
        LARGE_INTEGER li;
        QueryPerformanceFrequency(&li);
        f = li.QuadPart;
    }
    return f;
}
int64_t NowTicks() {
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}
double TicksToMs(int64_t ticks) {
    // integer math first: the game runs the FPU in single precision mode
    int64_t us = ticks * 1000000 / QpcFreq();
    return (double)us / 1000.0;
}

// ------------------------------------------------------------------ keys (user32: main process only)
// DirectInput key codes are the keyboard's scan codes (0x80 set for the extended keys).
struct NamedKey { const char* name; int dik; };
static const NamedKey kNamedKeys[] = {
    { "F1", 0x3B }, { "F2", 0x3C }, { "F3", 0x3D }, { "F4", 0x3E }, { "F5", 0x3F }, { "F6", 0x40 },
    { "F7", 0x41 }, { "F8", 0x42 }, { "F9", 0x43 }, { "F10", 0x44 }, { "F11", 0x57 }, { "F12", 0x58 },
    { "Num0", 0x52 }, { "Num1", 0x4F }, { "Num2", 0x50 }, { "Num3", 0x51 }, { "Num4", 0x4B },
    { "Num5", 0x4C }, { "Num6", 0x4D }, { "Num7", 0x47 }, { "Num8", 0x48 }, { "Num9", 0x49 },
    { "Einfg", 0xD2 }, { "Insert", 0xD2 }, { "Entf", 0xD3 }, { "Delete", 0xD3 }, { "Del", 0xD3 },
    { "Pos1", 0xC7 }, { "Home", 0xC7 }, { "Ende", 0xCF }, { "End", 0xCF },
    { "BildAuf", 0xC9 }, { "PageUp", 0xC9 }, { "PgUp", 0xC9 }, { "BildAb", 0xD1 }, { "PageDown", 0xD1 },
    { "PgDn", 0xD1 }, { "Pause", 0xC5 }, { "Rollen", 0x46 }, { "ScrollLock", 0x46 },
    { "Leertaste", 0x39 }, { "Space", 0x39 }, { "Tab", 0x0F }, { "Enter", 0x1C }, { "Return", 0x1C },
};

static std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool ParseKey(const std::string& text, KeyCombo* out) {
    KeyCombo k;
    std::string t = Trim(text);
    std::string lower = t;
    for (char& c : lower) c = (char)tolower((unsigned char)c);
    if (lower.empty() || lower == "aus" || lower == "off" || lower == "keine" || lower == "none" || lower == "0") {
        *out = k;
        return true;
    }
    // modifiers before the last '+' (a lone "+" key is not supported)
    size_t start = 0, plus;
    while ((plus = lower.find('+', start)) != std::string::npos && plus + 1 < lower.size()) {
        std::string m = Trim(lower.substr(start, plus - start));
        if (m == "shift" || m == "umschalt" || m == "umsch") k.mods |= KM_SHIFT;
        else if (m == "ctrl" || m == "strg" || m == "control") k.mods |= KM_CTRL;
        else if (m == "alt") k.mods |= KM_ALT;
        else return false;
        start = plus + 1;
    }
    std::string key = Trim(t.substr(start)), keyLower = Trim(lower.substr(start));
    for (const NamedKey& n : kNamedKeys) {
        std::string nl = n.name;
        for (char& c : nl) c = (char)tolower((unsigned char)c);
        if (nl == keyLower) {
            k.dik = n.dik;
            *out = k;
            return true;
        }
    }
    if (keyLower.size() > 2 && keyLower[0] == '0' && keyLower[1] == 'x') { // any DirectInput code
        k.dik = (int)strtol(keyLower.c_str() + 2, nullptr, 16);
        if (k.dik <= 0 || k.dik > 0xFF) return false;
        *out = k;
        return true;
    }
    if (key.size() == 1 && isalnum((unsigned char)key[0])) {
        // letters and digits: the key that carries this character on the player's keyboard layout
        UINT vk = (UINT)toupper((unsigned char)key[0]);
        UINT sc = MapVirtualKeyExA(vk, MAPVK_VK_TO_VSC, GetKeyboardLayout(0));
        if (!sc || sc > 0x7F) return false;
        k.dik = (int)sc;
        *out = k;
        return true;
    }
    return false;
}

std::string KeyName(const KeyCombo& k) {
    if (!k.dik) return "aus";
    std::string r;
    if (k.mods & KM_CTRL) r += "Strg+";
    if (k.mods & KM_ALT) r += "Alt+";
    if (k.mods & KM_SHIFT) r += "Umschalt+";
    for (const NamedKey& n : kNamedKeys)
        if (n.dik == k.dik) return r + n.name;
    UINT vk = MapVirtualKeyExA((UINT)k.dik, MAPVK_VSC_TO_VK, GetKeyboardLayout(0));
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return r + (char)vk;
    char buf[16];
    sprintf_s(buf, "0x%02X", k.dik);
    return r + buf;
}

static KeyCombo IniKey(const char* f, const char* name, const char* def) {
    char buf[64] = {};
    GetPrivateProfileStringA("Keys", name, def, buf, sizeof(buf), f);
    KeyCombo k;
    if (!ParseKey(buf, &k)) {
        ParseKey(def, &k);
        // the log is not open yet: DllMain writes these notes after the first line
        g_cfg.notes.push_back(std::string("SaveBoost.ini [Keys] ") + name + "=" + buf + " is not a known key - using " + def);
    }
    return k;
}

// ------------------------------------------------------------------ configuration
const char* ModeName(int mode) {
    switch (mode) {
    case 0: return "Vanilla";
    case 1: return "Live-Abbild";
    case 2: return "Effizient";
    default: return "?";
    }
}

void LoadConfig() {
    std::string ini = g_moduleDir + "SaveBoost.ini";
    const char* f = ini.c_str();
    // always Effizient; the other modes only for tests (-sbmode:N below). Older SaveBoost.ini files have Mode and
    // ModeSwitch: no longer read.
    g_cfg.mode = 2;
    const int iniMode = GetPrivateProfileIntA("SaveBoost", "Mode", 2, f);
    if (iniMode != 2)
        g_cfg.notes.push_back("SaveBoost.ini [SaveBoost] Mode=" + std::to_string(iniMode) +
                              " is no longer used - SaveBoost always saves with Effizient");
    // [Keys] Enable; older SaveBoost.ini files had [SaveBoost] EnableQuickSave
    g_cfg.keysOn = GetPrivateProfileIntA("Keys", "Enable", GetPrivateProfileIntA("SaveBoost", "EnableQuickSave", 1, f), f) != 0;
    g_cfg.iniKeySave = g_cfg.keySave = IniKey(f, "QuickSave", "F5");
    g_cfg.iniKeyLoad = g_cfg.keyLoad = IniKey(f, "QuickLoad", "F9");
    g_cfg.message = GetPrivateProfileIntA("SaveBoost", "Message", 1, f);
    if (g_cfg.message < 0 || g_cfg.message > 2) g_cfg.message = 1;
    g_cfg.saveBar = GetPrivateProfileIntA("SaveBoost", "SaveBar", 0, f) != 0;
    g_cfg.childTimeoutSec = GetPrivateProfileIntA("Option1", "ChildTimeoutSec", 120, f);
    if (g_cfg.childTimeoutSec < 5) g_cfg.childTimeoutSec = 5;
    g_cfg.fastVisuals = GetPrivateProfileIntA("Option2", "FastVisuals", 1, f) != 0;
    g_cfg.testEnable = GetPrivateProfileIntA("Test", "Enable", 0, f) != 0;
    char slots[64] = {};
    GetPrivateProfileStringA("Test", "Slots", "18,19,20", slots, sizeof(slots), f);
    int a = 18, b = 19, c = 20;
    if (sscanf_s(slots, "%d,%d,%d", &a, &b, &c) == 3) {
        g_cfg.testSlots[0] = a; g_cfg.testSlots[1] = b; g_cfg.testSlots[2] = c;
    }
    g_cfg.profile = GetPrivateProfileIntA("Test", "Profile", 0, f) != 0;

    // measuring runs are started only from the command line, never by the INI
    std::string cmd = GetCommandLineA();
    for (char& ch : cmd) ch = (char)tolower((unsigned char)ch);
    size_t p = cmd.find("-sbbench");
    if (p != std::string::npos) {
        g_cfg.autoBench = 5;
        if (cmd[p + 8] == ':') g_cfg.autoBench = atoi(cmd.c_str() + p + 9);
        if (g_cfg.autoBench < 1) g_cfg.autoBench = 1;
        g_cfg.profile = true;
    }
    p = cmd.find("-sbload:");
    if (p != std::string::npos) g_cfg.autoLoadSlot = atoi(cmd.c_str() + p + 8);
    if (cmd.find("-sbprofile") != std::string::npos) g_cfg.profile = true;
    if (cmd.find("-sbshow") != std::string::npos) {
        g_cfg.showTest = true;
        if (g_cfg.autoLoadSlot < 0) g_cfg.autoLoadSlot = 0;
    }
    if (cmd.find("-sbkeys") != std::string::npos) {
        g_cfg.keyTest = true;
        if (g_cfg.autoLoadSlot < 0) g_cfg.autoLoadSlot = 0;
    }
    p = cmd.find("-sbloadbench");
    if (p != std::string::npos) {
        g_cfg.loadBench = 3;
        if (cmd.size() > p + 12 && cmd[p + 12] == ':') g_cfg.loadBench = atoi(cmd.c_str() + p + 13);
        if (g_cfg.loadBench < 1) g_cfg.loadBench = 1;
        if (g_cfg.autoLoadSlot < 0) g_cfg.autoLoadSlot = 0; // the profiler only with -sbprofile (it costs time)
    }
    p = cmd.find("-sblevelbench");
    if (p != std::string::npos) {
        g_cfg.levelBench = 4;
        if (cmd.size() > p + 13 && cmd[p + 13] == ':') g_cfg.levelBench = atoi(cmd.c_str() + p + 14);
        if (g_cfg.levelBench < 1) g_cfg.levelBench = 1;
        if (g_cfg.autoLoadSlot < 0) g_cfg.autoLoadSlot = 0;
    }
    p = cmd.find("-sblevelto:");
    if (p != std::string::npos) {
        size_t e = cmd.find_first_of(" \t\"", p + 11);
        std::string name = cmd.substr(p + 11, e == std::string::npos ? std::string::npos : e - p - 11);
        for (char& ch : name) ch = (char)toupper((unsigned char)ch);
        if (!name.empty()) g_cfg.levelTo = name;
    }
    if (cmd.find("-sblevelnocheck") != std::string::npos) g_cfg.levelNoCheck = true; // times only
    if (cmd.find("-sbnofastload") != std::string::npos) g_cfg.fastLoad = false; // comparison runs
    if (cmd.find("-sbcheckfirst") != std::string::npos) g_cfg.checkFirst = true; // check the load from the menu too
    p = cmd.find("-sbcheckload:"); // check one load that the player or another mod starts
    if (p != std::string::npos) g_cfg.checkLoad = atoi(cmd.c_str() + p + 13);
    p = cmd.find("-sbmode:"); // tests only: 0 = Vanilla, 1 = Live-Abbild, 2 = Effizient
    if (p != std::string::npos) {
        const int m = atoi(cmd.c_str() + p + 8);
        if (m >= 0 && m <= 2) g_cfg.mode = m;
    }
    p = cmd.find("-sbloadsave:");
    if (p != std::string::npos) g_cfg.loadSaveSlot = atoi(cmd.c_str() + p + 12);
    p = cmd.find("-sbmenu");
    if (p != std::string::npos) {
        g_cfg.menuTest = "MENU_OPT_SAVEBOOST";
        if (cmd.size() > p + 7 && cmd[p + 7] == ':') {
            size_t e = cmd.find_first_of(" \t\"", p + 8);
            std::string name = cmd.substr(p + 8, e == std::string::npos ? std::string::npos : e - p - 8);
            for (char& ch : name) ch = (char)toupper((unsigned char)ch);
            if (!name.empty()) g_cfg.menuTest = name;
        }
    }
}

// ------------------------------------------------------------------ paths
std::string FullPathA(const std::string& p) {
    char buf[1024];
    DWORD n = GetFullPathNameA(p.c_str(), sizeof(buf), buf, nullptr);
    if (n == 0 || n >= sizeof(buf)) return p;
    return std::string(buf, n);
}

std::string StripSlash(std::string p) {
    while (p.size() > 3 && (p.back() == '\\' || p.back() == '/')) p.pop_back();
    return p;
}

std::string NormPath(std::string p) {
    for (char& c : p) {
        if (c == '/') c = '\\';
        else c = (char)tolower((unsigned char)c);
    }
    return StripSlash(p);
}

bool IsUnder(const std::string& normFull, const std::string& normDir) {
    return normFull.size() > normDir.size() + 1 && normFull.compare(0, normDir.size(), normDir) == 0 &&
           normFull[normDir.size()] == '\\';
}

bool DirExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool FileExistsA(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DeleteTree(const std::string& dir) {
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    bool ok = true;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            std::string p = dir + "\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                ok &= DeleteTree(p);
            } else {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                ok &= DeleteFileA(p.c_str()) != 0;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    // removing a directory can fail for a moment if a virus scanner looks at it
    for (int i = 0; i < 20; i++) {
        if (RemoveDirectoryA(dir.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
            return ok;
        Sleep(25);
    }
    return false;
}

std::vector<std::string> ListFiles(const std::string& dir) {
    std::vector<std::string> r;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return r;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) r.push_back(fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return r;
}

static bool StampOf(const std::string& path, uint64_t* size, uint64_t* mtime) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a)) return false;
    *size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    *mtime = ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
    return true;
}

bool CopyDirFiles(const std::string& src, const std::string& dst, uint64_t* bytes, int* files) {
    bool ok = true;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((src + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return true; // nothing to copy (vanilla: empty current dir)
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string s = src + "\\" + fd.cFileName, d = dst + "\\" + fd.cFileName;
        // The copy runs in the background while the game goes on: if another program (a mod) writes the file at
        // the same time, the copy could be half old, half new. Size and time are compared before and after.
        bool copied = false, stable = false;
        uint64_t size = 0;
        for (int attempt = 0; attempt < 4 && !stable; attempt++) {
            uint64_t s1 = 0, t1 = 0, s2 = 0, t2 = 0;
            if (attempt) Sleep(20);
            bool have = StampOf(s, &s1, &t1);
            copied = CopyFileA(s.c_str(), d.c_str(), FALSE) != 0;
            if (!copied) break;
            stable = !have || (StampOf(s, &s2, &t2) && s1 == s2 && t1 == t2);
            size = s1;
            if (!stable) Log("note: %s changed while it was copied - copying it again", s.c_str());
        }
        if (!copied) {
            Log("copy failed: %s -> %s (error %lu)", s.c_str(), d.c_str(), GetLastError());
            ok = false;
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
            SetFileAttributesA(d.c_str(), fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
        if (bytes) *bytes += size ? size : (((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
        if (files) ++*files;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}

std::vector<FileStamp> ListFileStamps(const std::string& dir) {
    std::vector<FileStamp> r;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return r;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        FileStamp s;
        s.name = fd.cFileName;
        s.size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        s.mtime = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        r.push_back(s);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return r;
}

uint64_t FileTimeNow() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

bool WriteWholeFile(const std::string& path, const std::vector<std::pair<const void*, size_t>>& parts) {
    DWORD attr = GetFileAttributesA(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesA(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        Log("write failed: cannot create %s (error %lu)", path.c_str(), GetLastError());
        return false;
    }
    bool ok = true;
    for (auto& p : parts) {
        const uint8_t* d = (const uint8_t*)p.first;
        size_t left = p.second;
        while (left) {
            DWORD chunk = (DWORD)std::min<size_t>(left, 8u << 20), w = 0;
            if (!WriteFile(h, d, chunk, &w, nullptr) || w != chunk) {
                Log("write failed: %s (error %lu)", path.c_str(), GetLastError());
                ok = false;
                break;
            }
            d += chunk;
            left -= chunk;
        }
        if (!ok) break;
    }
    CloseHandle(h);
    return ok;
}

bool ReadWholeFile(const std::string& path, std::vector<uint8_t>& out) {
    out.clear();
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < (1ll << 31);
    if (ok) {
        out.resize((size_t)sz.QuadPart);
        DWORD r = 0;
        ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &r, nullptr) && r == out.size());
    }
    CloseHandle(h);
    return ok;
}
