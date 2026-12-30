// SaveBoost - logging, timing, configuration and file helpers.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string>
#include <vector>

// ------------------------------------------------------------------ logging
void LogInit(const std::string& path);
void LogReopenInChild();                 // child process: open its own handle to the log file
void Log(const char* fmt, ...);
CRITICAL_SECTION* LogLock();             // taken around process cloning

// ------------------------------------------------------------------ timing
int64_t  NowTicks();
double   TicksToMs(int64_t ticks);
inline double MsSince(int64_t t0) { return TicksToMs(NowTicks() - t0); }

// ------------------------------------------------------------------ keys
// A key combination as CGameManager::HandleEvent sees it: DirectInput key code plus Shift/Ctrl/Alt.
enum { KM_SHIFT = 1, KM_CTRL = 2, KM_ALT = 4 };
struct KeyCombo {
    int dik = 0;  // 0 = no key
    int mods = 0; // KM_SHIFT | KM_CTRL | KM_ALT, matched exactly
    bool operator==(const KeyCombo& o) const { return dik == o.dik && (dik == 0 || mods == o.mods); }
};
// "F5", "Umschalt+F10", "Strg+S", "Num5", "0x3F", "aus" (German or English names); false: not understood
bool ParseKey(const std::string& text, KeyCombo* out);
std::string KeyName(const KeyCombo& k); // "F5", "Umschalt+F10", "aus"

// ------------------------------------------------------------------ configuration (SaveBoost.ini)
// saveBar, message and the keys can also be set in the game menu (with Union): Gothic.ini [SAVEBOOST], see
// saveboost.cpp. The saving mode is always Effizient; the others only for tests (-sbmode:N).
struct Config {
    int  mode = 2;               // 0 = vanilla (measure only), 1 = live image (clone), 2 = efficient save
    bool keysOn = true;          // SaveBoost's own keys below ([Keys] Enable)
    KeyCombo keySave{ 0x3F, 0 }; // quicksave into the quicksave slot (F5)
    KeyCombo keyLoad{ 0x43, 0 }; // load the quicksave (F9)
    KeyCombo iniKeySave, iniKeyLoad; // as SaveBoost.ini sets them (menu entry "SaveBoost.ini")
    int  message = 1;            // top left after saving: 0 = nothing, 1 = "Spiel gespeichert", 2 = with the times
    bool saveBar = false;        // modes 0 and 2: show the engine's saving screen with its progress bar
    int  childTimeoutSec = 120;  // option 1: watchdog for the background process
    bool fastVisuals = true;     // options 1+2: items/NPCs are not taken out of the world while they are written
    bool testEnable = false;     // F10 comparison test
    int  testSlots[3] = { 18, 19, 20 };
    bool profile = false;        // sampling profiler while saving: SaveBoost_profile.txt (Test.Profile, -sbprofile)
    int  autoBench = 0;          // -sbbench[:N]: load a savegame instead of the main menu, measure, exit
    int  autoLoadSlot = -1;      // -sbload:N: load slot N instead of the main menu (0 = quicksave, default with -sbbench)
    bool showTest = false;       // -sbshow: load slot 0, save once into the middle test slot, messages stay 30 s
    std::string menuTest;        // -sbmenu[:NAME]: open this menu (default MENU_OPT_SAVEBOOST) before the main menu
    bool keyTest = false;        // -sbkeys: load slot 0, run SaveBoost's key actions one after another, exit
    int  loadBench = 0;          // -sbloadbench[:N]: load slot -sbload (default 0), then N more times in the game, exit
    int  levelBench = 0;         // -sblevelbench[:N]: load slot -sbload, then N level changes through the worlds' triggers
    std::string levelTo = "OLDWORLD"; // -sblevelto:NAME: the world the first change of -sblevelbench goes to
    bool levelNoCheck = false;   // -sblevelnocheck: the last change of -sblevelbench is not in check mode (times only)
    bool fastLoad = true;        // loading: name index for SAVEDAT.SAV, savegame files read from memory (-sbnofastload: off)
    int  loadSaveSlot = -1;      // -sbloadsave:N: right after the last load of -sbloadbench, save into slot N (checks)
    bool checkFirst = false;     // -sbcheckfirst: the first load (-sbload, from the main menu) compares too (slow)
    int  checkLoad = 0;          // -sbcheckload:N: the Nth load of this start compares (however it is started; slow)
    std::vector<std::string> notes; // problems found in SaveBoost.ini (logged after the log is opened)
};
extern Config g_cfg;
extern std::string g_moduleDir;  // directory of SaveBoost.ini / SaveBoost.log, with trailing backslash
void LoadConfig();
const char* ModeName(int mode);

// ------------------------------------------------------------------ paths (ANSI, like the engine)
std::string FullPathA(const std::string& p);           // GetFullPathNameA
std::string NormPath(std::string p);                   // lower case, backslashes, no trailing slash
std::string StripSlash(std::string p);                 // no trailing slash, original case
bool IsUnder(const std::string& normFull, const std::string& normDir); // normFull is inside normDir
bool DirExists(const std::string& p);
bool FileExistsA(const std::string& p);
bool DeleteTree(const std::string& dir);               // recursive, clears read-only attributes
// Files only. A file that changes while it is copied (another program writes it) is copied again.
bool CopyDirFiles(const std::string& src, const std::string& dst, uint64_t* bytes, int* files);
bool WriteWholeFile(const std::string& path, const std::vector<std::pair<const void*, size_t>>& parts);
bool ReadWholeFile(const std::string& path, std::vector<uint8_t>& out);
std::vector<std::string> ListFiles(const std::string& dir);  // file names only
struct FileStamp {
    std::string name;            // as on disk
    uint64_t size = 0, mtime = 0; // mtime: FILETIME of the last write
};
std::vector<FileStamp> ListFileStamps(const std::string& dir); // files only
uint64_t FileTimeNow();                                         // current time as FILETIME (UTC)
