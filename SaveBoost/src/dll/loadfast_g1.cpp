// SaveBoost - faster loading in Gothic I (GothicMod.exe 1.08k_mod, also mods such as Othello): fixes for engine code that
// gets slow with many objects. The same ideas as in loadfast.cpp (Gothic II), with that game's addresses, layouts and code
// checks; the numbers of the parts are the ones of loadfast.cpp. Only the parts that a profile of Gothic I showed.
//
// 1. The NPC caches' operator[] walks from the end of its table to the last used slot for an iterator nobody uses.
// 2. The light cache is cleared entry by entry, once for every object that is removed.
// 6. zCWayNet::GetWaypoint counts and walks a linked list for every step of its binary search.
// 7. oCAniCtrl_Human::InitAllAnis looks up some 600 animation names for every NPC with the same result.
// 8. oCWorld::InsertInLists walks the world's object list twice for every new object.
// 16. oCWorld::RemoveFromLists walks these lists for every object that leaves the world.
// 26. zCWayNet::Unarchive puts every waypoint into a sorted linked list by walking it from the start.
// 28. (Gothic I only) zSTRING::PickWord cuts a word out of a text with a temporary string per character. Every object of a
//    savegame starts with a line like "[visual zCModel 0 1234]", taken apart with it. Here the word is found with the same
//    rules (zSTRING::PickWordPos and the loop behind it) and copied once: the same text, length and capacity.
// 29. (Gothic I only) zCBuffer::Read goes through a function for single bits. Savegames in the older binary format (Othello)
//    are read from such a buffer in pieces of one to four bytes, texts byte by byte.
// 30. (Gothic I only) A load first deletes the files in the folder "current" and copies the savegame there, one file after
//    the other. Most of that time is spent opening and closing files, so here all files are done at the same time.
// 31. (Gothic I only, saving) zCArchiverBinSafe::WriteObject looks through the list of all objects written so far for every
//    object. Here an index says at once that an object is new; everything else stays the game's.
#include "loadfast.h"
#include "engine.h"
#include "hook.h"
#include "util.h"
#include <algorithm>
#include <atomic>
#include <intrin.h>
#include <process.h>
#include <map>
#include <vector>

namespace {

typedef void (__thiscall* void_this_t)(void*);
typedef void (__thiscall* free_t)(void*, void*);
typedef void (__thiscall* sa_delete_t)(void*, const void*);

// ---------------------------------------------------------------- the game's code
uint32_t Fnv(const uint8_t* p, uint32_t n) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

// the file name of the module an address lies in (for the log)
std::string ModuleOf(uintptr_t at) {
    HMODULE m = nullptr;
    char path[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)at, &m) && m)
        GetModuleFileNameA(m, path, MAX_PATH);
    const char* name = strrchr(path, '\\');
    return name ? name + 1 : path;
}

// the bytes of Gothic2.exe on disk at a code address (to name what another module changed in memory)
bool ExeFileBytes(uintptr_t at, uint8_t* out, uint32_t n) {
    const uint8_t* base = (const uint8_t*)GetModuleHandleA(nullptr);
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    const uint32_t rva = (uint32_t)(at - (uintptr_t)base);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (rva < s->VirtualAddress || rva + n > s->VirtualAddress + s->SizeOfRawData) continue;
        char path[MAX_PATH];
        if (!GetModuleFileNameA(nullptr, path, MAX_PATH)) return false;
        HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD got = 0;
        const bool ok = SetFilePointer(h, (LONG)(s->PointerToRawData + (rva - s->VirtualAddress)), nullptr,
                                       FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                        ReadFile(h, out, n, &got, nullptr) && got == n;
        CloseHandle(h);
        return ok;
    }
    return false;
}

// for the log: where code in memory differs from GothicMod.exe on disk - the first changed bytes, the file's bytes there,
// how many bytes are changed in all and where a jump or call written there leads
std::string ExeDiff(uintptr_t at, uint32_t len) {
    std::vector<uint8_t> file(len);
    if (!ExeFileBytes(at, file.data(), len)) return "GothicMod.exe not readable";
    const uint8_t* p = (const uint8_t*)at;
    uint32_t first = len, count = 0;
    for (uint32_t i = 0; i < len; i++)
        if (p[i] != file[i]) {
            if (first == len) first = i;
            count++;
        }
    if (first == len) return "as in GothicMod.exe";
    char buf[256];
    int o = sprintf_s(buf, "+0x%X:", first);
    const uint32_t n = len - first < 8 ? len - first : 8;
    for (uint32_t i = 0; i < n; i++) o += sprintf_s(buf + o, sizeof buf - o, " %02X", p[first + i]);
    o += sprintf_s(buf + o, sizeof buf - o, " instead of");
    for (uint32_t i = 0; i < n; i++) o += sprintf_s(buf + o, sizeof buf - o, " %02X", file[first + i]);
    sprintf_s(buf + o, sizeof buf - o, ", %u byte(s) changed", count);
    std::string r = buf;
    for (uint32_t j = 0; j <= 1 && j <= first; j++) { // a jump or call written there, or its target changed
        const uint32_t k = first - j;
        if ((p[k] == 0xE9 || p[k] == 0xE8) && k + 5 <= len) {
            const uintptr_t to = at + k + 5 + *(const int32_t*)(p + k + 1);
            sprintf_s(buf, ", %s to %08X in %s", p[k] == 0xE9 ? "jump" : "call", (unsigned)to, ModuleOf(to).c_str());
            r += buf;
            break;
        }
    }
    return r;
}

// a call instruction at 'at' to 'expect' is pointed to 'to'
bool RedirectCall(const char* name, uintptr_t at, uintptr_t expect, void* to) {
    int32_t was = (int32_t)(expect - (at + 5)), now = (int32_t)((uintptr_t)to - (at + 5));
    char a[32], b[32];
    sprintf_s(a, "E8 %02X %02X %02X %02X", was & 0xFF, (was >> 8) & 0xFF, (was >> 16) & 0xFF, (was >> 24) & 0xFF);
    sprintf_s(b, "E8 %02X %02X %02X %02X", now & 0xFF, (now >> 8) & 0xFF, (now >> 16) & 0xFF, (now >> 24) & 0xFF);
    return PatchBytes(name, at, a, b);
}

// A function as in GothicMod.exe 1.08k_mod: its length and the check sums over all of it and from its 9th byte on
struct Fn {
    uintptr_t at;
    uint32_t len, fnv, fnvRest;
    const char* name;
};
// The mod Othello puts the world's three lists somewhere else in the world object, at every game start at another place,
// and changes the offset in every instruction that reads them. These are the ones in InsertInLists and RemoveFromLists:
struct WlRef {
    uintptr_t at; // the instruction's four offset bytes
    int list;     // all objects, NPCs, items
};
const WlRef kWlRefs[] = {{0x006D76A3, 0}, {0x006D76FB, 1}, {0x006D7724, 2},
                         {0x006D7806, 0}, {0x006D788A, 1}, {0x006D78BF, 2}, {0x006D78FD, 1}};
const uint32_t kWlOffset[3] = {0x6268, 0x626C, 0x6270}; // the game's own places in oCWorld

enum FnState { FN_SAME, FN_HOOKED, FN_OTHER }; // hooked: another module's jump at its start, the rest as it was
FnState FnIs(const Fn& f) {
    std::vector<uint8_t> code((const uint8_t*)f.at, (const uint8_t*)f.at + f.len);
    for (const WlRef& r : kWlRefs) // the lists' offsets do not count here (WlReadOffsets checks them)
        if (r.at >= f.at && r.at + 4 <= f.at + f.len) memcpy(&code[r.at - f.at], &kWlOffset[r.list], 4);
    const uint8_t* p = code.data();
    if (Fnv(p, f.len) == f.fnv) return FN_SAME;
    const bool jump = p[0] == 0xE9 || p[0] == 0x68 || (p[0] == 0xFF && p[1] == 0x25);
    return jump && f.len > 8 && Fnv(p + 8, f.len - 8) == f.fnvRest ? FN_HOOKED : FN_OTHER;
}
// all of them exactly the game's; else 'why' names the first other one (for the log)
template <size_t N> bool FnSame(const Fn (&f)[N], std::string& why) {
    for (const Fn& x : f)
        if (FnIs(x) != FN_SAME) {
            why = std::string(x.name) + " (" + ExeDiff(x.at, x.len) + ")";
            return false;
        }
    return true;
}

// ---------------------------------------------------------------- 2. light cache
void_this_t o_LC_ClearCache = nullptr;
int g_lcFast = 0, g_lcOrig = 0, g_lcSlow = 0, g_lcEmpty = 0;

// zCSparseArrayBase members (the array starts 0x10 bytes into the cache object). A slot: key (+0), element (+4),
// frame (+8), management word (+12: bit 31 = used, low 31 bits = probe sequences through the slot).
struct SparseArray {
    void** vtbl;
    int iterators;     // +0x04 active iterators (no resize while > 0)
    uint32_t size;     // +0x08 number of slots (a prime)
    uint32_t minSize;  // +0x0C
    uint8_t* table;    // +0x10
    uint32_t inUse;    // +0x14 slots with a probe count
    uint32_t maxProbe; // +0x18
    int resize;        // +0x1C shrink/grow on the next access
};
inline uint32_t* Slot(SparseArray* a, uint32_t i) { return (uint32_t*)(a->table + i * 16); }
inline bool Used(const uint32_t* s) { return (s[3] & 0x80000000u) != 0; }

void __fastcall h_LC_ClearCache(uint8_t* self, void*) {
    SparseArray* a = self ? (SparseArray*)(self + 0x10) : nullptr;
    // only the layout this code knows; with an active iterator the original's behaviour is left to it
    if (!a || a->vtbl != (void**)eng::A_LC_SparseVtbl || a->iterators != 0 || !a->table || a->size == 0) {
        g_lcOrig++;
        o_LC_ClearCache(self);
        return;
    }
    // a used slot always has a probe count: no slot with a count = empty table, the original finds nothing either
    if (a->inUse == 0) {
        g_lcEmpty++;
        return;
    }
    const void_this_t releaseLights = (void_this_t)eng::A_LC_ReleaseLights;
    const free_t poolFree = (free_t)eng::A_MemPool_Free;
    // pass 1, as the original: from the last slot down, each used slot's element releases its lights (a light can be
    // destroyed then) and goes back to the pool. The table stays intact meanwhile, only the element pointers become 0.
    bool any = false;
    a->iterators++; // like the original's iterator: no resize meanwhile
    for (int32_t i = (int32_t)a->size - 1; i >= 0; i--) {
        uint32_t* s = Slot(a, (uint32_t)i);
        if (!Used(s)) continue;
        any = true;
        void* elem = (void*)(uintptr_t)s[1];
        if (elem) {
            releaseLights(elem);
            poolFree((void*)eng::A_LC_MemPool, elem);
        }
        s[1] = 0;
    }
    a->iterators--;
    g_lcFast++;
    if (!any) return; // nothing was used: the original changes nothing either
    // pass 2: normally every used slot now has no element. If something added an entry while the lights were
    // released, the emptied entries are deleted one by one as the original does, and the new ones stay.
    for (uint32_t i = 0; i < a->size; i++) {
        const uint32_t* s = Slot(a, i);
        if (Used(s) && s[1]) {
            g_lcSlow++;
            const sa_delete_t del = (sa_delete_t)eng::A_SA_Delete;
            for (int32_t k = (int32_t)a->size - 1; k >= 0; k--) {
                uint32_t* t = Slot(a, (uint32_t)k);
                if (Used(t) && !t[1]) del(a, t);
            }
            return;
        }
    }
    for (uint32_t i = 0; i < a->size; i++) Slot(a, i)[3] = 0;
    // every deletion lowers the probe counts on its way; the last count to reach 0 sets the shrink flag when
    // (slots with a count * 3 + 6) * 2 < size and the table is larger than its minimum - with 0 counts left
    a->inUse = 0;
    if (12u < a->size && a->size > a->minSize) a->resize = 1;
}

// ---------------------------------------------------------------- 6. waypoints by name
typedef void* (__fastcall* getwp_t)(void*, const void*);
getwp_t o_WN_GetWaypoint = nullptr;
const Fn kWpFns[] = {{0x00706730, 0x16F, 0xFF9BAFD0, 0x7D49C9EF, "zCWayNet::GetWaypoint"}};
const void* (__thiscall* const p_GetObjectName)(const void*) = (const void* (__thiscall*)(const void*))0x0058A160;
void* (__thiscall* const p_StrAssign)(void*, const void*, unsigned, unsigned) =
    (void* (__thiscall*)(void*, const void*, unsigned, unsigned))0x00402E10; // std::string::assign(str, pos, n)
std::vector<uint8_t*> g_wpNodes;
// part 26: the nodes of the way net this load has read, in the list's order (empty: none), and its list (net +0x28)
std::vector<uint8_t*> g_wnNodes;
uint8_t* g_wnList = nullptr;
bool g_wnReading = false; // the net is being read right now
volatile LONG g_wpBusy = 0;
bool g_wpVerify = false;
int g_wpCalls = 0, g_wpChecked = 0, g_wpMismatch = 0;

// as the game: the searched name (zSTRING: text +8, length +0xC) against the waypoint's (+0x5C: text +0x64,
// length +0x68), bytes unsigned, then the length
int WpCompare(const uint8_t* name, const uint8_t* wp) {
    const char* a = *(const char* const*)(name + 8);
    uint32_t al = *(const uint32_t*)(name + 0xC);
    const char* b = *(const char* const*)(wp + 0x64);
    uint32_t bl = *(const uint32_t*)(wp + 0x68);
    if (!b) b = "";
    uint32_t m = al < bl ? al : bl;
    int r = m ? memcmp(a, b, m) : 0;
    if (r) return r < 0 ? -1 : 1;
    if (al < bl) return -1;
    return al != bl ? 1 : 0;
}

void WnForget() { // part 26: the array does not belong to the list any more
    g_wnNodes.clear();
    g_wnList = nullptr;
    g_wnReading = false;
}

// the list still leads from the noted node in front of i to node i (i = their number: to its end)
bool WnLinked(size_t i) {
    const uint8_t* before = i ? g_wnNodes[i - 1] : g_wnList;
    return *(uint8_t* const*)(before + 8) == (i < g_wnNodes.size() ? g_wnNodes[i] : nullptr);
}

// the game's search on an array of the list's nodes (node: element +4, next +8); (void*)-1: ask the game instead
void* WpSearch(uint8_t* net, const uint8_t* name) {
    const bool noted = g_wnList == net + 0x28 && !g_wnReading && !g_wnNodes.empty();
    if (!noted) {
        g_wpNodes.clear();
        for (uint8_t* n = *(uint8_t**)(net + 0x30); n; n = *(uint8_t**)(n + 8)) g_wpNodes.push_back(n);
    }
    const std::vector<uint8_t*>& nodes = noted ? g_wnNodes : g_wpNodes;
    const int n = (int)nodes.size();
    if (n <= 0) return nullptr;
    int lo = 0, hi = n - 1, mid = hi / 2;
    for (;;) {
        if (mid < 0 || mid >= n) return (void*)-1; // cannot happen (mid stays within the list)
        if (noted && !WnLinked(mid)) { // somebody changed the list: walk it from now on
            WnForget();
            return WpSearch(net, name);
        }
        uint8_t* wp = *(uint8_t**)(nodes[mid] + 4);
        if (!wp) return (void*)-1;
        if (void* vob = *(void**)(wp + 0x70)) { // the probed waypoint takes its vob's name, as in the game
            const uint8_t* on = (const uint8_t*)p_GetObjectName(vob);
            p_StrAssign(wp + 0x60, on ? on + 4 : nullptr, 0, 0xFFFFFFFFu);
        }
        const int c = WpCompare(name, wp);
        if (hi <= lo && c > 0 && noted && !WnLinked(mid + 1)) { // a new one right where the name would be
            WnForget();
            return WpSearch(net, name);
        }
        if (hi <= lo) return c == 0 ? wp : nullptr;
        if (c == 0) return wp;
        if (c > 0) lo = mid + 1;
        else hi = mid - 1;
        mid = (lo + hi) / 2; // truncating, as the game's cdq/sub/sar
    }
}

void* __fastcall h_WN_GetWaypoint(uint8_t* net, const uint8_t* name) {
    if (!net || !name || InterlockedExchange(&g_wpBusy, 1)) return o_WN_GetWaypoint(net, name);
    void* r = WpSearch(net, name);
    InterlockedExchange(&g_wpBusy, 0);
    if (r == (void*)-1) return o_WN_GetWaypoint(net, name);
    g_wpCalls++;
    if (g_wpVerify) { // test runs: the game's own search must find the same waypoint
        g_wpChecked++;
        if (o_WN_GetWaypoint(net, name) != r) g_wpMismatch++;
    }
    return r;
}

// ---------------------------------------------------------------- loads and the first frames after one
const int kAfterFrames = 30; // parts 8 and 16 keep their index so long, a test run goes on comparing
int g_wlLoad = 0, g_afterFrames = 0; // loads running (they may nest); frames after the last one still counted
bool g_checkAfter = false;           // the last load was a test run

// ---------------------------------------------------------------- 7. animation tables of human NPCs
typedef void(__thiscall* initanis_t)(void*);
initanis_t o_InitAllAnis = nullptr;
const Fn kAniFns[] = {
    {0x0061D5B0, 0x3C10, 0x713E38A1, 0x6697B84D, "oCAniCtrl_Human::InitAllAnis"},
    {0x00621A70, 0x990, 0x571C61F9, 0x45807C6A, "oCAniCtrl_Human::InitFightAnis"},
    {0x0047EC50, 0x1F, 0x99DC0FC9, 0x138811D3, "zCModel::GetAniIDFromAniName"},
    {0x006211D0, 0x4, 0xB9043468, 0, "zCAIPlayer::GetModel"},
    {0x0056F920, 0x20, 0x085E8A41, 0x66BADDBC, "zCModelPrototype::SearchAni"},
    {0x0056F850, 0xC6, 0xC8138376, 0xD455D9D0, "zCModelPrototype::SearchAniIndex"},
};
const uint32_t kAniBegin = 0x2D8, kAniEnd = 0x11A0; // every field the two functions write lies in here
struct AniMemo {
    const uint8_t* proto; // the model's base prototype, with its name and animation array
    std::string name;
    const void* anis;
    int numAnis;
    std::vector<std::pair<uint16_t, uint32_t>> fields; // dword from kAniBegin, value
};
std::vector<AniMemo> g_aniMemo;
bool g_aniOff = false, g_aniVerify = false;
volatile LONG g_aniBusy = 0;
int g_aniHits = 0, g_aniMisses = 0, g_aniChecked = 0, g_aniMismatch = 0;

// the controller's model (+0x68, zCAIPlayer::GetModel) and its base prototype (model->modelProtoList[0], +0x58)
const uint8_t* AniProto(const uint8_t* ctrl) {
    const uint8_t* model = *(const uint8_t* const*)(ctrl + 0x68);
    if (!model) return nullptr;
    const uint8_t* const* list = *(const uint8_t* const* const*)(model + 0x58);
    return list ? list[0] : nullptr;
}

// prototype: name (zSTRING +0x0C: text +0x14, length +0x18), animations (array +0x48, count +0x50)
bool AniSameProto(const AniMemo& m, const uint8_t* p) {
    const char* nm = *(const char* const*)(p + 0x14);
    uint32_t nl = *(const uint32_t*)(p + 0x18);
    return m.proto == p && m.anis == *(const void* const*)(p + 0x48) && m.numAnis == *(const int*)(p + 0x50) &&
           m.name.size() == nl && (nl == 0 || (nm && memcmp(m.name.data(), nm, nl) == 0));
}

bool AniChecking() { return g_aniVerify || (g_wlLoad == 0 && g_afterFrames > 0 && g_checkAfter); }

// the game's function (run) on a copy of the controller; 'fill' != 0: every dword of the region holds it before.
// False if it changed anything outside the region (behind it: a guard the copy has there).
const uint32_t kAniGuard = 0x400;
template <class Run> bool AniRunCopy(const uint8_t* ctrl, uint32_t fill, std::vector<uint32_t>& region, Run run) {
    std::vector<uint8_t> copy(kAniEnd + kAniGuard, 0xA5);
    memcpy(copy.data(), ctrl, kAniEnd);
    if (fill)
        for (uint32_t o = kAniBegin; o < kAniEnd; o += 4) *(uint32_t*)&copy[o] = fill;
    run(copy.data()); // reads only the model pointer, writes only into the region
    if (memcmp(copy.data(), ctrl, kAniBegin) != 0) return false;
    for (uint32_t o = kAniEnd; o < kAniEnd + kAniGuard; o++)
        if (copy[o] != 0xA5) return false;
    region.assign((const uint32_t*)&copy[kAniBegin], (const uint32_t*)&copy[kAniEnd]);
    return true;
}

// which fields 'run' writes and with what, from two copies filled differently, checked against the real run (ctrl
// after it, 'before' its region before): 0 learned, 1 it wrote outside the region, 2 the result depends on more than
// the model
template <class Run>
int AniLearn(uint8_t* ctrl, const uint8_t* proto, const std::vector<uint32_t>& before, Run run, AniMemo& m,
             bool emptyOk) {
    const uint32_t S1 = 0x5AA5C33Cu, S2 = 0xA55A3CC3u;
    std::vector<uint32_t> r1, r2;
    if (!AniRunCopy(ctrl, S1, r1, run) || !AniRunCopy(ctrl, S2, r2, run)) return 1;
    m.proto = proto;
    m.name.assign(*(const char* const*)(proto + 0x14) ? *(const char* const*)(proto + 0x14) : "",
                  *(const uint32_t*)(proto + 0x18));
    m.anis = *(const void* const*)(proto + 0x48);
    m.numAnis = *(const int*)(proto + 0x50);
    const uint32_t* now = (const uint32_t*)(ctrl + kAniBegin);
    bool ok = true;
    for (size_t i = 0; i < r1.size(); i++) {
        const bool w1 = r1[i] != S1, w2 = r2[i] != S2;
        if (!w1 && !w2) { // not written: the real run must have left it as it was
            if (now[i] != before[i]) ok = false;
            continue;
        }
        const uint32_t v = w1 ? r1[i] : r2[i];
        if ((w1 && w2 && r1[i] != r2[i]) || now[i] != v) ok = false; // depends on the old contents
        m.fields.push_back({(uint16_t)i, v});
    }
    return ok && (emptyOk || !m.fields.empty()) ? 0 : 2;
}

void __fastcall h_InitAllAnis(uint8_t* ctrl) {
    const uint8_t* proto = (!g_aniOff && ctrl) ? AniProto(ctrl) : nullptr;
    if (!proto || InterlockedExchange(&g_aniBusy, 1)) {
        o_InitAllAnis(ctrl);
        return;
    }
    auto run = [](uint8_t* c) { o_InitAllAnis(c); };
    const AniMemo* m = nullptr;
    for (const AniMemo& e : g_aniMemo)
        if (AniSameProto(e, proto)) {
            m = &e;
            break;
        }
    if (m) {
        for (const auto& f : m->fields) *(uint32_t*)(ctrl + kAniBegin + f.first * 4u) = f.second;
        g_aniHits++;
        if (AniChecking()) { // test runs: the game's own function on a copy must give exactly the same
            std::vector<uint32_t> r;
            g_aniChecked++;
            if (!AniRunCopy(ctrl, 0, r, run) || memcmp(r.data(), ctrl + kAniBegin, kAniEnd - kAniBegin) != 0)
                g_aniMismatch++;
        }
    } else {
        std::vector<uint32_t> before((const uint32_t*)(ctrl + kAniBegin), (const uint32_t*)(ctrl + kAniEnd));
        o_InitAllAnis(ctrl);
        g_aniMisses++;
        if (g_aniMemo.size() < 64) {
            AniMemo nm;
            const int r = AniLearn(ctrl, proto, before, run, nm, false);
            if (r == 0) {
                g_aniMemo.push_back(std::move(nm));
            } else {
                g_aniOff = true;
                Log(r == 1 ? "animation tables: the game's InitAllAnis wrote outside its fields - not copied any more"
                           : "animation tables: the result of InitAllAnis depends on more than the model - not copied "
                             "any more");
            }
        }
    }
    InterlockedExchange(&g_aniBusy, 0);
}

// ---------------------------------------------------------------- 8. the world's object lists
typedef void(__fastcall* worldvob_t)(uint8_t*, uint8_t*);
worldvob_t o_InsertInLists = nullptr, o_RemoveFromLists = nullptr;
const Fn kWlFns[] = {
    {0x006D7670, 0xD8, 0xAC8982E9, 0x497AFB48, "oCWorld::InsertInLists"},
    {0x006D8260, 0x90, 0xB132D33F, 0x7C760808, "zCListSort<zCVob>::InsertSort"},
    {0x006D82F0, 0x70, 0xC33FF06B, 0x42D17798, "zCListSort<oCNpc>::InsertSort"},
    {0x006D8140, 0x90, 0x52A2582E, 0xE975F591, "zCListSort<oCItem>::InsertSort"},
    {0x006D5EB0, 0xC, 0x5E02EE49, 0xFAE09F6D, "the objects' compare function"},
    {0x006D5EC0, 0x20, 0x9B877C99, 0x6486FCBD, "the NPCs' compare function"},
    {0x006D5EE0, 0x20, 0x0A1C05B4, 0xD64E9A20, "the items' compare function"},
    {0x0054F170, 0x1A0, 0xBFA790CB, 0x5A9A712F, "zCMemPoolBase::Alloc"}, // its end sets a block's first two fields to 0
    {0x0054F320, 0x3B, 0x1ECAAB73, 0x3CFDFD39, "zCMemPoolBase::Free"},   // makes them the free list's links
};
const Fn kRemoveFn = {0x006D7750, 0x23C, 0x201F1012, 0xFA12DDA6, "oCWorld::RemoveFromLists"};
const Fn kRemoveFns[] = { // what it calls
    {0x006D81D0, 0x56, 0x1F3EE7FB, 0x86C0E878, "zCListSort<oCItem>::Remove"},
    {0x006D8230, 0x27, 0xEC64955B, 0x52B97435, "zCListSort<zCVob>::~zCListSort"},     // with next 0: nothing
    {0x006D6160, 0x30, 0x476C3AA0, 0x1E04E26F, "zCListSort<oCNpc>'s destructor"},     // the same, then the pool
    {0x0042AC30, 0x19, 0x0B6403B5, 0x88F3A429, "zCObject::Release"},
    {0x00470130, 0x24, 0x8CBFD19E, 0x5BA06339, "zCObject::CheckInheritance"}, // as Inherits below
};
const uintptr_t A_W_InsertInLists = 0x006D7670, A_W_RemoveFromLists = 0x006D7750, A_NPC_CleanUp = 0x0068BED0,
                A_Obj_Release = 0x0042AC30, A_Pool_Free = 0x0054F320;
const uintptr_t A_ListSortPool = 0x0087365C, A_PoolsDisabled = 0x0083E964; // s_ListSortPool, s_disablePools
const uintptr_t A_oCVob_classDef = 0x008DC418, A_oCNpc_classDef = 0x008DB408, A_oCItem_classDef = 0x008DAA80;
const uintptr_t kWlInsertSort[3] = {0x006D8260, 0x006D82F0, 0x006D8140};
const uintptr_t kWlCompare[3] = {0x006D5EB0, 0x006D5EC0, 0x006D5EE0};
// compare(a, b) < 0 when a lies at least so many bytes in front of b: (a - b) >> 8 for the objects, a truncating
// division by the element's size for NPCs and items
const int32_t kWlLessBy[3] = {1, 0xA38, 0x2FC};

struct LNode { // zCListSort<T>: the head's first field is the compare function, the nodes' is never read
    uint32_t cmp;
    uint8_t* data;
    LNode* next;
};

// where the two functions read the lists now; g_wlPlaced: all their instructions agree, with three places in the object
uint32_t g_wlOffset[3] = {};
bool g_wlPlaced = false;
void WlReadOffsets() {
    uint32_t o[3] = {};
    g_wlPlaced = false;
    for (const WlRef& r : kWlRefs) {
        const uint32_t v = *(const uint32_t*)r.at;
        if (o[r.list] && o[r.list] != v) return;
        o[r.list] = v;
    }
    for (int k = 0; k < 3; k++)
        if ((o[k] & 3) || o[k] < kWlOffset[0] || o[k] >= 0x6400 || o[k] == o[(k + 1) % 3]) return;
    memcpy(g_wlOffset, o, sizeof(o));
    g_wlPlaced = true;
}

// a hash map from a non-zero 32-bit key to a non-zero 32-bit value (open addressing, linear probing; taking an entry
// out moves the entries behind it back)
struct PtrMap {
    std::vector<uint32_t> key, val;
    uint32_t count = 0, mask = 0;
    static uint32_t Hash(uint32_t x) {
        x ^= x >> 16;
        x *= 0x7FEB352Du;
        x ^= x >> 15;
        x *= 0x846CA68Bu;
        return x ^ (x >> 16);
    }
    uint32_t Get(uint32_t k) const { // 0: not in it
        if (!count) return 0;
        for (uint32_t i = Hash(k) & mask;; i = (i + 1) & mask) {
            if (key[i] == k) return val[i];
            if (!key[i]) return 0;
        }
    }
    void Put(uint32_t k, uint32_t v) {
        if ((count + 1) * 2 > (uint32_t)key.size()) Grow();
        for (uint32_t i = Hash(k) & mask;; i = (i + 1) & mask) {
            if (key[i] == k) {
                val[i] = v;
                return;
            }
            if (!key[i]) {
                key[i] = k;
                val[i] = v;
                count++;
                return;
            }
        }
    }
    void Erase(uint32_t k) {
        if (!count) return;
        uint32_t i = Hash(k) & mask;
        while (key[i] != k) {
            if (!key[i]) return;
            i = (i + 1) & mask;
        }
        for (uint32_t j = (i + 1) & mask; key[j]; j = (j + 1) & mask)
            if (((j - (Hash(key[j]) & mask)) & mask) >= ((j - i) & mask)) { // its search passes i: it moves there
                key[i] = key[j];
                val[i] = val[j];
                i = j;
            }
        key[i] = val[i] = 0;
        count--;
    }
    void Grow() {
        std::vector<uint32_t> k2, v2;
        k2.swap(key);
        v2.swap(val);
        const uint32_t cap = k2.empty() ? 4096u : (uint32_t)k2.size() * 2;
        key.assign(cap, 0);
        val.assign(cap, 0);
        mask = cap - 1;
        count = 0;
        for (size_t i = 0; i < k2.size(); i++)
            if (k2[i]) Put(k2[i], v2[i]);
    }
    void Reset() { // empty, the memory kept
        if (!count) return;
        std::fill(key.begin(), key.end(), 0u);
        count = 0;
    }
    void Free() {
        std::vector<uint32_t>().swap(key);
        std::vector<uint32_t>().swap(val);
        count = mask = 0;
    }
};

struct WlState {
    LNode* head = nullptr; // the list this belongs to (null: not looked at)
    // known: every node in the list is noted - 'elem' (element -> its node) and 'prev' (node -> the node or the head in
    // front of it); a node another function took out and gave back to the pool has lost its mark
    bool known = false;
    bool sorted = false; // known, and the elements increase strictly as numbers: all of them are in 'order'
    bool off = false;    // the list holds what the index cannot follow: the game's walks until it is empty again
    PtrMap elem, prev;
    std::map<uint32_t, LNode*> order;
    uint32_t lo = 0xFFFFFFFFu, hi = 0; // smallest and largest element noted since the index began
};
WlState g_wl[3];
bool g_wlVerify = false;
int g_wlAdded = 0, g_wlFound = 0, g_wlSearched = 0, g_wlWalks = 0, g_wlOdd = 0, g_wlChecked = 0, g_wlMismatch = 0;
int g_wlRemoved = 0, g_wlBuilt = 0, g_wlPredWalks = 0, g_wlTwice = 0;
void(__thiscall* const p_PoolFree)(void*, void*) = (void(__thiscall*)(void*, void*))A_Pool_Free;

// while loading and in the frames right after it, only with the pool (it overwrites the marks when a node goes)
bool WlActive() { return (g_wlLoad > 0 || g_afterFrames > 0) && g_wlPlaced && *(const int*)A_PoolsDisabled == 0; }
bool WlCheck() { return g_wlVerify || (g_wlLoad == 0 && g_afterFrames > 0 && g_checkAfter); }

// odd, so never what the pool writes into the field (a free-list pointer, or 0 from Alloc)
uint32_t WlStamp(const LNode* n, const LNode* h) { return (((uint32_t)n * 0x9E3779B1u) ^ (uint32_t)h ^ 0x5A17C0DEu) | 1u; }

// a node noted here that is still in list h with element v: not given back to the pool (the pool would have
// overwritten the mark, and it would carry another element if it was used again)
bool WlLive(const LNode* n, const LNode* h, uint32_t v) {
    return n->cmp == WlStamp(n, h) && (uint32_t)n->data == v;
}

void WlClear(WlState& s) {
    s.elem.Reset();
    s.prev.Reset();
    s.order.clear();
    s.lo = 0xFFFFFFFFu;
    s.hi = 0;
}
void WlForget(WlState& s) {
    WlClear(s);
    s.head = nullptr;
    s.known = s.sorted = s.off = false;
}
void WlForgetAll(bool freeMemory) {
    for (WlState& s : g_wl) {
        WlForget(s);
        if (freeMemory) {
            s.elem.Free();
            s.prev.Free();
        }
    }
}
// the list holds a node the index does not know: no index until the list is empty again
void WlDrop(WlState& s) {
    WlClear(s);
    s.known = s.sorted = false;
    s.off = true;
}
void WlUnsort(WlState& s) {
    s.sorted = false;
    s.order.clear();
}

// node n (element x, behind p) into the index, marked
void WlNote(WlState& s, LNode* h, LNode* n, LNode* p, uint32_t x) {
    n->cmp = WlStamp(n, h);
    s.elem.Put(x, (uint32_t)n);
    s.prev.Put((uint32_t)n, (uint32_t)p);
    if (n->next) s.prev.Put((uint32_t)n->next, (uint32_t)n);
    if (x < s.lo) s.lo = x;
    if (x > s.hi) s.hi = x;
}

// a list that is not empty read into the index once: every node noted (an element twice or none: no index)
void WlBuild(WlState& s, LNode* h) {
    g_wlBuilt++;
    WlClear(s);
    bool up = true;
    LNode* p = h;
    for (LNode* n = h->next; n; p = n, n = n->next) {
        const uint32_t x = (uint32_t)n->data;
        if (!x || s.elem.Get(x)) {
            g_wlTwice++;
            WlDrop(s);
            return;
        }
        if (p != h && (uint32_t)p->data >= x) up = false;
        WlNote(s, h, n, p, x);
    }
    s.known = true;
    s.sorted = up;
    if (up)
        for (LNode* n = h->next; n; n = n->next) s.order.emplace_hint(s.order.end(), (uint32_t)n->data, n);
}

// the index of list h (k), null if there is none: only while loading and right after, from the moment the list is
// empty or read in from the list once
WlState* WlIndex(int k, LNode* h) {
    if (!WlActive()) return nullptr;
    WlState& s = g_wl[k];
    if (s.head != h) {
        WlForget(s);
        s.head = h;
    }
    if (!h->next) { // empty: from here on every node is known
        if (!s.known || s.off || s.elem.count || !s.order.empty()) WlClear(s);
        s.known = s.sorted = true;
        s.off = false;
        return &s;
    }
    if (!s.known && !s.off) WlBuild(s, h);
    return s.known ? &s : nullptr;
}

// the index of list h (k) if it has one, without reading the list
WlState* WlKnown(int k, LNode* h) {
    WlState& s = g_wl[k];
    return s.known && s.head == h && WlActive() ? &s : nullptr;
}

LNode* WlWalkNode(LNode* h, const uint8_t* v) { // the game's walk: the first node of v
    for (LNode* n = h->next; n; n = n->next)
        if (n->data == v) return n;
    return nullptr;
}

// the game's compare(a, b) < 0 (the 32-bit difference)
bool WlLess(const uint8_t* a, const uint8_t* b, int32_t by) { return (int32_t)((uint32_t)a - (uint32_t)b) <= -by; }

// where the game's InsertSort puts v: behind the last node of the walk that stops at the first element v is less than
LNode* WlGamePred(LNode* h, uint8_t* v) {
    int(__cdecl* cmp)(void*, void*) = (int(__cdecl*)(void*, void*))h->cmp;
    LNode* p = h;
    for (LNode* c = h->next; c && cmp(v, c->data) >= 0; c = c->next) p = c;
    return p;
}

// the node of element x if the index has it (an entry whose node went is dropped)
LNode* WlFind(WlState& s, LNode* h, uint32_t x) {
    LNode* n = (LNode*)s.elem.Get(x);
    if (n && !WlLive(n, h, x)) {
        s.elem.Erase(x);
        n = nullptr;
    }
    return n;
}

// the first node of v in list h (k), as the game's walk finds it (null: v is not in the list)
LNode* WlFirst(int k, LNode* h, uint8_t* v) {
    WlState* s = WlIndex(k, h);
    if (!s) {
        g_wlWalks++;
        return WlWalkNode(h, v);
    }
    LNode* n = WlFind(*s, h, (uint32_t)v);
    if (WlCheck()) { // test runs: the game's walk must find the same
        g_wlChecked++;
        LNode* o = WlWalkNode(h, v);
        if (o != n) {
            g_wlMismatch++;
            WlDrop(*s);
            return o;
        }
    }
    return n;
}

// the node (or the head) in front of node n: from the index while that holds (marked and pointing to n), else walked
LNode* WlPredOf(int k, LNode* h, LNode* n) {
    WlState* s = WlKnown(k, h);
    LNode* p = s ? (LNode*)s->prev.Get((uint32_t)n) : nullptr;
    if (p && p->next == n && (p == h || p->cmp == WlStamp(p, h))) {
        if (WlCheck()) { // test runs: the game's walk must end at the same node
            g_wlChecked++;
            LNode* o = h;
            while (o && o->next != n) o = o->next;
            if (o != p) {
                g_wlMismatch++;
                WlDrop(*s);
                return o;
            }
        }
        return p;
    }
    if (s) g_wlPredWalks++;
    for (p = h; p && p->next != n; p = p->next) {}
    if (s && p) s->prev.Put((uint32_t)n, (uint32_t)p);
    return p;
}

// node n (behind p) out of list h (k) as the game takes it out: its next set to 0, the node back to the list pool (the
// game's node destructors do nothing else with next 0)
void WlUnlink(int k, LNode* h, LNode* p, LNode* n) {
    LNode* nx = n->next;
    p->next = nx;
    n->next = nullptr;
    if (WlState* s = WlKnown(k, h)) {
        const uint32_t x = (uint32_t)n->data;
        if (s->elem.Get(x) == (uint32_t)n) s->elem.Erase(x);
        s->prev.Erase((uint32_t)n);
        if (nx) s->prev.Put((uint32_t)nx, (uint32_t)p);
        if (s->sorted) {
            auto it = s->order.find(x);
            if (it != s->order.end() && it->second == n) s->order.erase(it);
        }
    }
    p_PoolFree((void*)A_ListSortPool, n);
}

// zCListSort<T>::InsertSort: a new node in front of the first element v is less than
void WlInsert(int k, LNode* h, uint8_t* v) {
    WlState* s = WlIndex(k, h);
    const int32_t by = kWlLessBy[k];
    const uint32_t x = (uint32_t)v;
    uint32_t lo = x, hi = x;
    if (s) {
        if (s->lo < lo) lo = s->lo;
        if (s->hi > hi) hi = s->hi;
    }
    // with every element noted and v within 2 GB of each other, the game's 32-bit difference is the true one: v is
    // less than exactly the elements from x + by on
    const bool exact = hi - lo <= 0x7FFFFFFFu && (uint64_t)x + (uint64_t)by <= 0xFFFFFFFFull;
    LNode* pred = nullptr;
    if (s && s->sorted && exact) {
        // the list increases: the game's walk ends behind the largest element below x + by (or at the head)
        auto it = s->order.lower_bound(x + (uint32_t)by);
        while (it != s->order.begin()) {
            auto p = std::prev(it);
            if (WlLive(p->second, h, p->first)) {
                pred = p->second;
                break;
            }
            s->order.erase(p); // a node that went
        }
        if (!pred) pred = h;
        if (pred->next && !WlLess(v, pred->next->data, by)) { // cannot be: something unknown in the list
            pred = nullptr;
            WlDrop(*s);
            s = nullptr;
            g_wlOdd++;
        } else {
            g_wlFound++;
        }
    }
    if (!pred) { // the game's walk, its compare function computed inline
        pred = h;
        for (LNode* c = h->next; c && !WlLess(v, c->data, by); c = c->next) pred = c;
        g_wlSearched++;
    }
    if (WlCheck()) { // test runs: the game's walk with its compare function must end at the same node
        g_wlChecked++;
        LNode* o = WlGamePred(h, v);
        if (o != pred) {
            g_wlMismatch++;
            pred = o;
            if (s) {
                WlDrop(*s);
                s = nullptr;
            }
        }
    }
    // the game's own InsertSort makes the node and puts it in, from this place on (its first comparison checks the place)
    LNode* const after = pred->next;
    LNode from = {h->cmp, nullptr, after};
    ((void(__thiscall*)(void*, void*))kWlInsertSort[k])(&from, v);
    LNode* n = from.next;
    if (n == after) { // it compared differently: the object is in the list, further on
        g_wlOdd++;
        if (s) WlDrop(*s);
        return;
    }
    pred->next = n;
    g_wlAdded++;
    if (!s) return;
    WlNote(*s, h, n, pred, x);
    if (s->sorted) { // still increasing as numbers?
        if (!exact || (pred != h && (uint32_t)pred->data >= x) || (n->next && (uint32_t)n->next->data <= x))
            WlUnsort(*s);
        else
            s->order[x] = n;
    }
}

const uint8_t* ClassOf(uint8_t* obj) { return ((const uint8_t*(__thiscall*)(void*))(*(void***)obj)[0])(obj); }
bool Inherits(const uint8_t* cd, uintptr_t want) { // as the game: the class or one of its bases
    for (; cd; cd = *(const uint8_t* const*)(cd + 0x3C))
        if ((uintptr_t)cd == want) return true;
    return false;
}

// the three list heads of a world, if they are the game's lists (their compare functions)
bool WlHeads(uint8_t* world, LNode* h[3]) {
    if (!world) return false;
    for (int k = 0; k < 3; k++) {
        h[k] = *(LNode**)(world + g_wlOffset[k]);
        if (!h[k] || h[k]->cmp != (uint32_t)kWlCompare[k]) return false;
    }
    return true;
}

// oCWorld::InsertInLists, step by step as the game (the same class queries, the same reference counts)
void __fastcall h_InsertInLists(uint8_t* world, uint8_t* vob) {
    LNode* h[3] = {};
    if (!WlActive() || !WlHeads(world, h)) {
        if (WlActive()) WlForgetAll(false); // the lists are read again next time
        o_InsertInLists(world, vob);
        return;
    }
    if (!vob || !Inherits(ClassOf(vob), A_oCVob_classDef)) return;
    if (!WlFirst(0, h[0], vob)) {
        WlInsert(0, h[0], vob);
        ++*(int*)(vob + 4); // the list holds a reference
    }
    if (Inherits(ClassOf(vob), A_oCNpc_classDef)) {
        if (!WlFirst(1, h[1], vob)) {
            WlInsert(1, h[1], vob);
            ++*(int*)(vob + 4);
        }
        return;
    }
    if (!Inherits(ClassOf(vob), A_oCItem_classDef)) return;
    if (!WlFirst(2, h[2], vob)) {
        WlInsert(2, h[2], vob);
        ++*(int*)(vob + 4);
    }
}

// ---------------------------------------------------------------- 16. objects out of the world's lists
void WlDestroy(uint8_t* obj) { (*(void(__thiscall***)(void*, int))obj)[3](obj, 1); } // the last reference went

// oCWorld::RemoveFromLists, step by step as the game (the same class queries, oCNpc::CleanUp, the reference counts,
// the nodes back to the pool); the object's node and the one in front of it come from part 8's index
void __fastcall h_RemoveFromLists(uint8_t* world, uint8_t* vob) {
    LNode* h[3] = {};
    if (!WlActive() || !vob || *(const int*)(vob + 4) <= 0 || !WlHeads(world, h)) {
        o_RemoveFromLists(world, vob);
        return;
    }
    g_wlRemoved++;
    int& refs = *(int*)(vob + 4);
    refs++; // held meanwhile
    if (Inherits(ClassOf(vob), A_oCVob_classDef)) {
        if (LNode* n = WlFirst(0, h[0], vob)) {
            if (LNode* p = WlPredOf(0, h[0], n)) WlUnlink(0, h[0], p, n);
            if (--refs <= 0) WlDestroy(vob); // the list's reference
        }
        if (Inherits(ClassOf(vob), A_oCNpc_classDef) && WlFirst(1, h[1], vob)) {
            ((void(__thiscall*)(void*))A_NPC_CleanUp)(vob);
            if (LNode* n = WlFirst(1, h[1], vob)) // looked for again from the start, as the game (CleanUp may change it)
                if (LNode* p = WlPredOf(1, h[1], n)) WlUnlink(1, h[1], p, n);
            if (--refs <= 0) WlDestroy(vob);
        } else if (Inherits(ClassOf(vob), A_oCItem_classDef)) {
            if (LNode* n = WlFirst(2, h[2], vob)) {
                if (LNode* p = WlPredOf(2, h[2], n)) WlUnlink(2, h[2], p, n);
                if (--refs <= 0) WlDestroy(vob);
            }
        }
    }
    ((int(__thiscall*)(void*))A_Obj_Release)(vob);
}

// the inline comparison against the game's compare functions (pure arithmetic on the two arguments)
bool WlCompareSame(int k) {
    int(__cdecl* f)(uint32_t, uint32_t) = (int(__cdecl*)(uint32_t, uint32_t))kWlCompare[k];
    const int32_t by = kWlLessBy[k];
    auto same = [&](uint32_t a, uint32_t b) { return (f(a, b) < 0) == WlLess((const uint8_t*)a, (const uint8_t*)b, by); };
    const int32_t edge[] = {0, 1, -1, by, -by, by - 1, 1 - by, by + 1, -by - 1, 2 * by, -2 * by, 0x7FFFFFFF,
                            (int32_t)0x80000000, (int32_t)0x80000001, 0x7FFFFFFE};
    for (int32_t d : edge)
        if (!same((uint32_t)d, 0) || !same(0x10000000u, 0x10000000u - (uint32_t)d)) return false;
    uint32_t r = 0x2545F491u;
    for (int i = 0; i < 20000; i++) {
        r = r * 1664525u + 1013904223u;
        const uint32_t a = r;
        r = r * 1664525u + 1013904223u;
        if (!same(a, (i & 1) ? r : a - (r & 0xFFFFu) + 0x8000u)) return false; // also many small differences
    }
    return true;
}

// n bytes from p can be read (committed, not guarded, in one region)
bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}
uintptr_t PeekPtr(uintptr_t at) { return Readable((const void*)at, 4) ? *(const uintptr_t*)at : 0; }

// where code at p jumps to (jmp rel32, jmp [address], push address + ret), 0 if it starts otherwise
uintptr_t JumpTo(const uint8_t* p) {
    if (!Readable(p, 6)) return 0;
    if (p[0] == 0xE9) return (uintptr_t)p + 5 + *(const int32_t*)(p + 1);
    if (p[0] == 0xFF && p[1] == 0x25) return PeekPtr(*(const uintptr_t*)(p + 2));
    if (p[0] == 0x68 && p[5] == 0xC3) return *(const uintptr_t*)(p + 1);
    return 0;
}

// part 16 behind another mod's hook: the game's function at fn starts with "mov eax, fs:[0]" (6 bytes), whose place a
// jump took (5 bytes and a filler byte - the D3D11 renderer's hook, g1_avx2.dll); that mod reaches the game's code
// through a copy of the instruction and a jump to fn + 6. SaveBoost's jump goes to fn + 6 (in place of "push -1; push
// handler", 7 bytes); its own way into the game's function does the three instructions and goes on at fn + 13.
bool HookBehindFirst(const char* name, uintptr_t fn, void* detour, void** original) {
    uint8_t* at = (uint8_t*)fn + 6;
    uint8_t* tramp = AllocCode(6 + 7 + 5);
    if (!tramp) {
        Log("HOOK FAILED %s: no memory", name);
        return false;
    }
    static const uint8_t kFirst[6] = {0x64, 0xA1, 0x00, 0x00, 0x00, 0x00}; // mov eax, fs:[0]
    memcpy(tramp, kFirst, 6);
    memcpy(tramp + 6, at, 7);
    tramp[13] = 0xE9;
    *(int32_t*)(tramp + 14) = (int32_t)((uintptr_t)at + 7 - ((uintptr_t)tramp + 18));
    FlushInstructionCache(GetCurrentProcess(), tramp, 18);
    DWORD old;
    if (!VirtualProtect(at, 7, PAGE_EXECUTE_READWRITE, &old)) {
        Log("HOOK FAILED %s: VirtualProtect (error %lu)", name, GetLastError());
        return false;
    }
    *original = tramp;
    at[0] = 0xE9;
    *(int32_t*)(at + 1) = (int32_t)((uintptr_t)detour - ((uintptr_t)at + 5));
    at[5] = at[6] = 0x90;
    VirtualProtect(at, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 7);
    Log("hook %s @%08X: behind the hook of %s at the start (from the second instruction on)", name, (unsigned)fn,
        ModuleOf(JumpTo((const uint8_t*)fn)).c_str());
    return true;
}

// ---------------------------------------------------------------- 26. the way net: waypoints put in and looked up
typedef void(__thiscall* wn_unarchive_t)(void*, void*);
typedef void(__thiscall* wn_insert_t)(void*, void*);
typedef int(__cdecl* wn_compare_t)(void*, void*);
typedef void(__thiscall* wp_dtor_t)(void*);
const Fn kWnFns[] = {
    {0x00708530, 0x5F0, 0xE9C9E8D7, 0xD5DBF012, "zCWayNet::Unarchive"},
    {0x0070A400, 0x90, 0xFBA545A8, 0x069E517B, "zCListSort<zCWaypoint>::InsertSort"},
    {0x00705A20, 0x14F, 0xE8282BA1, 0xF441AB45, "zCWayNet::SortWpList"},
    {0x00705E80, 0xA8, 0x7197E1E5, 0x001DDCB0, "zCWaypoint::~zCWaypoint"},
};
const uintptr_t A_WN_Unarchive = 0x00708530, A_WP_Dtor = 0x00705E80;
wn_insert_t const p_WnInsertSort = (wn_insert_t)0x0070A400; // zCListSort<zCWaypoint>::InsertSort
wn_compare_t const p_WnCompare = (wn_compare_t)0x00705A20;  // zCWayNet::SortWpList
wn_unarchive_t o_WN_Unarchive = nullptr;
wp_dtor_t o_WP_Dtor = nullptr;
bool g_wnOn = false, g_wnVerify = false;
int g_wnPut = 0, g_wnGame = 0, g_wnChecked = 0, g_wnMismatch = 0;

// the waypoint's place in the list (list: compare function, element, first node; node: element +4, next +8)
bool WnPut(uint8_t* list, uint8_t* wp) {
    if (!g_wnReading || list != g_wnList || !wp || *(void**)(wp + 0x70)) return false; // with an object: its name first
    size_t lo = 0, hi = g_wnNodes.size();
    while (lo < hi) { // behind the last one the new one is not in front of, as the game's walk
        const size_t mid = (lo + hi) / 2;
        const uint8_t* other = *(uint8_t**)(g_wnNodes[mid] + 4);
        if (!other || *(void* const*)(other + 0x70)) return false;
        if (WpCompare(wp + 0x5C, other) < 0) hi = mid;
        else lo = mid + 1;
    }
    if (!WnLinked(lo)) return false;
    uint8_t* before = lo ? g_wnNodes[lo - 1] : list;
    uint8_t* after = *(uint8_t**)(before + 8);
    if (g_wnVerify) { // test run: where the game's walk ends
        g_wnChecked++;
        uint8_t* at = list;
        for (uint8_t* n; (n = *(uint8_t**)(at + 8)) != nullptr; at = n)
            if (p_WnCompare(wp, *(void**)(n + 4)) < 0) break;
        if (at != before) g_wnMismatch++;
    }
    void* from[3] = {(void*)p_WnCompare, nullptr, after}; // a list that starts at that place
    p_WnInsertSort(from, wp);
    if (from[2] == after) { // the game compared differently: it is in the list, further on
        WnForget();
        return true;
    }
    *(void**)(before + 8) = from[2];
    g_wnNodes.insert(g_wnNodes.begin() + lo, (uint8_t*)from[2]);
    g_wnPut++;
    return true;
}

// called instead of InsertSort from the three places in zCWayNet::Unarchive
void __fastcall WnInsert(uint8_t* list, void*, uint8_t* wp) {
    if (WnPut(list, wp)) return;
    if (g_wnReading) WnForget(); // not noted from here on
    g_wnGame++;
    p_WnInsertSort(list, wp);
}

void __fastcall h_WN_Unarchive(uint8_t* net, void*, void* arc) {
    WnForget();
    if (g_wnOn && net && g_wlLoad > 0 && !*(void**)(net + 0x30) && *(void**)(net + 0x28) == (void*)p_WnCompare) {
        g_wnList = net + 0x28;
        g_wnReading = true;
    }
    o_WN_Unarchive(net, arc);
    g_wnReading = false;
}

void __fastcall h_WP_Dtor(uint8_t* wp) {
    if (g_wnList) WnForget();
    o_WP_Dtor(wp);
}

// one of the two places where zCWayNet::Unarchive has InsertSort inline (a way's two waypoints): instead of it
//   mov eax,[esp+18h] (the net); push reg (the waypoint); lea ecx,[eax+28h]; call WnInsert; jmp behind it
// where the game also goes on when the waypoint is in the net already (with the registers as they are here)
bool WnInline(const char* name, uintptr_t at, const char* expect, uint8_t pushReg, uintptr_t behind) {
    const int32_t rel = (int32_t)((uintptr_t)&WnInsert - (at + 13));
    char code[64];
    sprintf_s(code, "8B 44 24 18 %02X 8D 48 28 E8 %02X %02X %02X %02X EB %02X", pushReg, rel & 0xFF, (rel >> 8) & 0xFF,
              (rel >> 16) & 0xFF, (rel >> 24) & 0xFF, (unsigned)(behind - (at + 15)) & 0xFF);
    return PatchBytes(name, at, expect, code);
}

bool WnInstall() {
    std::string why;
    if (!FnSame(kWnFns, why)) {
        Log("way net: other code in %s - left as it is", why.c_str());
        return false;
    }
    bool ok = HookFunction("WP_Dtor", A_WP_Dtor, PROLOGUE_A, (void*)&h_WP_Dtor, (void**)&o_WP_Dtor);
    ok = ok && HookFunction("WN_Unarchive", A_WN_Unarchive, PROLOGUE_A, (void*)&h_WN_Unarchive, (void**)&o_WN_Unarchive);
    ok = ok && RedirectCall("way net: waypoint put in", 0x007086D7, (uintptr_t)p_WnInsertSort, (void*)&WnInsert);
    ok = ok && WnInline("way net: left waypoint put in", 0x0070883A, "8B 44 24 18 68 3A 02 00 00 68 58 1B 85 00 68", 0x56, 0x007088B9);
    ok = ok && WnInline("way net: right waypoint put in", 0x0070897C, "8B 44 24 18 68 3A 02 00 00 68 58 1B 85 00 68", 0x57, 0x007089EF);
    g_wnOn = ok; // (otherwise the places that were changed call the game's InsertSort)
    return ok;
}

// ---------------------------------------------------------------- 28. words of a text
typedef eng::zSTRING* (__thiscall* pickword_t)(const eng::zSTRING*, eng::zSTRING*, unsigned, const eng::zSTRING*,
                                               const eng::zSTRING*);
const Fn kPwFns[] = {{0x00465DB0, 0x248, 0x8649B8C6, 0x7F017137, "zSTRING::PickWord"},
                     {0x00466000, 0x167, 0x90B79F55, 0x70BE194C, "zSTRING::PickWordPos"}};
const uintptr_t A_zSTRING_vtbl = 0x007D06E8;
void* (__thiscall* const p_StrAssignN)(void*, const char*, unsigned) =
    (void* (__thiscall*)(void*, const char*, unsigned))0x00403010; // std::string::assign(text, n)
pickword_t o_PickWord = nullptr;
DWORD g_pwTid = 0; // the thread that loads
bool g_pwVerify = false;
int g_pwCalls = 0, g_pwChecked = 0, g_pwMismatch = 0;

inline bool PwIn(const eng::zSTRING* set, char c) {
    for (uint32_t i = 0; i < set->len; i++)
        if (set->ptr[i] == c) return true;
    return false;
}

// zSTRING::PickWordPos: the n-th word or separator (characters of 'skip' only end a word)
const char* PwStart(const eng::zSTRING* s, unsigned n, const eng::zSTRING* sep, const eng::zSTRING* skip) {
    bool inWord = false;
    for (int i = 0; i < (int)s->len; i++) {
        const char c = s->ptr[i];
        if (PwIn(skip, c)) {
            inWord = false;
        } else if (PwIn(sep, c)) {
            if (--n == 0) return s->ptr + i;
            inWord = false;
        } else if (!inWord) {
            if (--n == 0) return s->ptr + i;
            inWord = true;
        }
    }
    return nullptr;
}

eng::zSTRING* __fastcall h_PickWord(const eng::zSTRING* s, void*, eng::zSTRING* ret, unsigned n, const eng::zSTRING* sep,
                                    const eng::zSTRING* skip) {
    if (g_wlLoad <= 0 || GetCurrentThreadId() != g_pwTid) return o_PickWord(s, ret, n, sep, skip);
    g_pwCalls++;
    const char* p = PwStart(s, n, sep, skip);
    uint32_t len = 0;
    if (p && PwIn(sep, *p)) len = 1; // a separator is a word of its own
    else if (p)
        while (p[len] && !PwIn(skip, p[len]) && !PwIn(sep, p[len])) len++;
    ret->vtbl = (void*)A_zSTRING_vtbl;
    ret->alloc = 0;
    ret->ptr = nullptr;
    ret->len = ret->res = 0;
    if (len) p_StrAssignN(&ret->alloc, p, len);
    if (g_pwVerify) { // test runs: the game's own word must be the same
        eng::zSTRING own;
        o_PickWord(s, &own, n, sep, skip);
        g_pwChecked++;
        if (own.len != ret->len || own.res != ret->res || !own.ptr != !ret->ptr ||
            (own.ptr && memcmp(own.ptr, ret->ptr, own.len + 1) != 0))
            g_pwMismatch++;
        eng::ZFree(&own);
    }
    return ret;
}

// ---------------------------------------------------------------- 29. small pieces out of a buffer
struct ZBuffer { // zCBuffer
    void* vtbl;
    uint32_t size;
    const uint8_t* data;
    uint32_t pos, bitPos; // the next byte and the next bit to read
};
typedef uint32_t(__thiscall* bufread_t)(ZBuffer*, void*, uint32_t);
const Fn kBufFns[] = {{0x0043D360, 0x1F, 0x6AFE4E7D, 0xDBFAE714, "zCBuffer::Read"},
                      {0x0043D380, 0xB5, 0x59A7839E, 0x24325DD9, "zCBuffer::ReadBits"}};
bufread_t o_Buf_Read = nullptr;

uint32_t __fastcall h_Buf_Read(ZBuffer* b, void*, uint8_t* to, uint32_t n) {
    if ((b->bitPos & 7) || n > 0x0FFFFFFF) return o_Buf_Read(b, to, n); // in the middle of a byte
    const uint8_t* from = b->data + b->pos;
    if (n == 1) *to = *from;
    else if (n == 4) *(uint32_t*)to = *(const uint32_t*)from;
    else memcpy(to, from, n);
    b->bitPos += n * 8;
    b->pos = (b->bitPos + 7) >> 3;
    return n;
}

// ---------------------------------------------------------------- 30. the savegame's files to the folder "current"
typedef void(__cdecl* dirfn_t)(const eng::zSTRING*, const eng::zSTRING*);
const Fn kDirFns[] = {{0x004445D0, 0x1A2, 0x5F2DFBE9, 0x6FCDF27D, "Dir_Clear"},
                      {0x00444780, 0x256, 0x9876E005, 0x07C3B1D2, "Dir_Copy"}};
dirfn_t o_Dir_Clear = nullptr, o_Dir_Copy = nullptr;
int g_dirDeleted = 0, g_dirCopied = 0, g_dirGame = 0, g_dirChecked = 0, g_dirMismatch = 0;

// job(i) for i = 0 .. n - 1 on up to six threads, this one included; returns when all are done
struct ParallelRun {
    std::atomic<int> next{0};
    int n = 0;
    void (*job)(int, void*) = nullptr;
    void* arg = nullptr;
    void Work() {
        for (int i; (i = next++) < n;) job(i, arg);
    }
    static unsigned __stdcall Main(void* p) {
        ((ParallelRun*)p)->Work();
        return 0;
    }
};
void Parallel(int n, void (*job)(int, void*), void* arg) {
    ParallelRun r;
    r.n = n;
    r.job = job;
    r.arg = arg;
    HANDLE t[5];
    int threads = 0;
    while (threads < 5 && threads < n - 1) {
        t[threads] = (HANDLE)_beginthreadex(nullptr, 256 * 1024, &ParallelRun::Main, &r, STACK_SIZE_PARAM_IS_A_RESERVATION,
                                            nullptr);
        if (!t[threads]) break;
        threads++;
    }
    r.Work();
    for (int i = 0; i < threads; i++) {
        WaitForSingleObject(t[i], INFINITE);
        CloseHandle(t[i]);
    }
}

struct DirJob {
    std::string from, to; // to: empty when 'from' is deleted
    uint64_t size = 0;
    bool ok = false, same = true;
};

// the files (no folders) of a folder whose name ends with a backslash, as the game's _findfirst("*.*") lists them
bool DirFiles(const std::string& dir, std::vector<DirJob>& files) {
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "*.*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        DirJob j;
        j.from = dir + fd.cFileName;
        j.size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        files.push_back(j);
    } while (FindNextFileA(h, &fd));
    const bool all = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return all;
}
// the whole path of a folder of the savegame directory, as the game names it after its last change of directory
// ("savegame9\\"; that directory is the game's own, not the process's); empty if it cannot be used here
std::string DirFull(const eng::zSTRING* name) {
    const std::string s = eng::ZStd(name);
    std::string base = eng::ZStd((const eng::zSTRING*)eng::V_zFILE_physPath);
    if (base.size() < 3 || base[1] != ':' || s.size() < 2 || s.back() != '\\' || s[0] == '\\' || s[0] == '/' || s[1] == ':')
        return std::string();
    if (base.back() != '\\' && base.back() != '/') base += '\\';
    return base + s;
}

void DirDeleteOne(int i, void* arg) {
    DirJob& j = (*(std::vector<DirJob>*)arg)[i];
    SetFileAttributesA(j.from.c_str(), FILE_ATTRIBUTE_NORMAL); // as the game: a write-protected file goes, too
    j.ok = DeleteFileA(j.from.c_str()) != 0;
}
bool g_dirVerify = false;
void DirCopyOne(int i, void* arg) { // read and written as a new file, as the game does
    DirJob& j = (*(std::vector<DirJob>*)arg)[i];
    const DWORD kPart = 1u << 20;
    uint8_t* part = (uint8_t*)VirtualAlloc(nullptr, kPart * 2, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE in = CreateFileA(j.from.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    HANDLE out = part && in != INVALID_HANDLE_VALUE
                     ? CreateFileA(j.to.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, nullptr)
                     : INVALID_HANDLE_VALUE;
    if (out != INVALID_HANDLE_VALUE) {
        uint64_t done = 0;
        DWORD got = 0, put = 0;
        bool ok = true;
        while ((ok = ReadFile(in, part, kPart, &got, nullptr) != 0) && got) {
            if (!(ok = WriteFile(out, part, got, &put, nullptr) && put == got)) break;
            done += got;
        }
        j.ok = ok && done == j.size;
        if (j.ok && g_dirVerify) { // test runs: both files read again
            SetFilePointer(in, 0, nullptr, FILE_BEGIN);
            SetFilePointer(out, 0, nullptr, FILE_BEGIN);
            for (uint64_t at = 0; at < done && j.same; at += got) {
                DWORD got2 = 0;
                j.same = ReadFile(in, part, kPart, &got, nullptr) && ReadFile(out, part + kPart, kPart, &got2, nullptr) && got &&
                         got == got2 && !memcmp(part, part + kPart, got);
            }
        }
        if (!CloseHandle(out)) j.ok = false;
    }
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (part) VirtualFree(part, 0, MEM_RELEASE);
}

bool DirClear(const std::string& dir) { // false: something is left (or the folder cannot be read)
    std::vector<DirJob> f;
    if (!DirFiles(dir, f)) return false;
    Parallel((int)f.size(), &DirDeleteOne, &f);
    for (const DirJob& j : f)
        if (!j.ok) return false;
    g_dirDeleted += (int)f.size();
    return true;
}
bool DirCopy(const std::string& from, const std::string& to) {
    std::vector<DirJob> f;
    if (!DirClear(to) || !DirFiles(from, f)) return false;
    for (DirJob& j : f) j.to = to + j.from.substr(from.size());
    Parallel((int)f.size(), &DirCopyOne, &f);
    for (const DirJob& j : f) {
        if (!j.ok) return false;
        if (g_dirVerify) g_dirChecked++;
        if (!j.same) g_dirMismatch++;
    }
    g_dirCopied += (int)f.size();
    return true;
}

bool DirActive() { return g_wlLoad > 0 && GetCurrentThreadId() == g_pwTid; } // only what a load does
void __cdecl h_Dir_Clear(const eng::zSTRING* dir, const eng::zSTRING* pattern) {
    const std::string d = DirActive() && eng::ZStd(pattern) == "*.*" ? DirFull(dir) : std::string();
    const DWORD a = d.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesA(d.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && DirClear(d)) return;
    if (DirActive()) {
        g_dirGame++;
        Log("  folder \"%s\" (%s) cleared by the game (error %lu)", eng::ZStd(dir).c_str(), eng::ZStd(pattern).c_str(), GetLastError());
    }
    o_Dir_Clear(dir, pattern); // whatever is left, with the game's own messages
}
void __cdecl h_Dir_Copy(const eng::zSTRING* from, const eng::zSTRING* to) {
    const std::string f = DirActive() ? DirFull(from) : std::string(), t = f.empty() ? f : DirFull(to);
    const DWORD a = t.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesA(t.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && DirCopy(f, t)) return;
    if (DirActive()) {
        g_dirGame++;
        Log("  folder \"%s\" copied to \"%s\" by the game (error %lu)", eng::ZStd(from).c_str(), eng::ZStd(to).c_str(), GetLastError());
    }
    o_Dir_Copy(from, to); // everything again, with the game's own messages
}

// ---------------------------------------------------------------- 31. objects already written (saving)
typedef void(__fastcall* writeobj_t)(uint8_t*, const char*, uint8_t*);
const Fn kWoFn[] = {{0x0050E450, 0x8E, 0x682EAF51, 0x94C18FC1, "zCArchiverBinSafe::WriteObject"}};
writeobj_t o_BS_WriteObject = nullptr;
struct {
    uint8_t* arc = nullptr; // the archiver the index belongs to
    int known = 0;          // entries of its list noted: object -> its first place + 1
    uint8_t *first = nullptr, *last = nullptr;
    PtrMap place;
} g_wo;
bool g_woVerify = false;
int g_woNew = 0, g_woOld = 0, g_woChecked = 0, g_woMismatch = 0;

void WoForget() {
    g_wo.arc = nullptr;
    g_wo.known = 0;
    g_wo.place.Free();
}

// zCArchiverBinSafe::WriteObject: the list of the objects written so far is at +4C (number: +54)
void __fastcall h_BS_WriteObject(uint8_t* arc, const char* name, uint8_t* obj) {
    if (!g_fastWriteObjects || !obj || (ClassOf(obj)[0x48] & 2)) { // the game writes "no object" for these
        o_BS_WriteObject(arc, name, obj);
        return;
    }
    uint8_t** list = *(uint8_t***)(arc + 0x4C);
    const int n = *(int*)(arc + 0x54);
    if (g_wo.arc != arc || n < g_wo.known || (g_wo.known && (list[0] != g_wo.first || list[g_wo.known - 1] != g_wo.last))) {
        WoForget();
        g_wo.arc = arc;
    }
    if (n > g_wo.known) {
        for (int i = g_wo.known; i < n; i++)
            if (!g_wo.place.Get((uint32_t)list[i])) g_wo.place.Put((uint32_t)list[i], (uint32_t)i + 1);
        g_wo.known = n;
        g_wo.first = list[0];
        g_wo.last = list[n - 1];
    }
    const uint32_t at = g_wo.place.Get((uint32_t)obj);
    if (g_woVerify) { // test runs: the game's search must say the same
        g_woChecked++;
        int i = 0;
        while (i < n && list[i] != obj) i++;
        if (i < n ? at != (uint32_t)i + 1 : at != 0) {
            g_woMismatch++;
            WoForget();
            o_BS_WriteObject(arc, name, obj);
            return;
        }
    }
    if (at) { // written before: the game finds it and writes a reference
        g_woOld++;
        o_BS_WriteObject(arc, name, obj);
        return;
    }
    g_woNew++; // what the game does when its search finds nothing
    (*(writeobj_t**)arc)[0x3C / 4](arc, name, obj);
}

// ---------------------------------------------------------------- reports
// what parts 8 and 16 did since the last report (appended to s); the counts start again
void WlReportTo(std::string& s) {
    char buf[384];
    if (g_wlAdded || g_wlRemoved || g_wlWalks) {
        sprintf_s(buf, "%sworld lists: %d entries added (%d places looked up, %d found by walking), %d removals, %d "
                  "list(s) read in, walked: %d presence checks, %d neighbours%s%s",
                  s.empty() ? "" : " | ", g_wlAdded, g_wlFound, g_wlSearched, g_wlRemoved, g_wlBuilt, g_wlWalks,
                  g_wlPredWalks,
                  g_wlTwice ? " - AN OBJECT TWICE IN A LIST (that list walked by the game)" : "",
                  g_wlOdd ? " - UNEXPECTED LIST CONTENT" : "");
        s += buf;
        if (g_wlChecked) {
            sprintf_s(buf, " (%d compared with the game's own walks, %d different%s)", g_wlChecked, g_wlMismatch,
                      g_wlMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    g_wlAdded = g_wlFound = g_wlSearched = g_wlWalks = g_wlOdd = g_wlChecked = g_wlMismatch = 0;
    g_wlRemoved = g_wlBuilt = g_wlPredWalks = g_wlTwice = 0;
}

// "what: did (n compared with the game's own, m different)"; the counts start again
void ReportTo(std::string& s, const std::string& did, int& checked, int& different) {
    if (did.empty()) return;
    char buf[128] = "";
    if (checked)
        sprintf_s(buf, " (%d compared with the game's own, %d different%s)", checked, different, different ? " - ERROR" : "");
    s += (s.empty() ? "" : " | ") + did + buf;
    checked = different = 0;
}

// the end of the frames after a load ('frames' of them): the index goes, what happened in them into the log
void AfterEnd(int frames) {
    if (g_afterFrames <= 0) return;
    g_afterFrames = 0;
    WlForgetAll(true);
    std::string s;
    WlReportTo(s);
    if (!s.empty()) Log("  first %d frames after loading: %s", frames, s.c_str());
}

} // namespace

bool g_fastWriteObjects = false;
void LoadFastArcClosed() { WoForget(); }

void LoadFastModules() {}
void LoadFastKeepEnd() {}
std::string LoadFastAbiReport() { return std::string(); }

void LoadFastFrame() {
    if (g_afterFrames <= 0 || g_wlLoad > 0) return;
    if (g_afterFrames == 1)
        AfterEnd(kAfterFrames); // the last of them
    else
        g_afterFrames--;
}

void LoadFastListsBegin() {
    if (g_wlLoad++ > 0) return;
    AfterEnd(kAfterFrames - g_afterFrames); // the frames after the previous load end here
    WlForgetAll(false);
    WlReadOffsets();
    WnForget(); // part 26: the net this load reads
    g_pwTid = GetCurrentThreadId();
}

void LoadFastListsEnd() {
    if (g_wlLoad <= 0 || --g_wlLoad > 0) return;
    WnForget(); // part 26: lookups walk the list again
    g_afterFrames = kAfterFrames; // the index stays for the first frames (they still change many lists)
    g_checkAfter = g_wlVerify || g_aniVerify;
}

void LoadFastVerify(bool on) { g_wpVerify = g_aniVerify = g_wlVerify = g_wnVerify = g_pwVerify = g_dirVerify = g_woVerify = on; }

std::string LoadFastReport() {
    std::string s, d;
    char buf[256];
    if (g_lcFast || g_lcOrig || g_lcEmpty) {
        sprintf_s(buf, "light cache: cleared %d times (%d of them entry by entry), %d times already empty, %d times by "
                  "the game", g_lcFast, g_lcSlow, g_lcEmpty, g_lcOrig);
        s = buf;
    }
    g_lcFast = g_lcOrig = g_lcEmpty = g_lcSlow = 0;
    if (g_wpCalls) {
        sprintf_s(buf, "waypoints: %d looked up", g_wpCalls);
        ReportTo(s, buf, g_wpChecked, g_wpMismatch);
    }
    if (g_wnPut || g_wnGame) {
        sprintf_s(buf, "way net: %d waypoints put in, %d by the game's walk", g_wnPut, g_wnGame);
        ReportTo(s, buf, g_wnChecked, g_wnMismatch);
    }
    if (g_aniHits || g_aniMisses) {
        sprintf_s(buf, "animation tables: %d copied, %d computed by the game", g_aniHits, g_aniMisses);
        ReportTo(s, buf, g_aniChecked, g_aniMismatch);
    }
    if (g_pwCalls) {
        sprintf_s(buf, "words cut out of texts: %d", g_pwCalls);
        ReportTo(s, buf, g_pwChecked, g_pwMismatch);
    }
    if (g_dirCopied || g_dirDeleted || g_dirGame) {
        sprintf_s(buf, "folder \"current\": %d files deleted, %d copied%s", g_dirDeleted, g_dirCopied,
                  g_dirGame ? ", by the game (something failed here)" : "");
        ReportTo(s, buf, g_dirChecked, g_dirMismatch);
    }
    if (g_woNew || g_woOld) {
        sprintf_s(buf, "objects written: %d new, %d again", g_woNew, g_woOld);
        ReportTo(s, buf, g_woChecked, g_woMismatch);
    }
    g_dirCopied = g_dirDeleted = g_dirGame = g_woNew = g_woOld = 0;
    g_wpCalls = g_wnPut = g_wnGame = g_aniHits = g_aniMisses = g_pwCalls = 0;
    WlReportTo(s);
    return s;
}

bool LoadFastInit() {
    bool any = false;
    std::string why;
    // 1. NPC caches: "mov edi,[esi+8]" (start the walk at the table end) -> "xor edi,edi; nop" (start at slot 0:
    //    dec edi gives -1, the walk ends at once and the iterator is registered exactly as before)
    any |= PatchBytes("NPC shrink cache lookup", 0x006B9CC2, "8B 7E 08", "31 FF 90");
    any |= PatchBytes("NPC active info cache lookup", 0x006B9552, "8B 7E 08", "31 FF 90");
    // 2. light cache: only with the table functions this code assumes (16-byte slots, element at +4, word at +12)
    void** vt = (void**)eng::A_LC_SparseVtbl;
    if (vt[1] == (void*)0x005B0E00 && vt[2] == (void*)0x005B0E10 && vt[3] == (void*)0x005B0E20 &&
        vt[4] == (void*)0x005B0E30 && vt[5] == (void*)0x005B0E40 && vt[6] == (void*)0x005B0E50 &&
        vt[12] == (void*)0x005B0EF0)
        any |= HookFunction("LC_ClearCache", eng::A_LC_ClearCache, PROLOGUE_A, (void*)&h_LC_ClearCache,
                            (void**)&o_LC_ClearCache);
    else
        Log("light cache: unexpected table layout - left as it is");
    // 6. waypoints by name: only with exactly the game's GetWaypoint (the search repeats it)
    if (FnSame(kWpFns, why))
        any |= HookFunction("WN_GetWaypoint", kWpFns[0].at, "83 EC 10 53 55", (void*)&h_WN_GetWaypoint,
                            (void**)&o_WN_GetWaypoint);
    else
        Log("waypoint search: other code in %s - left as it is", why.c_str());
    // 7. animation tables: only with exactly the game's two functions and the lookups they use
    if (FnSame(kAniFns, why))
        any |= HookFunction("AniCtrl_InitAllAnis", kAniFns[0].at, PROLOGUE_A, (void*)&h_InitAllAnis, (void**)&o_InitAllAnis);
    else
        Log("animation tables: other code in %s - left as it is", why.c_str());
    // 8. world lists: only with exactly the game's functions
    WlReadOffsets();
    if (g_wlPlaced && memcmp(g_wlOffset, kWlOffset, sizeof(kWlOffset)) != 0)
        Log("world lists: at +%X, +%X, +%X in the world object (the game's own places: +%X, +%X, +%X)", g_wlOffset[0],
            g_wlOffset[1], g_wlOffset[2], kWlOffset[0], kWlOffset[1], kWlOffset[2]);
    if (!g_wlPlaced) {
        Log("world lists: no common place in the world object - left as they are");
    } else if (!FnSame(kWlFns, why)) {
        Log("world lists: other code in %s - left as it is", why.c_str());
    } else if (!WlCompareSame(0) || !WlCompareSame(1) || !WlCompareSame(2)) {
        Log("world lists: the compare functions give other results - left as it is");
    } else if (HookFunction("World_InsertInLists", A_W_InsertInLists, "56 8B F2 85 F6", (void*)&h_InsertInLists,
                            (void**)&o_InsertInLists)) {
        any = true;
        // 16. RemoveFromLists: only with part 8 (it sees every node put into the lists). With the D3D11 renderer's hook
        //     at its start: behind that hook.
        const uint8_t* rem = (const uint8_t*)A_W_RemoveFromLists;
        const FnState is = FnIs(kRemoveFn);
        if (!FnSame(kRemoveFns, why) || is == FN_OTHER || (is == FN_HOOKED && (rem[0] != 0xE9 || (rem[5] != 0xCC && rem[5] != 0x90))))
            Log("world lists: other code in %s - objects taken out as the game does",
                why.empty() ? ("oCWorld::RemoveFromLists (" + ExeDiff(kRemoveFn.at, kRemoveFn.len) + ")").c_str() : why.c_str());
        else if (is == FN_SAME)
            any |= HookFunction("World_RemoveFromLists", A_W_RemoveFromLists, "64 A1 00 00 00 00",
                                (void*)&h_RemoveFromLists, (void**)&o_RemoveFromLists, kJumpIndirect);
        else
            any |= HookBehindFirst("World_RemoveFromLists", A_W_RemoveFromLists, (void*)&h_RemoveFromLists,
                                   (void**)&o_RemoveFromLists);
    }
    // 26. way net: only with exactly the game's functions
    any |= WnInstall();
    // 28. words of a text: only with exactly the game's two functions
    if (FnSame(kPwFns, why))
        any |= HookFunction("zSTRING_PickWord", kPwFns[0].at, PROLOGUE_A, (void*)&h_PickWord, (void**)&o_PickWord);
    else
        Log("words: other code in %s - left as it is", why.c_str());
    // 29. pieces out of a buffer: only with exactly the game's two functions
    if (FnSame(kBufFns, why))
        any |= HookFunction("Buffer_Read", kBufFns[0].at, "8B 44 24 08 8D 14 C5 00 00 00 00", (void*)&h_Buf_Read,
                            (void**)&o_Buf_Read, kJumpIndirect); // mov eax,[esp+8]; lea edx,[eax*8]
    else
        Log("buffer: other code in %s - left as it is", why.c_str());
    // 30. the folder "current": only with exactly the game's two functions
    if (FnSame(kDirFns, why)) {
        any |= HookFunction("Dir_Clear", kDirFns[0].at, PROLOGUE_B, (void*)&h_Dir_Clear, (void**)&o_Dir_Clear);
        any |= HookFunction("Dir_Copy", kDirFns[1].at, PROLOGUE_A, (void*)&h_Dir_Copy, (void**)&o_Dir_Copy);
    } else {
        Log("savegame folders: other code in %s - left as it is", why.c_str());
    }
    // 31. objects already written: only with exactly the game's function
    if (FnSame(kWoFn, why))
        any |= HookFunction("BS_WriteObject", kWoFn[0].at, "53 56 57 8B 7C 24 10", (void*)&h_BS_WriteObject,
                            (void**)&o_BS_WriteObject, kJumpIndirect); // push ebx; push esi; push edi; mov edi,[esp+10]
    else
        Log("objects written: other code in %s - left as it is", why.c_str());
    return any;
}
