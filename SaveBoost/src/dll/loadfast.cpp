// SaveBoost - faster loading: fixes for engine code that gets slow with many objects.
//
// 1. zCCache<oCNpc const*, ...>::operator[] (the NPC caches "shrink helper" and "active info") builds an iterator
//    over its table on every call, and the iterator's constructor walks from the end of the table to the last used
//    slot. The iterator is only there to forbid a resize while the entry is set up; its position is never used.
//    After many NPCs were removed (loading removes all of them) the table is large and nearly empty, so every call
//    walks thousands of slots. Fix: the walk starts at slot 0 (one step), the iterator is registered as before.
// 2. zCCache<zCVob const*, zCDynVobLightCacheElement>::ClearCache (zCWorld::DisposeVobs calls it once per object it
//    removes, tens of thousands of times per load) walks its whole table through virtual calls even when it is
//    empty, and deletes the entries one by one with a new hash search each. Replaced by: an empty table returns at
//    once; otherwise the elements release their lights and go back to the pool in the original's order (last slot
//    first), then the table is emptied in one pass and left as the original leaves it (all slots free, no probe
//    counts, shrink flag as the deletions would set it).
// 3. Loading a savegame of the world that is running: the engine keeps the visuals of the world's objects
//    (oCGame::CacheVisualsIn) so that the new objects find them by name instead of loading them again. Meshes that
//    are not directly an object's visual fall through: items in inventories, armour and body parts of the NPCs
//    (zCModelMeshLib), ... They are destroyed while the old objects are removed (the D3D11 renderer then searches
//    its object list once per mesh and frees GPU memory) and loaded again from the archives right after. From the
//    engine's CacheVisualsIn until the end of the load, a zCProgMeshProto or zCModelMeshLib whose last reference
//    goes is kept (reference count 1, still found by name) and released after the load - meshes the new world uses
//    by then stay, the others are destroyed as before, only later.
//    Every load (also the first one from the menu, a level change): oCNpc::InitModel, run for every NPC that is
//    read, removes all of the NPC's mesh libraries (body, armour) and applies them again right after - the last
//    reference goes, the library is destroyed (with the renderer's search) and read again from its file. From the
//    start of every load a zCModelMeshLib is kept the same way; ApplyMeshLib finds it by name, as it finds a library
//    that another NPC still uses.
// 4. New Balance (Union_ABi.dll): after loading, a script gives every chest a new random lock combination. The
//    external that does it finds the i-th object of the world's object list by walking the list from its start and
//    counts the list again for every object: quadratic, 0.3-0.6 s in New Balance's worlds - a stutter about a
//    second after loading. Its loop is replaced by one walk over the list that does the same per object in the same
//    order (same chests, same calls of the same random function, same results). Only with exactly this code.
// 5. NPCs removed with the old world: oCNpc::CleanUp (oCWorld::DisposeVobs calls it for every NPC, ~oCNpc again)
//    sets one field of the NPC's model (GetModel()->[0x124] = 0). For a shrunk NPC (far away: model, animation
//    control, AI and collision were released) GetModel first rebuilds all of that (oCNpc::UnShrink: model, all
//    animations, AI, collision object) - right before the NPC is destroyed: about 15 % of a load in Gothic 2. A new
//    model has that field at 0 anyway (zCModel::Init). Only when CleanUp is called by those two (the NPC goes away),
//    a shrunk NPC's field is written into a scratch buffer instead of rebuilding the NPC.
// 6. zCWayNet::GetWaypoint: a binary search over the waypoint list, which is sorted by name - but the list is
//    linked, so the game counts it twice and walks from its start to every probed position (n * (2 + log2 n / 2)
//    steps per lookup), and every NPC looks up the waypoints of its daily routine. Here the list is walked once into
//    an array, then the same search: the same probes in the same order, each probed waypoint first takes its name
//    from its vob as in the game, the same comparison, the same result.
// 7. oCAniCtrl_Human::InitAllAnis builds about 600 animation names as strings for every fight mode and looks each up
//    in the model's base prototype (with InitFightAnis for every mode), storing the ids in the animation controller.
//    The two functions read nothing from the controller but its model and from the model nothing but its base
//    prototype, so the result is the same for every NPC with that prototype. While loading, every human NPC gets it
//    twice (once when its talents unshrink it, once at the end of oCNpc::Unarchive): about 9 % of a load. The game
//    computes it once per prototype; which fields it writes and with what is found by running the game's function
//    on two copies of the controller filled with different values. After that, those fields are set directly.
// 8. oCWorld::InsertInLists puts every new object into the world's object list (NPCs and items also into their own
//    lists). It walks the whole linked list to see whether the object is in it already, then the list's sorted
//    insert walks it again and calls the compare function for every element (sorted by address): twice quadratic,
//    about 11 % of a load in Gothic 2. While a savegame or level loads and in the first 30 frames after it, each list
//    has an index: every node by its element and the node in front of it, each node marked in a field the list does
//    not use (the pool overwrites the mark when a node is freed, so a node another function took out is noticed). It
//    begins when the list is seen empty, or by reading the list once. The presence check is a lookup there; the
//    place for a new node too while the list increases by address (behind the largest element the new one is not
//    less than by the game's compare function, computed inline exactly as it, checked against the next node), else
//    the game's walk with the compare computed inline. Nothing else puts nodes into these lists (the game's other
//    sorted inserts go into item containers) - except New Balance's Union_ABi.dll: its hook of InsertInLists puts the
//    objects in itself while it loads a world (at the start of the lists, with sets of its own for the presence
//    check) and otherwise calls the game's function. SaveBoost goes in front of that hook, only with exactly its known
//    code and only if what it calls is the game's function: while Union_ABi's byte says it fills the lists, its hook
//    runs and the node it put at the start is noted; otherwise the game's function as above. An object twice in a
//    list, or anything else the index cannot follow: the game's walks for that list until it is empty again.
// 9. oCInfoManager::oCInfoManager (oCGame::ClearGameState builds it for every load) puts every dialogue info of the
//    scripts into its sorted list one after another: the new info goes in front of the first info whose number is
//    larger (oCInfoManager::CompareInfos), so it is compared with every info before that - an insertion sort, about
//    70 ms per load in New Balance. Here the constructor runs as in the game (same infos, same script calls, same
//    nodes from the same pool in the same order), only its own comparisons answer "in front" (one comparison per
//    info). Afterwards the same nodes are linked in the order the game's insertions give: sorted with the game's
//    compare function, infos with the same number in the order they were created (a stable sort). The test run also
//    computes the game's insertion sort step by step and compares.
// 10. zCParser::ResetWithVarReferenceList (~oCItem and ~oCNpc: for every item and NPC that is destroyed) walks the
//    class's list of script instance variables and sets those that point to the object to 0 - per entry two calls of
//    zCPar_SymbolTable::GetSymbol(int) and one of zCPar_Symbol::GetInstanceAdr. The same loop without the calls
//    (they are checked to be the game's: an array lookup with a range check, reading and writing one field): the same
//    reads, the same writes in the same order.
// 11. zCModelPrototype::SearchAniIndex finds an animation by name: a binary search over the prototype's animations,
//    each probe compares the names with "repe cmpsb" (slow, byte by byte). The same search - the same probes in the
//    same order, the same comparison (bytes unsigned, then the lengths, an empty name as the game's empty string) -
//    with memcmp: the same result in every case. While a savegame or a level loads (half a million searches in New
//    Balance): per prototype a hash index of its animations' names, made with that search - a name in the array gets
//    the answer the search gives for it, any other name -1 (the search answers only with a place of an equal name).
//    The index belongs to the array as it was (address, count, four entries) and goes at the end of the load.
// 12. zCVob::CalcGroundPoly / CalcWaterVob (every object placed while a world loads, about 13 % of a load in Gothic 2)
//    cast rays down and up against the static world only (the flags ignore all objects). The answer depends on the ray,
//    the BSP tree, its polygons and materials, a few flags and the FPU control word. Loading a savegame of the running
//    world keeps the static world and the objects stand where they stood: the same rays again. Each trace of a load is
//    stored (the world's trace report, the globals the trace leaves, how far it moves the engine's counters); the next
//    load answers the same ray from there, after its first ray test found the static world unchanged (fingerprint over
//    the tree, every polygon's plane, vertices and flags, the material properties read - the polygons folded by up to
//    seven threads in 64 fixed parts). The answers are also kept in a
//    file for the next game start (System\SaveBoost_cache\rays_<fingerprint>.bin, the 4 newest worlds): its fingerprint
//    leaves out every address (polygons and vertices by their place in the blocks the static world's mesh is loaded
//    into), and a file is used only for the world with the same fingerprint, counts and ray test code. The test run
//    lets the game trace every stored ray again (from this game start or from the file) and compares the answer and
//    every global the trace writes.
//    Union's own System\Union.patch puts a NaN check into zCBspBase::RayIntersection (LOW_FPS_NaN_check, always on):
//    allowed exactly as written there - it only reads the ray, the answer stays a function of the same input.
// 13. zCArchiverGeneric::SkipChunk in an ASCII archive (New Balance's worlds are ASCII .ZEN files): loading a savegame
//    reads only the static part of the world's .ZEN and skips its object tree - in New Balance's NEWWORLD.ZEN 35 MB,
//    1.3 million lines. The game reads them with RestoreStringEOL one byte per call, each through the VDFS library and
//    its lock: about 1.2 s. Here the file is read on from the same place in blocks - the first one 512 bytes, each next
//    one 8 times larger up to 1 MB (a world loaded from its .ZEN skips some 79 000 chunks of one line each; reading
//    1 MB ahead for each of them cost 2.5 s) - and the lines are counted as
//    SkipChunk counts them (a line ends at '\r' or '\n', its tabs are dropped, a line starting with "[" opens a chunk,
//    with "[]" closes one); then the file is set behind the closing line and what the game's skip leaves is set: the
//    last read's result (1 byte), the end-of-file flag as it was, the archiver's flag for more than one line, the chunk
//    taken off its stack. A zero byte or the end of the file before the chunk ends: the game skips. The test run lets
//    the game skip from the same place and compares the position and all of these.
// 14. Union (Shw32.dll): Common::CStringA::operator< and operator> compare two strings without regard to case,
//    character by character, each character of both through the C runtime's toupper (msvcr100; with a locale set,
//    every call looks up the locale, for bytes from 0x80 it even calls Windows). Union's sorted maps use them: in
//    New Balance zParserExtender rebuilds one after every load (oCGame::EnterWorld) - about a million comparisons,
//    some 0.15 s. During a load (main thread) the same comparison with a table of toupper's answers for all 256
//    bytes, made at the start of the load with the same toupper the two functions call (their import): the same
//    answer for every pair of strings. Only with exactly this code in Shw32.dll; the test run compares with Union's.
// 15. zParserExtender.dll: one of its functions builds a Union Map (name -> list node) with one Map::Insert per list
//    node - two binary searches and a memmove of the sorted array each time, quadratic (New Balance: some 10 000
//    names after every load) - and then looks up every entry of the savegame with Map::Search. While loading: the
//    inserts are collected and put in at the end of the list in one go, sorted with Union's operator< (part 14's
//    table), a name that comes twice as Map::Insert leaves it (the first name, the last value), with the capacity the
//    inserts one by one leave; the lookups that follow go through a hash index. Only with exactly this code in
//    zParserExtender.dll and Shw32.dll, names of the characters 1..0x7F (else Union's inserts one by one) and only if
//    Union's operator== (_mbsicmp) agrees with the toupper table for every pair of these characters, so that equal
//    for operator== is equal for operator<. The test run builds the map with Union's inserts too and compares all
//    entries, the capacity and every lookup.
// 16. oCWorld::RemoveFromLists (every object that leaves the world, and every item put into an inventory - New
//    Balance reads thousands of them with the NPCs, none of them in the world) walks the object list to find the
//    object and again to find the node in front of it, then the NPC or item list the same way: about 0.1 s per load
//    and its first frame in New Balance. The same steps as the game (the same class queries, oCNpc::CleanUp, the
//    reference counts, the nodes back to the pool as the game gives them back); the node and the one in front of it
//    come from part 8's index (used only if that one is marked and points to the node, else walked). Only with
//    exactly the game's function and those it calls, and only with part 8 (it sees every node put into the lists).
// 17. Where part 7 cannot be (New Balance: Union_ABi.dll has an InitAllAnis of its own, which still calls the game's
//    oCAniCtrl_Human::InitFightAnis for every fight mode): InitFightAnis alone, the same way as part 7 - which fields
//    it writes and with what is learned once per prototype and fight mode, then they are set directly.
// 18. The D3D11 renderer GD3D11 (g2a_avx2.dll, this build only): when the old world's objects go, it deletes the shadow
//    object of every point light it had drawn (a cube map and the meshes around the light). With DXVK every texture
//    and buffer given back is a call into the kernel: about 0.25 s per load in New Balance, more the longer one played
//    before. While a savegame or a level loads, a light whose start is done goes to a second thread instead, which
//    runs the same destructor (it gives back only the light's own D3D11 objects and memory); the game's thread goes
//    on. At the end of the load everything left is deleted and waited for: afterwards all is as without SaveBoost.
// 19. GD3D11 again: for every texture of a world it builds, it tries to open the texture's material file
//    (system\GD3D11\textures\infos\<name>.mi; 745 exist) - most of them in vain, each through the file system: about
//    0.28 s per load from the menu in New Balance. While loading (and in the first frames after), the folder is listed
//    once and a plain name that is not in it gets what fopen gives for a missing file; all others go to fopen.
// 20. GD3D11 again: for every mesh that is deleted it walks its whole map of static vobs (to drop the ones left
//    without a visual and to clear the ones that show this mesh) - after an in-game load of New Balance 188 times over
//    some 33 000 entries, each step of the linked list waiting for the last. While loading and in the frames after,
//    the walk goes through a copy of the list as an array that is checked against the list each time (every node's
//    next is the following one): the same entries in the same order, each read anew, erased exactly as GD3D11 does.
//    (The same was tried for the vob lists GD3D11 walks for each point light's shadow in the first frame after a load:
//    no gain - those lists are read some 250 times per frame and are in the cache anyway; left out.)
// 21. GD3D11 again: for every world it loads it turns the static mesh into its own buffers, and indexes the triangle
//    list of every section's material (WorldConverter::IndexVertices): equal vertices get one index (a std::map with
//    a heap node per vertex; "equal" means position and texture coordinates each within 0.001, so the result depends
//    on the tree's shape), then triangles that are there twice are dropped and the rest sorted (a std::set). About
//    16 % of a level change to Khorinis in New Balance. Here: the same red-black tree (MSVC's insert and rebalancing,
//    the same comparisons with the same tolerance, so the same shape and the same answers) in one block, searched once
//    per vertex instead of twice, and the triangles sorted at once - the same indices, the same vertices, the buffers
//    allocated as GD3D11's own vectors would be (same sizes and capacities, its operator new). ConvertWorldMesh fills
//    all lists first and indexes them afterwards: the lists it fills are noted, and at its first indexing call all of
//    them are indexed at once on several threads; a call gets that result only if its list still has the same length
//    and the same check sum over what the indexing reads (otherwise it is indexed then).
// 22. GD3D11 again: for every polygon of the static mesh it asks whether the texture is a waterfall (its name, in
//    capitals, holds "FALL" and "A0" but not "SURFACE" or "STONE"): each time a copy of the name, converted letter by
//    letter, and four searches. The answer depends only on the name: kept per texture with its name, and given again
//    while the name is still the same.
// 23. GD3D11 again: for every polygon of the static mesh it puts the polygon's vertices into a list of its own on the
//    heap, hands it to TriangleFanToList and frees it (two heap calls per polygon, about 3 % of a level change to
//    Khorinis in New Balance). The list gets a fixed block instead - the same capacity, the same contents.
// 24. zCArchiverGeneric::RestoreStringEOL, the line reader of ASCII archives (and of the strings of binary ones): one
//    byte per call through the file. From a file read from memory the line is taken at once: up to and with the
//    first '\n' or '\r' (binary: '\n' or a zero byte), the tabs dropped (ASCII), the string emptied and filled as the
//    game's own appends do; the file then stands where the game's one-byte reads leave it (same fields). No end of the
//    line before the end of the file, or a zero byte in an ASCII line (the game's line ends there while it reads on):
//    the game reads it. The test run and the read check (SB_RDVERIFY) let the game read every line and compare the
//    string, the position and the fields with the line taken here.
// 25. zCArchiverGeneric's ASCII entries ("name=type:value", every value of a world's .ZEN goes through
//    ReadEntryASCII): the game cuts out the first word with zSTRING::PickWord - a temporary string per character -
//    and copies the value twice; ReadRawFloat (each object's bounding box) calls PickWord once per number, each time
//    from the start of the value; ReadChunkStartASCII and ReadChunkStart read each chunk's head with five PickWords.
//    Here the same loops as the game's (the lines through the table's RestoreStringEOL, the same SkipChunk, RestoreSeek,
//    EndOfArchive calls and flags, the same message and counter for an entry not found), only the words are found in
//    place, with exactly PickWord's rules and the separators the game passes; numbers still go through the game's own
//    atof/atol (a raw float stored as its code stores it, fstp dword). Only with exactly the game's five functions and
//    PickWord/PickWordPos/zSTRING::Copy, on files read from memory while loading. The test run lets every call run
//    here first, puts the file and everything it changed back, lets the game's function run and compares the answer,
//    the strings, the flags, the counter, the chunk record and the position (raw floats: both ways on the same value).
// 26. zCWayNet::Unarchive puts every waypoint into the net's list, sorted by name (zCListSort::InsertSort, once more
//    inline): it walks the linked list from its start and compares the names of every waypoint up to the place -
//    quadratic: 0.6 s of every load in the mod "The Chronicles of Myrtana: Archolos". Here the nodes are noted in an
//    array in the list's order and the place is found by a binary search with the same comparison; the game's own
//    InsertSort then puts the waypoint in, only its walk starts right in front of that place (same node from the same
//    pool, and its first comparison checks the place). Until the end of the load GetWaypoint (part 6) searches this
//    array instead of walking the list for every lookup - each probed node must still be linked behind the one before
//    it and no waypoint may have been destroyed since, else the list is walked again. Archolos replaces GetWaypoint
//    (KmLib.dll): it counts the whole list on every call, looks up a hash of the name and walks to the place. Only that
//    build of KmLib.dll: during a load the first waypoint with the name (the one its map has) comes from the array;
//    the first lookup after the net was read still goes through KmLib, so that its map is up to date.
//    The test run lets the game walk for every waypoint and compares the place, and every lookup with the game's or
//    KmLib's own.
// 27. zCRayCache::~zCRayCache (six for every NPC with a collision object: old world removed, NPCs rebuilt) takes the
//    cache out of the linked list of all of them and walks that list to its end every time: 0.26 s per load in
//    Archolos. While loading, the cache in front of each one is noted (new ones are always put at the start of the
//    list), the cache is taken out directly, and the game's destructor runs with a list it has nothing to walk in. The
//    last cache of the list goes the game's way. The test run also walks the list and compares.
#include "loadfast.h"
#include "engine.h"
#include "gdindex.h"
#include "hook.h"
#include "saveio.h"
#include "util.h"
#include <algorithm>
#include <errno.h>
#include <intrin.h>
#include <math.h>
#include <nmmintrin.h>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

typedef void (__thiscall* void_this_t)(void*);
typedef void (__thiscall* free_t)(void*, void*);
typedef void (__thiscall* sa_delete_t)(void*, const void*);
typedef void* (__thiscall* vdtor_t)(void*, unsigned);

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

// ---------------------------------------------------------------- 3. meshes kept while loading
struct Kept { uint8_t* obj; vdtor_t dtor; };
std::vector<Kept> g_keep;
std::unordered_set<uint8_t*> g_keepSet;
bool g_keepOn = false;   // from oCGame::CacheVisualsIn: meshes and mesh libraries
bool g_keepLibs = false; // the whole load: mesh libraries (oCNpc::InitModel removes all and applies them again)
DWORD g_keepTid = 0;
int g_kept = 0, g_keptReused = 0, g_keptFreed = 0;
vdtor_t o_PMP_Dtor = nullptr, o_MML_Dtor = nullptr;
void_this_t o_G_CacheVisualsIn = nullptr;

void* KeepOrDestroy(uint8_t* self, unsigned flags, vdtor_t orig, bool lib) {
    // the last reference went (zCObject::Release: count 0, then "delete this" through the table)
    if ((g_keepOn || (lib && g_keepLibs)) && flags == 1 && *(int*)(self + 4) == 0 &&
        GetCurrentThreadId() == g_keepTid) {
        *(int*)(self + 4) = 1; // our reference until the load is over
        if (g_keepSet.insert(self).second) g_keep.push_back({ self, orig });
        g_kept++;
        return self;
    }
    if (!g_keepSet.empty()) g_keepSet.erase(self); // kept, but destroyed some other way: forget it
    return orig(self, flags);
}
void* __fastcall h_PMP_Dtor(uint8_t* self, void*, unsigned flags) {
    return KeepOrDestroy(self, flags, o_PMP_Dtor, false);
}
void* __fastcall h_MML_Dtor(uint8_t* self, void*, unsigned flags) {
    return KeepOrDestroy(self, flags, o_MML_Dtor, true);
}

void __fastcall h_G_CacheVisualsIn(void* game, void*) {
    o_G_CacheVisualsIn(game); // only called when a savegame of the running world is loaded
    g_keepTid = GetCurrentThreadId();
    g_keepOn = true;
}

// ---------------------------------------------------------------- 4. New Balance: chest lock combinations
// The external in Union_ABi.dll (0x1A0 bytes at +0x15BC50; ?? = addresses the loader relocates)
const char kAbiCode[] =
    "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 83 EC 20 A1 ?? ?? ?? ?? 33 C5 89 45 F0 56 57 50 8D 45 F4 64 A3 "
    "00 00 00 00 8B 0D ?? ?? ?? ?? 0F 57 C0 0F 11 45 DC C7 45 EC 00 00 00 00 C7 45 DC ?? ?? ?? ?? FF 15 ?? ?? ?? ?? 83 "
    "F8 04 75 08 8D 4D DC E8 C8 DE EB FF C7 45 FC 00 00 00 00 8B 0D 84 08 AB 00 8B 01 8B 80 8C 00 00 00 FF D0 33 C9 8B "
    "80 80 62 00 00 8B 40 08 85 C0 0F 84 F9 00 00 00 8B 40 08 41 85 C0 75 F8 85 C9 0F 84 E9 00 00 00 33 F6 BF 84 08 AB "
    "00 89 75 D4 8B 0F 8B 01 8B 80 8C 00 00 00 FF D0 33 C9 8B 80 80 62 00 00 8B 40 08 85 C0 74 08 8B 40 08 41 85 C0 75 "
    "F8 3B F1 0F 8D B4 00 00 00 8B 0F 8B 01 8B 80 8C 00 00 00 FF D0 33 C9 8B 80 80 62 00 00 8B 40 08 85 C0 74 10 3B CE "
    "0F 84 89 00 00 00 8B 40 08 41 85 C0 75 F0 33 C0 6A 00 68 ?? ?? ?? ?? 68 ?? ?? ?? ?? 6A 00 50 E8 84 D4 2D 00 8B F8 "
    "83 C4 14 85 FF 74 5C 8B 87 58 02 00 00 89 45 D8 83 F8 01 7E 4E 8D 8F 4C 02 00 00 68 ?? ?? ?? ?? E8 01 E1 EB FF 83 "
    "7D D8 00 74 38 8B 75 D8 FF 15 ?? ?? ?? ?? 99 B9 64 00 00 00 F7 F9 B9 ?? ?? ?? ?? B8 ?? ?? ?? ?? 83 FA 32 0F 4E C1 "
    "8D 8F 4C 02 00 00 50 E8 AE E0 EB FF 39 B7 58 02 00 00 75 CE 8B 75 D4 46 E9 21 FF FF FF 8B 40 04 E9 79 FF FF FF 8D "
    "4D DC E8 1D E0 EB FF 33 C0 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 8B 4D F0 33 CD E8 F6 BB 2D 00 8B E5 5D C3";
const uint32_t kAbiFn = 0x15BC50;
enum : uint32_t { // offsets in the function
    AB_LOOP = 0x5F,     // the loop starts here (both ways of the engine-version check meet before it)
    AB_EXIT = 0x17B,    // after the loop: the local string's destructor, return 0
    AB_TD_DST = 0xF7,   // push type descriptor oCMobContainer
    AB_TD_SRC = 0xFC,   // push type descriptor zCVob
    AB_CAST = 0x103,    // call __RTDynamicCast
    AB_EMPTY = 0x126,   // push "" (assigned to the lock string first)
    AB_ASSIGN = 0x12A,  // call zSTRING::operator=(char const*)
    AB_RAND = 0x13A,    // call [rand]
    AB_R = 0x147,       // mov ecx,"R"
    AB_L = 0x14C,       // mov eax,"L"
    AB_APPEND = 0x15D,  // call zSTRING::operator+=(char const*)
};
struct AbiLock {
    void* (__cdecl* cast)(void*, long, void*, void*, int);
    void* tdSrc;
    void* tdDst;
    void (__thiscall* assign)(void*, const char*);
    void (__thiscall* append)(void*, const char*);
    int (__cdecl* rnd)();
    const char* empty;
    const char* r;
    const char* l;
};
AbiLock g_abi;
int g_abiCalls = 0, g_abiChests = 0;
bool g_abiTried = false;

// one walk over the world's object list (oCWorld +0x6280: list head, element +4, next +8) instead of a new walk
// from the start for every index; per object exactly what the original does
void __cdecl AbiLockLoop() {
    g_abiCalls++;
    void* game = *(void**)eng::A_ogame;
    if (!game) return;
    uint8_t* world = ((uint8_t*(__thiscall*)(void*))(*(void***)game)[0x8C / 4])(game); // GetGameWorld
    if (!world) return;
    uint8_t* head = *(uint8_t**)(world + 0x6280);
    if (!head) return;
    for (uint8_t* node = *(uint8_t**)(head + 8); node; node = *(uint8_t**)(node + 8)) {
        uint8_t* chest = (uint8_t*)g_abi.cast(*(void**)(node + 4), 0, g_abi.tdSrc, g_abi.tdDst, 0);
        if (!chest) continue;
        int len = *(int*)(chest + 0x258); // oCMobLockable::pickLockStr (+0x24C), its length
        if (len <= 1) continue;
        g_abiChests++;
        g_abi.assign(chest + 0x24C, g_abi.empty);
        do {
            int x = g_abi.rnd() % 100;
            g_abi.append(chest + 0x24C, x <= 50 ? g_abi.r : g_abi.l);
        } while (*(int*)(chest + 0x258) != len);
    }
}

// code bytes as hex ("??" = any byte)
bool CodeIs(const uint8_t* p, const char* hex) {
    for (const char* s = hex; *s;) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] != '?' && *p != (uint8_t)strtoul(std::string(s, 2).c_str(), nullptr, 16)) return false;
        p++;
        s += 2;
    }
    return true;
}

// where code differs from the expected bytes (for the log): offset, the bytes there and the module a jump leads to
std::string CodeDiff(const uint8_t* p, const char* hex) {
    int i = 0;
    for (const char* s = hex; *s; i++) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] != '?' && p[i] != (uint8_t)strtoul(std::string(s, 2).c_str(), nullptr, 16)) {
            char buf[160];
            sprintf_s(buf, "+0x%X: %02X %02X %02X %02X %02X %02X %02X %02X", i, p[i], p[i + 1], p[i + 2], p[i + 3],
                      p[i + 4], p[i + 5], p[i + 6], p[i + 7]);
            std::string r = buf;
            if (p[i] == 0xE9 || p[i] == 0xE8) { // a jump or call: where to
                uintptr_t to = (uintptr_t)(p + i + 5) + *(const int32_t*)(p + i + 1);
                HMODULE m = nullptr;
                char path[MAX_PATH] = "?";
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       (LPCSTR)to, &m) && m)
                    GetModuleFileNameA(m, path, MAX_PATH);
                const char* name = strrchr(path, '\\');
                sprintf_s(buf, " (to %08X in %s)", (unsigned)to, name ? name + 1 : path);
                r += buf;
            }
            return r;
        }
        s += 2;
    }
    return "same";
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

// for the log: where code in memory differs from Gothic2.exe on disk - the first changed bytes, the file's bytes there,
// how many bytes are changed in all and where a jump or call written there leads
std::string ExeDiff(uintptr_t at, uint32_t len) {
    std::vector<uint8_t> file(len);
    if (!ExeFileBytes(at, file.data(), len)) return "Gothic2.exe not readable";
    const uint8_t* p = (const uint8_t*)at;
    uint32_t first = len, count = 0;
    for (uint32_t i = 0; i < len; i++)
        if (p[i] != file[i]) {
            if (first == len) first = i;
            count++;
        }
    if (first == len) return "as in Gothic2.exe";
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

// ---------------------------------------------------------------- 5. NPCs removed with the old world
// oCNpc::CleanUp from its start to the call of GetModel: 5 registers saved, every call in between leaves the stack
// as it was (the caller's return address is found from that)
const char kCleanUpCode[] =
    "51 53 55 56 57 33 ED 8B F1 55 8D 8E 88 05 00 00 55 E8 CA DC 03 00 8B 86 48 07 00 00 33 FF 3B C5 7E 2F 8D 9E 40 "
    "07 00 00 57 8B CB E8 30 74 DA FF 8B 00 8B 0D 3C B0 99 00 89 44 24 10 8B 11 8D 44 24 10 50 FF 52 34 8B 86 48 07 "
    "00 00 47 3B F8 7C D7 89 AE 4C 07 00 00 8B CE E8 52 FF 00 00 85 C0 74 F5 8B 8E AC 09 00 00 3B CD 74 0B E8 8F DE "
    "CD FF 89 AE AC 09 00 00 8B CE E8 62 F3 02 00 55 8B CE E8 2A C8 01 00 8B BE C0 00 00 00 3B FD 74 2A 8B 17 8B CF "
    "FF 12 50 68 68 D4 AA 00 E8 7F 89 D4 FF 83 C4 08 85 C0 74 12 8B 86 64 09 00 00 3B C5 74 08 8B 17 50 8B CF FF 52 "
    "40 8B CE 89 AE 64 09 00 00 E8 49 A2 00 00 8D 8E 54 09 00 00 3B CD 89 A8 24 01 00 00";
const uintptr_t A_NPC_CleanUp = 0x0072E410;
const uintptr_t A_NPC_GetModel = 0x00738720, A_zCModel_classDef = 0x008D8920;
const uintptr_t A_CleanUp_GetModelCall = 0x0072E4D2;                      // in oCNpc::CleanUp
const uint32_t RET_DisposeVobs_CleanUp = 0x00780BEF, RET_NpcDtor_CleanUp = 0x0072E783; // CleanUp called from there
uint8_t g_noModel[0x400]; // CleanUp writes its field here for a shrunk NPC
int g_npcStayedShrunk = 0;

bool IsModel(void* visual) { // as oCNpc::GetModel: the visual's class is zCModel or derived from it
    if (!visual) return false;
    void* cd = ((void*(__thiscall*)(void*))(*(void***)visual)[0])(visual);
    for (; cd; cd = *(void**)((uint8_t*)cd + 0x3C))
        if ((uintptr_t)cd == A_zCModel_classDef) return true;
    return false;
}

// called instead of oCNpc::GetModel from oCNpc::CleanUp (ecx = the NPC)
void* __fastcall CleanUpModel(uint8_t* npc) {
    // CleanUp saved 5 registers before this call: its own return address is 6 slots above this one's
    uint32_t caller = ((const uint32_t*)_AddressOfReturnAddress())[6];
    if ((caller == RET_DisposeVobs_CleanUp || caller == RET_NpcDtor_CleanUp) && !IsModel(*(void**)(npc + 0xC8))) {
        g_npcStayedShrunk++;
        return g_noModel;
    }
    return ((void*(__thiscall*)(void*))A_NPC_GetModel)(npc);
}

// ---------------------------------------------------------------- 6. waypoints by name
typedef void* (__fastcall* getwp_t)(void*, const void*);
getwp_t o_WN_GetWaypoint = nullptr;
const uintptr_t A_WN_GetWaypoint = 0x007B0330;
const char kGetWaypointCode[] = // the whole function as in Gothic 2.6: the search below is only used with exactly this
    "83 EC 10 53 55 56 8B F1 57 8B FA 8B 56 30 8B C2 33 C9 85 C0 89 7C 24 1C 89 74 24 18 0F 84 11 01 00 00 8B 40 08 "
    "41 85 C0 75 F8 85 C9 0F 8E 01 01 00 00 89 44 24 14 8B C2 33 C9 85 C0 74 0A 8B FF 8B 40 08 41 85 C0 75 F8 8D 41 "
    "FF 89 44 24 10 99 2B C2 8B E8 8B 46 30 D1 FD 33 C9 85 C0 74 0D 90 3B CD 74 1F 8B 40 08 41 85 C0 75 F4 33 F6 8B "
    "4E 70 85 C9 74 22 E8 26 99 DF FF 85 C0 74 0A 83 C0 04 EB 07 8B 70 04 EB E6 33 C0 6A FF 6A 00 50 8D 4E 60 E8 F9 "
    "29 C5 FF 8D 46 5C 85 C0 74 05 83 C0 04 EB 02 33 C0 8B 58 08 8B 40 04 85 C0 75 05 B8 B0 E8 82 00 8B 57 0C 3B D3 "
    "8B CA 72 02 8B CB 8B 77 08 8B F8 33 C0 F3 A6 74 05 1B C0 83 D8 FF 85 C0 75 10 3B D3 73 05 83 C8 FF EB 07 33 C0 "
    "3B D3 0F 95 C0 8B 4C 24 10 3B 4C 24 14 7E 29 85 C0 7E 07 45 89 6C 24 14 EB 07 7D 43 4D 89 6C 24 10 8B 54 24 10 "
    "8B 44 24 14 8B 7C 24 1C 8B 74 24 18 03 C2 E9 39 FF FF FF 85 C0 75 19 8B 4C 24 18 8B 41 30 33 C9 85 C0 74 0C 3B "
    "CD 74 39 8B 40 08 41 85 C0 75 F4 5F 5E 5D 33 C0 5B 83 C4 10 C3 8B 54 24 18 8B 42 30 33 C9 85 C0 74 E9 8D 9B 00 "
    "00 00 00 3B CD 74 10 8B 40 08 41 85 C0 75 F4 5F 5E 5D 5B 83 C4 10 C3 8B 40 04 5F 5E 5D 5B 83 C4 10 C3";
const void* (__thiscall* const p_GetObjectName)(const void*) = (const void* (__thiscall*)(const void*))0x005A9CD0;
void* (__thiscall* const p_StrAssign)(void*, const void*, unsigned, unsigned) =
    (void* (__thiscall*)(void*, const void*, unsigned, unsigned))0x00402DC0; // std::string::assign(str, pos, n)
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
typedef void(__thiscall* initfight_t)(void*, int);
initanis_t o_InitAllAnis = nullptr;
initfight_t o_InitFightAnis = nullptr;
const uintptr_t A_InitAllAnis = 0x006A5BF0, A_InitFightAnis = 0x006AA0B0;
const uint32_t kInitAllAnisLen = 0x3C10, kInitAllAnisFnv = 0x2D06FA6C; // the whole function as in Gothic 2.6
const uint32_t kInitFightAnisLen = 0x990, kInitFightAnisFnv = 0xBC4F2AC0;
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

uint32_t Fnv(const uint8_t* p, uint32_t n) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

// the controller's model (+0x68, zCAIPlayer::GetModel) and its base prototype (model->modelProtoList[0], +0x64)
const uint8_t* AniProto(const uint8_t* ctrl) {
    const uint8_t* model = *(const uint8_t* const*)(ctrl + 0x68);
    if (!model) return nullptr;
    const uint8_t* const* list = *(const uint8_t* const* const*)(model + 0x64);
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

// ---------------------------------------------------------------- 17. fight animations of human NPCs alone
struct FightMemo {
    int mode;
    AniMemo m;
};
std::vector<FightMemo> g_fightMemo;
bool g_fightOff = false;
int g_fightHits = 0, g_fightMisses = 0, g_fightChecked = 0, g_fightMismatch = 0;

// oCAniCtrl_Human::InitFightAnis(mode) where part 7 cannot be: as part 7, per prototype and fight mode (0..7)
void __fastcall h_InitFightAnis(uint8_t* ctrl, void*, int mode) {
    const uint8_t* proto = (!g_fightOff && ctrl && mode >= 0 && mode < 8) ? AniProto(ctrl) : nullptr;
    if (!proto || InterlockedExchange(&g_aniBusy, 1)) {
        o_InitFightAnis(ctrl, mode);
        return;
    }
    auto run = [mode](uint8_t* c) { o_InitFightAnis(c, mode); };
    const AniMemo* m = nullptr;
    for (const FightMemo& e : g_fightMemo)
        if (e.mode == mode && AniSameProto(e.m, proto)) {
            m = &e.m;
            break;
        }
    if (m) {
        for (const auto& f : m->fields) *(uint32_t*)(ctrl + kAniBegin + f.first * 4u) = f.second;
        g_fightHits++;
        if (AniChecking()) { // test runs: the game's own function on a copy must give exactly the same
            std::vector<uint32_t> r;
            g_fightChecked++;
            if (!AniRunCopy(ctrl, 0, r, run) || memcmp(r.data(), ctrl + kAniBegin, kAniEnd - kAniBegin) != 0)
                g_fightMismatch++;
        }
    } else {
        std::vector<uint32_t> before((const uint32_t*)(ctrl + kAniBegin), (const uint32_t*)(ctrl + kAniEnd));
        o_InitFightAnis(ctrl, mode);
        g_fightMisses++;
        if (g_fightMemo.size() < 512) {
            FightMemo f;
            f.mode = mode;
            const int r = AniLearn(ctrl, proto, before, run, f.m, true);
            if (r == 0) {
                g_fightMemo.push_back(std::move(f));
            } else {
                g_fightOff = true;
                Log(r == 1 ? "fight animations: the game's InitFightAnis wrote outside its fields - not copied any more"
                           : "fight animations: the result of InitFightAnis depends on more than the model and the "
                             "mode - not copied any more");
            }
        }
    }
    InterlockedExchange(&g_aniBusy, 0);
}

// ---------------------------------------------------------------- 8. the world's object lists
typedef void(__fastcall* worldvob_t)(uint8_t*, uint8_t*);
worldvob_t o_InsertInLists = nullptr, o_RemoveFromLists = nullptr;
const uintptr_t A_W_InsertInLists = 0x007808B0, A_W_RemoveFromLists = 0x00780990;
const char kInsertInListsCode[] = // oCWorld::InsertInLists as in Gothic 2.6 (fastcall: ecx = world, edx = object)
    "56 8B F2 85 F6 57 8B F9 0F 84 C7 00 00 00 8B 06 8B CE FF 10 85 C0 0F 84 B9 00 00 00 8D 64 24 00 "
    "3D 10 35 AB 00 74 0A 8B 40 3C 85 C0 75 F2 5F 5E C3 8B 8F 80 62 00 00 8B 41 08 85 C0 74 0E 8B FF "
    "39 70 04 74 10 8B 40 08 85 C0 75 F4 56 E8 7E 0B 00 00 FF 46 04 8B 16 8B CE FF 12 85 C0 74 0F 90 "
    "3D 20 1E AB 00 74 22 8B 40 3C 85 C0 75 F2 8B 06 8B CE FF 10 85 C0 74 5D 3D 68 11 AB 00 74 33 8B "
    "40 3C 85 C0 75 F2 5F 5E C3 8B 8F 84 62 00 00 8B 41 08 85 C0 74 0C 39 70 04 74 D3 8B 40 08 85 C0 "
    "75 F4 56 E8 A8 0B 00 00 8B 46 04 40 5F 89 46 04 5E C3 8B 8F 88 62 00 00 8B 41 08 85 C0 74 0D 90 "
    "39 70 04 74 10 8B 40 08 85 C0 75 F4 56 E8 1E 07 F9 FF FF 46 04 5F 5E C3";
const char kInsertSortCode[] = // zCListSort<zCVob/oCNpc/oCItem>::InsertSort, the same code three times
    "53 55 56 8B E9 57 B9 B4 83 8D 00 E8 ?? ?? ?? ?? 33 C9 3B C1 74 0A 89 48 08 89 48 04 8B D8 EB 02 "
    "33 DB 8B 44 24 14 8D 75 08 89 43 04 8B 16 89 53 08 39 0E 8B FD 74 23 8B 06 8B 48 04 8B 54 24 14 "
    "51 52 FF 55 00 83 C4 08 85 C0 7C 1B 8B 3E 8B 47 08 85 C0 8D 77 08 75 DF 33 C9 89 4B 08 89 5F 08 "
    "5F 5E 5D 5B C2 04 00 8B 47 08 89 43 08 89 5F 08 5F 5E 5D 5B C2 04 00";
const char* const kWlCompareCode[3] = { // the lists' compare functions: (a - b) / sizeof(element), 32 bits
    "8B 54 24 08 8B 4C 24 04 2B CA B8 39 8E E3 38 F7 E9 8B C2 C1 F8 06 8B C8 C1 E9 1F 03 C1 C3",
    "8B 54 24 08 8B 4C 24 04 2B CA B8 81 3D 66 00 F7 E9 8B C2 C1 F8 02 8B C8 C1 E9 1F 03 C1 C3",
    "8B 44 24 08 8B 4C 24 04 2B C8 B8 9D C0 09 9C F7 E9 8B C2 03 C1 C1 F8 09 8B C8 C1 E9 1F 03 C1 C3"};
// zCMemPoolBase::Free: a freed block's first two fields become free-list links; the end of Alloc sets them to 0
const char kPoolFreeCode[] =
    "8B 44 24 04 85 C0 74 30 8B 15 58 25 8A 00 85 D2 74 0C 50 E8 ?? ?? ?? ?? 83 C4 04 C2 04 00 8D 51 0C 56 8B 32 "
    "89 30 89 50 04 89 02 8B 10 85 D2 5E 74 03 89 42 04 FF 41 10 C2 04 00";
const char kPoolAllocEndCode[] = "C7 00 00 00 00 00 C7 40 04 00 00 00 00";
const uintptr_t A_Pool_Alloc = 0x005664E0, A_Pool_AllocEnd = 0x00566651, A_Pool_Free = 0x00566680;
const uintptr_t A_ListSortPool = 0x008D83B4, A_PoolsDisabled = 0x008A2558; // s_ListSortPool, s_disablePools
const uintptr_t A_oCVob_classDef = 0x00AB3510, A_oCNpc_classDef = 0x00AB1E20, A_oCItem_classDef = 0x00AB1168;
const uint32_t kWlOffset[3] = {0x6280, 0x6284, 0x6288}; // in oCWorld: all objects, NPCs, items
const uintptr_t kWlInsertSort[3] = {0x00781480, 0x00781500, 0x007110A0};
const uintptr_t kWlCompare[3] = {0x0077EF50, 0x0077EF70, 0x0077EF90};
const int32_t kWlSize[3] = {0x120, 0xA04, 0x348}; // the divisors of the compare functions
// 16. oCWorld::RemoveFromLists and what it calls, as in Gothic 2.6
const char kRemoveFromListsCode[] = // fastcall: ecx = world, edx = object
    "64 A1 00 00 00 00 6A FF 68 88 92 82 00 50 64 89 25 00 00 00 00 83 EC 18 53 56 8B F2 8B 46 04 85 C0 8B "
    "D9 7F 6F 8D 44 24 0B 50 68 94 B6 8B 00 8D 4C 24 18 E8 48 97 C8 FF BE F0 E6 82 00 89 74 24 0C 6A 00 68 "
    "08 B5 8B 00 68 A1 02 00 00 6A 00 6A 00 8D 4C 24 20 51 6A 00 6A 02 B9 D0 DC 8C 00 C7 44 24 48 00 00 00 "
    "00 E8 D4 BE CC FF 6A 01 8D 4C 24 14 C7 44 24 2C FF FF FF FF 89 74 24 10 E8 6D 28 C8 FF 5E 5B 8B 4C 24 "
    "18 64 89 0D 00 00 00 00 83 C4 24 C3 8B 16 40 8B CE 89 46 04 FF 12 50 68 10 35 AB 00 E8 F7 63 CF FF 83 "
    "C4 08 85 C0 0F 84 61 01 00 00 8B 8B 80 62 00 00 8B 41 08 85 C0 74 5F 39 70 04 74 09 8B 40 08 85 C0 75 "
    "F4 EB 51 8B 41 08 85 C0 74 34 39 70 04 74 0B 8B C8 8B 41 08 85 C0 75 F2 EB 24 57 8B 79 08 8B 47 08 89 "
    "41 08 8B CF C7 47 08 00 00 00 00 E8 C2 09 00 00 57 B9 B4 83 8D 00 E8 E7 5B DE FF 5F 8B 4E 04 49 8B C1 "
    "85 C0 89 4E 04 7F 09 8B 16 6A 01 8B CE FF 52 0C 8B 06 8B CE FF 10 50 68 20 1E AB 00 E8 6F 63 CF FF 83 "
    "C4 08 85 C0 74 19 8B 8B 84 62 00 00 8B 41 08 85 C0 74 0C 39 70 04 74 5A 8B 40 08 85 C0 75 F4 8B 06 8B "
    "CE FF 10 50 68 68 11 AB 00 E8 3E 63 CF FF 83 C4 08 85 C0 0F 84 90 00 00 00 8B 8B 88 62 00 00 8B 41 08 "
    "85 C0 0F 84 7F 00 00 00 8B FF 39 70 04 74 5C 8B 40 08 85 C0 75 F4 8B CE E8 ED B7 C8 FF 5E 5B 8B 4C 24 "
    "18 64 89 0D 00 00 00 00 83 C4 24 C3 8B CE E8 D5 D8 FA FF 8B 93 84 62 00 00 8B 42 08 85 C0 74 2F 39 70 "
    "04 74 0B 8B D0 8B 42 08 85 C0 75 F2 EB 1F 8B 4A 08 8B 41 08 89 42 08 6A 01 C7 41 08 00 00 00 00 E8 A1 "
    "E6 FF FF EB 06 56 E8 79 08 00 00 8B 4E 04 49 8B C1 85 C0 89 4E 04 7F 09 8B 16 8B CE 6A 01 FF 52 0C 8B "
    "CE E8 7C B7 C8 FF 5E 5B 8B 4C 24 18 64 89 0D 00 00 00 00 83 C4 24 C3 8B 4E 04 49 8B C1 85 C0 89 4E 04 "
    "7F 09 8B 06 6A 01 8B CE FF 50 0C 8B 4C 24 20 5E 5B 64 89 0D 00 00 00 00 83 C4 24 C3";
const char kItemListRemoveCode[] = // zCListSort<oCItem>::Remove
    "8B 41 08 85 C0 56 74 4A 8B 54 24 08 8D 64 24 00 39 50 04 74 0D 8B C8 8B 41 08 85 C0 75 F2 5E C2 04 00 "
    "8B 71 08 8B 46 08 89 41 08 C7 46 08 00 00 00 00 8B 4E 08 85 C9 74 0E 6A 01 E8 00 82 F8 FF C7 46 08 00 "
    "00 00 00 56 B9 B4 83 8D 00 E8 3E 52 DE FF 5E C2 04 00";
const char kNodeDelVobCode[] = // what the game calls on a vob list node it takes out (its next is 0: nothing)
    "56 57 8B F9 8B 77 08 85 F6 74 19 8B CE E8 EE FF FF FF 56 B9 B4 83 8D 00 E8 13 52 DE FF C7 47 08 00 00 "
    "00 00 5F 5E C3";
const char kNodeDelNpcCode[] = // the same for an NPC list node (with 1: back to the pool)
    "56 8B F1 8B 4E 08 85 C9 74 0E 6A 01 E8 EF FF FF FF C7 46 08 00 00 00 00 F6 44 24 08 01 74 0B 56 B9 B4 "
    "83 8D 00 E8 46 74 DE FF 8B C6 5E C2 04 00";
const char kReleaseCode[] = "8B 51 04 4A 56 8B F2 85 F6 89 51 04 7F 07 8B 01 6A 01 FF 50 0C 8B C6 5E C3";
const char kCheckInhCode[] = // zCObject::CheckInheritance (as Inherits below)
    "8B 44 24 08 85 C0 74 13 8B 4C 24 04 8D 64 24 00 3B C1 74 0A 8B 40 3C 85 C0 75 F5 33 C0 C3 B8 01 00 00 "
    "00 C3";
const uintptr_t A_ItemListRemove = 0x007813F0, A_NodeDelVob = 0x00781450, A_NodeDelNpc = 0x0077F210,
                A_Obj_Release = 0x0040C310, A_CheckInheritance = 0x00476E30;
// New Balance: Union_ABi.dll's hook of InsertInLists. While Union_ABi loads a world (its byte at +56424F is 1) it puts
// the objects in itself: at the start of the lists, with sets of its own for the presence check. Otherwise its hook
// calls the next function in Union's chain (checked to be the game's code); with no object it returns.
const uint32_t kAbiWlHook = 0x3E5170, kAbiWlFlag = 0x56424F, kAbiWlNull = 0x3E5236, kAbiWlPass = 0x3E529D,
               kAbiWlNext = 0x564BB8;
const char kAbiWlHookCode[] = "55 8B EC 83 EC 10 A1 {55F00C} 33 C5 89 45 FC 89 55 F8 53 8B D9 85 D2 0F 84 A8 00 00 00 "
                              "80 3D {56424F} 00 0F 84 02 01 00 00";
const char kAbiWlNullCode[] = "5B 8B 4D FC 33 CD E8 A1 27 05 00 8B E5 5D C3";
const char kAbiWlPassCode[] = "A1 {564BB8} 8B 40 04 8B 00 FF D0 8B 4D FC 33 CD 5B E8 2E 27 05 00 8B E5 5D C3";

struct LNode { // zCListSort<T>: the head's first field is the compare function, the nodes' is never read
    uint32_t cmp;
    uint8_t* data;
    LNode* next;
};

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
const volatile uint8_t* g_abiWlFlag = nullptr; // New Balance: Union_ABi's byte "I put the objects in myself"
bool g_wlVerify = false;
int g_wlAdded = 0, g_wlFound = 0, g_wlSearched = 0, g_wlWalks = 0, g_wlOdd = 0, g_wlChecked = 0, g_wlMismatch = 0;
int g_wlRemoved = 0, g_wlBuilt = 0, g_wlAdopted = 0, g_wlPredWalks = 0, g_wlTwice = 0, g_wlAbiCalls = 0;
void* (__thiscall* const p_PoolAlloc)(void*) = (void* (__thiscall*)(void*))A_Pool_Alloc;
void(__thiscall* const p_PoolFree)(void*, void*) = (void(__thiscall*)(void*, void*))A_Pool_Free;

// while loading and in the frames right after it, only with the pool (it overwrites the marks when a node goes)
bool WlActive() { return (g_wlLoad > 0 || g_afterFrames > 0) && *(const int*)A_PoolsDisabled == 0; }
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

// the game's compare(a, b) < 0: the 32-bit difference divided (truncating) by the element size
bool WlLess(const uint8_t* a, const uint8_t* b, int32_t sz) { return (int32_t)((uint32_t)a - (uint32_t)b) / sz < 0; }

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

// zCListSort<T>::InsertSort: a node from the pool, put in front of the first element v is less than
void WlInsert(int k, LNode* h, uint8_t* v) {
    WlState* s = WlIndex(k, h);
    const int32_t sz = kWlSize[k];
    const uint32_t x = (uint32_t)v;
    uint32_t lo = x, hi = x;
    if (s) {
        if (s->lo < lo) lo = s->lo;
        if (s->hi > hi) hi = s->hi;
    }
    // with every element noted and v within 2 GB of each other, the game's 32-bit difference is the true one: v is
    // less than exactly the elements from x + sz on
    const bool exact = hi - lo <= 0x7FFFFFFFu && (uint64_t)x + (uint64_t)sz <= 0xFFFFFFFFull;
    LNode* pred = nullptr;
    if (s && s->sorted && exact) {
        // the list increases: the game's walk ends behind the largest element below x + sz (or at the head)
        auto it = s->order.lower_bound(x + (uint32_t)sz);
        while (it != s->order.begin()) {
            auto p = std::prev(it);
            if (WlLive(p->second, h, p->first)) {
                pred = p->second;
                break;
            }
            s->order.erase(p); // a node that went
        }
        if (!pred) pred = h;
        if (pred->next && !WlLess(v, pred->next->data, sz)) { // cannot be: something unknown in the list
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
        for (LNode* c = h->next; c && !WlLess(v, c->data, sz); c = c->next) pred = c;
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
    LNode* n = (LNode*)p_PoolAlloc((void*)A_ListSortPool);
    if (!n) { // no memory: the game's insert (it fails the same way)
        if (s) WlDrop(*s);
        ((void(__thiscall*)(void*, void*))kWlInsertSort[k])(h, v);
        return;
    }
    n->next = nullptr;
    n->data = v;
    n->next = pred->next;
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
        h[k] = *(LNode**)(world + kWlOffset[k]);
        if (!h[k] || h[k]->cmp != (uint32_t)kWlCompare[k]) return false;
    }
    return true;
}

// New Balance, while Union_ABi loads a world: its hook puts the object at the start of each list it is missing from by
// its own sets (one node per list at most). The index notes such a node; anything else changed in a list: that list's
// index is dropped.
void WlAbiInsert(uint8_t* world, uint8_t* vob) {
    LNode* h[3] = {};
    LNode* first[3] = {};
    const bool ok = WlActive() && WlHeads(world, h);
    if (ok)
        for (int k = 0; k < 3; k++) first[k] = h[k]->next;
    o_InsertInLists(world, vob);
    g_wlAbiCalls++;
    if (!ok) {
        if (WlActive()) WlForgetAll(false); // read again next time
        return;
    }
    for (int k = 0; k < 3; k++) {
        WlState& s = g_wl[k];
        LNode* n = h[k]->next;
        if (!s.known || s.head != h[k] || n == first[k]) continue; // no index yet (read in when needed), or nothing new
        const uint32_t x = n ? (uint32_t)n->data : 0;
        if (!n || n->next != first[k] || !x || WlFind(s, h[k], x)) { // not one new node in front, or the object twice
            if (x && n && n->next == first[k]) g_wlTwice++;
            WlDrop(s);
            continue;
        }
        WlNote(s, h[k], n, h[k], x);
        g_wlAdopted++;
        if (s.sorted) {
            if (!first[k] || x < (uint32_t)first[k]->data)
                s.order[x] = n;
            else
                WlUnsort(s);
        }
    }
}

// oCWorld::InsertInLists, step by step as the game (the same class queries, the same reference counts)
void __fastcall h_InsertInLists(uint8_t* world, uint8_t* vob) {
    if (g_abiWlFlag && *g_abiWlFlag) { // New Balance: Union_ABi puts the objects in itself (it loads a world)
        WlAbiInsert(world, vob);
        return;
    }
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

// the inline division against the game's compare function (pure arithmetic on the two arguments)
bool WlCompareSame(int k) {
    int(__cdecl* f)(uint32_t, uint32_t) = (int(__cdecl*)(uint32_t, uint32_t))kWlCompare[k];
    const int32_t sz = kWlSize[k];
    const int32_t edge[] = {0, 1, -1, sz, -sz, sz - 1, 1 - sz, sz + 1, -sz - 1, 2 * sz, -2 * sz, 0x7FFFFFFF,
                            (int32_t)0x80000000, (int32_t)0x80000001, 0x7FFFFFFE};
    for (int32_t d : edge)
        if (f((uint32_t)d, 0) != d / sz || f(0x10000000u, 0x10000000u - (uint32_t)d) != d / sz) return false;
    uint32_t r = 0x2545F491u;
    for (int i = 0; i < 20000; i++) {
        r = r * 1664525u + 1013904223u;
        const uint32_t a = r;
        r = r * 1664525u + 1013904223u;
        const uint32_t b = (i & 1) ? r : a - (r & 0xFFFFu) + 0x8000u; // also many small differences
        if (f(a, b) != (int32_t)(a - b) / sz) return false;
    }
    return true;
}

// ---------------------------------------------------------------- 9. dialogue infos sorted once
typedef void* (__thiscall* infoctor_t)(void*, void*);
typedef int (__cdecl* infocmp_t)(void*, void*);
infoctor_t o_InfoMgrCtor = nullptr;
infocmp_t o_CompareInfos = nullptr;
const uintptr_t A_InfoMgr_Ctor = 0x007023F0, A_CompareInfos = 0x007026F0;
const uint32_t kInfoCtorLen = 0x2F3, kInfoCtorFnv = 0x1FBA58CF; // the whole constructor as in Gothic 2.6
const char kCompareInfosCode[] = // oCInfoManager::CompareInfos: the infos' numbers (+0x20), 0 if one is missing
    "8B 44 24 04 85 C0 74 23 8B 4C 24 08 85 C9 74 1B 8B 40 20 8B 49 20 3B C1 7E 06 B8 01 00 00 00 C3 33 D2 3B C1 "
    "0F 94 C2 4A 8B C2 C3 33 C0 C3";
const uintptr_t RET_InfoCtor_Compare = 0x00702575; // the constructor's call of its list's compare function
bool g_infoFront = false, g_infoVerify = false;
DWORD g_infoTid = 0;
std::vector<void*> g_infoNew; // in the constructor: each info that was put in front, in this order
int g_infoRuns = 0, g_infoSorted = 0, g_infoChecked = 0, g_infoMismatch = 0, g_infoOdd = 0;

int __cdecl h_CompareInfos(void* a, void* b) {
    if (g_infoFront && (uintptr_t)_ReturnAddress() == RET_InfoCtor_Compare && GetCurrentThreadId() == g_infoTid) {
        g_infoNew.push_back(a); // the info being put into the list: in front for now, sorted afterwards
        return -1;
    }
    return o_CompareInfos(a, b);
}

// the game's insertion, step by step: each node in front of the first one whose info the game's compare function puts
// its info before (nodes in the order they were created)
void InfoGameOrder(const std::vector<LNode*>& created, std::vector<LNode*>& order) {
    order.clear();
    order.reserve(created.size());
    for (LNode* x : created) {
        size_t j = 0;
        while (j < order.size() && o_CompareInfos(x->data, order[j]->data) >= 0) j++;
        order.insert(order.begin() + j, x);
    }
}

void* __fastcall h_InfoMgrCtor(uint8_t* self, void*, void* parser) {
    if (g_infoFront) { // built while another one is built (does not happen): entirely as the game
        g_infoFront = false;
        void* r = o_InfoMgrCtor(self, parser);
        g_infoFront = true;
        return r;
    }
    g_infoNew.clear();
    g_infoTid = GetCurrentThreadId();
    g_infoFront = true;
    void* r = o_InfoMgrCtor(self, parser);
    g_infoFront = false;
    LNode* head = (LNode*)(self + 4); // the list (zCListSort<oCInfo>) lies in the manager: compare +4, next +0xC
    std::vector<LNode*> nodes;
    for (LNode* n = head->next; n; n = n->next) nodes.push_back(n);
    // The first info went into the empty list without a comparison, every further one through h_CompareInfos, in
    // front: the list must hold them newest first - the last node the first info, the others as h_CompareInfos saw
    // them come.
    bool known = nodes.size() == g_infoNew.size() + 1;
    for (size_t i = 1; known && i < nodes.size(); i++)
        known = nodes[nodes.size() - 1 - i]->data == g_infoNew[i - 1];
    g_infoNew.clear();
    if (nodes.size() < 2) return r; // nothing was compared: as the game's
    if (!known) { // cannot happen with the checked constructor: the order of creation is not known, left as it is
        g_infoOdd++;
        return r;
    }
    std::reverse(nodes.begin(), nodes.end()); // the order of creation (node k holds the k-th info created)
    std::vector<LNode*> order = nodes;
    bool missing = false;
    for (LNode* x : nodes) missing |= x->data == nullptr;
    if (missing) InfoGameOrder(nodes, order); // "equal" to a missing info is no order: the game's way, step by step
    else
        std::stable_sort(order.begin(), order.end(),
                         [](const LNode* a, const LNode* b) { return o_CompareInfos(a->data, b->data) < 0; });
    if (g_infoVerify) { // test runs: the game's insertion sort must give exactly this order
        std::vector<LNode*> game;
        InfoGameOrder(nodes, game);
        g_infoChecked += (int)game.size();
        for (size_t i = 0; i < game.size(); i++)
            if (game[i] != order[i]) g_infoMismatch++;
    }
    LNode* prev = head; // the same nodes, linked in that order
    for (LNode* n : order) {
        prev->next = n;
        prev = n;
    }
    prev->next = nullptr;
    g_infoRuns++;
    g_infoSorted += (int)order.size();
    return r;
}

// ---------------------------------------------------------------- 10. script variables that point to a removed object
typedef void(__thiscall* resetrefs_t)(void*, void*, void*);
resetrefs_t o_ResetVarRefs = nullptr;
const uintptr_t A_Par_ResetVarRefs = 0x00796BC0, A_ST_GetSymbolInt = 0x007A3EE0, A_Sym_GetInstanceAdr = 0x007A1DC0,
                A_Sym_SetOffset = 0x007A2F20;
const char kResetVarRefsCode[] = // zCParser::ResetWithVarReferenceList(zCArray<int>&, void*) as in Gothic 2.6
    "56 57 8B 7C 24 0C 8B 47 08 33 F6 85 C0 7E 6B 53 55 8B 6C 24 18 8D 59 10 8B 07 8B 04 B0 50 8B CB E8 FB D2 00 00 "
    "85 C0 74 47 8B 48 20 81 E1 00 F0 00 00 81 F9 00 70 00 00 75 36 8B C8 E8 BF B1 00 00 3B C5 75 2B 8B 17 8B 04 B2 "
    "50 8B CB E8 CE D2 00 00 85 C0 74 1A 8B 48 20 81 E1 00 F0 00 00 81 F9 00 70 00 00 75 09 6A 00 8B C8 E8 F0 C2 00 "
    "00 8B 47 08 46 3B F0 7C A0 5D 5B 5F 5E C2 08 00";
const char kGetSymbolIntCode[] = // zCPar_SymbolTable::GetSymbol(int): index in range? table[index] : 0
    "8B 44 24 04 85 C0 7C 0E 3B 41 10 7D 09 8B 49 08 8B 04 81 C2 04 00 33 C0 C2 04 00";
const char kGetInstanceAdrCode[] = "8B 41 1C C3";                // zCPar_Symbol::GetInstanceAdr: return offset (+0x1C)
const char kSetOffsetCode[] = "8B 44 24 04 89 41 1C C2 04 00"; // zCPar_Symbol::SetOffset: offset = value
bool g_rvOn = false, g_rvVerify = false;
int g_rvCalls = 0, g_rvReset = 0, g_rvChecked = 0, g_rvMismatch = 0;
int64_t g_rvEntries = 0;

// the game's three helper functions are exactly the known ones (also checked again once the game runs: a mod loaded
// later could hook one of them, its hook would then be skipped by the loop below)
bool RvHelpersSame() {
    return CodeIs((const uint8_t*)A_ST_GetSymbolInt, kGetSymbolIntCode) &&
           CodeIs((const uint8_t*)A_Sym_GetInstanceAdr, kGetInstanceAdrCode) &&
           CodeIs((const uint8_t*)A_Sym_SetOffset, kSetOffsetCode);
}

// once the game runs and before every load: a helper changed meanwhile -> from then on always the game's own loop
void RvCheckHelpers() {
    if (!g_rvOn || RvHelpersSame()) return;
    g_rvOn = false;
    Log("script variables: other code in the symbol functions now (another mod?) - from now on the game's own loop");
}

void __fastcall h_ResetVarRefs(uint8_t* parser, void*, const uint8_t* arr, void* obj) {
    if (!g_rvOn || !parser || !arr) {
        o_ResetVarRefs(parser, (void*)arr, obj);
        return;
    }
    // zCArray<int>: entries +0, count +8. The parser's symbol table at +0x10: symbols +8, count +0x10. A symbol:
    // offset (the instance it points to) +0x1C, flags +0x20 (bits 12-15: type, 7 = instance).
    const int32_t* idx = *(const int32_t* const*)arr;
    const int n = *(const int*)(arr + 8);
    uint8_t* const* syms = *(uint8_t* const* const*)(parser + 0x18);
    const int count = *(const int*)(parser + 0x20);
    std::vector<uint8_t*> expect, done;
    if (g_rvVerify) { // test runs: which symbols the game's own functions find, before anything is changed
        void* tbl = parser + 0x10;
        for (int i = 0; i < n; i++) {
            uint8_t* s = ((uint8_t*(__thiscall*)(void*, int))A_ST_GetSymbolInt)(tbl, idx[i]);
            if (s && (*(const uint32_t*)(s + 0x20) & 0xF000) == 0x7000 &&
                ((void*(__thiscall*)(void*))A_Sym_GetInstanceAdr)(s) == obj)
                expect.push_back(s);
        }
    }
    for (int i = 0; i < n; i++) {
        if (i + 8 < n) { // the symbols a few entries ahead are fetched meanwhile (reading only)
            const int k = idx[i + 8];
            if (k >= 0 && k < count) _mm_prefetch((const char*)syms[k] + 0x1C, _MM_HINT_T0);
        }
        const int k = idx[i];
        if (k < 0 || k >= count) continue;
        uint8_t* s = syms[k];
        if (!s || (*(const uint32_t*)(s + 0x20) & 0xF000) != 0x7000 || *(void* const*)(s + 0x1C) != obj) continue;
        *(int*)(s + 0x1C) = 0; // SetOffset(0)
        g_rvReset++;
        if (g_rvVerify) done.push_back(s);
    }
    g_rvCalls++;
    if (n > 0) g_rvEntries += n;
    if (g_rvVerify) {
        g_rvChecked++;
        if (expect != done) g_rvMismatch++;
    }
}

// ---------------------------------------------------------------- 11. animations by name
typedef int(__fastcall* searchani_t)(const void*, const void*);
searchani_t o_SearchAniIndex = nullptr;
const uintptr_t A_MP_SearchAniIndex = 0x00589FC0, A_SAI_NullStr = 0x0058A00D; // mov edi, offset _Nullstr (operand)
const char kSearchAniIndexCode[] = // zCModelPrototype::SearchAniIndex(zSTRING const&) as in Gothic 2.6 (fastcall)
    "83 EC 10 8B 41 50 85 C0 53 55 56 8B F2 57 89 74 24 1C 0F 8E A3 00 00 00 8B 49 48 48 C7 44 24 14 00 00 00 00 89 "
    "44 24 10 89 4C 24 18 99 2B C2 8B 54 24 18 D1 F8 8B 0C 82 83 C1 24 74 05 83 C1 04 EB 02 33 C9 8B 69 08 8B 49 04 "
    "85 C9 BF B0 E8 82 00 74 02 8B F9 8B 5E 0C 3B DD 8B CB 72 02 8B CD 8B 76 08 33 D2 F3 A6 74 05 1B D2 83 DA FF 85 "
    "D2 75 10 3B DD 73 05 83 CA FF EB 07 33 D2 3B DD 0F 95 C2 8B 4C 24 10 3B 4C 24 14 7E 2B 85 D2 7E 0F 8B 74 24 1C "
    "40 8B D1 89 44 24 14 03 C2 EB 8D 7D 1D 8B 74 24 1C 48 89 44 24 10 8B D0 8B 44 24 14 03 C2 E9 75 FF FF FF 85 D2 "
    "74 03 83 C8 FF 5F 5E 5D 5B 83 C4 10 C3";
const uint8_t* g_saEmpty = nullptr; // what the game compares with when an animation's name has no text
bool g_saVerify = false;
int g_saCalls = 0, g_saIndexed = 0, g_saBuilt = 0, g_saChecked = 0, g_saMismatch = 0;
int g_loadDepth = 0; // while a savegame or a level loads (the report counts the searches made then)

// the game's search: the same probes in the same order, the same comparison (name: text np, length nl)
int SaSearch(const uint8_t* proto, const uint8_t* np, uint32_t nl) {
    // prototype: animations (array +0x48, count +0x50); animation: its name at +0x24 (text +0x2C, length +0x30)
    const int n = *(const int*)(proto + 0x50);
    if (n <= 0) return -1;
    const uint8_t* const* anis = *(const uint8_t* const* const*)(proto + 0x48);
    int lo = 0, hi = n - 1, mid = hi / 2;
    for (;;) {
        const uint8_t* ani = anis[mid];
        const uint8_t* ap = *(const uint8_t* const*)(ani + 0x2C);
        const uint32_t al = *(const uint32_t*)(ani + 0x30);
        if (!ap) ap = g_saEmpty;
        const uint32_t m = nl < al ? nl : al;
        int c = m ? memcmp(np, ap, m) : 0; // bytes unsigned, as "repe cmpsb"
        if (c) c = c < 0 ? -1 : 1;
        else c = nl < al ? -1 : (nl != al ? 1 : 0);
        if (hi <= lo) return c == 0 ? mid : -1;
        if (c == 0) return mid;
        if (c > 0) lo = mid + 1;
        else hi = mid - 1;
        mid = (lo + hi) / 2; // truncating, as the game's cdq/sub/sar
    }
}

// While a savegame or a level loads: per prototype an index of the names of its animations. The search's answer
// depends only on the names in their places: for a name that is in the array it is what the game's search gives for
// it (computed once, above); for any other name -1 (the game's search answers only with a place of an equal name).
// The index belongs to the array (address, count and four of its entries); anything else: made again - but only after
// as many searches in the same array as a quarter of its animations (an array that grows one animation at a time, as
// while a model's script is read, is searched as the game does: no index made for every step).
struct SaEntry {
    uint32_t hash, off, len;
    int result;
};
struct SaIndex {
    const void* anis = nullptr;
    int n = 0;
    const void* probe[4] = {};
    int seen = 0; // searches since the array was last seen changed
    bool built = false, usable = false;
    uint32_t mask = 0;
    std::vector<uint32_t> slots; // entry + 1, 0 = free
    std::vector<SaEntry> entries;
    std::vector<uint8_t> text; // the names' bytes
};
std::unordered_map<const uint8_t*, SaIndex> g_saIndex; // per prototype, emptied at the start of every load
const uint8_t* g_saLastProto = nullptr;
SaIndex* g_saLast = nullptr;

inline uint32_t SaHash(const uint8_t* p, uint32_t n) {
    uint32_t h = 0x9E3779B9u ^ n;
    for (; n >= 4; p += 4, n -= 4) {
        uint32_t w;
        memcpy(&w, p, 4);
        h = _rotl((h ^ w) * 0x85EBCA6Bu, 13) * 5u + 0xE6546B64u;
    }
    uint32_t w = 0;
    memcpy(&w, p, n);
    h = (h ^ w) * 0xC2B2AE35u;
    return h ^ (h >> 16);
}

inline void SaProbes(const uint8_t* const* anis, int n, const void* out[4]) {
    out[0] = anis[0];
    out[1] = anis[n / 3];
    out[2] = anis[2 * n / 3];
    out[3] = anis[n - 1];
}

void SaBuild(SaIndex& x, const uint8_t* proto, const uint8_t* const* anis, int n) {
    x.built = true;
    g_saBuilt++;
    if (n > 65536) return;
    uint32_t size = 64;
    while (size < (uint32_t)n * 2) size <<= 1;
    x.slots.assign(size, 0);
    x.mask = size - 1;
    x.entries.reserve(n);
    for (int i = 0; i < n; i++) {
        const uint8_t* ani = anis[i];
        const uint8_t* ap = *(const uint8_t* const*)(ani + 0x2C);
        const uint32_t al = *(const uint32_t*)(ani + 0x30);
        if ((!ap && al) || al > 4096) return; // a name the game reads from its empty string: not here
        if (!ap) ap = g_saEmpty;
        const uint32_t h = SaHash(ap, al);
        uint32_t s = h & x.mask;
        bool known = false;
        for (; x.slots[s]; s = (s + 1) & x.mask) {
            const SaEntry& e = x.entries[x.slots[s] - 1];
            if (e.hash == h && e.len == al && (al == 0 || memcmp(&x.text[e.off], ap, al) == 0)) {
                known = true; // the same name twice: one answer
                break;
            }
        }
        if (known) continue;
        SaEntry e = { h, (uint32_t)x.text.size(), al, SaSearch(proto, ap, al) };
        x.text.insert(x.text.end(), ap, ap + al);
        x.entries.push_back(e);
        x.slots[s] = (uint32_t)x.entries.size();
    }
    x.usable = true;
}

// the index of this prototype's array as it is now
SaIndex* SaFor(const uint8_t* proto, const uint8_t* const* anis, int n) {
    const void* pr[4];
    SaProbes(anis, n, pr);
    SaIndex* x = proto == g_saLastProto ? g_saLast : nullptr;
    if (!x) x = &g_saIndex[proto]; // nodes stay where they are
    g_saLastProto = proto;
    g_saLast = x;
    if (x->anis != anis || x->n != n || memcmp(x->probe, pr, sizeof pr) != 0) { // another array: no index (yet)
        x->anis = anis;
        x->n = n;
        memcpy(x->probe, pr, sizeof pr);
        x->seen = 0;
        x->built = x->usable = false;
        x->mask = 0;
        x->slots.clear();
        x->entries.clear();
        x->text.clear();
    }
    if (!x->built && ++x->seen >= std::max(16, n / 4)) SaBuild(*x, proto, anis, n);
    return x;
}

void SaForget() {
    std::unordered_map<const uint8_t*, SaIndex>().swap(g_saIndex);
    g_saLastProto = nullptr;
    g_saLast = nullptr;
}

int __fastcall h_SearchAniIndex(const uint8_t* proto, const uint8_t* name) {
    const uint8_t* np = *(const uint8_t* const*)(name + 8); // zSTRING: text +8, length +0xC
    const uint32_t nl = *(const uint32_t*)(name + 0xC);
    if (!np && nl) return o_SearchAniIndex(proto, name); // as the game (it would read from address 0)
    const int n = *(const int*)(proto + 0x50);
    int r = -2;
    if (g_loadDepth > 0 && n > 0) {
        SaIndex* x = SaFor(proto, *(const uint8_t* const* const*)(proto + 0x48), n);
        if (x->usable) {
            const uint8_t* q = np ? np : (const uint8_t*)"";
            const uint32_t h = SaHash(q, nl);
            r = -1;
            for (uint32_t s = h & x->mask; x->slots[s]; s = (s + 1) & x->mask) {
                const SaEntry& e = x->entries[x->slots[s] - 1];
                if (e.hash == h && e.len == nl && (nl == 0 || memcmp(&x->text[e.off], q, nl) == 0)) {
                    r = e.result;
                    break;
                }
            }
            g_saIndexed++;
        }
    }
    if (r == -2) r = SaSearch(proto, np, nl);
    if (g_loadDepth > 0) g_saCalls++;
    if (g_saVerify) { // test runs: the game's own search must give the same
        g_saChecked++;
        if (o_SearchAniIndex(proto, name) != r) g_saMismatch++;
    }
    return r;
}

// ---------------------------------------------------------------- 12. ray tests against the static world
typedef int(__fastcall* trnh_t)(void*, const float*, const float*, void*, int);
const trnh_t p_TraceRayNearestHit = (trnh_t)0x00621FA0; // zCWorld::TraceRayNearestHit(start, ray, ignoreVob, flags)
const uintptr_t A_RtCalls[3] = { 0x0061AD99, 0x0061ADFA, 0x0061AEA1 }; // zCVob::CalcGroundPoly (2x), CalcWaterVob
const char* const kRtCallNames[3] = { "ground ray test", "ground ray test from the top", "water ray test" };
struct RtFn {
    uintptr_t at;
    uint32_t len, fnv;
    const char* name;
};
// every function a ray test with these flags runs through, whole, as in Gothic 2.6
const RtFn kRtFns[] = {
    { 0x00621FA0, 0x130, 0x1F29216F, "zCWorld::TraceRayNearestHit" },
    { 0x00621B80, 0x2F0, 0x4A3F2F09, "zCWorld::TraceRayNearestHit (vob list)" },
    { 0x00532550, 0x280, 0x04ADE228, "zCBspTree::TraceRay" },
    { 0x005321F0, 0x360, 0xC10F7BFC, "zCBspBase::RayIntersection" },
    { 0x00531D30, 0x310, 0x52DE3180, "zCBspBase::CheckRayAgainstPolysNearestHit" },
    { 0x005B9B20, 0x390, 0x81329F53, "zCPolygon::CheckRayPolyIntersection" },
    { 0x005B9EB0, 0x370, 0x805364D5, "zCPolygon::CheckRayPolyIntersection2Sided" },
    { 0x0053BC20, 0x050, 0x053D9FA0, "zTRayTurboValMap::GetAt" },
    { 0x0053AA00, 0x170, 0x27FAAABD, "zCRayTurboAdmin::CreateRayTurboItem" },
    { 0x0053AFF0, 0x1A0, 0x579D6FFE, "zCRayTurbo::TraverseTree" },
    { 0x00545370, 0x170, 0xBDFFDBD1, "zTBBox3D::IsIntersecting" },
    { 0x0053B550, 0x530, 0xA35ADD20, "zCMeshOctreeNode::Build" },
};
const RtFn kRtCallers[2] = { { 0x0061ACD0, 0x150, 0x8ED8B199, "zCVob::CalcGroundPoly" },
                             { 0x0061AE20, 0x0D0, 0x74D23267, "zCVob::CalcWaterVob" } }; // before the patch
// Union's own System\Union.patch (patch LOW_FPS_NaN_check, without a condition for Gothic 2.6) puts a jump into
// zCBspBase::RayIntersection +0xB2 to a check in a free spot of the exe: a ray part whose end x is a NaN (0xFFC00000 or
// 0x7FC00000) goes on with the node's back side only; else the two moved instructions run and it jumps back. It only
// reads (the ray part's end, no state), so a ray test stays a function of the same ray and static world - allowed, but
// only exactly as Union.patch writes it, and the rest of the function as in Gothic 2.6.
const uintptr_t A_RtNanJump = 0x005322A2, A_RtNanCave = 0x0066E59A;
const char* const kRtNanJump = "E9 F3 C2 13 00 90 90"; // jmp 0066E59A, nop, nop
const uint8_t kRtNanOrig[7] = { 0xD9, 0x45, 0x00, 0x8D, 0x44, 0x8C, 0x20 }; // fld [ebp]; lea eax, [esp+ecx*4+0x20]
const char* const kRtNanCave = "81 3A 00 00 C0 FF 0F 84 F3 3C EC FF 81 3A 00 00 C0 7F 0F 84 E7 3C EC FF " // NaN: 532299
                               "D9 45 00 8D 44 8C 20 E9 EB 3C EC FF"; // the moved instructions, jmp 005322A9

// a function's FNV as in Gothic 2.6; Union.patch's NaN check (exactly as written) counts as the original bytes
uint32_t RtFnv(const RtFn& f, bool* unionNan = nullptr) {
    const uint8_t* p = (const uint8_t*)f.at;
    if (A_RtNanJump >= f.at && A_RtNanJump + sizeof kRtNanOrig <= f.at + f.len &&
        CodeIs((const uint8_t*)A_RtNanJump, kRtNanJump) && CodeIs((const uint8_t*)A_RtNanCave, kRtNanCave)) {
        uint8_t buf[0x600];
        if (f.len > sizeof buf) return 0;
        memcpy(buf, p, f.len);
        memcpy(buf + (A_RtNanJump - f.at), kRtNanOrig, sizeof kRtNanOrig);
        if (unionNan) *unionNan = true;
        return Fnv(buf, f.len);
    }
    return Fnv(p, f.len);
}
// What zCBspTree::TraceRay and the functions below it write with these flags (no vob list, no ray cache). The rest of
// what they write is scratch of the same trace (its stack, the reused polygon list of CheckRayAgainstPolysNearestHit).
uint32_t* const G_RtVobList = (uint32_t*)0x008D7EB8;    // the vob list to fill (0: vobs ignored), 0 afterwards
uint32_t* const G_RtRayCache = (uint32_t*)0x008D7EBC;   // the zCRayCache to use, 0 after every trace
uint32_t* const G_RtNoWater = (uint32_t*)0x008D49E0;    // !(flags & 0x200)
uint32_t* const G_RtNoPortals = (uint32_t*)0x008D4A0C;  // !(flags & 0x40)
uint32_t* const G_RtStatIgnore = (uint32_t*)0x008D4A34; // flags & 0x10
uint32_t* const G_RtNoTransp = (uint32_t*)0x008D4A3C;   // flags & 0x100
uint32_t* const G_RtStatPoly = (uint32_t*)0x008D4998;   // flags & 0x120
uint32_t* const G_RtFlags = (uint32_t*)0x008D7E60;      // flags
uint32_t* const G_RtPoly = (uint32_t*)0x008D7E8C;       // the polygon found (0: none)
uint32_t* const G_RtBox = (uint32_t*)0x008D4A18;        // the ray's box: min x y z, max x y z
uint32_t* const G_RtStart = (uint32_t*)0x008D49B4;      // the ray's start
uint32_t* const G_RtEnd = (uint32_t*)0x008D4950;        // the ray's end (start + ray)
uint32_t* const G_RtCollect = (uint32_t*)0x0089FE94;    // bspCollectCtr: +1 per trace
uint32_t* const G_RtNodes = (uint32_t*)0x008D7E9C;      // RayIntersection calls of the last trace
uint32_t* const G_RtStat = (uint32_t*)0x008D4364;       // zengineStats: ray tests, +1 per trace
uint32_t* const G_RtLeafs = (uint32_t*)0x008D49F0;      // leaves visited, summed up
uint32_t* const G_RtLeafPolys = (uint32_t*)0x008D498C;  // polygons of the leaves tested, summed up
const uint8_t* const G_RtInitTurbo = (const uint8_t*)0x008D4990; // bit 0: zCRayTurboAdmin built (static init)
const uint8_t* const G_RtInitList = (const uint8_t*)0x008D49E8;  // bit 0: CheckRayAgainstPolysNearestHit's list built
const uint32_t* const G_RtCompileLight = (const uint32_t*)0x008D7E98; // g_bIsInCompileLightMode (read)
const int32_t* const G_RtTreshold = (const int32_t*)0x0089FE9C;       // zCRayTurboAdmin::s_iPolyTreshold (read)
const uintptr_t kRtGlobals[] = { 0x008D7EB8, 0x008D7EBC, 0x008D49E0, 0x008D4A0C, 0x008D4A34, 0x008D4A3C, 0x008D4998,
                                 0x008D7E60, 0x008D7E8C, 0x008D4A18, 0x008D4A1C, 0x008D4A20, 0x008D4A24, 0x008D4A28,
                                 0x008D4A2C, 0x008D49B4, 0x008D49B8, 0x008D49BC, 0x008D4950, 0x008D4954, 0x008D4958,
                                 0x0089FE94, 0x008D7E9C, 0x008D4364, 0x008D49F0, 0x008D498C };
const int kRtNumGlobals = sizeof(kRtGlobals) / sizeof(kRtGlobals[0]);

struct RtKey { // the ray: start, direction (bits), flags and the FPU control word it is computed with
    uint32_t start[3], ray[3], flags, cw;
};
inline bool operator==(const RtKey& a, const RtKey& b) { return memcmp(&a, &b, sizeof a) == 0; }
struct RtVal {          // what the game's trace left behind
    uint32_t report[10]; // the world's trace report (+0x38: hit, vob, polygon, intersection, normal, vertex)
    uint32_t end[3], box[6], nodes, leafs, leafPolys;
};
// the stored answers: keys and values in the order they came, found through open addressing (a ray once stored keeps
// its answer, as std::unordered_map::emplace keeps it)
struct RtTable {
    std::vector<RtKey> keys;
    std::vector<RtVal> vals;
    std::vector<uint32_t> slots; // entry + 1, 0 = free
    uint32_t mask = 0;
    size_t size() const { return keys.size(); }
    bool empty() const { return keys.empty(); }
    static uint32_t Hash(const RtKey& k) {
        const uint32_t* w = (const uint32_t*)&k;
        uint32_t h = 0x2545F491u;
        for (int i = 0; i < (int)(sizeof k / 4); i++) {
            uint32_t x = w[i] * 0xCC9E2D51u;
            h = _rotl(h ^ _rotl(x, 15) * 0x1B873593u, 13) * 5u + 0xE6546B64u;
        }
        h ^= h >> 16;
        h *= 0x85EBCA6Bu;
        h ^= h >> 13;
        return h;
    }
    void Clear() {
        std::vector<RtKey>().swap(keys);
        std::vector<RtVal>().swap(vals);
        std::vector<uint32_t>().swap(slots);
        mask = 0;
    }
    void Slots(size_t want) { // a table for 'want' entries, at most half full
        uint32_t size = 1024;
        while (size < want * 2) size <<= 1;
        slots.assign(size, 0);
        mask = size - 1;
        for (uint32_t i = 0; i < (uint32_t)keys.size(); i++) {
            uint32_t s = Hash(keys[i]) & mask;
            while (slots[s]) s = (s + 1) & mask;
            slots[s] = i + 1;
        }
    }
    void Reserve(size_t n) {
        keys.reserve(n);
        vals.reserve(n);
        if (n * 2 > slots.size()) Slots(n);
    }
    const RtVal* Find(const RtKey& k) const {
        if (!mask) return nullptr;
        for (uint32_t s = Hash(k) & mask; slots[s]; s = (s + 1) & mask)
            if (keys[slots[s] - 1] == k) return &vals[slots[s] - 1];
        return nullptr;
    }
    bool Emplace(const RtKey& k, const RtVal& v) {
        if (Find(k)) return false;
        if ((keys.size() + 1) * 2 > slots.size()) Slots(std::max<size_t>(keys.size() + 1, slots.size()));
        keys.push_back(k);
        vals.push_back(v);
        uint32_t s = Hash(k) & mask;
        while (slots[s]) s = (s + 1) & mask;
        slots[s] = (uint32_t)keys.size();
        return true;
    }
};
struct RtId { // the static world the stored answers belong to
    const uint8_t* world;
    const void *root, *mesh, *polys;
    uint32_t numNodes, numLeafs, numPolys;
    int32_t treshold;
};
inline bool operator==(const RtId& a, const RtId& b) { return memcmp(&a, &b, sizeof a) == 0; }
struct RtSnap {
    uint32_t report[10], vobs, g[kRtNumGlobals];
};
enum { RT_IDLE, RT_UNCHECKED, RT_READY, RT_OFF };
RtTable g_rtCache;
const size_t kRtMax = 250000; // answers kept at most (about 140 bytes each)
RtId g_rtId = {};
uint64_t g_rtSig = 0;
bool g_rtOn = false, g_rtKnown = false, g_rtFull = false, g_rtVerify = false, g_rtWalkLogged = false;
int g_rtState = RT_IDLE, g_rtRehash = 0;
DWORD g_rtTid = 0;
int g_rtHits = 0, g_rtTraced = 0, g_rtStored = 0, g_rtOdd = 0, g_rtDropped = 0, g_rtWalks = 0, g_rtPolys = 0;
int g_rtChecked = 0, g_rtMismatch = 0;
double g_rtWalkMs = 0;
const uint8_t* g_rtStack[4096];

inline uint32_t RtFpuCw() {
    uint16_t cw;
    __asm fnstcw cw
    return cw;
}

// The static world's mesh (zCMesh::LoadMSH puts its polygons and vertices into one block each): a polygon or vertex
// is known by its place in the block, the same after a new start of the game (stored answers in a file).
struct RtMesh {
    const uint8_t* polys = nullptr; // +0x50 polygons (0x34 bytes each), +0x34 their number
    const uint8_t* verts = nullptr; // +0x4C vertices (0x14 bytes each), +0x38 their number
    uint32_t numPolys = 0, numVerts = 0;
};
const uint32_t kRtPolySize = 0x34, kRtVertSize = 0x14;
RtMesh RtTakeMesh(const void* meshObj) {
    RtMesh m;
    const uint8_t* mesh = (const uint8_t*)meshObj;
    if (!mesh) return m;
    __try {
        m.polys = *(const uint8_t* const*)(mesh + 0x50);
        m.numPolys = *(const uint32_t*)(mesh + 0x34);
        m.verts = *(const uint8_t* const*)(mesh + 0x4C);
        m.numVerts = *(const uint32_t*)(mesh + 0x38);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        m = RtMesh();
    }
    if (!m.polys || !m.numPolys) m = RtMesh();
    return m;
}
// place in the block, -1: not in it
inline int RtPlace(const uint8_t* block, uint32_t count, uint32_t size, uint32_t p) {
    const uint32_t d = p - (uint32_t)(uintptr_t)block;
    if (!block || p < (uint32_t)(uintptr_t)block || d % size || d / size >= count) return -1;
    return (int)(d / size);
}

// The static world as the ray tests read it, folded into 64 bits: the BSP tree from its root (node: type +0x24, plane
// distance +0x28 on the axis in byte +0x48, children +0x38/+0x3C; leaf: top of its box +0x14, polygons +0x1C/+0x20)
// and every polygon of every leaf (address, plane, number of vertices, portal bits, vertex positions; its material:
// water (group 5) and flag 0x10 at +0x70). false: an unexpected structure (or not readable).
// *stable: the same without any address (children only as there or not, polygons and their vertices by their place in
// the mesh's blocks) - the same world after a new start of the game; 0 if one is not in its block.
// In two steps: the tree is walked here (its nodes, and of every leaf its place, box top and polygon count) and the
// leaves are listed in that order; then their polygons are folded in 64 parts of that list (cut by polygon counts),
// by several threads at once, and the parts are folded in order - the same value with any number of threads. Only
// reads, while the game's thread waits here.
struct RtLanes {
    uint32_t a = 2166136261u, b = 0x6A09E667u, c = 2166136261u, d = 0x3C6EF372u;
    void A(uint32_t v) { // with addresses
        a = (a ^ v) * 16777619u;
        b = _rotl(b + v, 13) * 0x9E3779B1u;
    }
    void S(uint32_t v) { // stable
        c = (c ^ v) * 16777619u;
        d = _rotl(d + v, 13) * 0x9E3779B1u;
    }
    void Both(uint32_t v) {
        A(v);
        S(v);
    }
};
const int kRtParts = 64;
struct RtPart {
    uint32_t from, to; // leaves [from, to)
    RtLanes lanes;
    int polys;
    bool st, ok;
};
struct RtWork {
    const uint8_t* const* leaves;
    RtMesh mesh;
    RtPart part[kRtParts];
    volatile LONG next;
};
RtWork g_rtWork;
std::vector<const uint8_t*> g_rtLeaves;
int g_rtThreads = -1; // helper threads for the fingerprint (by the number of processors)

// the polygons of the leaves of one part
void RtFoldPart(const RtWork& w, RtPart& pt) {
    RtLanes L;
    bool st = w.mesh.polys != nullptr;
    int n = 0;
    pt.ok = false;
    __try {
        for (uint32_t i = pt.from; i < pt.to; i++) {
            const uint8_t* nd = w.leaves[i];
            const int np = *(const int*)(nd + 0x20);
            const uint8_t* const* list = *(const uint8_t* const* const*)(nd + 0x1C);
            for (int j = 0; j < np; j++) {
                const uint8_t* p = list[j];
                const uint32_t* pw = (const uint32_t*)p;
                const uint8_t nv = p[0x30];
                const uint8_t* mat = *(const uint8_t* const*)(p + 0x18);
                L.A((uint32_t)(uintptr_t)p);
                const int place = RtPlace(w.mesh.polys, w.mesh.numPolys, kRtPolySize, (uint32_t)(uintptr_t)p);
                if (place < 0) st = false;
                L.S((uint32_t)place);
                L.Both(pw[2]);
                L.Both(pw[3]);
                L.Both(pw[4]);
                L.Both(pw[5]);
                uint32_t bits = nv | (uint32_t)(p[0x31] & 3) << 8;
                if (mat)
                    bits |= (uint32_t)(*(const int32_t*)(mat + 0x40) == 5) << 10 | (uint32_t)((mat[0x70] & 0x10) != 0) << 11;
                else
                    bits |= 1u << 12;
                L.Both(bits);
                const uint32_t* const* vs = *(const uint32_t* const* const*)p;
                for (int k = 0; k < nv; k++) {
                    const uint32_t* v = vs[k];
                    const int vplace = RtPlace(w.mesh.verts, w.mesh.numVerts, kRtVertSize, (uint32_t)(uintptr_t)v);
                    if (vplace < 0) st = false;
                    L.S((uint32_t)vplace);
                    L.Both(v[0]);
                    L.Both(v[1]);
                    L.Both(v[2]);
                }
            }
            n += np;
        }
        pt.ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        pt.ok = false;
    }
    pt.lanes = L;
    pt.polys = n;
    pt.st = st;
}
void RtFoldParts(RtWork& w) {
    for (;;) {
        const LONG i = InterlockedIncrement(&w.next) - 1;
        if (i >= kRtParts) return;
        RtFoldPart(w, w.part[i]);
    }
}
DWORD WINAPI RtFoldMain(void* arg) {
    RtFoldParts(*(RtWork*)arg);
    return 0;
}

// the tree: nodes folded, leaves listed (false: an unexpected structure or not readable)
bool RtWalkTree(const uint8_t* root, uint32_t maxVisits, RtLanes& L) {
    int sp = 0;
    uint32_t visits = 0;
    __try {
        if (root) g_rtStack[sp++] = root;
        while (sp > 0) {
            const uint8_t* nd = g_rtStack[--sp];
            if (++visits > maxVisits) return false;
            const uint32_t type = *(const uint32_t*)(nd + 0x24);
            L.A((uint32_t)(uintptr_t)nd);
            L.Both(type);
            if (type == 1) {
                const int np = *(const int*)(nd + 0x20);
                const uint8_t* const* list = *(const uint8_t* const* const*)(nd + 0x1C);
                L.Both(*(const uint32_t*)(nd + 0x14));
                L.Both((uint32_t)np);
                if (np < 0 || (np > 0 && !list)) return false;
                if (g_rtLeaves.size() >= g_rtLeaves.capacity()) return false; // reserved for all leaves
                g_rtLeaves.push_back(nd);
            } else {
                const uint8_t* front = *(const uint8_t* const*)(nd + 0x38);
                const uint8_t* back = *(const uint8_t* const*)(nd + 0x3C);
                L.Both(*(const uint32_t*)(nd + 0x28));
                L.Both(nd[0x48]);
                L.A((uint32_t)(uintptr_t)front);
                L.A((uint32_t)(uintptr_t)back);
                L.S((front ? 1 : 0) | (back ? 2 : 0));
                if (sp + 2 > (int)(sizeof g_rtStack / sizeof g_rtStack[0])) return false;
                if (back) g_rtStack[sp++] = back;
                if (front) g_rtStack[sp++] = front;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

bool RtWalk(const uint8_t* root, uint32_t maxVisits, uint64_t* sig, int* polys, const RtMesh& mesh, uint64_t* stable) {
    RtLanes L;
    g_rtLeaves.clear();
    g_rtLeaves.reserve(maxVisits);
    if (!RtWalkTree(root, maxVisits, L)) return false;
    // the parts, cut by polygon counts (the same cut for the same world)
    RtWork& w = g_rtWork;
    w.leaves = g_rtLeaves.data();
    w.mesh = mesh;
    w.next = 0;
    const uint32_t nl = (uint32_t)g_rtLeaves.size();
    uint64_t total = 0;
    for (uint32_t i = 0; i < nl; i++) total += (uint32_t)*(const int*)(g_rtLeaves[i] + 0x20);
    uint64_t sum = 0;
    uint32_t at = 0;
    for (int k = 0; k < kRtParts; k++) {
        RtPart& pt = w.part[k];
        pt.from = at;
        const uint64_t end = total * (uint64_t)(k + 1) / kRtParts;
        while (at < nl && (k == kRtParts - 1 || sum < end)) sum += (uint32_t)*(const int*)(g_rtLeaves[at++] + 0x20);
        pt.to = at;
    }
    if (g_rtThreads < 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        g_rtThreads = std::max(0, std::min(6, (int)si.dwNumberOfProcessors - 1));
    }
    HANDLE th[6];
    int nt = 0;
    for (int i = 0; i < g_rtThreads; i++) {
        th[nt] = CreateThread(nullptr, 0, RtFoldMain, &w, 0, nullptr);
        if (th[nt]) nt++;
    }
    RtFoldParts(w); // this thread too
    if (nt) WaitForMultipleObjects(nt, th, TRUE, INFINITE);
    for (int i = 0; i < nt; i++) CloseHandle(th[i]);
    bool st = mesh.polys != nullptr;
    int n = 0;
    for (int k = 0; k < kRtParts; k++) {
        const RtPart& pt = w.part[k];
        if (!pt.ok) return false;
        L.A(pt.lanes.a);
        L.A(pt.lanes.b);
        L.S(pt.lanes.c);
        L.S(pt.lanes.d);
        L.Both((uint32_t)pt.polys);
        st = st && pt.st;
        n += pt.polys;
    }
    *sig = (uint64_t)L.a << 32 | L.b;
    *stable = st ? ((uint64_t)L.c << 32 | L.d) : 0;
    *polys = n;
    return true;
}

RtId RtTakeId(const uint8_t* world) {
    const uint8_t* tree = world + 0x1AC; // zCBspTree: root +8, mesh +0xC, polygons +0x10, counts +0x1C/+0x20/+0x24
    RtId id = {};
    id.world = world;
    id.root = *(void* const*)(tree + 8);
    id.mesh = *(void* const*)(tree + 0xC);
    id.polys = *(void* const*)(tree + 0x10);
    id.numNodes = *(const uint32_t*)(tree + 0x1C);
    id.numLeafs = *(const uint32_t*)(tree + 0x20);
    id.numPolys = *(const uint32_t*)(tree + 0x24);
    id.treshold = *G_RtTreshold;
    return id;
}

void RtClear() {
    g_rtCache.Clear();
    g_rtKnown = g_rtFull = false;
}

// ---- the answers of earlier game starts: SaveBoost_cache\rays_<world>.bin next to SaveBoost.ini. Used only for the
// static world with the same stable fingerprint, the same counts (tree, mesh), the same ray turbo threshold and the
// same ray test code (with or without Union.patch's NaN check). Polygons and vertices by their place in the mesh's
// blocks; written after a load that added answers, by a background thread (temporary file, then replaced at once).
const char kRtMagic[8] = { 'S', 'B', 'R', 'A', 'Y', 'S', '0', '2' }; // 02: fingerprint folded in 64 parts
const size_t kRtKeepFiles = 4; // worlds kept (about 120 bytes per answer, New Balance's NEWWORLD about 10 MB)
struct RtFileHead {
    char magic[8];
    uint32_t headSize, entrySize, count, nan;
    uint64_t stable, check; // check: over the entries
    uint32_t numNodes, numLeafs, numPolys, meshPolys, meshVerts;
    int32_t treshold;
};
struct RtFileEntry { // report[2]: polygon place + 1 (0: none), report[9]: vertex place + 1 (0: none)
    RtKey k;
    RtVal v;
};
uint64_t g_rtStable = 0; // the stable fingerprint of the static world in g_rtId (0: no file for it)
RtMesh g_rtMesh;
size_t g_rtDiskCount = 0; // answers the file has (read or written)
int g_rtFromDisk = 0;
bool g_rtNan = false; // Union.patch's NaN check is in the ray test
volatile LONG g_rtWriting = 0;

uint64_t RtCheckSum(const uint32_t* w, size_t n) {
    uint32_t a = 2166136261u, b = 0x6A09E667u;
    for (size_t i = 0; i < n; i++) {
        a = (a ^ w[i]) * 16777619u;
        b = _rotl(b + w[i], 13) * 0x9E3779B1u;
    }
    return (uint64_t)a << 32 | b;
}
std::string RtDir() { return g_moduleDir + "SaveBoost_cache\\"; }
std::string RtFile(uint64_t stable) {
    char b[48];
    sprintf_s(b, "rays_%016llX.bin", (unsigned long long)stable);
    return RtDir() + b;
}
RtFileHead RtHead(uint32_t count) {
    RtFileHead h = {};
    memcpy(h.magic, kRtMagic, sizeof h.magic);
    h.headSize = sizeof(RtFileHead);
    h.entrySize = sizeof(RtFileEntry);
    h.count = count;
    h.nan = g_rtNan ? 1 : 0;
    h.stable = g_rtStable;
    h.numNodes = g_rtId.numNodes;
    h.numLeafs = g_rtId.numLeafs;
    h.numPolys = g_rtId.numPolys;
    h.meshPolys = g_rtMesh.numPolys;
    h.meshVerts = g_rtMesh.numVerts;
    h.treshold = g_rtId.treshold;
    return h;
}

// the first ray test of a load with a new static world: the answers of earlier game starts (the cache is empty)
void RtDiskLoad() {
    const std::string path = RtFile(g_rtStable);
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    const int64_t t = NowTicks();
    std::vector<uint8_t> buf;
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart >= (LONGLONG)sizeof(RtFileHead) &&
              size.QuadPart <= (LONGLONG)(sizeof(RtFileHead) + kRtMax * sizeof(RtFileEntry));
    if (ok) {
        buf.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = ReadFile(h, buf.data(), (DWORD)buf.size(), &got, nullptr) && got == buf.size();
    }
    CloseHandle(h);
    RtFileHead hd;
    if (ok) {
        memcpy(&hd, buf.data(), sizeof hd);
        RtFileHead want = RtHead(hd.count);
        want.check = hd.check;
        ok = memcmp(&hd, &want, sizeof hd) == 0 && buf.size() == sizeof hd + (size_t)hd.count * sizeof(RtFileEntry) &&
             RtCheckSum((const uint32_t*)(buf.data() + sizeof hd), hd.count * sizeof(RtFileEntry) / 4) == hd.check;
    }
    if (!ok) {
        Log("static ray tests: %s does not belong to this world or is damaged - not used", path.c_str());
        return;
    }
    const RtFileEntry* e = (const RtFileEntry*)(buf.data() + sizeof hd);
    g_rtCache.Reserve(hd.count);
    for (uint32_t i = 0; i < hd.count; i++) {
        RtVal v = e[i].v;
        const uint32_t pp = v.report[2], vp = v.report[9];
        if (v.report[1] || (pp && pp - 1 >= g_rtMesh.numPolys) || (vp && (vp - 1 >= g_rtMesh.numVerts || !g_rtMesh.verts))) {
            ok = false;
            break;
        }
        v.report[2] = pp ? (uint32_t)(uintptr_t)(g_rtMesh.polys + (pp - 1) * kRtPolySize) : 0;
        v.report[9] = vp ? (uint32_t)(uintptr_t)(g_rtMesh.verts + (vp - 1) * kRtVertSize) : 0;
        g_rtCache.Emplace(e[i].k, v);
    }
    if (!ok) {
        RtClear();
        g_rtKnown = true;
        Log("static ray tests: %s has an answer outside the static world - not used", path.c_str());
        return;
    }
    g_rtDiskCount = g_rtCache.size();
    g_rtFromDisk += (int)g_rtCache.size();
    Log("static ray tests: %u answers read from %s (%.1f ms)", hd.count, path.c_str(), MsSince(t));
}

// keeps the newest files (one per world) and removes what an interrupted write left
void RtTrim(const std::string& dir) {
    std::vector<std::pair<uint64_t, std::string>> files;
    WIN32_FIND_DATAA fd;
    HANDLE f = FindFirstFileA((dir + "rays_*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string name = fd.cFileName;
        if (name.size() > 4 && _stricmp(name.c_str() + name.size() - 4, ".tmp") == 0) {
            DeleteFileA((dir + name).c_str());
            continue;
        }
        files.push_back({ (uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime, name });
    } while (FindNextFileA(f, &fd));
    FindClose(f);
    std::sort(files.begin(), files.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    for (size_t i = kRtKeepFiles; i < files.size(); i++) DeleteFileA((dir + files[i].second).c_str());
}

struct RtWriteJob {
    std::string dir, path;
    std::vector<uint8_t> data;
    uint32_t count = 0;
};
DWORD WINAPI RtWriterMain(void* arg) {
    RtWriteJob* j = (RtWriteJob*)arg;
    CreateDirectoryA(j->dir.c_str(), nullptr);
    const std::string tmp = j->path + ".tmp";
    HANDLE h = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        DWORD w = 0;
        ok = WriteFile(h, j->data.data(), (DWORD)j->data.size(), &w, nullptr) && w == j->data.size();
        ok = CloseHandle(h) && ok;
    }
    ok = ok && MoveFileExA(tmp.c_str(), j->path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) DeleteFileA(tmp.c_str());
    RtTrim(j->dir);
    Log("static ray tests: %u answers %s %s (%.1f MB)", j->count, ok ? "written to" : "could NOT be written to",
        j->path.c_str(), j->data.size() / 1048576.0);
    delete j;
    InterlockedExchange(&g_rtWriting, 0);
    return 0;
}

// after a load: the answers into the file if the load added enough of them (copied here, written by a thread)
void RtDiskSave() {
    if (!g_rtOn || !g_rtKnown || !g_rtStable || g_rtCache.empty() ||
        g_rtCache.size() < g_rtDiskCount + std::max<size_t>(500, g_rtDiskCount / 20))
        return;
    if (InterlockedCompareExchange(&g_rtWriting, 1, 0) != 0) return; // the last file is still being written
    RtWriteJob* j = new RtWriteJob;
    j->dir = RtDir();
    j->path = RtFile(g_rtStable);
    j->data.resize(sizeof(RtFileHead) + g_rtCache.size() * sizeof(RtFileEntry));
    RtFileEntry* e = (RtFileEntry*)(j->data.data() + sizeof(RtFileHead));
    uint32_t n = 0;
    for (size_t i = 0; i < g_rtCache.size(); i++) {
        RtFileEntry x = { g_rtCache.keys[i], g_rtCache.vals[i] };
        const uint32_t p = x.v.report[2], v = x.v.report[9];
        const int pp = p ? RtPlace(g_rtMesh.polys, g_rtMesh.numPolys, kRtPolySize, p) : 0;
        const int vp = v ? RtPlace(g_rtMesh.verts, g_rtMesh.numVerts, kRtVertSize, v) : 0;
        if (x.v.report[1] || pp < 0 || vp < 0) continue; // not in the blocks: only for this game start
        x.v.report[2] = p ? (uint32_t)pp + 1 : 0;
        x.v.report[9] = v ? (uint32_t)vp + 1 : 0;
        e[n++] = x;
    }
    j->data.resize(sizeof(RtFileHead) + n * sizeof(RtFileEntry));
    RtFileHead hd = RtHead(n);
    hd.check = RtCheckSum((const uint32_t*)(j->data.data() + sizeof hd), n * sizeof(RtFileEntry) / 4);
    memcpy(j->data.data(), &hd, sizeof hd);
    j->count = n;
    g_rtDiskCount = g_rtCache.size();
    HANDLE th = CreateThread(nullptr, 0, RtWriterMain, j, 0, nullptr);
    if (th) {
        SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
        CloseHandle(th);
    } else {
        delete j;
        InterlockedExchange(&g_rtWriting, 0);
    }
}

// The first ray test of a load (and again if the static world was exchanged meanwhile): the stored answers are used
// only if the static world is the one they were stored with; otherwise they are dropped and this load stores new ones.
bool RtReady(const uint8_t* world) {
    const RtId id = RtTakeId(world);
    if (g_rtState == RT_READY) {
        if (id == g_rtId) return true;
        if (++g_rtRehash > 2) {
            g_rtState = RT_OFF;
            return false;
        }
    } else if (g_rtState != RT_UNCHECKED) {
        return false;
    }
    uint64_t sig = 0, stable = 0;
    int polys = 0;
    const int64_t t = NowTicks();
    const RtMesh mesh = RtTakeMesh(id.mesh);
    const bool ok = id.root && RtWalk((const uint8_t*)id.root, (id.numNodes + id.numLeafs) * 2 + 1024, &sig, &polys,
                                      mesh, &stable);
    g_rtWalkMs += MsSince(t);
    g_rtWalks++;
    g_rtPolys = polys;
    if (!ok) {
        g_rtDropped += (int)g_rtCache.size();
        RtClear();
        g_rtState = RT_OFF;
        if (!g_rtWalkLogged) Log("static ray tests: the static world has an unexpected structure - the game's own tests");
        g_rtWalkLogged = true;
        return false;
    }
    if (!g_rtKnown || sig != g_rtSig || !(id == g_rtId)) {
        g_rtDropped += (int)g_rtCache.size();
        RtClear();
        g_rtSig = sig;
        g_rtId = id;
        g_rtKnown = true;
        g_rtStable = stable;
        g_rtMesh = mesh;
        g_rtDiskCount = 0;
        if (stable) RtDiskLoad();
    }
    g_rtState = RT_READY;
    return true;
}

// a stored answer: everything the game's trace leaves behind, the counters moved on as far as it moves them
int RtApply(uint8_t* world, const RtKey& k, const RtVal& v) {
    const uint32_t f = k.flags;
    *(uint32_t*)(world + 0xA8) = 0; // found vobs
    memcpy(world + 0x38, v.report, sizeof v.report);
    *G_RtVobList = 0;
    *G_RtRayCache = 0;
    *G_RtNoWater = (~f >> 9) & 1;
    *G_RtNoPortals = (~f >> 6) & 1;
    *G_RtStatIgnore = f & 0x10;
    *G_RtNoTransp = f & 0x100;
    *G_RtStatPoly = f & 0x120;
    *G_RtFlags = f;
    *G_RtPoly = v.report[2];
    memcpy(G_RtBox, v.box, sizeof v.box);
    memcpy(G_RtStart, k.start, sizeof k.start);
    memcpy(G_RtEnd, v.end, sizeof v.end);
    *G_RtCollect += 1;
    *G_RtStat += 1;
    *G_RtNodes = v.nodes;
    *G_RtLeafs += v.leafs;
    *G_RtLeafPolys += v.leafPolys;
    return (int)v.report[0];
}

// the game traces; its answer is stored if it left exactly what RtApply writes
int RtRecord(uint8_t* world, const float* start, const float* ray, int flags, const RtKey& k) {
    const uint32_t c0 = *G_RtCollect, s0 = *G_RtStat, l0 = *G_RtLeafs, p0 = *G_RtLeafPolys;
    const int r = p_TraceRayNearestHit(world, start, ray, nullptr, flags);
    g_rtTraced++;
    if (g_rtFull) return r;
    RtVal v;
    memcpy(v.report, world + 0x38, sizeof v.report);
    memcpy(v.end, G_RtEnd, sizeof v.end);
    memcpy(v.box, G_RtBox, sizeof v.box);
    v.nodes = *G_RtNodes;
    v.leafs = *G_RtLeafs - l0;
    v.leafPolys = *G_RtLeafPolys - p0;
    const uint32_t f = (uint32_t)flags;
    const bool same = (uint32_t)r == v.report[0] && v.report[1] == 0 && *(const uint32_t*)(world + 0xA8) == 0 &&
                      *G_RtVobList == 0 && *G_RtRayCache == 0 && *G_RtNoWater == ((~f >> 9) & 1) &&
                      *G_RtNoPortals == ((~f >> 6) & 1) && *G_RtStatIgnore == (f & 0x10) &&
                      *G_RtNoTransp == (f & 0x100) && *G_RtStatPoly == (f & 0x120) && *G_RtFlags == f &&
                      *G_RtPoly == v.report[2] && memcmp(G_RtStart, k.start, sizeof k.start) == 0 &&
                      *G_RtCollect - c0 == 1 && *G_RtStat - s0 == 1;
    if (!same) {
        g_rtOdd++;
        return r;
    }
    if (g_rtCache.size() >= kRtMax) {
        g_rtFull = true;
        return r;
    }
    g_rtCache.Emplace(k, v);
    g_rtStored++;
    return r;
}

void RtTake(RtSnap& s, const uint8_t* world) {
    memcpy(s.report, world + 0x38, sizeof s.report);
    s.vobs = *(const uint32_t*)(world + 0xA8);
    for (int i = 0; i < kRtNumGlobals; i++) s.g[i] = *(const uint32_t*)kRtGlobals[i];
}
void RtPut(const RtSnap& s, uint8_t* world) {
    memcpy(world + 0x38, s.report, sizeof s.report);
    *(uint32_t*)(world + 0xA8) = s.vobs;
    for (int i = 0; i < kRtNumGlobals; i++) *(uint32_t*)kRtGlobals[i] = s.g[i];
}

// test runs: the stored answer is applied, everything put back, then the game traces the same ray from the same state;
// the answer, the world's report and every global the trace writes must be the same
int RtCheck(uint8_t* world, const float* start, const float* ray, int flags, const RtKey& k, const RtVal& v) {
    RtSnap before, mine, game;
    RtTake(before, world);
    const int r1 = RtApply(world, k, v);
    RtTake(mine, world);
    RtPut(before, world);
    const int r2 = p_TraceRayNearestHit(world, start, ray, nullptr, flags);
    RtTake(game, world);
    g_rtChecked++;
    g_rtTraced++;
    if (r1 != r2 || memcmp(&mine, &game, sizeof mine) != 0) {
        if (g_rtMismatch < 5) {
            int at = -1;
            for (int i = 0; i < (int)(sizeof mine / 4) && at < 0; i++)
                if (((const uint32_t*)&mine)[i] != ((const uint32_t*)&game)[i]) at = i;
            Log("static ray test check: flags %X, answer %d / game %d, first difference at dword %d: %08X / game %08X",
                flags, r1, r2, at, at >= 0 ? ((const uint32_t*)&mine)[at] : 0, at >= 0 ? ((const uint32_t*)&game)[at] : 0);
        }
        g_rtMismatch++;
    }
    return r2;
}

// called instead of zCWorld::TraceRayNearestHit from zCVob::CalcGroundPoly and zCVob::CalcWaterVob
int __fastcall h_RtTrace(uint8_t* world, const float* start, const float* ray, void* ignoreVob, int flags) {
    if (!g_rtOn || g_loadDepth <= 0 || ignoreVob || !world || (flags != 0x422 && flags != 0x22 && flags != 0x222) ||
        *(const uint32_t*)(world + 0xC0) != 0 || *G_RtRayCache != 0 || *G_RtCompileLight != 0 ||
        !(*G_RtInitTurbo & 1) || !(*G_RtInitList & 1) || GetCurrentThreadId() != g_rtTid || !RtReady(world))
        return p_TraceRayNearestHit(world, start, ray, ignoreVob, flags);
    RtKey k;
    memcpy(k.start, start, sizeof k.start);
    memcpy(k.ray, ray, sizeof k.ray);
    k.flags = (uint32_t)flags;
    k.cw = RtFpuCw();
    const RtVal* v = g_rtCache.Find(k);
    if (!v) return RtRecord(world, start, ray, flags, k);
    if (g_rtVerify) return RtCheck(world, start, ray, flags, k, *v);
    g_rtHits++;
    return RtApply(world, k, *v);
}

// the functions on the way are still the game's (another mod could have hooked one since)
const RtFn* RtChanged() {
    for (const RtFn& f : kRtFns)
        if (RtFnv(f) != f.fnv) return &f;
    return nullptr;
}
std::string RtWhere(const RtFn& f) { return std::string(f.name) + " (" + ExeDiff(f.at, f.len) + ")"; }
// every function on the way (and the two callers, before the patch) that is not as expected, for the log
std::string RtAllChanged(bool* unionNan) {
    std::string r;
    for (const RtFn& f : kRtFns)
        if (RtFnv(f, unionNan) != f.fnv) r += (r.empty() ? "" : "; ") + RtWhere(f);
    for (const RtFn& f : kRtCallers)
        if (Fnv((const uint8_t*)f.at, f.len) != f.fnv) r += (r.empty() ? "" : "; ") + RtWhere(f);
    return r;
}

void RtLoadBegin() {
    g_rtState = RT_IDLE;
    if (!g_rtOn) return;
    if (const RtFn* f = RtChanged()) {
        g_rtOn = false;
        RtClear();
        Log("static ray tests: other code in %s now (another mod?) - from now on the game's own tests",
            RtWhere(*f).c_str());
        return;
    }
    g_rtTid = GetCurrentThreadId();
    g_rtRehash = 0;
    g_rtState = RT_UNCHECKED;
}

// ---------------------------------------------------------------- 13. skipping chunks of ASCII archives
typedef void(__fastcall* skipchunk_t)(uint8_t*, int);
skipchunk_t o_SkipChunk = nullptr;
const uintptr_t A_Arc_SkipChunk = 0x00526E00;  // zCArchiverGeneric::SkipChunk(int removeFromStack), fastcall
const uintptr_t A_Arc_RestoreEOL = 0x00525300; // zCArchiverGeneric::RestoreStringEOL(zSTRING&): reads its lines
const uintptr_t A_ArcGen_Vtbl = 0x008319DC;    // zCArchiverGeneric's table: +0x144 SkipChunk, +0x15C RestoreStringEOL
const uint32_t kSkipChunkLen = 0x1F3, kSkipChunkFnv = 0xEB102752;  // both whole, up to their ret
const uint32_t kRestoreEolLen = 0x3D2, kRestoreEolFnv = 0x5AE5292C;
// zCArchiverGeneric: +0x24 reads from a buffer (else from the file at +0x2C), +0x3C binary mode, +0x4C chunks on its
// stack, +0xB0 set by SkipChunk when it read more than one line
const uint32_t AK_FromBuffer = 0x24, AK_File = 0x2C, AK_Binary = 0x3C, AK_Chunks = 0x4C, AK_Skipped = 0xB0;
const uintptr_t A_AkSpaceChar = 0x00526EA7; // SkipChunk: mov eax, offset spaceChar (operand)
const long kAkBlock = 1L << 20, kAkFirst = 512; // the largest block, the first one
uint8_t* g_akBuf = nullptr;
bool g_akOn = false, g_akVerify = false;
DWORD g_akTid = 0; // the thread that loads
int g_akSkips = 0, g_akLeft = 0, g_akChecked = 0, g_akMismatch = 0;
int64_t g_akLines = 0, g_akBytes = 0;
double g_akMs = 0;
void __fastcall h_RestoreEol(uint8_t* arc, eng::zSTRING* s); // part 24: reads its lines as the game's
// RestoreStringEOL in the table: the game's own or part 24's (which reads exactly the same lines)
bool AkEolSame() {
    const void* e = ((void* const*)A_ArcGen_Vtbl)[0x15C / 4];
    return e == (void*)A_Arc_RestoreEOL || e == (void*)&h_RestoreEol;
}

typedef long(__thiscall* zf_read_t)(void*, void*, long);
typedef int(__thiscall* zf_seek_t)(void*, long);
typedef long(__thiscall* zf_pos_t)(void*);
// the file's own functions, as the game's code calls them
long ZfRead(void* f, void* d, long n) { return ((zf_read_t)(*(void***)f)[eng::VT_F_ReadBuf / 4])(f, d, n); }
int ZfSeek(void* f, long p) { return ((zf_seek_t)(*(void***)f)[eng::VT_F_Seek / 4])(f, p); }
long ZfPos(void* f) { return ((zf_pos_t)(*(void***)f)[eng::VT_F_Pos / 4])(f); }

struct AkScan {
    bool ok = false;
    uint32_t len = 0;  // bytes from the start up to and with the line end that closes the chunk
    int64_t lines = 0; // the lines the game would read (RestoreStringEOL calls)
};
// Reads on from the file's position as SkipChunk does with RestoreStringEOL: a line ends at '\r' or '\n' (read with it),
// its tabs are dropped; a line starting with "[" closes a chunk if its second character is ']' (a line of one character
// compares what zSTRING's operator[] gives outside the string, the game's spaceChar), else it opens one. Ends behind the
// line that closes the skipped chunk. A zero byte (the game's line strings end there) or the end of the file before
// that: not ok, the game skips.
AkScan AkScanFile(void* f, uint8_t sp) {
    AkScan s;
    int level = 1, cnt = 0;
    uint8_t first = 0, second = 0;
    uint32_t base = 0;
    long want = kAkFirst; // most chunks are short: the blocks grow from 512 bytes by 8 up to 1 MB
    for (;;) {
        const long got = ZfRead(f, g_akBuf, want);
        if (got <= 0) return s;
        const uint8_t* b = g_akBuf;
        for (long i = 0; i < got; i++) {
            const uint8_t c = b[i];
            if (c == '\n' || c == '\r') {
                s.lines++;
                if (cnt > 0 && first == '[') level += (cnt > 1 ? second : sp) == ']' ? -1 : 1;
                cnt = 0;
                if (level <= 0) {
                    s.ok = true;
                    s.len = base + (uint32_t)i + 1;
                    return s;
                }
            } else if (c == 0) {
                return s;
            } else if (c != '\t' && cnt < 2) {
                if (cnt++ == 0) first = c;
                else second = c;
            }
        }
        base += (uint32_t)got;
        if (got < want) return s; // the end of the file
        want = std::min(want * 8, kAkBlock);
    }
}

void __fastcall h_SkipChunk(uint8_t* arc, int remove) {
    void* f = arc ? *(void**)(arc + AK_File) : nullptr;
    if (!g_akOn || g_loadDepth <= 0 || GetCurrentThreadId() != g_akTid || !arc ||
        *(void**)arc != (void*)A_ArcGen_Vtbl || !AkEolSame() ||
        *(const int*)(arc + AK_Chunks) <= 0 || *(const int*)(arc + AK_Binary) != 0 ||
        *(const int*)(arc + AK_FromBuffer) != 0 || !f ||
        (*(void**)f != (void*)eng::A_zFILE_VDFS_vtbl && !ReadMemIsFile(f)) ||
        eng::Field<uint8_t>(f, eng::F_vdfEof) != 0 || eng::Field<long>(f, eng::F_vdfHandle) < 0) {
        o_SkipChunk(arc, remove);
        return;
    }
    if (!g_akBuf) g_akBuf = (uint8_t*)VirtualAlloc(nullptr, kAkBlock, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_akBuf) {
        o_SkipChunk(arc, remove);
        return;
    }
    const int64_t t = NowTicks();
    const long res0 = eng::Field<long>(f, eng::F_vdfResult);
    const uint8_t eof0 = 0;
    const long p0 = ZfPos(f);
    const AkScan s = p0 >= 0 ? AkScanFile(f, **(const uint8_t* const*)A_AkSpaceChar) : AkScan();
    bool back = !s.ok || g_akVerify;
    if (!back) { // behind the closing line, the fields as the game's last one-byte read leaves them
        ZfSeek(f, p0 + (long)s.len);
        back = eng::Field<long>(f, eng::F_vdfResult) < 0;
    }
    if (back) { // to where the game starts its skip, as before
        if (p0 >= 0) ZfSeek(f, p0);
        eng::SetField<long>(f, eng::F_vdfResult, res0);
        eng::SetField<uint8_t>(f, eng::F_vdfEof, eof0);
        if (!s.ok || !g_akVerify) {
            g_akLeft++;
            o_SkipChunk(arc, remove);
            return;
        }
        // test runs: the game's own skip from the same place, then compare
        const int skipped0 = *(const int*)(arc + AK_Skipped), chunks0 = *(const int*)(arc + AK_Chunks);
        o_SkipChunk(arc, remove);
        const long res1 = eng::Field<long>(f, eng::F_vdfResult);
        const uint8_t eof1 = eng::Field<uint8_t>(f, eng::F_vdfEof);
        const long p1 = ZfPos(f);
        eng::SetField<long>(f, eng::F_vdfResult, res1);
        g_akChecked++;
        if (p1 != p0 + (long)s.len || res1 != 1 || eof1 != eof0 ||
            *(const int*)(arc + AK_Skipped) != (s.lines > 1 ? 1 : skipped0) ||
            *(const int*)(arc + AK_Chunks) != chunks0 - (remove ? 1 : 0)) {
            if (g_akMismatch < 5)
                Log("ascii chunk check: from %ld - end %ld / game %ld, last read %ld, end of file %d / %d, flag %d, "
                    "chunks %d", p0, p0 + (long)s.len, p1, res1, eof0, eof1, *(const int*)(arc + AK_Skipped),
                    *(const int*)(arc + AK_Chunks));
            g_akMismatch++;
        }
        g_akSkips++;
        g_akLines += s.lines;
        g_akBytes += s.len;
        return;
    }
    eng::SetField<long>(f, eng::F_vdfResult, 1);
    eng::SetField<uint8_t>(f, eng::F_vdfEof, eof0);
    if (s.lines > 1) *(int*)(arc + AK_Skipped) = 1;
    if (remove) *(int*)(arc + AK_Chunks) -= 1; // RemoveIndex of the last entry: only the count
    g_akSkips++;
    g_akLines += s.lines;
    g_akBytes += s.len;
    g_akMs += MsSince(t);
}

// RestoreStringEOL as the game's, called through the table (another mod could have changed it since)
bool AkCodeSame() {
    return Fnv((const uint8_t*)A_Arc_RestoreEOL, kRestoreEolLen) == kRestoreEolFnv &&
           ((void* const*)A_ArcGen_Vtbl)[0x144 / 4] == (void*)A_Arc_SkipChunk && AkEolSame();
}
void AkLoadBegin() {
    if (!g_akOn) return;
    if (!AkCodeSame()) {
        g_akOn = false;
        Log("ascii chunks: other code in zCArchiverGeneric::RestoreStringEOL now (another mod?) - from now on the game "
            "skips them");
        return;
    }
    g_akTid = GetCurrentThreadId();
}

// ---------------------------------------------------------------- 24./25. ASCII archives: lines, entries, raw floats, chunks
const uintptr_t A_Arc_EntryAsc = 0x00527000;      // int  fastcall(arc, char const* name, zSTRING& value)     ret 4
const uintptr_t A_Arc_RawFloat = 0x005278D0;      // void fastcall(arc, char const* name, void*, ulong size)  ret 8
const uintptr_t A_Arc_ChunkStart = 0x00525FB0;    // int  fastcall(arc, char const* name)
const uintptr_t A_Arc_ChunkStartAsc = 0x00525D60; // void fastcall(arc, char const* name, zSTRING& line)     ret 4
const uintptr_t A_zS_PickWord = 0x0046AF80;       // zSTRING thiscall(uint num, zSTRING const& trenn, zSTRING const& skip)
const uintptr_t A_zS_PickWordPos = 0x0046B1D0;    // char const* thiscall(uint num, zSTRING const&, zSTRING const&)
const uintptr_t A_zS_Copy = 0x0046BFC0;           // int thiscall(uint pos, ulong len): the string becomes that part
const uint32_t kEntryAscLen = 0x45E, kEntryAscFnv = 0xB41B7775, kRawFloatLen = 0x1F6, kRawFloatFnv = 0x3AEC2671,
               kChunkStartLen = 0x42C, kChunkStartFnv = 0xA9528556, kChunkStartAscLen = 0x250,
               kChunkStartAscFnv = 0x6B20EF3B, kPickWordLen = 0x248, kPickWordFnv = 0x6BA646E4,
               kPickWordPosLen = 0x167, kPickWordPosFnv = 0x8748B039, kZsCopyLen = 0x1A8, kZsCopyFnv = 0x4ECB12E8;
// zCArchiverGeneric's table
const uint32_t VT_ArcRawFloat = 0xA8, VT_ArcChunkStart = 0xBC, VT_ArcEndOfArchive = 0xDC, VT_ArcSkipChunk = 0x144,
               VT_ArcChunkStartAsc = 0x148, VT_ArcEntryAsc = 0x150, VT_ArcRestoreEol = 0x15C, VT_ArcGetPos = 0x164,
               VT_ArcSeek = 0x168;
// zCArchiverGeneric: +0x44 the chunk stack (zCArray<zTChunkRecord>: array, allocated, used; a record has 0x38 bytes:
// start position, size, version (16 bits), object index, name, class name), +0x74 no second search round, +0x78 the
// string the typed readers read their value into, +0xB4 an entry was not found, +0xB8 an entry was out of order
const uint32_t AK_ChunkArr = 0x44, AK_ChunkAlloc = 0x48, AK_OneRound = 0x74, AK_Value = 0x78, AK_NotFound = 0xB4,
               AK_OutOfOrder = 0xB8;
const uint32_t kChunkRec = 0x38;
const uintptr_t A_ChunkAllocDelta = 0x005211C0;  // zCArray<zTChunkRecord>::AllocDelta(int), thiscall
const uintptr_t A_ArcNotFoundCount = 0x008D4934; // int: entries not found ("pack" not counted)
const uintptr_t A_SepChunkName = 0x008D4834, A_SepChunkIndex = 0x008D491C; // static zSTRINGs " [" and " ]"
const uintptr_t A_StrEntrySep = 0x0089FD44, A_StrSpace = 0x0088F7C8;        // " =\t", " "
const uintptr_t A_StrNotFound = 0x0089FD24, A_StrManyNotFound = 0x0089F800, A_StrSrcFile = 0x0089F974,
                A_StrPack = 0x0089F844;
const uintptr_t A_spaceChar = 0x008951AC, A_Nullstr = 0x0082E8B0, A_zerr = 0x008CDCD0;
const uintptr_t A_zS_OpPlusCz = 0x00404710; // zSTRING cdecl operator+(char const*, zSTRING const&), result first
const uintptr_t A_crt_atof = 0x007D14B8, A_crt_atol = 0x007D113D;
// the game's VC6 std::string (at zSTRING+4: allocator byte, text, length, capacity; the byte in front of the text counts
// the other owners, 0xFF = frozen), all thiscall
const uintptr_t A_bs_Eos = 0x00403060, A_bs_Grow = 0x00403080, A_bs_Split = 0x004031A0, A_bs_Tidy = 0x00403280,
                A_bs_Erase = 0x00402BB0;
typedef void(__thiscall* bs_eos_t)(void*, uint32_t);
typedef bool(__thiscall* bs_grow_t)(void*, uint32_t, bool);
typedef void(__thiscall* bs_split_t)(void*);
typedef void(__thiscall* bs_tidy_t)(void*, bool);
typedef void*(__thiscall* bs_erase_t)(void*, uint32_t, uint32_t);
typedef eng::zSTRING*(__thiscall* pickword_t)(const eng::zSTRING*, eng::zSTRING*, uint32_t, const eng::zSTRING*,
                                              const eng::zSTRING*);
typedef int(__thiscall* zerr_report_t)(void*, int, int, const eng::zSTRING*, signed char, unsigned, int, const char*,
                                       const char*);
typedef void(__fastcall* restoreeol_t)(uint8_t*, eng::zSTRING*);
typedef int(__fastcall* entryasc_t)(uint8_t*, const char*, eng::zSTRING*);
typedef void(__fastcall* rawfloat_t)(uint8_t*, const char*, void*, unsigned long);
typedef int(__fastcall* chunkstart_t)(uint8_t*, const char*);
typedef void(__fastcall* chunkstartasc_t)(uint8_t*, const char*, eng::zSTRING*);
restoreeol_t o_RestoreEol = nullptr;
entryasc_t o_EntryAsc = nullptr;
rawfloat_t o_RawFloat = nullptr;
chunkstart_t o_ChunkStart = nullptr;
chunkstartasc_t o_ChunkStartAsc = nullptr;
bool g_lnOn = false, g_aeEntryOn = false, g_aeRawOn = false, g_aeChunkOn = false, g_aeHeadOn = false;
bool g_aeVerify = false;
DWORD g_aeTid = 0;
int64_t g_lnLines = 0, g_lnBytes = 0;
int g_lnLeft = 0, g_lnChecked = 0, g_lnMismatch = 0;
int64_t g_aeEntries = 0, g_aeMissing = 0, g_aeRawCalls = 0, g_aeRawNums = 0, g_aeChunks = 0, g_aeHeads = 0;
int g_aeChecked = 0, g_aeMismatch = 0, g_aeUnchecked = 0;

inline void* Bs(eng::zSTRING* s) { return (uint8_t*)s + 4; }
inline bool BsOwned(const eng::zSTRING* s) { // nobody else shares the text (0xFF: frozen, also its own)
    const uint8_t c = (uint8_t)s->ptr[-1];
    return c == 0 || c == 0xFF;
}
inline void BsEnd(eng::zSTRING* s, uint32_t n) { // _Eos(n)
    s->len = n;
    s->ptr[n] = 0;
}
// p[0..n) without its tabs (keep characters) into d
inline void CopyNoTabs(char* d, const uint8_t* p, uint32_t n, uint32_t keep) {
    if (keep == n) {
        memcpy(d, p, n);
        return;
    }
    for (uint32_t i = 0; i < n; i++)
        if (p[i] != '\t') *d++ = (char)p[i];
}
// RestoreStringEOL's string work: _Split, erase(0, npos) (inlined there: _Grow(0) leaves it empty), the line appended
// (_Grow to the new length, copy, _Eos). The common case - its own text, room enough - needs none of the calls.
void EolSet(eng::zSTRING* s, const uint8_t* p, uint32_t n, uint32_t keep) {
    if (keep && s->ptr && BsOwned(s) && s->res >= keep) {
        CopyNoTabs(s->ptr, p, n, keep);
        BsEnd(s, keep);
        return;
    }
    void* t = Bs(s);
    ((bs_split_t)A_bs_Split)(t);
    if (s->len && ((bs_grow_t)A_bs_Grow)(t, 0, false)) ((bs_eos_t)A_bs_Eos)(t, 0);
    if (!keep || !((bs_grow_t)A_bs_Grow)(t, keep, false)) return;
    CopyNoTabs(s->ptr, p, n, keep);
    BsEnd(s, keep);
}
// a zSTRING set to p[0..n): the same text the game's assignments leave (a shared text is let go first)
void ZSetText(eng::zSTRING* s, const char* p, uint32_t n) {
    if (n && s->ptr && BsOwned(s) && s->res >= n) {
        memcpy(s->ptr, p, n);
        BsEnd(s, n);
        return;
    }
    void* t = Bs(s);
    if (s->ptr) {
        if (BsOwned(s)) ((bs_eos_t)A_bs_Eos)(t, 0);
        else ((bs_tidy_t)A_bs_Tidy)(t, true);
    }
    if (n && ((bs_grow_t)A_bs_Grow)(t, n, false)) {
        memcpy(s->ptr, p, n);
        BsEnd(s, n);
    }
}

// the first byte of p[0..n) that is a, b, c or d (n: none)
inline uint32_t FindAny4(const uint8_t* p, uint32_t n, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    uint32_t i = 0;
    const __m128i va = _mm_set1_epi8((char)a), vb = _mm_set1_epi8((char)b), vc = _mm_set1_epi8((char)c),
                  vd = _mm_set1_epi8((char)d);
    for (; i + 16 <= n; i += 16) {
        const __m128i x = _mm_loadu_si128((const __m128i*)(p + i));
        const int m = _mm_movemask_epi8(_mm_or_si128(_mm_or_si128(_mm_cmpeq_epi8(x, va), _mm_cmpeq_epi8(x, vb)),
                                                     _mm_or_si128(_mm_cmpeq_epi8(x, vc), _mm_cmpeq_epi8(x, vd))));
        if (m) {
            unsigned long k;
            _BitScanForward(&k, (unsigned long)m);
            return i + k;
        }
    }
    for (; i < n; i++)
        if (p[i] == a || p[i] == b || p[i] == c || p[i] == d) return i;
    return n;
}

// The line RestoreStringEOL reads from p[0..avail) (file mode, see its code): ASCII - every byte read, a line ends with
// '\n' or '\r', a tab is not kept, a zero byte is kept in its buffer (whose strlen then ends the line early: not done
// here); binary - a line ends with '\n' or a zero byte. The end is read with the line. ok = false: no end before the
// end of the file (the game's reads then leave its buffer as it was) or a zero byte (ASCII).
struct EolScan {
    bool ok = false;
    uint32_t end = 0;  // the end character's place (the line's bytes are p[0..end), take = end + 1)
    uint32_t keep = 0; // the characters kept
    uint32_t lead = 0; // tabs in front (the indentation of ASCII archives)
};
EolScan EolFind(const uint8_t* p, uint32_t avail, bool bin) {
    EolScan r;
    if (bin) {
        const uint32_t e = FindAny4(p, avail, '\n', 0, '\n', 0);
        if (e >= avail) return r;
        r.ok = true;
        r.end = r.keep = e;
        return r;
    }
    uint32_t tabs = 0, i = 0;
    while (i < avail && p[i] == '\t') i++; // the indentation
    tabs = r.lead = i;
    for (;;) {
        i += FindAny4(p + i, avail - i, '\n', '\r', '\t', 0);
        if (i >= avail || p[i] == 0) return r;
        if (p[i] != '\t') break;
        tabs++;
        i++;
    }
    r.ok = true;
    r.end = i;
    r.keep = i - tabs;
    return r;
}

// test runs and the read check: the game reads the line itself, compared with the one found here
void EolCheck(uint8_t* arc, eng::zSTRING* s, void* f, const uint8_t* p, const EolScan& sc) {
    std::string want(sc.keep, '\0');
    CopyNoTabs(&want[0], p, sc.end, sc.keep);
    ReadMemMark m0, m1;
    ReadMemMarkGet(f, &m0);
    o_RestoreEol(arc, s);
    const bool got = ReadMemMarkGet(f, &m1);
    const bool same = got && m1.pos == m0.pos + sc.end + 1 && m1.res == 1 && m1.eof == m0.eof &&
                      s->len == sc.keep && (!sc.keep || memcmp(s->ptr, want.data(), sc.keep) == 0);
    g_lnChecked++;
    if (same) return;
    if (g_lnMismatch < 5)
        Log("ascii line check: from %u - end %u / game %u, %u characters / game %u, last read %ld, end of file %d / %d",
            m0.pos, m0.pos + sc.end + 1, got ? m1.pos : 0, sc.keep, s->len, got ? m1.res : -1, m0.eof,
            got ? m1.eof : -1);
    g_lnMismatch++;
}

void __fastcall h_RestoreEol(uint8_t* arc, eng::zSTRING* s) {
    void* f = nullptr;
    void* h = nullptr;
    const uint8_t* p = nullptr;
    uint32_t avail = 0;
    if (g_lnOn && g_loadDepth > 0 && GetCurrentThreadId() == g_aeTid && *(const int*)(arc + AK_FromBuffer) == 0) {
        f = *(void**)(arc + AK_File);
        h = ReadMemPeek(f, &p, &avail);
    }
    if (!h) {
        o_RestoreEol(arc, s);
        return;
    }
    const EolScan sc = EolFind(p, avail, *(const int*)(arc + AK_Binary) != 0);
    if (!sc.ok) {
        g_lnLeft++;
        o_RestoreEol(arc, s);
        return;
    }
    if (ReadMemVerifying()) {
        EolCheck(arc, s, f, p, sc);
        return;
    }
    EolSet(s, p + sc.lead, sc.end - sc.lead, sc.keep);
    ReadMemTake(h, f, sc.end + 1);
    g_lnLines++;
    g_lnBytes += sc.end + 1;
}

// separators as zSTRING::PickWord gets them (a set of bytes)
struct SepSet {
    uint32_t bits[8] = {};
    void Add(const char* p, uint32_t n) {
        for (uint32_t i = 0; i < n; i++) bits[(uint8_t)p[i] >> 5] |= 1u << ((uint8_t)p[i] & 31);
    }
    bool Has(uint8_t c) const { return (bits[c >> 5] >> (c & 31)) & 1; }
};
SepSet g_aeSepEntry, g_aeSepSpace, g_aeSepName, g_aeSepIndex;
eng::zSTRING g_aeSpaceZ = {}; // " " for the test runs' calls of the game's PickWord

// zSTRING::PickWord(num, sep, sep) - the game always passes the same string twice, so each of its characters only ends
// a word: PickWordPos counts the starts of words over the string's length (a character not in the set after one in
// it, or the first), PickWord copies from there up to the next separator or the end of the C string (a zero byte).
// nullptr: there is no such word (the game's answer is then "").
const char* PickWordAt(const char* p, uint32_t len, uint32_t num, const SepSet& sep, uint32_t* wlen) {
    bool in = false;
    for (uint32_t i = 0; i < len; i++) {
        const uint8_t c = (uint8_t)p[i];
        if (sep.Has(c)) {
            in = false;
            continue;
        }
        if (in) continue;
        in = true;
        if (--num == 0) {
            uint32_t j = i;
            while (p[j] && !sep.Has((uint8_t)p[j])) j++;
            *wlen = j - i;
            return p + i;
        }
    }
    *wlen = 0;
    return nullptr;
}
// the same words one after the other (the k-th call gives PickWord(k)): one pass over the string
struct WordIter {
    const char* p;
    uint32_t len, i = 0;
    bool in = false;
    WordIter(const char* text, uint32_t n) : p(text), len(text ? n : 0) {}
    const char* Next(const SepSet& sep, uint32_t* wlen) {
        while (i < len) {
            const uint8_t c = (uint8_t)p[i++];
            if (sep.Has(c)) {
                in = false;
                continue;
            }
            if (in) continue;
            in = true;
            const char* w = p + i - 1;
            uint32_t j = 0;
            while (w[j] && !sep.Has((uint8_t)w[j])) j++;
            *wlen = j;
            return w;
        }
        *wlen = 0;
        return nullptr;
    }
};
// a word as its own C string (what PickWord's answer gives atof/atol; no word: the game's empty string)
struct WordText {
    char small[64];
    std::string big;
    const char* Of(const char* w, uint32_t n) {
        if (!w || !n) return (const char*)A_Nullstr;
        if (n < sizeof small) {
            memcpy(small, w, n);
            small[n] = 0;
            return small;
        }
        big.assign(w, n);
        return big.c_str();
    }
};
// the game's atof, its answer stored as ReadRawFloat stores it (fstp dword: the double rounded once)
void GameAtofTo(const char* s, float* dst) {
    __asm {
        mov eax, s
        push eax
        mov eax, 0x007D14B8
        call eax
        add esp, 4
        mov ecx, dst
        fstp dword ptr [ecx]
    }
}
long GameAtol(const char* s) { return ((long(__cdecl*)(const char*))A_crt_atol)(s); }

// line strings for the loops below, kept from call to call (their text stays allocated)
eng::zSTRING g_aeLines[4] = {};
int g_aeLinesUsed = 0;
eng::zSTRING* AeLineTake() {
    if (g_aeLinesUsed < 4) {
        eng::zSTRING* s = &g_aeLines[g_aeLinesUsed++];
        if (!s->vtbl) eng::ZInit(s, "");
        return s;
    }
    eng::zSTRING* s = new eng::zSTRING;
    eng::ZInit(s, "");
    g_aeLinesUsed++;
    return s;
}
void AeLineGive(eng::zSTRING* s) {
    g_aeLinesUsed--;
    if (s >= g_aeLines && s < g_aeLines + 4) return;
    eng::ZFree(s);
    delete s;
}

inline void* ArcSlot(const uint8_t* arc, uint32_t off) { return (*(void* const* const*)arc)[off / 4]; }
inline void ArcReadLine(uint8_t* arc, eng::zSTRING* s) { ((restoreeol_t)ArcSlot(arc, VT_ArcRestoreEol))(arc, s); }
inline void ArcSkipChunk(uint8_t* arc) { ((skipchunk_t)ArcSlot(arc, VT_ArcSkipChunk))(arc, 0); }
inline void ArcSeek(uint8_t* arc, uint32_t pos) {
    ((void(__fastcall*)(uint8_t*, uint32_t))ArcSlot(arc, VT_ArcSeek))(arc, pos);
}
inline uint32_t ArcGetPos(uint8_t* arc) { return ((uint32_t(__fastcall*)(uint8_t*))ArcSlot(arc, VT_ArcGetPos))(arc); }
inline int ArcAtEnd(uint8_t* arc) { return ((int(__fastcall*)(uint8_t*))ArcSlot(arc, VT_ArcEndOfArchive))(arc); }
inline int ArcEntry(uint8_t* arc, const char* name, eng::zSTRING* v) {
    return ((entryasc_t)ArcSlot(arc, VT_ArcEntryAsc))(arc, name, v);
}
inline void ArcChunkHead(uint8_t* arc, const char* name, eng::zSTRING* line) {
    ((chunkstartasc_t)ArcSlot(arc, VT_ArcChunkStartAsc))(arc, name, line);
}
// the start position of the innermost open chunk (as the game reads it: no check for an empty stack)
inline uint32_t ChunkTopStart(const uint8_t* arc) {
    const uint8_t* data = *(const uint8_t* const*)(arc + AK_ChunkArr);
    return *(const uint32_t*)(data + (ptrdiff_t)*(const int*)(arc + AK_Chunks) * kChunkRec - kChunkRec);
}
// a file read from memory, file mode, the loading thread
bool AeFast(const uint8_t* arc) {
    return g_loadDepth > 0 && GetCurrentThreadId() == g_aeTid && *(const int*)(arc + AK_FromBuffer) == 0 &&
           ReadMemIsFile(*(void* const*)(arc + AK_File));
}

// zERROR::Report as ReadEntryASCII calls it (type, text [+ name], its source line)
void AeReport(int type, const char* text, const char* name, int line) {
    eng::zSTRING msg;
    if (name) {
        eng::zSTRING nm;
        eng::ZInit(&nm, name);
        ((eng::zSTRING*(__cdecl*)(eng::zSTRING*, const char*, const eng::zSTRING*))A_zS_OpPlusCz)(&msg, text, &nm);
        eng::ZFree(&nm);
    } else {
        eng::ZInit(&msg, text);
    }
    ((zerr_report_t)eng::A_zERR_Report)((void*)A_zerr, type, 0, &msg, 0, 0, line, (const char*)A_StrSrcFile, nullptr);
    eng::ZFree(&msg);
}

// ReadEntryASCII (+0x150) as the game's: lines until "name..." - a chunk inside is skipped, the chunk's end ("[]")
// sends it back to the chunk's start (once; never with +0x74), every other entry sets the out-of-order flag. Found:
// the value is the text after the line's first ':' (none: the value stays as it was). Not found: the value is emptied,
// the flag set, reported and counted as the game does (report = false: test run, the game's own call reports it).
int AeEntry(uint8_t* arc, const char* name, eng::zSTRING* out, bool report) {
    g_aeEntries++;
    eng::zSTRING* line = AeLineTake();
    const uint8_t sp = *(const uint8_t*)A_spaceChar;
    const size_t nameLen = strlen(name);
    int round = *(const int*)(arc + AK_OneRound) != 0 ? 1 : 0;
    for (;;) {
        ArcReadLine(arc, line);
        const char* p = line->ptr;
        const uint32_t len = line->len;
        if ((len > 0 ? (uint8_t)p[0] : sp) == '[') {
            if ((len > 1 ? (uint8_t)p[1] : sp) != ']') {
                ArcSkipChunk(arc);
                continue;
            }
            ArcSeek(arc, ChunkTopStart(arc));
            if (round == 1) break;
            round++;
            continue;
        }
        if (len == 0) continue;
        uint32_t wl = 0;
        const char* w = PickWordAt(p, len, 1, g_aeSepEntry, &wl);
        if (wl != nameLen || (wl && memcmp(w, name, wl) != 0)) {
            *(int*)(arc + AK_OutOfOrder) = 1;
            continue;
        }
        if (const char* colon = (const char*)memchr(p, ':', len)) {
            const uint32_t k = (uint32_t)(colon - p) + 1;
            ZSetText(out, p + k, len - k);
        }
        AeLineGive(line);
        return 1;
    }
    AeLineGive(line);
    ((bs_erase_t)A_bs_Erase)(Bs(out), 0, 0xFFFFFFFFu);
    *(int*)(arc + AK_NotFound) = 1;
    if (report) AeReport(2, (const char*)A_StrNotFound, name, 0x54A);
    int& missing = *(int*)A_ArcNotFoundCount;
    if (strcmp(name, (const char*)A_StrPack) != 0) missing++;
    if (missing == 100 && report) AeReport(3, (const char*)A_StrManyNotFound, nullptr, 0x54E);
    g_aeMissing++;
    return 0;
}

// ReadChunkStartASCII (+0x148) as the game's: the line out emptied, then lines until a chunk start whose first word
// (separators: the game's " [") is the name (or any one for an empty name) - that line is the answer; another chunk is
// skipped, the end of the current one sends it back to its start once (not with +0x74 or an empty stack: back to
// where it began, no answer); after every line that is not the answer EndOfArchive may end it.
void AeHead(uint8_t* arc, const char* name, eng::zSTRING* out) {
    g_aeHeads++;
    ((bs_erase_t)A_bs_Erase)(Bs(out), 0, 0xFFFFFFFFu);
    const size_t nameLen = strlen(name);
    const uint32_t start = ArcGetPos(arc);
    int round = *(const int*)(arc + AK_OneRound) != 0 ? 1 : 0;
    const uint8_t sp = *(const uint8_t*)A_spaceChar;
    eng::zSTRING* line = AeLineTake();
    for (;;) {
        ArcReadLine(arc, line);
        const char* p = line->ptr;
        const uint32_t len = line->len;
        if ((len > 0 ? (uint8_t)p[0] : sp) == '[') {
            if ((len > 1 ? (uint8_t)p[1] : sp) == ']') {
                if (round == 1 || *(const int*)(arc + AK_Chunks) == 0) {
                    ArcSeek(arc, start);
                    break;
                }
                ArcSeek(arc, ChunkTopStart(arc));
                round++;
            } else {
                uint32_t wl = 0;
                const char* w = PickWordAt(p, len, 1, g_aeSepName, &wl);
                if (nameLen == 0 || (wl == nameLen && memcmp(w, name, wl) == 0)) {
                    ZSetText(out, p, len);
                    break;
                }
                ArcSkipChunk(arc);
            }
        }
        if (ArcAtEnd(arc)) break;
    }
    AeLineGive(line);
}

// ReadChunkStart (+0xBC), ASCII, as the game's: the head line through the table; none: 0. Else a record onto the chunk
// stack (zCArray::InsertEnd, growing as the game's: 16, then by half): the position after the head, size 0, the
// version (atol of word 3, separators " ", 16 bits), the object index (atol of word 4, " ]"), the name (word 1, " [")
// and the class name (word 2, " ").
int AeChunk(uint8_t* arc, const char* name) {
    eng::zSTRING* line = AeLineTake();
    ArcChunkHead(arc, name, line);
    if (line->len == 0) {
        AeLineGive(line);
        return 0;
    }
    g_aeChunks++;
    const uint32_t pos = ArcGetPos(arc);
    const char* p = line->ptr;
    const uint32_t len = line->len;
    uint32_t nl, cl, vl, il;
    const char* nw = PickWordAt(p, len, 1, g_aeSepName, &nl);
    const char* cw = PickWordAt(p, len, 2, g_aeSepSpace, &cl);
    const char* vw = PickWordAt(p, len, 3, g_aeSepSpace, &vl);
    const char* iw = PickWordAt(p, len, 4, g_aeSepIndex, &il);
    WordText t;
    const uint16_t version = (uint16_t)GameAtol(t.Of(vw, vl));
    const long index = GameAtol(t.Of(iw, il));
    const int alloc = *(const int*)(arc + AK_ChunkAlloc), used = *(const int*)(arc + AK_Chunks);
    if (alloc < used + 1) ((void(__thiscall*)(void*, int))A_ChunkAllocDelta)(arc + AK_ChunkArr, alloc < 16 ? 16 : alloc / 2);
    uint8_t* rec = *(uint8_t**)(arc + AK_ChunkArr) + (ptrdiff_t)used * kChunkRec;
    *(int*)(arc + AK_Chunks) = used + 1;
    *(uint32_t*)rec = pos;
    *(uint32_t*)(rec + 4) = 0;
    *(uint16_t*)(rec + 8) = version;
    *(long*)(rec + 0xC) = index;
    ZSetText((eng::zSTRING*)(rec + 0x10), nw, nl);
    ZSetText((eng::zSTRING*)(rec + 0x24), cw, cl);
    AeLineGive(line);
    return 1;
}

// ReadRawFloat (+0xA8), ASCII, as the game's: the entry into +0x78 through the table (its answer does not matter: not
// found leaves an empty value), then number k = atof of PickWord(k, " ", " ") - here the words in one pass
void RawFloatsHere(const eng::zSTRING* v, float* dst, int count) {
    WordIter it(v->ptr, v->len);
    WordText t;
    for (int k = 0; k < count; k++) {
        uint32_t wl;
        const char* w = it.Next(g_aeSepSpace, &wl);
        GameAtofTo(t.Of(w, wl), dst + k);
    }
}
// the game's way, for the test runs: PickWord(k, " ", " ") for every number
void RawFloatsGame(const eng::zSTRING* v, float* dst, int count) {
    for (int k = 1; k <= count; k++) {
        eng::zSTRING w;
        ((pickword_t)A_zS_PickWord)(v, &w, (uint32_t)k, &g_aeSpaceZ, &g_aeSpaceZ);
        GameAtofTo(w.ptr ? w.ptr : (const char*)A_Nullstr, dst + k - 1);
        eng::ZFree(&w);
    }
}

// ---- test runs: here first, then the file and everything changed put back, then the game's function, compared
struct AeState {
    std::string text; // the string the function fills
    int skipped = 0, notFound = 0, outOfOrder = 0, chunks = 0, missing = 0;
    bool operator==(const AeState& o) const {
        return text == o.text && skipped == o.skipped && notFound == o.notFound && outOfOrder == o.outOfOrder &&
               chunks == o.chunks && missing == o.missing;
    }
};
AeState AeStateGet(const uint8_t* arc, const eng::zSTRING* s) {
    AeState st;
    if (s) st.text = eng::ZStd(s);
    st.skipped = *(const int*)(arc + AK_Skipped);
    st.notFound = *(const int*)(arc + AK_NotFound);
    st.outOfOrder = *(const int*)(arc + AK_OutOfOrder);
    st.chunks = *(const int*)(arc + AK_Chunks);
    st.missing = *(const int*)A_ArcNotFoundCount;
    return st;
}
void AeStateSet(uint8_t* arc, eng::zSTRING* s, const AeState& st) {
    if (s) ZSetText(s, st.text.data(), (uint32_t)st.text.size());
    *(int*)(arc + AK_Skipped) = st.skipped;
    *(int*)(arc + AK_NotFound) = st.notFound;
    *(int*)(arc + AK_OutOfOrder) = st.outOfOrder;
    *(int*)(arc + AK_Chunks) = st.chunks;
    *(int*)A_ArcNotFoundCount = st.missing;
}
bool MarkSame(const ReadMemMark& a, const ReadMemMark& b) { return a.pos == b.pos && a.res == b.res && a.eof == b.eof; }
void AeResult(bool same, const char* what, const char* name, const char* detail) {
    g_aeChecked++;
    if (same) return;
    if (g_aeMismatch < 5) Log("ascii %s check: \"%s\" - %s", what, name ? name : "", detail);
    g_aeMismatch++;
}
// the position, or why there is none to go back to (then the game's function alone)
bool AeMark(const uint8_t* arc, ReadMemMark* m) {
    return ReadMemMarkGet(*(void* const*)(arc + AK_File), m) && m->pos < m->size;
}

int AeCheckEntry(uint8_t* arc, const char* name, eng::zSTRING* out) {
    void* f = *(void**)(arc + AK_File);
    ReadMemMark m0, m1, m2;
    if (!AeMark(arc, &m0)) {
        g_aeUnchecked++;
        return o_EntryAsc(arc, name, out);
    }
    const AeState s0 = AeStateGet(arc, out);
    const int r1 = AeEntry(arc, name, out, false);
    const AeState s1 = AeStateGet(arc, out);
    if (!ReadMemMarkGet(f, &m1) || !ReadMemMarkSet(f, m0)) {
        g_aeUnchecked++; // (the file is read directly now: no way back)
        return r1;
    }
    AeStateSet(arc, out, s0);
    const int r2 = o_EntryAsc(arc, name, out);
    const AeState s2 = AeStateGet(arc, out);
    const bool got = ReadMemMarkGet(f, &m2);
    char d[256];
    sprintf_s(d, "answer %d / game %d, value \"%.60s\" / \"%.60s\", position %u / %u, flags %d%d / %d%d, missing %d / %d",
              r1, r2, s1.text.c_str(), s2.text.c_str(), m1.pos, got ? m2.pos : 0, s1.notFound, s1.outOfOrder,
              s2.notFound, s2.outOfOrder, s1.missing, s2.missing);
    AeResult(r1 == r2 && s1 == s2 && got && MarkSame(m1, m2), "entry", name, d);
    return r2;
}
void AeCheckHead(uint8_t* arc, const char* name, eng::zSTRING* out) {
    void* f = *(void**)(arc + AK_File);
    ReadMemMark m0, m1, m2;
    if (!AeMark(arc, &m0)) {
        g_aeUnchecked++;
        o_ChunkStartAsc(arc, name, out);
        return;
    }
    const AeState s0 = AeStateGet(arc, out);
    AeHead(arc, name, out);
    const AeState s1 = AeStateGet(arc, out);
    if (!ReadMemMarkGet(f, &m1) || !ReadMemMarkSet(f, m0)) {
        g_aeUnchecked++;
        return;
    }
    AeStateSet(arc, out, s0);
    o_ChunkStartAsc(arc, name, out);
    const AeState s2 = AeStateGet(arc, out);
    const bool got = ReadMemMarkGet(f, &m2);
    char d[256];
    sprintf_s(d, "line \"%.60s\" / \"%.60s\", position %u / %u, skipped %d / %d", s1.text.c_str(), s2.text.c_str(),
              m1.pos, got ? m2.pos : 0, s1.skipped, s2.skipped);
    AeResult(s1 == s2 && got && MarkSame(m1, m2), "chunk head", name, d);
}
struct ChunkRecCopy {
    uint32_t pos = 0, size = 0;
    uint16_t version = 0;
    long index = 0;
    std::string name, cls;
    bool operator==(const ChunkRecCopy& o) const {
        return pos == o.pos && size == o.size && version == o.version && index == o.index && name == o.name &&
               cls == o.cls;
    }
};
ChunkRecCopy ChunkTop(const uint8_t* arc) {
    ChunkRecCopy c;
    const int used = *(const int*)(arc + AK_Chunks);
    if (used <= 0) return c;
    const uint8_t* rec = *(const uint8_t* const*)(arc + AK_ChunkArr) + (ptrdiff_t)(used - 1) * kChunkRec;
    c.pos = *(const uint32_t*)rec;
    c.size = *(const uint32_t*)(rec + 4);
    c.version = *(const uint16_t*)(rec + 8);
    c.index = *(const long*)(rec + 0xC);
    c.name = eng::ZStd((const eng::zSTRING*)(rec + 0x10));
    c.cls = eng::ZStd((const eng::zSTRING*)(rec + 0x24));
    return c;
}
int AeCheckChunk(uint8_t* arc, const char* name) {
    void* f = *(void**)(arc + AK_File);
    ReadMemMark m0, m1, m2;
    if (!AeMark(arc, &m0)) {
        g_aeUnchecked++;
        return o_ChunkStart(arc, name);
    }
    const AeState s0 = AeStateGet(arc, nullptr);
    const int r1 = AeChunk(arc, name);
    const AeState s1 = AeStateGet(arc, nullptr);
    const ChunkRecCopy c1 = r1 ? ChunkTop(arc) : ChunkRecCopy();
    if (!ReadMemMarkGet(f, &m1) || !ReadMemMarkSet(f, m0)) {
        g_aeUnchecked++;
        return r1;
    }
    AeStateSet(arc, nullptr, s0); // (the record is taken off the stack again)
    const int r2 = o_ChunkStart(arc, name);
    const AeState s2 = AeStateGet(arc, nullptr);
    const ChunkRecCopy c2 = r2 ? ChunkTop(arc) : ChunkRecCopy();
    const bool got = ReadMemMarkGet(f, &m2);
    char d[256];
    sprintf_s(d, "answer %d / game %d, record %u %u %u %ld \"%.30s\" \"%.30s\" / %u %u %u %ld \"%.30s\" \"%.30s\", "
              "chunks %d / %d, position %u / %u", r1, r2, c1.pos, c1.size, c1.version, c1.index, c1.name.c_str(),
              c1.cls.c_str(), c2.pos, c2.size, c2.version, c2.index, c2.name.c_str(), c2.cls.c_str(), s1.chunks,
              s2.chunks, m1.pos, got ? m2.pos : 0);
    AeResult(r1 == r2 && s1 == s2 && c1 == c2 && got && MarkSame(m1, m2), "chunk start", name, d);
    return r2;
}

int __fastcall h_EntryAsc(uint8_t* arc, const char* name, eng::zSTRING* out) {
    if (!g_aeEntryOn || !name || !AeFast(arc)) return o_EntryAsc(arc, name, out);
    if (g_aeVerify) return AeCheckEntry(arc, name, out);
    return AeEntry(arc, name, out, true);
}
void __fastcall h_ChunkStartAsc(uint8_t* arc, const char* name, eng::zSTRING* out) {
    if (!g_aeHeadOn || !name || !AeFast(arc)) {
        o_ChunkStartAsc(arc, name, out);
        return;
    }
    if (g_aeVerify) AeCheckHead(arc, name, out);
    else AeHead(arc, name, out);
}
int __fastcall h_ChunkStart(uint8_t* arc, const char* name) {
    if (!g_aeChunkOn || !name || *(const int*)(arc + AK_Binary) != 0 || !AeFast(arc)) return o_ChunkStart(arc, name);
    if (g_aeVerify) return AeCheckChunk(arc, name);
    return AeChunk(arc, name);
}
void __fastcall h_RawFloat(uint8_t* arc, const char* name, void* buf, unsigned long size) {
    if (!g_aeRawOn || *(const int*)(arc + AK_Binary) != 0 || !AeFast(arc)) {
        o_RawFloat(arc, name, buf, size);
        return;
    }
    eng::zSTRING* v = (eng::zSTRING*)(arc + AK_Value);
    ArcEntry(arc, name, v);
    const int count = (int)(size >> 2);
    if (count < 1) return;
    g_aeRawCalls++;
    g_aeRawNums += count;
    if (!g_aeVerify) {
        RawFloatsHere(v, (float*)buf, count);
        return;
    }
    std::vector<float> here((size_t)count);
    RawFloatsHere(v, here.data(), count);
    RawFloatsGame(v, (float*)buf, count);
    char d[200];
    sprintf_s(d, "%d numbers from \"%.120s\"", count, eng::ZStd(v).c_str());
    AeResult(memcmp(here.data(), buf, (size_t)count * 4) == 0, "raw float", name, d);
}

struct AeFn {
    const char* name;
    uintptr_t at;
    uint32_t len, fnv;
};
const AeFn kAeHelpers[] = {{"zSTRING::PickWord", A_zS_PickWord, kPickWordLen, kPickWordFnv},
                           {"zSTRING::PickWordPos", A_zS_PickWordPos, kPickWordPosLen, kPickWordPosFnv},
                           {"zSTRING::Copy", A_zS_Copy, kZsCopyLen, kZsCopyFnv}};
struct AeHook {
    AeFn fn;
    uint32_t slot;
    void* hook;
    void** orig;
    bool* on;
    bool helpers; // uses PickWord's rules
};
AeHook g_aeHooks[] = {
    {{"zCArchiverGeneric::RestoreStringEOL", A_Arc_RestoreEOL, kRestoreEolLen, kRestoreEolFnv}, VT_ArcRestoreEol,
     (void*)&h_RestoreEol, (void**)&o_RestoreEol, &g_lnOn, false},
    {{"zCArchiverGeneric::ReadEntryASCII", A_Arc_EntryAsc, kEntryAscLen, kEntryAscFnv}, VT_ArcEntryAsc,
     (void*)&h_EntryAsc, (void**)&o_EntryAsc, &g_aeEntryOn, true},
    {{"zCArchiverGeneric::ReadRawFloat", A_Arc_RawFloat, kRawFloatLen, kRawFloatFnv}, VT_ArcRawFloat,
     (void*)&h_RawFloat, (void**)&o_RawFloat, &g_aeRawOn, true},
    {{"zCArchiverGeneric::ReadChunkStartASCII", A_Arc_ChunkStartAsc, kChunkStartAscLen, kChunkStartAscFnv},
     VT_ArcChunkStartAsc, (void*)&h_ChunkStartAsc, (void**)&o_ChunkStartAsc, &g_aeHeadOn, true},
    {{"zCArchiverGeneric::ReadChunkStart", A_Arc_ChunkStart, kChunkStartLen, kChunkStartFnv}, VT_ArcChunkStart,
     (void*)&h_ChunkStart, (void**)&o_ChunkStart, &g_aeChunkOn, true},
};
bool AeFnSame(const AeFn& f) { return Fnv((const uint8_t*)f.at, f.len) == f.fnv; }
// the first of PickWord, PickWordPos, zSTRING::Copy that is not as in the game (nullptr: all are)
const AeFn* AeHelperChanged() {
    for (const AeFn& f : kAeHelpers)
        if (!AeFnSame(f)) return &f;
    return nullptr;
}
void AeInstall() {
    const AeFn* helper = AeHelperChanged();
    for (AeHook& h : g_aeHooks) {
        void* const* slot = (void* const*)(A_ArcGen_Vtbl + h.slot);
        if (h.helpers && helper) {
            Log("ascii archives: other code in %s (%s) - %s left as it is", helper->name,
                ExeDiff(helper->at, helper->len).c_str(), h.fn.name);
            continue;
        }
        if (!AeFnSame(h.fn) || *slot != (void*)h.fn.at) {
            Log("ascii archives: other code in %s (%s%s) - left as it is", h.fn.name, ExeDiff(h.fn.at, h.fn.len).c_str(),
                *slot != (void*)h.fn.at ? ", another function in zCArchiverGeneric's table" : "");
            continue;
        }
        *h.on = PatchPointer(h.fn.name, A_ArcGen_Vtbl + h.slot, h.hook, h.orig);
    }
}
bool AeAnyOn() { return g_lnOn || g_aeEntryOn || g_aeRawOn || g_aeHeadOn || g_aeChunkOn; }
void AeLoadBegin() {
    if (!AeAnyOn()) return;
    const AeFn* helper = nullptr;
    bool helperLooked = false;
    for (AeHook& h : g_aeHooks) {
        if (!*h.on) continue;
        if (h.helpers && !helperLooked) {
            helper = AeHelperChanged();
            helperLooked = true;
        }
        const bool slotOurs = *(void* const*)(A_ArcGen_Vtbl + h.slot) == h.hook;
        if (slotOurs && AeFnSame(h.fn) && !(h.helpers && helper)) continue;
        *h.on = false;
        Log("ascii archives: other code in %s now (another mod?) - from now on the game's own",
            !slotOurs ? "zCArchiverGeneric's table" : h.helpers && helper ? helper->name : h.fn.name);
    }
    if (!AeAnyOn()) return;
    g_aeTid = GetCurrentThreadId();
    g_aeSepEntry = SepSet();
    g_aeSepEntry.Add((const char*)A_StrEntrySep, (uint32_t)strlen((const char*)A_StrEntrySep));
    g_aeSepSpace = SepSet();
    g_aeSepSpace.Add((const char*)A_StrSpace, (uint32_t)strlen((const char*)A_StrSpace));
    const eng::zSTRING* zn = (const eng::zSTRING*)A_SepChunkName;
    const eng::zSTRING* zi = (const eng::zSTRING*)A_SepChunkIndex;
    g_aeSepName = SepSet();
    if (zn->ptr) g_aeSepName.Add(zn->ptr, zn->len);
    g_aeSepIndex = SepSet();
    if (zi->ptr) g_aeSepIndex.Add(zi->ptr, zi->len);
    if (!g_aeSpaceZ.vtbl) eng::ZInit(&g_aeSpaceZ, (const char*)A_StrSpace);
}
void AeReportTo(std::string& s) {
    char buf[400];
    if (g_lnLines || g_lnLeft) {
        sprintf_s(buf, "%sascii lines: %lld taken at once (%.1f MB), %d read by the game", s.empty() ? "" : " | ",
                  (long long)g_lnLines, g_lnBytes / 1048576.0, g_lnLeft);
        s += buf;
        if (g_lnChecked) {
            sprintf_s(buf, " (%d compared with the game's own reading, %d different%s)", g_lnChecked, g_lnMismatch,
                      g_lnMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_aeEntries || g_aeRawCalls || g_aeHeads || g_aeChunks) {
        sprintf_s(buf, "%sascii entries: %lld read directly (%lld not found), %lld raw float lists (%lld numbers), %lld "
                  "chunk heads, %lld chunk starts", s.empty() ? "" : " | ", (long long)g_aeEntries,
                  (long long)g_aeMissing, (long long)g_aeRawCalls, (long long)g_aeRawNums, (long long)g_aeHeads,
                  (long long)g_aeChunks);
        s += buf;
        if (g_aeChecked || g_aeUnchecked) {
            sprintf_s(buf, " (%d compared with the game's own functions, %d different%s%s)", g_aeChecked,
                      g_aeMismatch, g_aeMismatch ? " - ERROR" : "",
                      g_aeUnchecked ? ", some not compared: the file was read directly" : "");
            s += buf;
        }
    }
    g_lnLines = g_lnBytes = 0;
    g_lnLeft = g_lnChecked = g_lnMismatch = 0;
    g_aeEntries = g_aeMissing = g_aeRawCalls = g_aeRawNums = g_aeChunks = g_aeHeads = 0;
    g_aeChecked = g_aeMismatch = g_aeUnchecked = 0;
}

// ---------------------------------------------------------------- 14. Union: string order without regard to case
// Shw32.dll's two functions (thiscall, ret 4; CStringA: +8 characters, +0xC length). ?? = the import slot of toupper.
const char* const kUcLessCode =
    "55 8B EC 83 EC 10 8B 41 0C 8B 55 08 8B 52 0C 89 4D F8 89 45 F0 89 55 F4 89 45 FC 3B C2 72 03 89 55 FC 53 56 "
    "33 F6 57 39 75 FC 76 37 8B 3D ?? ?? ?? ?? EB 03 8B 4D F8 8B 41 08 0F BE 04 30 50 FF D7 8B 4D 08 8A D8 8B 41 08 "
    "0F BE 14 30 52 FF D7 83 C4 08 3A D8 75 0E 46 3B 75 FC 72 D7 8B 55 F4 8B 45 F0 3B C2 5F 1B C0 5E F7 D8 5B 8B "
    "E5 5D C2 04 00";
const char* const kUcGreaterCode = // the same with the operands of both comparisons swapped
    "55 8B EC 83 EC 10 8B 41 0C 8B 55 08 8B 52 0C 89 4D F8 89 45 F0 89 55 F4 89 45 FC 3B C2 72 03 89 55 FC 53 56 "
    "33 F6 57 39 75 FC 76 37 8B 3D ?? ?? ?? ?? EB 03 8B 4D F8 8B 41 08 0F BE 04 30 50 FF D7 8B 4D 08 8A D8 8B 41 08 "
    "0F BE 14 30 52 FF D7 83 C4 08 3A C3 75 0E 46 3B 75 FC 72 D7 8B 55 F4 8B 45 F0 3B D0 5F 1B C0 5E F7 D8 5B 8B "
    "E5 5D C2 04 00";
const uint32_t kUcSlotAt = 0x2E; // mov edi, [toupper slot]
typedef uint32_t(__fastcall* ucmp_t)(const uint8_t*, void*, const uint8_t*);
typedef int(__cdecl* toupper_t)(int);
ucmp_t o_UcLess = nullptr, o_UcGreater = nullptr;
const toupper_t* g_ucSlot = nullptr;
uint8_t g_ucTable[256];
bool g_ucReady = false, g_ucOn = false, g_ucVerify = false;
DWORD g_ucTid = 0;
int64_t g_ucCalls = 0;
int g_ucChecked = 0, g_ucMismatch = 0;

// a < b as Union's operator<: the first character whose toupper differs decides (as unsigned bytes), else the length
inline uint32_t UcLess(const uint8_t* a, const uint8_t* b) {
    const uint32_t la = *(const uint32_t*)(a + 0xC), lb = *(const uint32_t*)(b + 0xC);
    const uint32_t n = la < lb ? la : lb;
    const uint8_t* pa = *(const uint8_t* const*)(a + 8);
    const uint8_t* pb = *(const uint8_t* const*)(b + 8);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t x = g_ucTable[pa[i]], y = g_ucTable[pb[i]];
        if (x != y) return x < y ? 1u : 0u;
    }
    return la < lb ? 1u : 0u;
}
uint32_t UcCheck(uint32_t mine, uint32_t game) {
    g_ucChecked++;
    if (mine != game && ++g_ucMismatch <= 5) Log("union string order check: %u / Union %u", mine, game);
    return game;
}
uint32_t __fastcall h_UcLess(const uint8_t* self, void* edx, const uint8_t* other) {
    if (!g_ucOn || GetCurrentThreadId() != g_ucTid) return o_UcLess(self, edx, other);
    g_ucCalls++;
    const uint32_t r = UcLess(self, other);
    return g_ucVerify ? UcCheck(r, o_UcLess(self, edx, other)) : r;
}
uint32_t __fastcall h_UcGreater(const uint8_t* self, void* edx, const uint8_t* other) {
    if (!g_ucOn || GetCurrentThreadId() != g_ucTid) return o_UcGreater(self, edx, other);
    g_ucCalls++;
    const uint32_t r = UcLess(other, self);
    return g_ucVerify ? UcCheck(r, o_UcGreater(self, edx, other)) : r;
}

// start of a load (main thread): toupper's answers now, through the import the two functions use
void UcLoadBegin() {
    g_ucOn = false;
    if (!g_ucReady) return;
    const toupper_t up = *g_ucSlot;
    if (!up) return;
    for (int c = 0; c < 256; c++) g_ucTable[c] = (uint8_t)up((int)(int8_t)c);
    g_ucTid = GetCurrentThreadId();
    g_ucOn = true;
}

void UcInstall() {
    HMODULE shw = GetModuleHandleA("Shw32.dll");
    if (!shw) return; // no Union
    const uint8_t* less = (const uint8_t*)GetProcAddress(shw, "??MCStringA@Common@@QBE_NABV01@@Z");
    const uint8_t* greater = (const uint8_t*)GetProcAddress(shw, "??OCStringA@Common@@QBE_NABV01@@Z");
    if (!less || !greater) {
        Log("union string order: Shw32.dll without CStringA::operator< / operator> - left as it is");
        return;
    }
    if (!CodeIs(less, kUcLessCode) || !CodeIs(greater, kUcGreaterCode) ||
        *(const uint32_t*)(less + kUcSlotAt) != *(const uint32_t*)(greater + kUcSlotAt)) {
        Log("union string order: other code in Shw32.dll (operator< %s, operator> %s) - left as it is",
            CodeDiff(less, kUcLessCode).c_str(), CodeDiff(greater, kUcGreaterCode).c_str());
        return;
    }
    g_ucSlot = *(const toupper_t* const*)(less + kUcSlotAt);
    g_ucReady = HookFunction("Union CStringA::operator<", (uintptr_t)less, "55 8B EC 83 EC 10", (void*)&h_UcLess,
                             (void**)&o_UcLess, kJumpIndirect) &&
                HookFunction("Union CStringA::operator>", (uintptr_t)greater, "55 8B EC 83 EC 10",
                             (void*)&h_UcGreater, (void**)&o_UcGreater, kJumpIndirect);
    if (g_ucReady) Log("union string order: CStringA::operator< and operator> through a toupper table while loading");
}

// ---------------------------------------------------------------- 15. zParserExtender: its name map in one go
// zParserExtender.dll (RVAs; the file's image base is 0x10000000, the code bytes below mark its relocations {RVA}).
// kPmFn builds a Union Map<CStringA, node*> from a list (one Map::Insert per node, the map grows by memmove) and then
// looks up every entry of the archive in it (Map::Search). Map object: +4 data; data: +0 entries (24 bytes: CStringA
// +0, value +0x14), +4 count, +8 capacity, +0xC/+0x10 sizes in bytes, +0x14 growth factor, +0x18 references.
const uint32_t kPmFn = 0x710E0, kPmInsertSite = 0x7119A, kPmSearchSite = 0x7123B;
const uint32_t kPmInsert = 0x862C0, kPmInsertPair = 0x88200, kPmSearch = 0x8CAE0, kPmInsertAt = 0x8E860,
               kPmGrow = 0x8ED70, kPmInsertFront = 0x8EB20;
const uint32_t kPmIatEq = 0xA9124, kPmIatCopy = 0xA9148, kPmIatDtor = 0xA9274, kPmIatRealloc = 0xA92DC,
               kPmIatMalloc = 0xA92F0, kPmIatFree = 0xA92EC;
const char* const kPmFnCode = // RVA 0x710E0, 608 bytes
    "55 8B EC 83 E4 F8 6A FF 68 {96175} 64 A1 00 00 00 00 50 83 EC 38 53 56 57 A1 {BF018} 33 "
    "C4 50 8D 44 24 48 64 A3 00 00 00 00 89 4C 24 14 8B 3D {A92F0} 6A 1C C7 44 24 28 {ACA48} "
    "FF D7 8B F0 33 DB 83 C4 04 3B F3 74 28 53 C7 46 18 01 00 00 00 FF D7 83 C4 04 "
    "89 06 89 5E 04 89 5E 08 89 5E 0C 89 5E 10 C7 46 14 02 00 00 00 89 74 24 10 EB "
    "06 89 5C 24 10 8B F3 89 74 24 28 89 5C 24 50 8B 44 24 14 8B 78 0C 3B FB 74 46 "
    "8B 4F 04 8D 47 04 83 C1 08 8D 74 24 30 89 44 24 18 E8 6C E8 F9 FF 8D 4C 24 18 "
    "51 8B D6 52 8D 5C 24 2C C6 44 24 58 01 E8 26 51 01 00 8B CE C6 44 24 50 00 FF "
    "15 {A9274} 8B 7F 08 85 FF 75 C0 8B 74 24 10 33 DB 8B 7D 08 8B 07 8B 40 60 8D 4C 24 "
    "1C 51 BA {AB854} 8B CF FF D0 89 5C 24 18 39 5C 24 1C 0F 8E F3 00 00 00 EB 09 8D 9B "
    "00 00 00 00 8B 7D 08 6A 5C FF 15 {A92F0} 83 C4 04 89 44 24 20 C6 44 24 50 02 3B C3 "
    "74 08 50 E8 1F F8 F9 FF 8B D8 C6 44 24 50 00 8B 13 8B 42 04 57 8B CB FF D0 8D "
    "4B 08 8D 74 24 30 E8 D2 E7 F9 FF 8B 74 24 10 C6 44 24 50 03 83 7E 04 00 74 3A "
    "8D 4C 24 30 51 8D 44 24 28 E8 A5 B8 01 00 8B F8 3B 7E 04 73 25 8B 54 24 10 8B "
    "0A 8D 34 7F 03 F6 03 F6 8D 44 24 30 03 F6 03 CE 50 FF 15 {A9124} 85 C0 74 05 83 FF "
    "FF 75 04 33 FF EB 08 8B 4C 24 10 8B 39 03 FE 8D 4C 24 30 C6 44 24 50 00 FF 15 "
    "{A9274} 85 FF 75 10 8B 54 24 14 53 83 C2 04 52 E8 FC D7 00 00 EB 1C 8B 7F 14 8B 37 "
    "85 F6 74 11 8B CE E8 2A F8 F9 FF 56 FF 15 {A92EC} 83 C4 04 89 1F 8B 44 24 18 40 33 "
    "DB 89 44 24 18 3B 44 24 1C 0F 8C 19 FF FF FF 8B 74 24 10 C7 44 24 50 FF FF FF "
    "FF 83 7E 18 01 75 39 8B 46 04 89 44 24 14 89 5C 24 18 3B C3 76 1A 8B F8 8D 9B "
    "00 00 00 00 8B 0E 03 CB 74 06 FF 15 {A9274} 83 C3 18 4F 75 EE 8D 44 24 18 50 8D 5C "
    "24 18 8B C6 E8 FE D2 01 00 FF 4E 18 75 14 8B 0E 8B 3D {A92EC} 51 FF D7 83 C4 04 56 "
    "FF D7 83 C4 04 8B 4C 24 48 64 89 0D 00 00 00 00 59 5F 5E 5B 8B E5 5D C2 04 00";
const char* const kPmInsertCode = // RVA 0x862C0, 225 bytes: Map::Insert(ebx = map; key, &value)
    "55 8B EC 6A FF 68 {8FDE1} 64 A1 00 00 00 00 50 83 EC 18 56 57 A1 {BF018} 33 C5 50 8D 45 "
    "F4 64 A3 00 00 00 00 8B 43 04 8B 40 04 85 C0 74 56 8B 45 08 50 8B C3 E8 E4 67 "
    "00 00 8B F8 8B 43 04 3B 78 04 73 41 8B 08 8B 55 08 8D 34 7F 03 F6 03 F6 03 F6 "
    "03 CE 52 FF 15 {A9124} 85 C0 74 26 83 FF FF 74 21 8B 43 04 8B 08 8B 55 0C 8B 02 89 "
    "44 31 14 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 8B E5 5D C2 08 00 8D 4D DC FF "
    "15 {A9144} 8B 4D 08 51 8D 4D DC C7 45 FC 00 00 00 00 FF 15 {A912C} 8B 55 0C 8B 02 89 45 "
    "F0 8D 4D DC 51 8B CB C7 45 FC 01 00 00 00 E8 82 1E 00 00 8D 4D DC C7 45 FC FF "
    "FF FF FF FF 15 {A9274} 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 8B E5 5D C2 08 00";
const char* const kPmInsertPairCode = // RVA 0x88200, 245 bytes
    "55 8B EC 6A FF 68 {8FDA6} 64 A1 00 00 00 00 50 83 EC 08 53 56 57 A1 {BF018} 33 C5 50 8D "
    "45 F4 64 A3 00 00 00 00 8B F1 8B 7D 08 57 8B C6 E8 AB 48 00 00 89 45 F0 83 F8 "
    "FF 75 6B 8B 76 04 8B 5E 04 8D 7B 01 89 75 F0 3B 7E 08 76 30 8B 46 14 8B 16 0F "
    "AF C7 89 46 08 8D 04 40 03 C0 8D 0C 7F 03 C9 03 C0 03 C0 03 C9 50 03 C9 52 89 "
    "4E 0C 89 46 10 FF 15 {A92DC} 83 C4 08 89 06 8B 0E 8D 04 5B 89 7E 04 8D 34 C1 C7 45 "
    "FC 00 00 00 00 85 F6 74 49 8B 7D 08 57 8B CE FF 15 {A9148} 8B 57 14 89 56 14 EB 37 "
    "8B 46 04 8D 4D 08 51 8D 55 F0 BB 01 00 00 00 52 89 45 EC 89 5D 08 E8 9D 65 00 "
    "00 8B F0 89 5D FC 85 F6 74 11 57 8B CE FF 15 {A9148} 8B 47 14 89 46 14 EB 02 33 F6 "
    "8B C6 8B 4D F4 64 89 0D 00 00 00 00 59 5F 5E 5B 8B E5 5D C2 04 00";
const char* const kPmSearchCode = // RVA 0x8CAE0, 175 bytes: Map::Search(eax = map; key)
    "55 8B EC 8B 48 04 83 EC 08 83 79 04 00 75 08 33 C0 8B E5 5D C2 04 00 8B 55 08 "
    "53 56 8B D9 8B 73 04 8B 0B 57 89 75 F8 D1 EE 8D 3C 76 03 FF 03 FF 03 FF 03 CF "
    "52 C7 45 FC 00 00 00 00 FF 15 {A9124} 85 C0 75 4D 8B 0B 8B 45 08 03 CF 50 FF 15 {A911C} "
    "8B 4D F8 8B 55 FC 8B F9 2B FA 83 FF 01 76 3B 84 C0 74 07 89 75 FC 8B D6 EB 05 "
    "89 75 F8 8B CE 8D 34 11 8B 0B 8B 55 08 D1 EE 8D 3C 76 03 FF 03 FF 03 FF 03 CF "
    "52 FF 15 {A9124} 85 C0 74 B3 5F 8B C6 5E 5B 8B E5 5D C2 04 00 84 C0 8B C1 75 02 8B "
    "C2 5F 5E 5B 8B E5 5D C2 04 00";
const char* const kPmInsertAtCode = // RVA 0x8E860, 151 bytes
    "55 8B EC 51 56 8B F0 8B 45 08 8B 10 85 D2 75 10 8B 4D 0C 51 E8 A7 02 00 00 5E "
    "8B E5 5D C2 08 00 8B 46 04 57 3B D0 74 48 8B C8 2B C2 8B 55 0C 53 8D 1C 40 8B "
    "02 03 DB 03 C1 03 DB 8D 7D FC 03 DB 89 45 FC E8 C8 04 00 00 8B 4D 08 8B 09 8B "
    "16 8D 04 49 8D 04 C2 53 50 8B 45 0C 8B 00 03 C1 8D 0C 40 8D 14 CA 52 E8 20 10 "
    "00 00 83 C4 0C 5B EB 12 8B 4D 0C 8B 11 03 D0 8D 7D 0C 89 55 0C E8 8E 04 00 00 "
    "8B 45 08 8B 00 8B 16 8D 0C 40 5F 8D 04 CA 5E 8B E5 5D C2 08 00";
const char* const kPmGrowCode = // RVA 0x8ED70, 71 bytes
    "8B 07 3B 46 08 76 3A 8B 4E 14 0F AF C8 89 4E 08 8B 07 8D 14 40 8B C1 8D 04 40 "
    "03 C0 03 C0 03 C0 03 D2 50 03 D2 89 46 10 8B 06 03 D2 50 89 56 0C FF 15 {A92DC} 89 "
    "06 8B 0F 83 C4 08 89 4E 04 C3 8B D0 89 56 04 C3";
const char* const kPmInsertFrontCode = // RVA 0x8EB20, 112 bytes
    "55 8B EC 8B 46 04 8B 4D 08 53 8D 1C 40 03 DB 57 8B 39 03 DB 03 F8 03 DB 3B 7E "
    "08 76 30 8B 46 14 0F AF C7 89 46 08 8D 04 40 03 C0 03 C0 03 C0 8D 14 7F 03 D2 "
    "50 03 D2 89 46 10 8B 06 03 D2 50 89 56 0C FF 15 {A92DC} 83 C4 08 89 06 8B 4D 08 8B "
    "06 89 7E 04 8B 09 53 50 8D 14 49 8D 04 D0 50 E8 65 0D 00 00 8B 06 83 C4 0C 5F "
    "5B 5D C2 04 00";

// code bytes of a module: "XX" a byte, "??" any byte, "{RVA}" the 4-byte address base + RVA (a relocation)
bool ModCodeIs(const uint8_t* base, uint32_t rva, const char* hex) {
    const uint8_t* p = base + rva;
    for (const char* s = hex; *s;) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s == '{') {
            char* e = nullptr;
            const uint32_t r = strtoul(s + 1, &e, 16);
            if (!e || *e != '}') return false;
            if (*(const uint32_t*)p != (uint32_t)(uintptr_t)base + r) return false;
            p += 4;
            s = e + 1;
            continue;
        }
        if (s[0] != '?' && *p != (uint8_t)strtoul(std::string(s, 2).c_str(), nullptr, 16)) return false;
        p++;
        s += 2;
    }
    return true;
}

typedef void(__thiscall* cs_copy_t)(void* self, const void* from); // Union CStringA (0x14 bytes)
typedef void(__thiscall* cs_dtor_t)(void* self);
typedef uint32_t(__thiscall* cs_eq_t)(const void* self, const void* other);
typedef void*(__cdecl* um_realloc_t)(void*, size_t); // Union's memory (Shw32 ordinals 257, 258, 259)
typedef void*(__cdecl* um_malloc_t)(size_t);
typedef void(__cdecl* um_free_t)(void*);
cs_copy_t g_csCopy = nullptr;
cs_dtor_t g_csDtor = nullptr;
cs_eq_t g_csEq = nullptr;
um_realloc_t g_umRealloc = nullptr;
um_malloc_t g_umMalloc = nullptr;
um_free_t g_umFree = nullptr;
void* o_PmInsert = nullptr; // the originals (trampolines)
void* o_PmSearch = nullptr;
uint32_t g_pmInsertSite = 0, g_pmSearchSite = 0; // return addresses of kPmFn's two calls
bool g_pmReady = false, g_pmVerify = false;

struct PmItem { // = one map entry: the name (Union CStringA) and the value
    uint8_t key[0x14];
    uint32_t value;
};
static_assert(sizeof(PmItem) == 24, "map entry");
std::vector<PmItem> g_pmItems; // the inserts of the running kPmFn, in list order
uint8_t* g_pmMap = nullptr;    // its map object while they are collected
DWORD g_pmTid = 0;
uint8_t* g_pmIndexed = nullptr; // map data the index belongs to (until the next kPmFn or the end of the load)
std::vector<uint32_t> g_pmHash; // open addressing: entry + 1, 0 = free
uint32_t g_pmHashMask = 0;
uint8_t g_pmTested[256];        // toupper table for which operator== was compared character by character
int g_pmTestState = 0;          // 0 not yet, 1 the same as the table, -1 different
int g_pmBuilds = 0, g_pmNames = 0, g_pmEntries = 0, g_pmSame = 0, g_pmOneByOne = 0;
int g_pmChecked = 0, g_pmMismatch = 0;
int64_t g_pmLookups = 0, g_pmLookOrig = 0;
int g_pmLookChecked = 0, g_pmLookMismatch = 0;

inline uint8_t* PmData(const uint8_t* map) { return *(uint8_t* const*)(map + 4); }
inline uint32_t PmLen(const uint8_t* cs) { return *(const uint32_t*)(cs + 0xC); }
inline const uint8_t* PmChars(const uint8_t* cs) { return *(const uint8_t* const*)(cs + 8); }
inline bool PmAscii(const uint8_t* cs) {
    const uint8_t* p = PmChars(cs);
    for (uint32_t i = 0, n = PmLen(cs); i < n; i++)
        if ((uint8_t)(p[i] - 1) >= 0x7F) return false; // 1..0x7F only
    return true;
}
// the same name for Union's order: the same length and the same characters after toupper
inline bool PmSame(const uint8_t* a, const uint8_t* b) {
    const uint32_t n = PmLen(a);
    if (n != PmLen(b)) return false;
    const uint8_t *pa = PmChars(a), *pb = PmChars(b);
    for (uint32_t i = 0; i < n; i++)
        if (g_ucTable[pa[i]] != g_ucTable[pb[i]]) return false;
    return true;
}
inline uint32_t PmHash(const uint8_t* cs) {
    const uint8_t* p = PmChars(cs);
    const uint32_t n = PmLen(cs);
    uint32_t h = 2166136261u ^ n;
    for (uint32_t i = 0; i < n; i++) h = (h ^ g_ucTable[p[i]]) * 16777619u;
    return h ^ (h >> 15);
}

// Union's operator== (lengths, then _mbsicmp) against the toupper table, for every pair of characters 1..0x7F: if
// they agree, two names of these characters are equal for operator== exactly when they are equal for operator<
// (both compare character by character). Once per toupper table.
bool PmCharTest() {
    if (g_pmTestState != 0 && memcmp(g_pmTested, g_ucTable, 256) == 0) return g_pmTestState > 0;
    char ca[2] = {}, cb[2] = {};
    uint8_t sa[0x14] = {}, sb[0x14] = {}; // what operator== reads: +8 characters, +0xC length
    *(char**)(sa + 8) = ca;
    *(char**)(sb + 8) = cb;
    *(uint32_t*)(sa + 0xC) = *(uint32_t*)(sb + 0xC) = 1;
    int bad = 0, bx = 0, by = 0;
    for (int x = 1; x < 0x80; x++)
        for (int y = 1; y < 0x80; y++) {
            ca[0] = (char)x;
            cb[0] = (char)y;
            if ((g_csEq(sa, sb) != 0) != (g_ucTable[x] == g_ucTable[y]) && bad++ == 0) bx = x, by = y;
        }
    memcpy(g_pmTested, g_ucTable, 256);
    g_pmTestState = bad ? -1 : 1;
    if (bad)
        Log("zParserExtender name map: Union's operator== and toupper differ for %d pairs of characters (first 0x%02X "
            "0x%02X) - Union's own insert", bad, bx, by);
    return !bad;
}

__declspec(naked) void __cdecl PmCallInsert(uint8_t* map, const void* key, const uint32_t* value) {
    __asm {
        push ebx
        mov ebx, [esp + 8]
        push dword ptr [esp + 16]
        push dword ptr [esp + 16]
        call dword ptr [o_PmInsert]
        pop ebx
        ret
    }
}
__declspec(naked) uint32_t __cdecl PmCallSearch(uint8_t* map, const void* key) {
    __asm {
        mov eax, [esp + 4]
        push dword ptr [esp + 8]
        call dword ptr [o_PmSearch]
        ret
    }
}

void PmDropIndex() {
    g_pmIndexed = nullptr;
}

// the original's capacity after inserting n names one by one: it grows to growth x (count + 1) when full
void PmCapacity(uint32_t n, uint32_t growth, uint32_t& cap, uint32_t& grown) {
    cap = grown = 0;
    while (cap < n) {
        grown = cap + 1;
        cap = growth * grown;
    }
}

void PmBuild(uint8_t* map) {
    uint8_t* data = PmData(map);
    std::vector<PmItem>& items = g_pmItems;
    const uint32_t n = (uint32_t)items.size();
    // test run: Union's own inserts, one by one, into a second map
    uint8_t refData[0x1C] = {}, refMap[8] = {};
    if (g_pmVerify) {
        *(void**)refData = g_umMalloc(0);
        *(uint32_t*)(refData + 0x14) = *(const uint32_t*)(data + 0x14);
        *(uint32_t*)(refData + 0x18) = 1;
        *(uint8_t**)(refMap + 4) = refData;
        for (PmItem& it : items) PmCallInsert(refMap, it.key, &it.value);
    }
    // Union's order (operator<, part 14's table); equal names keep their list order
    std::vector<uint32_t> ord(n);
    for (uint32_t i = 0; i < n; i++) ord[i] = i;
    std::stable_sort(ord.begin(), ord.end(),
                     [&](uint32_t a, uint32_t b) { return UcLess(items[a].key, items[b].key) != 0; });
    // a name the map has already: Map::Insert keeps the entry (the first name) and takes the new value
    std::vector<PmItem> out;
    out.reserve(n);
    for (uint32_t i = 0; i < n;) {
        uint32_t j = i + 1;
        while (j < n && !UcLess(items[ord[i]].key, items[ord[j]].key)) j++;
        PmItem e = items[ord[i]];
        e.value = items[ord[j - 1]].value;
        for (uint32_t k = i + 1; k < j; k++) g_csDtor(items[ord[k]].key);
        g_pmSame += (int)(j - i - 1);
        out.push_back(e);
        i = j;
    }
    items.clear();
    const uint32_t u = (uint32_t)out.size();
    uint32_t cap, grown;
    PmCapacity(u, *(const uint32_t*)(data + 0x14), cap, grown);
    uint8_t* arr = (uint8_t*)g_umRealloc(*(void**)data, cap * sizeof(PmItem));
    *(void**)data = arr;
    memcpy(arr, out.data(), u * sizeof(PmItem));
    *(uint32_t*)(data + 4) = u;
    *(uint32_t*)(data + 8) = cap;
    *(uint32_t*)(data + 0xC) = grown * (uint32_t)sizeof(PmItem);
    *(uint32_t*)(data + 0x10) = cap * (uint32_t)sizeof(PmItem);
    g_pmBuilds++;
    g_pmNames += (int)n;
    g_pmEntries += (int)u;
    if (g_pmVerify) {
        const uint8_t* ref = *(uint8_t* const*)refData;
        int diff = memcmp(refData + 4, data + 4, 16) != 0 ? 1 : 0; // count, capacity, sizes
        const uint32_t rn = *(const uint32_t*)(refData + 4);
        for (uint32_t i = 0; i < u && i < rn; i++) {
            const uint8_t* a = arr + i * sizeof(PmItem);
            const uint8_t* b = ref + i * sizeof(PmItem);
            if (PmLen(a) != PmLen(b) || memcmp(PmChars(a), PmChars(b), PmLen(a)) != 0 ||
                *(const uint32_t*)(a + 0x14) != *(const uint32_t*)(b + 0x14))
                diff++;
        }
        g_pmChecked += (int)u;
        if (diff && (g_pmMismatch += diff) == diff)
            Log("zParserExtender name map check: %d differences (%u entries, Union's own %u)", diff, u, rn);
        for (uint32_t i = 0; i < rn; i++) g_csDtor((void*)(ref + i * sizeof(PmItem)));
        g_umFree(*(void**)refData);
    }
    // the index for the lookups that follow
    uint32_t size = 64;
    while (size < 2 * u) size *= 2;
    g_pmHash.assign(size, 0);
    g_pmHashMask = size - 1;
    for (uint32_t i = 0; i < u; i++) {
        uint32_t h = PmHash(arr + i * sizeof(PmItem));
        while (g_pmHash[h & g_pmHashMask]) h++;
        g_pmHash[h & g_pmHashMask] = i + 1;
    }
    g_pmIndexed = data;
}

// the end of kPmFn's list: one map, or Union's own inserts one by one where the names need them
void PmFinish() {
    uint8_t* map = g_pmMap;
    g_pmMap = nullptr;
    bool fast = true;
    for (const PmItem& it : g_pmItems)
        if (!PmAscii(it.key)) {
            fast = false;
            break;
        }
    if (fast) {
        PmBuild(map);
        return;
    }
    g_pmOneByOne++;
    for (PmItem& it : g_pmItems) {
        PmCallInsert(map, it.key, &it.value);
        g_csDtor(it.key);
    }
    g_pmItems.clear();
}

// kPmFn's Map::Insert (ebx = map; name, &value): 0 = done here, 1 = Union's insert
int __cdecl PmInsert(uint8_t* map, const uint8_t* key, const uint32_t* pvalue) {
    const DWORD tid = GetCurrentThreadId();
    if (map != g_pmMap || tid != g_pmTid) {
        g_pmIndexed = nullptr; // a new kPmFn: its own map
        const uint8_t* d = PmData(map);
        if (g_pmMap || !g_ucOn || tid != g_ucTid || !d || *(const uint32_t*)(d + 4) != 0 ||
            *(const uint32_t*)(d + 8) != 0 || *(const uint32_t*)(d + 0x14) == 0 || !PmCharTest())
            return 1;
        g_pmMap = map;
        g_pmTid = tid;
        g_pmItems.clear();
    }
    const uint32_t value = *pvalue; // the list node's data field (node + 4); the node's next pointer follows
    g_pmItems.emplace_back();
    PmItem& it = g_pmItems.back();
    g_csCopy(it.key, key);
    it.value = value;
    if (*(const uint32_t*)(uintptr_t)(value + 4) == 0) PmFinish(); // the last node
    return 0;
}

// kPmFn's Map::Search (eax = map; name): the entry's index, the count when the map does not have the name, -2 = Union's
int __cdecl PmSearch(uint8_t* map, const uint8_t* key) {
    uint8_t* data = PmData(map);
    if (!g_pmIndexed || data != g_pmIndexed || GetCurrentThreadId() != g_pmTid) return -2;
    if (!PmAscii(key)) {
        g_pmLookOrig++;
        return -2;
    }
    const uint8_t* arr = *(uint8_t* const*)data;
    const uint32_t count = *(const uint32_t*)(data + 4);
    uint32_t found = count;
    for (uint32_t h = PmHash(key);; h++) {
        const uint32_t e = g_pmHash[h & g_pmHashMask];
        if (!e) break;
        if (PmSame(arr + (e - 1) * sizeof(PmItem), key)) {
            found = e - 1;
            break;
        }
    }
    g_pmLookups++;
    if (g_pmVerify) { // what kPmFn makes of Union's search: the entry when operator== agrees, else none
        const uint32_t r = PmCallSearch(map, key);
        const uint32_t game = r < count && g_csEq(arr + r * sizeof(PmItem), key) ? r : count;
        g_pmLookChecked++;
        if (game != found && ++g_pmLookMismatch <= 5)
            Log("zParserExtender name map lookup check: %u / Union %u (of %u)", found, game, count);
    }
    return (int)found;
}

__declspec(naked) void h_PmInsert() {
    __asm {
        mov ecx, [esp]
        cmp ecx, g_pmInsertSite
        jne orig
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        push ebx
        call PmInsert
        add esp, 12
        test eax, eax
        jnz orig
        ret 8
    orig:
        jmp dword ptr [o_PmInsert]
    }
}
__declspec(naked) void h_PmSearch() {
    __asm {
        mov ecx, [esp]
        cmp ecx, g_pmSearchSite
        jne orig
        push eax
        push dword ptr [esp + 8]
        push eax
        call PmSearch
        add esp, 8
        cmp eax, -2
        je again
        add esp, 4
        ret 4
    again:
        pop eax
    orig:
        jmp dword ptr [o_PmSearch]
    }
}

void PmLoadEnd() {
    if (g_pmMap) { // a list that did not end (should not happen): Union's own inserts
        uint8_t* map = g_pmMap;
        g_pmMap = nullptr;
        for (PmItem& it : g_pmItems) {
            PmCallInsert(map, it.key, &it.value);
            g_csDtor(it.key);
        }
        g_pmItems.clear();
        Log("zParserExtender name map: list without its end - inserted by Union's code");
    }
    g_pmIndexed = nullptr;
}

void PmInstall() {
    if (!g_ucReady) return; // part 14: the checked Shw32.dll and its toupper table
    uint8_t* base = (uint8_t*)GetModuleHandleA("zParserExtender.dll");
    HMODULE shw = GetModuleHandleA("Shw32.dll");
    if (!base || !shw) return;
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage < 0xAA000) {
        Log("zParserExtender name map: other zParserExtender.dll (image 0x%X bytes) - left as it is",
            (unsigned)nt->OptionalHeader.SizeOfImage);
        return;
    }
    struct { uint32_t rva; const char* code; const char* name; } fns[] = {
        {kPmFn, kPmFnCode, "map builder"},        {kPmInsert, kPmInsertCode, "Map::Insert"},
        {kPmInsertPair, kPmInsertPairCode, "Insert pair"}, {kPmSearch, kPmSearchCode, "Map::Search"},
        {kPmInsertAt, kPmInsertAtCode, "insert at"},  {kPmGrow, kPmGrowCode, "grow"},
        {kPmInsertFront, kPmInsertFrontCode, "insert in front"}};
    for (const auto& f : fns)
        if (!ModCodeIs(base, f.rva, f.code)) {
            Log("zParserExtender name map: other code in zParserExtender.dll (%s, RVA 0x%X) - left as it is", f.name,
                (unsigned)f.rva);
            return;
        }
    // the functions the code calls through its imports must be Union's
    g_csEq = *(cs_eq_t*)(base + kPmIatEq);
    g_csCopy = *(cs_copy_t*)(base + kPmIatCopy);
    g_csDtor = *(cs_dtor_t*)(base + kPmIatDtor);
    g_umRealloc = *(um_realloc_t*)(base + kPmIatRealloc);
    g_umMalloc = *(um_malloc_t*)(base + kPmIatMalloc);
    g_umFree = *(um_free_t*)(base + kPmIatFree);
    if ((void*)g_csEq != (void*)GetProcAddress(shw, "??8CStringA@Common@@QBEIABV01@@Z") ||
        (void*)g_csCopy != (void*)GetProcAddress(shw, "??0CStringA@Common@@QAE@ABV01@@Z") ||
        (void*)g_csDtor != (void*)GetProcAddress(shw, "??1CStringA@Common@@UAE@XZ") ||
        (void*)g_umRealloc != (void*)GetProcAddress(shw, MAKEINTRESOURCEA(257)) ||
        (void*)g_umMalloc != (void*)GetProcAddress(shw, MAKEINTRESOURCEA(258)) ||
        (void*)g_umFree != (void*)GetProcAddress(shw, MAKEINTRESOURCEA(259))) {
        Log("zParserExtender name map: its imports lead elsewhere - left as it is");
        return;
    }
    // operator== as part 15 assumes it: lengths, then _mbsicmp of msvcr100 (character by character)
    const uint8_t* eq = (const uint8_t*)g_csEq;
    HMODULE crt = GetModuleHandleA("msvcr100.dll");
    const void* mbsicmp = crt ? (const void*)GetProcAddress(crt, "_mbsicmp") : nullptr;
    if (!CodeIs(eq, "55 8B EC 8B 41 0C 8B 55 08 85 C0 75 13 83 7A 0C 00 75 09 B8 01 00 00 00 5D C2 04 00 85 C0 74 1F "
                    "3B 42 0C 75 1A 8B 42 08 8B 49 08 50 51 FF 15 ?? ?? ?? ?? 83 C4 08 F7 D8 1B C0 40 5D C2 04 00 33 "
                    "C0 5D C2 04 00") ||
        !mbsicmp || **(void* const* const*)(eq + 0x2F) != mbsicmp) {
        Log("zParserExtender name map: other CStringA::operator== in Shw32.dll - left as it is");
        return;
    }
    g_pmInsertSite = (uint32_t)(uintptr_t)(base + kPmInsertSite);
    g_pmSearchSite = (uint32_t)(uintptr_t)(base + kPmSearchSite);
    if (!HookFunction("zParserExtender Map::Insert", (uintptr_t)(base + kPmInsert), "55 8B EC 6A FF 68 ?? ?? ?? ??",
                      (void*)&h_PmInsert, &o_PmInsert, kJumpIndirect))
        return;
    if (!HookFunction("zParserExtender Map::Search", (uintptr_t)(base + kPmSearch), "55 8B EC 8B 48 04 83 EC 08",
                      (void*)&h_PmSearch, &o_PmSearch, kJumpIndirect))
        g_pmSearchSite = 0; // the map still in one go; the lookups Union's
    g_pmReady = true;
    Log("zParserExtender name map: built in one go while loading, lookups through an index (zParserExtender.dll at "
        "%p)", base);
}

bool InModule(const void* p, uint8_t* base, uint32_t size) {
    return (const uint8_t*)p >= base && (const uint8_t*)p < base + size;
}
uint8_t* RelTarget(uint8_t* call) { return call + 5 + *(int32_t*)(call + 1); } // E8 rel32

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
// jump took (5 bytes and a filler byte - the D3D11 renderer's hook, g2a_avx2.dll); that mod reaches the game's code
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

// part 8, New Balance: 'to' must be Union_ABi.dll's known hook of InsertInLists, and the function that hook calls the
// game's (its first five bytes, then a jump into the game's function behind them). Returns Union_ABi's byte "I put
// the objects in myself", null if not (why: for the log).
const uint8_t* WlAbiHook(uintptr_t to, std::string& why) {
    const uint8_t* base = (const uint8_t*)GetModuleHandleA("Union_ABi.dll");
    if (!base) return nullptr;
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage < kAbiWlFlag + 0x1000 || to != (uintptr_t)base + kAbiWlHook) {
        why = ", Union_ABi.dll: another hook";
        return nullptr;
    }
    if (!ModCodeIs(base, kAbiWlHook, kAbiWlHookCode) || !ModCodeIs(base, kAbiWlNull, kAbiWlNullCode) ||
        !ModCodeIs(base, kAbiWlPass, kAbiWlPassCode)) {
        why = ", Union_ABi.dll: other code in its hook";
        return nullptr;
    }
    const uintptr_t obj = PeekPtr((uintptr_t)base + kAbiWlNext); // the hook calls [[[+564BB8] + 4]]
    const uintptr_t slot = obj ? PeekPtr(obj + 4) : 0;
    const uint8_t* next = slot ? (const uint8_t*)PeekPtr(slot) : nullptr;
    if (!next || !Readable(next, 16) || !CodeIs(next, "56 8B F2 85 F6") || JumpTo(next + 5) != A_W_InsertInLists + 5) {
        char buf[128] = ", Union_ABi.dll's hook calls unreadable code";
        if (next && Readable(next, 10))
            sprintf_s(buf, ", Union_ABi.dll's hook calls %08X: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                      (unsigned)(uintptr_t)next, next[0], next[1], next[2], next[3], next[4], next[5], next[6], next[7],
                      next[8], next[9]);
        why = buf;
        return nullptr;
    }
    return base + kAbiWlFlag;
}

void PatchAbiLocks() {
    HMODULE mod = GetModuleHandleA("Union_ABi.dll");
    if (!mod) return;
    uint8_t* base = (uint8_t*)mod;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    uint32_t size = nt->OptionalHeader.SizeOfImage;
    if (size < kAbiFn + 0x1A0) return;
    uint8_t* fn = base + kAbiFn;
    // the code must be exactly the known one (also the other mod's version)
    uint8_t want[0x1A0];
    bool wild[0x1A0];
    int n = 0;
    for (const char* p = kAbiCode; *p && n < 0x1A0;) {
        while (*p == ' ') p++;
        if (!*p) break;
        wild[n] = p[0] == '?';
        want[n] = wild[n] ? 0 : (uint8_t)strtoul(std::string(p, 2).c_str(), nullptr, 16);
        n++;
        p += 2;
    }
    if (n != 0x1A0) return;
    for (int i = 0; i < n; i++)
        if (!wild[i] && fn[i] != want[i]) {
            Log("New Balance chest locks: Union_ABi.dll has other code - left as it is");
            return;
        }
    AbiLock a = {};
    a.tdDst = *(void**)(fn + AB_TD_DST);
    a.tdSrc = *(void**)(fn + AB_TD_SRC);
    a.cast = (decltype(a.cast))RelTarget(fn + AB_CAST);
    a.empty = *(const char**)(fn + AB_EMPTY);
    a.assign = (decltype(a.assign))RelTarget(fn + AB_ASSIGN);
    void** randSlot = *(void***)(fn + AB_RAND);
    a.r = *(const char**)(fn + AB_R);
    a.l = *(const char**)(fn + AB_L);
    a.append = (decltype(a.append))RelTarget(fn + AB_APPEND);
    bool ok = InModule(a.tdDst, base, size) && InModule(a.tdSrc, base, size) && InModule((void*)a.cast, base, size) &&
              InModule(a.empty, base, size) && InModule((void*)a.assign, base, size) && InModule(randSlot, base, size) &&
              InModule(a.r, base, size) && InModule(a.l, base, size) && InModule((void*)a.append, base, size) &&
              strcmp((const char*)a.tdDst + 8, ".?AVoCMobContainer@Gothic_II_Addon@@") == 0 &&
              strcmp((const char*)a.tdSrc + 8, ".?AVzCVob@Gothic_II_Addon@@") == 0 && a.empty[0] == 0 &&
              strcmp(a.r, "R") == 0 && strcmp(a.l, "L") == 0;
    // the imported function must be the C runtime's rand of the module it comes from
    HMODULE crt = nullptr;
    if (ok) {
        a.rnd = (int(__cdecl*)())*randSlot;
        ok = GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCSTR)a.rnd, &crt) && crt && GetProcAddress(crt, "rand") == (FARPROC)a.rnd;
    }
    if (!ok || fn[AB_EXIT] != 0x8D) {
        Log("New Balance chest locks: unexpected references in Union_ABi.dll - left as it is");
        return;
    }
    g_abi = a;
    uint8_t* at = fn + AB_LOOP;
    DWORD old;
    if (!VirtualProtect(at, 10, PAGE_EXECUTE_READWRITE, &old)) return;
    at[0] = 0xE8; // call AbiLockLoop
    *(int32_t*)(at + 1) = (int32_t)((uintptr_t)&AbiLockLoop - (uintptr_t)(at + 5));
    at[5] = 0xE9; // jmp to the end of the original loop
    *(int32_t*)(at + 6) = (int32_t)((uintptr_t)(fn + AB_EXIT) - (uintptr_t)(at + 10));
    VirtualProtect(at, 10, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 10);
    Log("New Balance chest locks: Union_ABi.dll+%X walks the object list once (was quadratic)", kAbiFn);
}

// ---------------------------------------------------------------- 26. the way net: waypoints put in and looked up
typedef void(__thiscall* wn_unarchive_t)(void*, void*);
typedef void(__thiscall* wn_insert_t)(void*, void*);
typedef int(__cdecl* wn_compare_t)(void*, void*);
typedef void(__thiscall* wp_dtor_t)(void*);
const uintptr_t A_WN_Unarchive = 0x007B2200;
const uint32_t kWnUnarchiveLen = 0x614, kWnUnarchiveFnv = 0x2F81C121;
const uint32_t kWnInsertLen = 0x77, kWnInsertFnv = 0x2E643962;
const uint32_t kWnCompareLen = 0x14F, kWnCompareFnv = 0xBC01F3F4;
const uint32_t kWpDtorLen = 0xB0, kWpDtorFnv = 0xF31575B1;
const uintptr_t A_WP_Dtor = 0x007AFA80;
wn_insert_t const p_WnInsertSort = (wn_insert_t)0x007B4080; // zCListSort<zCWaypoint>::InsertSort
wn_compare_t const p_WnCompare = (wn_compare_t)0x007AF620;  // zCWayNet::SortWpList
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

bool g_kmPrime = false; // KmLib's own search runs once for every way net read

void __fastcall h_WN_Unarchive(uint8_t* net, void*, void* arc) {
    WnForget();
    if (g_wnOn && net && g_wlLoad > 0 && !*(void**)(net + 0x30) && *(void**)(net + 0x28) == (void*)p_WnCompare) {
        g_wnList = net + 0x28;
        g_wnReading = true;
    }
    o_WN_Unarchive(net, arc);
    g_wnReading = false;
    g_kmPrime = true;
}

void __fastcall h_WP_Dtor(uint8_t* wp) {
    if (g_wnList) WnForget();
    o_WP_Dtor(wp);
}

// KmLib.dll (The Chronicles of Myrtana: Archolos): what it puts in GetWaypoint's place, with the world and the name
const char kKmWaypointCode[] = // RVA 0x3BB0, 451 bytes
    "55 8B EC 83 EC 1C A1 {3F00C} 33 C5 89 45 FC 8B C1 53 89 45 EC 8B DA 56 8B 80 90 00 00 00 33 D2 57 8B 78 30 8B C7 "
    "85 C0 74 0D 0F 1F 44 00 00 8B 40 08 42 85 C0 75 F8 39 15 {3F840} 0F 84 8A 00 00 00 E8 07 19 00 00 C7 45 F4 00 00 "
    "00 00 85 FF 74 59 8B 4F 04 8D 49 5C E8 D1 D9 FF FF 8B D0 B9 05 15 00 00 0F BE 32 42 85 F6 74 16 66 90 8B C1 8D 52 "
    "01 C1 E1 05 03 CE 0F BE 72 FF 03 C8 85 F6 75 EC 8D 45 F4 89 4D F8 50 8D 45 F8 50 E8 DC 1D 00 00 50 83 C0 10 50 51 "
    "8D 45 E4 50 E8 FD 1D 00 00 8B 7F 08 FF 45 F4 85 FF 75 A7 8B 45 EC 33 D2 8B 80 90 00 00 00 8B 40 30 85 C0 74 09 90 "
    "8B 40 08 42 85 C0 75 F8 89 15 {3F840} 8B CB E8 5B D9 FF FF 8B D0 B9 05 15 00 00 0F BE 32 42 85 F6 74 14 8B C1 8D "
    "52 01 C1 E1 05 03 CE 0F BE 72 FF 03 C8 85 F6 75 EC 8B 3D {41E50} 8B D7 89 4D F0 8B 42 04 80 78 0D 00 0F 85 8C 00 "
    "00 00 39 48 10 73 05 8B 40 08 EB 04 8B D0 8B 00 80 78 0D 00 74 EC 3B D7 74 74 3B 4A 10 72 6F 8B F7 8B 46 04 80 78 "
    "0D 00 75 1D 39 48 10 73 05 8B 40 08 EB 04 8B F0 8B 00 80 78 0D 00 74 EC 3B F7 74 05 3B 4E 10 73 23 8D 45 F0 89 45 "
    "F8 8D 45 F8 51 50 51 E8 9A 21 00 00 50 83 C0 10 50 56 8D 45 F8 50 E8 BB 21 00 00 8B 75 F8 8B 45 EC 33 C9 8B 56 14 "
    "8B 80 90 00 00 00 8B 40 30 85 C0 74 0F 0F 1F 00 3B CA 74 1B 8B 40 08 41 85 C0 75 F4 5F 5E 33 C0 5B 8B 4D FC 33 CD "
    "E8 9F 84 00 00 8B E5 5D C3 8B 4D FC 8B 40 04 33 CD 5F 5E 5B E8 8B 84 00 00 8B E5 5D C3";
const uint32_t kKmWaypointRva = 0x3BB0, kKmTime = 0x64A59E50, kKmSize = 0x47000;
typedef void*(__fastcall* km_getwp_t)(uint8_t*, const uint8_t*);
km_getwp_t o_KmWaypoint = nullptr;
bool g_kmTried = false;

// the first waypoint of the list with this name, nullptr: none; (void*)-1: ask KmLib
void* WnFirst(const uint8_t* name) {
    size_t lo = 0, hi = g_wnNodes.size();
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (!WnLinked(mid)) return (void*)-1;
        const uint8_t* wp = *(uint8_t**)(g_wnNodes[mid] + 4);
        if (!wp) return (void*)-1;
        if (WpCompare(name, wp) > 0) lo = mid + 1;
        else hi = mid;
    }
    if (!WnLinked(lo)) return (void*)-1;
    if (lo == g_wnNodes.size()) return nullptr;
    uint8_t* wp = *(uint8_t**)(g_wnNodes[lo] + 4);
    if (!wp) return (void*)-1;
    return WpCompare(name, wp) == 0 ? wp : nullptr;
}

void* __fastcall h_KmWaypoint(uint8_t* world, const uint8_t* name) {
    if (!world || !name || g_kmPrime || !g_wnList || InterlockedExchange(&g_wpBusy, 1)) {
        g_kmPrime = false;
        return o_KmWaypoint(world, name);
    }
    const uint8_t* net = *(uint8_t**)(world + 0x90);
    const bool noted = net && g_wnList == net + 0x28 && !g_wnReading && !g_wnNodes.empty();
    void* r = noted ? WnFirst(name) : (void*)-1;
    if (noted && r == (void*)-1) WnForget();
    InterlockedExchange(&g_wpBusy, 0);
    if (r == (void*)-1) return o_KmWaypoint(world, name);
    g_wpCalls++;
    if (g_wpVerify) { // test runs: KmLib's own search must find the same waypoint
        g_wpChecked++;
        if (o_KmWaypoint(world, name) != r) g_wpMismatch++;
    }
    return r;
}

void KmInstall() { // at the start of every load until it is there: the scripts load it
    if (g_kmTried || !g_wnOn) return;
    const uint8_t* base = (const uint8_t*)GetModuleHandleA("KmLib.dll");
    if (!base) return;
    g_kmTried = true;
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != kKmTime || nt->OptionalHeader.SizeOfImage != kKmSize ||
        !ModCodeIs(base, kKmWaypointRva, kKmWaypointCode)) {
        Log("KmLib.dll: another build (time stamp %08X, image size %X) - its waypoint search left as it is",
            (unsigned)nt->FileHeader.TimeDateStamp, (unsigned)nt->OptionalHeader.SizeOfImage);
        return;
    }
    HookFunction("KmLib waypoint search", (uintptr_t)base + kKmWaypointRva, "55 8B EC 83 EC 1C", (void*)&h_KmWaypoint,
                 (void**)&o_KmWaypoint, kJumpIndirect);
}

bool WnInstall() {
    if (Fnv((const uint8_t*)A_WN_Unarchive, kWnUnarchiveLen) != kWnUnarchiveFnv ||
        Fnv((const uint8_t*)p_WnInsertSort, kWnInsertLen) != kWnInsertFnv ||
        Fnv((const uint8_t*)p_WnCompare, kWnCompareLen) != kWnCompareFnv ||
        Fnv((const uint8_t*)A_WP_Dtor, kWpDtorLen) != kWpDtorFnv) {
        Log("way net: other code in zCWayNet::Unarchive (%s), InsertSort (%s), SortWpList (%s) or ~zCWaypoint (%s) - left "
            "as it is", ExeDiff(A_WN_Unarchive, kWnUnarchiveLen).c_str(),
            ExeDiff((uintptr_t)p_WnInsertSort, kWnInsertLen).c_str(), ExeDiff((uintptr_t)p_WnCompare, kWnCompareLen).c_str(),
            ExeDiff(A_WP_Dtor, kWpDtorLen).c_str());
        return false;
    }
    // the third place has InsertSort inline (a way's left waypoint): instead of it
    //   mov eax,[esp+1Ch] (the net); push esi (the waypoint); lea ecx,[eax+28h]; call WnInsert; mov ebx,[esp+15Ch];
    //   jmp behind it - as the inline code leaves the registers that are read afterwards
    const int32_t rel = (int32_t)((uintptr_t)&WnInsert - 0x007B25B1);
    char code[80];
    sprintf_s(code, "8B 44 24 1C 56 8D 48 28 E8 %02X %02X %02X %02X 8B 9C 24 5C 01 00 00 EB 51", rel & 0xFF, (rel >> 8) & 0xFF,
              (rel >> 16) & 0xFF, (rel >> 24) & 0xFF);
    bool ok = HookFunction("WP_Dtor", A_WP_Dtor, PROLOGUE_A, (void*)&h_WP_Dtor, (void**)&o_WP_Dtor);
    ok = ok && HookFunction("WN_Unarchive", A_WN_Unarchive, PROLOGUE_A, (void*)&h_WN_Unarchive, (void**)&o_WN_Unarchive);
    ok = ok && RedirectCall("way net: waypoint put in", 0x007B23F2, (uintptr_t)p_WnInsertSort, (void*)&WnInsert);
    ok = ok && RedirectCall("way net: right waypoint put in", 0x007B271B, (uintptr_t)p_WnInsertSort, (void*)&WnInsert);
    ok = ok && PatchBytes("way net: left waypoint put in", 0x007B25A4,
                          "8B 44 24 1C B9 B4 83 8D 00 8D 58 28 E8 2B 3F DB FF 33 ED 3B C5 74", code);
    g_wnOn = ok; // (otherwise the places that were changed call the game's InsertSort)
    return ok;
}

// ---------------------------------------------------------------- 27. the characters' ray caches
typedef void(__thiscall* rc_dtor_t)(void*);
const uintptr_t A_RC_Dtor = 0x005D3170; // zCRayCache::~zCRayCache (cache: first element +0, next cache +4)
const uint32_t kRcDtorLen = 0x95, kRcDtorFnv = 0x0C49FBA5;
uint8_t** const p_rcFirst = (uint8_t**)0x00982E78; // zCRayCache::s_anchor
rc_dtor_t o_RC_Dtor = nullptr;
std::unordered_map<uint8_t*, uint8_t*> g_rcBefore; // cache -> the one in front of it (nullptr: it is the first)
uint8_t* g_rcSeen = nullptr;                       // the first one when the list was looked at last
bool g_rcVerify = false;
int g_rcOut = 0, g_rcChecked = 0, g_rcMismatch = 0;

void RcForget() {
    g_rcBefore.clear();
    g_rcSeen = nullptr;
}

bool RcTakeOut(uint8_t* cache) {
    uint8_t* first = *p_rcFirst;
    if (first != g_rcSeen) { // new ones, always at the start
        uint8_t* before = nullptr;
        for (uint8_t* c = first; c; before = c, c = *(uint8_t**)(c + 4)) {
            auto known = g_rcBefore.find(c);
            if (known != g_rcBefore.end()) { // the rest is as it was
                known->second = before;
                break;
            }
            g_rcBefore.emplace(c, before);
        }
        g_rcSeen = first;
    }
    auto it = g_rcBefore.find(cache);
    if (it == g_rcBefore.end()) return false;
    uint8_t* before = it->second;
    uint8_t* after = *(uint8_t**)(cache + 4);
    uint8_t** link = before ? (uint8_t**)(before + 4) : p_rcFirst;
    if (*link != cache || (!before && !after)) return false; // the last one of all: the game also clears its lists then
    if (g_rcVerify) { // test run: the walk of the game
        g_rcChecked++;
        uint8_t** at = p_rcFirst;
        while (*at && *at != cache) at = (uint8_t**)(*at + 4);
        if (at != link) g_rcMismatch++;
    }
    *link = after;
    g_rcBefore.erase(it);
    if (after) g_rcBefore[after] = before;
    if (!before) g_rcSeen = after;
    return true;
}

void __fastcall h_RC_Dtor(uint8_t* cache) {
    if (g_wlLoad <= 0 || !RcTakeOut(cache)) {
        if (g_rcSeen) RcForget();
        o_RC_Dtor(cache);
        return;
    }
    static uint8_t* s_other[4] = {}; // the only cache in the list while the game's destructor looks for this one
    uint8_t* first = *p_rcFirst;
    *p_rcFirst = (uint8_t*)s_other;
    o_RC_Dtor(cache);
    *p_rcFirst = first;
    g_rcOut++;
}

// ---------------------------------------------------------------- 18./19. GD3D11 (g2a_avx2.dll)
// The D3D11 renderer (both installs: g2a_avx2.dll, image base 0x10000000, moved by ASLR - the code bytes below mark its
// relocations {RVA}). Only this build of it (time stamp and image size) and exactly this code.
const char* const kGdNames[] = { "g2a_avx2.dll" };
const uint32_t kGdStamp = 0x698C5337, kGdImage = 0x143000;
const uint8_t* g_gdBase = nullptr;

// 18. Its hook of zCWorld::DisposeVobs (+0x81870) resets the renderer's objects of the game world (+0x5F360). Its
// last loop (+0x5F653) goes over the light vobs (a list: vob +8, light info +0xC) and deletes the shadow object of
// each (light info +0x14: a point light of 0x1C0 bytes, table +0x119FAC, destructor +0x37310). The destructor waits
// until the light's start (another thread) is done (byte +0x1BD), then gives back only what the light owns: its cube
// map (+0x24: six depth views, a shader view, the texture - Release, +0xA960), a COM object (+0x1B8), the meshes of
// its own cache (+0x14: vertex and index buffers - Release, +0x6B60/+0xF5DE0) and the nodes of three containers -
// nothing of the renderer's or the game's, no device context. GD3D11 makes its device without
// D3D11_CREATE_DEVICE_SINGLETHREADED (flags 0x20) and starts lights on threads itself.
const uint32_t kGdLightLoop = 0x5F653, kGdLightSite = 0x5F672, kGdLightDel = 0x372E0, kGdLightDtor = 0x37310,
               kGdLightVtbl = 0x119FAC, kGdCubeDel = 0xA960, kGdBufDel = 0x6B60, kGdMeshDel = 0xF5DE0;
const char* const kGdLightLoopCode =
    "8B 0D {1301B0} FF 76 08 8B 01 FF 90 C0 00 00 00 8B 7E 0C 85 FF 74 20 8B 4F 14 85 C9 74 06 8B 01 6A 01 FF 10 8D "
    "4F 08 E8 90 70 FA FF 6A 28 57 E8 BE 49 0A 00 83 C4 08 8B 06 8B F0 3B C3 75 C0";
const char* const kGdLightDelCode =
    "55 8B EC 56 8B F1 E8 25 00 00 00 F6 45 08 01 74 0E 68 C0 01 00 00 56 E8 4A CD 0C 00 83 C4 08 8B C6 5E 5D C2 04 00";
const char* const kGdLightDtorCode =
    "55 8B EC 51 56 57 8B F9 C7 07 {119FAC} 66 90 8A 87 BD 01 00 00 90 84 C0 74 F5 8B 47 24 C7 47 24 00 00 00 00 85 "
    "C0 74 06 50 E8 21 36 FD FF 8B B7 B8 01 00 00 C7 87 B8 01 00 00 00 00 00 00 85 F6 74 1D 8B 0E 85 C9 74 0C C7 06 "
    "00 00 00 00 8B 01 51 FF 50 08 6A 0C 56 E8 D9 CC 0C 00 83 C4 08 8B 77 14 53 8D 5F 14 8B 36 89 75 FC 80 7E 0D 00 "
    "75 25 8B 4E 1C 85 C9 74 06 8B 01 6A 01 FF 10 8D 4D FC C7 46 1C 00 00 00 00 E8 E2 F7 FE FF 8B 75 FC 80 7E 0D 00 "
    "74 DB 8B B7 B8 01 00 00 85 F6 74 1D 8B 0E 85 C9 74 0C C7 06 00 00 00 00 8B 01 51 FF 50 08 6A 0C 56 E8 7B CC 0C "
    "00 83 C4 08 8B 47 24 85 C0 74 06 50 E8 85 35 FD FF 8B 03 8B CB FF 70 04 53 E8 68 27 FF FF 6A 20 FF 33 E8 55 CC "
    "0C 00 8B 4F 0C 83 C4 08 8B 41 04 5B C7 00 00 00 00 00 8B 01 85 C0 74 13 8B 30 6A 0C 50 E8 35 CC 0C 00 83 C4 08 "
    "8B C6 85 F6 75 ED 6A 0C FF 77 0C E8 22 CC 0C 00 8B 4F 04 83 C4 08 8B 41 04 C7 00 00 00 00 00 8B 01 85 C0 74 1A "
    "0F 1F 80 00 00 00 00 8B 30 6A 0C 50 E8 FC CB 0C 00 83 C4 08 8B C6 85 F6 75 ED 6A 0C FF 77 04 E8 E9 CB 0C 00 83 "
    "C4 08 C7 07 {122F30} 5F 5E 8B E5 5D C3";
const char* const kGdCubeDelCode =
    "55 8B EC 53 8B 5D 08 85 DB 74 6C 56 57 BF 06 00 00 00 8D 73 2C 8B 4E FC 8D 76 FC 4F 85 C9 74 0C C7 06 00 00 00 "
    "00 8B 01 51 FF 50 08 85 FF 75 E5 8B 4B 10 5F 5E 85 C9 74 0D C7 43 10 00 00 00 00 8B 01 51 FF 50 08 8B 4B 0C 85 "
    "C9 74 0D C7 43 0C 00 00 00 00 8B 01 51 FF 50 08 8B 0B 85 C9 74 0C C7 03 00 00 00 00 8B 01 51 FF 50 08 6A 2C 53 "
    "E8 72 96 0F 00 83 C4 08 5B 5D C2 04 00";
const char* const kGdBufDelCode =
    "56 8B F1 8B 4E 08 85 C9 74 0D C7 46 08 00 00 00 00 8B 01 51 FF 50 08 8B 4E 04 85 C9 74 0D C7 46 04 00 00 00 00 "
    "8B 01 51 FF 50 08 8B 0E 85 C9 74 0C C7 06 00 00 00 00 8B 01 51 FF 50 08 6A 10 56 E8 A1 D4 0F 00 83 C4 08 8B C6 "
    "5E C2 04 00";
const char* const kGdMeshDelCode =
    "55 8B EC 56 8B F1 8B 4E 04 C7 06 {119308} 85 C9 74 06 51 E8 67 0D F1 FF 8B 4E 08 85 C9 74 06 51 E8 5A 0D F1 FF "
    "8D 4E 18 E8 52 A2 F3 FF 8D 4E 0C E8 BA 2D F3 FF F6 45 08 01 74 0B 6A 30 56 E8 22 E2 00 00 83 C4 08 8B C6 5E 5D "
    "C2 04";
bool g_gdlOn = false, g_gdlVerify = false;
const void* g_gdlVtbl = nullptr; // the point light's table
SRWLOCK g_gdlLock = SRWLOCK_INIT;
std::vector<uint8_t*> g_gdlQueue; // under the lock: lights to delete, from g_gdlHead on
size_t g_gdlHead = 0;
HANDLE g_gdlWake = nullptr, g_gdlThread = nullptr;
volatile LONG g_gdlPending = 0; // handed to the thread and not deleted yet
volatile LONG g_gdlDone = 0;    // deleted by the thread
int g_gdlQueued = 0, g_gdlSync = 0, g_gdlByMain = 0, g_gdlLeft = 0, g_gdlDrains = 0, g_gdlChecks = 0;
int g_gdlCheckedQueued = 0, g_gdlCheckedDone = 0;
double g_gdlWaitMs = 0;

inline void GdlDelete(uint8_t* light) { ((vdtor_t)(*(void***)light)[0])(light, 1); } // as GD3D11: delete light

uint8_t* GdlPop() {
    AcquireSRWLockExclusive(&g_gdlLock);
    uint8_t* o = nullptr;
    if (g_gdlHead < g_gdlQueue.size()) o = g_gdlQueue[g_gdlHead++];
    if (g_gdlHead >= g_gdlQueue.size()) {
        g_gdlQueue.clear();
        g_gdlHead = 0;
    }
    ReleaseSRWLockExclusive(&g_gdlLock);
    return o;
}

DWORD WINAPI GdlMain(void*) {
    for (;;) {
        WaitForSingleObject(g_gdlWake, INFINITE);
        while (uint8_t* o = GdlPop()) {
            GdlDelete(o);
            InterlockedIncrement(&g_gdlDone);
            InterlockedDecrement(&g_gdlPending);
        }
    }
}

bool GdlStart() {
    if (g_gdlThread) return true;
    if (!g_gdlWake) g_gdlWake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    if (g_gdlWake) g_gdlThread = CreateThread(nullptr, 0, GdlMain, nullptr, 0, nullptr);
    return g_gdlThread != nullptr;
}

// GD3D11's loop calls this in place of "delete light" (ecx = the light, not 0): while a savegame or a level loads, a
// point light whose start is done goes to the second thread; anything else is deleted here as before
void __fastcall h_GdLightDelete(uint8_t* light) {
    if (g_gdlOn && g_loadDepth > 0 && *(const void* const*)light == g_gdlVtbl && light[0x1BD] != 0 && GdlStart()) {
        InterlockedIncrement(&g_gdlPending);
        AcquireSRWLockExclusive(&g_gdlLock);
        g_gdlQueue.push_back(light);
        ReleaseSRWLockExclusive(&g_gdlLock);
        SetEvent(g_gdlWake);
        g_gdlQueued++;
        return;
    }
    if (g_loadDepth > 0) g_gdlSync++;
    GdlDelete(light);
}

// the end of a load: what the thread has not taken yet is deleted here, then until it has finished its last one -
// after a load nothing of the old world's lights is left, as without SaveBoost
void GdlDrain(bool end) {
    if (!g_gdlThread) return;
    if (InterlockedCompareExchange(&g_gdlPending, 0, 0) > 0) {
        const int64_t t = NowTicks();
        g_gdlDrains++;
        while (uint8_t* o = GdlPop()) {
            GdlDelete(o);
            InterlockedDecrement(&g_gdlPending);
            g_gdlByMain++;
        }
        while (InterlockedCompareExchange(&g_gdlPending, 0, 0) > 0 && MsSince(t) < 10000) SwitchToThread();
        const LONG left = InterlockedCompareExchange(&g_gdlPending, 0, 0);
        if (left > 0) Log("GD3D11 point light shadows: %ld still being released after 10 s", left);
        g_gdlLeft += (int)left;
        g_gdlWaitMs += MsSince(t);
    }
    if (end && g_gdlVerify) { // test runs: every light handed over in this load is deleted now
        g_gdlChecks++;
        g_gdlCheckedQueued += g_gdlQueued;
        g_gdlCheckedDone += (int)InterlockedExchange(&g_gdlDone, 0) + g_gdlByMain;
    }
}

// 19. When it builds its version of the static world (and for new textures later), GD3D11 (+0x5D270) looks for a
// material file of every texture: fopen("system\GD3D11\textures\infos\<texture>.mi", "rb") (+0x5D308, its import of
// the C runtime's fopen). There are 745 of them; for every other texture the file system is asked in vain - about
// 0.28 s per load from the menu in New Balance. While a savegame or a level loads and in the frames after it (the
// game's thread): the folder is listed once (names and short names, plain ASCII only, else not used); a name not in
// the list (plain ASCII letters, digits, '_', '-', '.', no device name, the same working folder) gets what fopen gives
// for a missing file - 0, errno ENOENT, _doserrno and the last error ERROR_FILE_NOT_FOUND; any other: the real fopen.
// The test run calls the real fopen for every such name and compares all four.
const uint32_t kGdMiFn = 0x5D270, kGdMiSite = 0x5D308, kGdMiIat = 0x10B538, kGdMiDirStr = 0x11CB54,
               kGdMiExtStr = 0x11CC50, kGdMiModeStr = 0x11C6D8;
const char* const kGdMiFnCode =
    "55 8B EC 8B 55 08 83 EC 5C B8 FF FF FF 7F 56 8B F1 8B 4A 10 2B C1 57 83 F8 1D 0F 82 4C 01 00 00 83 7A 14 0F 76 "
    "02 8B 12 51 52 6A 1D 68 {11CB54} 51 FF 75 08 8D 4D CC E8 23 BB FC FF 6A 03 68 {11CC50} 8D 4D CC E8 B4 62 FA FF "
    "C7 45 F4 00 00 00 00 C7 45 F8 00 00 00 00 C5 F9 EF C0 C5 FA 7F 45 E4 C5 FA 6F 00 C5 FA 7F 45 E4 C5 FA 7E 40 10 "
    "C5 F9 D6 45 F4 C7 40 10 00 00 00 00 C7 40 14 0F 00 00 00 C6 00 00 8D 45 E4 83 7D F8 0F 68 {11C6D8} 0F 47 45 E4 "
    "50 FF 15 {10B538} 8B 4D F8 83 C4 08";
const char kGdMiDir[] = "system\\GD3D11\\textures\\infos\\";
typedef void*(__cdecl* fopen_t)(const char*, const char*);
bool g_miOn = false, g_miVerify = false, g_miCheckAfter = false; // (also in the frames after a test load)
uintptr_t g_miSlot = 0; // GD3D11's import of fopen (read at every call)
int*(__cdecl* g_miErrno)() = nullptr;
unsigned long*(__cdecl* g_miDosErrno)() = nullptr;
enum { MI_NONE, MI_READY, MI_FAILED };
int g_miState = MI_NONE;
std::string g_miCwd;
std::unordered_set<std::string> g_miNames; // upper case
DWORD g_miTid = 0;
int g_miMissing = 0, g_miPresent = 0, g_miOther = 0, g_miLists = 0, g_miFiles = 0, g_miChecked = 0, g_miMismatch = 0;

void MiForget() {
    g_miState = MI_NONE;
    std::unordered_set<std::string>().swap(g_miNames);
}

// the folder's names, once per load and its frames (and again if the working folder changed); false: not usable
bool MiList() {
    char cwd[MAX_PATH];
    const DWORD cl = GetCurrentDirectoryA(MAX_PATH, cwd);
    if (!cl || cl >= MAX_PATH) return false;
    if (g_miState != MI_NONE && g_miCwd == cwd) return g_miState == MI_READY;
    const DWORD keep = GetLastError();
    g_miNames.clear();
    g_miCwd = cwd;
    g_miState = MI_FAILED;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileExA((std::string(kGdMiDir) + "*").c_str(), FindExInfoStandard, &fd, FindExSearchNameMatch,
                                nullptr, 0);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        bool more = true;
        while (ok && more) {
            const char* names[2] = { fd.cFileName, fd.cAlternateFileName };
            for (const char* nm : names) {
                if (!nm[0]) continue;
                std::string u;
                for (const char* p = nm; *p; p++) {
                    const unsigned char ch = (unsigned char)*p;
                    if (ch >= 0x80 || ch == '?') ok = false; // not plain ASCII: the file system's own case rules
                    u += (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
                }
                g_miNames.insert(u);
            }
            more = FindNextFileA(h, &fd) != 0;
        }
        if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = false;
        FindClose(h);
    }
    SetLastError(keep);
    if (!ok) {
        g_miNames.clear();
        return false;
    }
    g_miState = MI_READY;
    g_miLists++;
    g_miFiles = (int)g_miNames.size();
    return true;
}

// a device name (CON, PRN, AUX, NUL, COM0-9, LPT0-9) up to the first dot: those open a device, not a file
bool MiDevice(const char* up, size_t nl) {
    size_t b = 0;
    while (b < nl && up[b] != '.') b++;
    const std::string base(up, b);
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") return true;
    return b == 4 && (base.compare(0, 3, "COM") == 0 || base.compare(0, 3, "LPT") == 0) && base[3] >= '0' &&
           base[3] <= '9';
}

void* MiCheck(const char* path, const char* mode, fopen_t real) {
    void* f = real(path, mode);
    const DWORD le = GetLastError();
    const int e = *g_miErrno();
    const unsigned long d = *g_miDosErrno();
    g_miChecked++;
    if (f || e != ENOENT || d != ERROR_FILE_NOT_FOUND || le != ERROR_FILE_NOT_FOUND) {
        if (g_miMismatch < 5)
            Log("GD3D11 material file check: %s - fopen %s, errno %d, _doserrno %lu, last error %lu", path,
                f ? "opened it" : "failed", e, d, le);
        g_miMismatch++;
    }
    SetLastError(le);
    return f;
}

// called by GD3D11 in place of fopen (cdecl, as its import)
void* __cdecl h_MiFopen(const char* path, const char* mode) {
    const fopen_t real = *(const fopen_t*)g_miSlot;
    if (!g_miOn || (g_loadDepth <= 0 && g_afterFrames <= 0) || GetCurrentThreadId() != g_miTid || !path || !mode ||
        strcmp(mode, "rb") != 0 || strncmp(path, kGdMiDir, sizeof kGdMiDir - 1) != 0)
        return real(path, mode);
    const char* name = path + sizeof kGdMiDir - 1;
    const size_t nl = strlen(name);
    char up[164];
    if (nl < 4 || nl > 160 || memcmp(name + nl - 3, ".mi", 3) != 0) {
        g_miOther++;
        return real(path, mode);
    }
    for (size_t i = 0; i < nl; i++) {
        const char ch = name[i];
        const bool plain = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
                           ch == '_' || ch == '-' || ch == '.';
        if (!plain) {
            g_miOther++;
            return real(path, mode);
        }
        up[i] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch;
    }
    if (MiDevice(up, nl) || !MiList()) {
        g_miOther++;
        return real(path, mode);
    }
    if (g_miNames.count(std::string(up, nl))) {
        g_miPresent++;
        return real(path, mode);
    }
    g_miMissing++;
    if (g_miVerify || g_miCheckAfter) return MiCheck(path, mode, real);
    *g_miErrno() = ENOENT; // what fopen leaves for a file that is not there
    *g_miDosErrno() = ERROR_FILE_NOT_FOUND;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return nullptr;
}

// 20. GD3D11 walks its map of static vobs (std::unordered_map<zCVob*, VobInfo*>, +0x5C8 in its GothicAPI, some
// 33 000 entries in New Balance) node after node - each step of the linked list waiting for the last one - for every
// mesh that is deleted (188 times after an in-game load of New Balance). While a savegame or a level loads and in the
// frames after it, SaveBoost keeps a copy of the list as an array. Before it is used, the copy is checked against the
// list: the count is the map's, the first node is the head's next, each node's next is the following one in the copy,
// the last one's next is the head (so every node in the copy is one of the list, in its order; read with an exception
// handler). Then the nodes are taken from the copy - the same nodes in the same order as GD3D11's walk, every field
// read anew - so the processor can read many of them at once. Anything else (no copy, a copy that does not fit,
// another thread): the walk as GD3D11 does it.
struct GdNode { // a node of the vob map (0x10 bytes)
    GdNode* next;
    GdNode* prev;
    const void* key;
    uint8_t* value;
};
const uint32_t kGdOpDelete = 0x104046;
const char* const kGdOpDeleteCode = "55 8B EC FF 75 08 E8 D8 01 00 00 59 5D C3";
void(__cdecl* g_gdDelete)(void*, size_t) = nullptr; // GD3D11's sized operator delete

inline bool GdWindow() { return (g_loadDepth > 0 || g_afterFrames > 0) && GetCurrentThreadId() == g_miTid; }
inline bool GdCheckAfter() { return g_loadDepth == 0 && g_afterFrames > 0 && g_checkAfter; }

// the copy is the list: head -> v[0] -> ... -> v[n-1] -> head (each node's next at +0)
bool GdChainIs(const void* head, const void* const* v, size_t n) {
    if (!n) return *(const void* const*)head == head;
    uintptr_t bad = (uintptr_t)*(const void* const*)head ^ (uintptr_t)v[0];
    __try {
        for (size_t i = 0; i + 1 < n; i++) bad |= (uintptr_t)*(const void* const*)v[i] ^ (uintptr_t)v[i + 1];
        bad |= (uintptr_t)*(const void* const*)v[n - 1] ^ (uintptr_t)head;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return bad == 0;
}

// 20. GothicAPI::OnVisualDeleted (+0x63060), for a mesh (".3DS", from +0x637B7 on): for every entry of the vob map,
// in its order - VobInfo +4 (its visual info) empty: delete the VobInfo, erase the entry (FNV-1a of the key's 4
// bytes, buckets {first, last} at +0x5D0, mask +0x5DC, count +0x5CC; node freed with operator delete(p, 0x10));
// else, its visual (+0x34) the deleted one: empty +4. Then on at +0x6389F (the mesh's own visual info).
const uint32_t kGdVdLoop = 0x637B7, kGdVdCont = 0x6389F;
const char* const kGdVdLoopCode =
    "8B 87 C8 05 00 00 8B 30 3B F0 0F 84 D8 00 00 00 8B 45 08 66 0F 1F 44 00 00 8B 4E 0C 8B 51 04 85 D2 0F 85 A4 00 "
    "00 00 85 C9 74 06 8B 01 6A 01 FF 10 0F B6 4E 08 8B C6 81 F1 C5 9D 1C 81 69 D1 93 01 00 01 0F B6 4E 09 33 D1 0F "
    "B6 4E 0A 69 D2 93 01 00 01 33 D1 0F B6 4E 0B 69 D2 93 01 00 01 33 D1 69 CA 93 01 00 01 8B 97 DC 05 00 00 23 D1 "
    "8B 8F D0 05 00 00 39 74 D1 04 75 1D 39 34 D1 75 0F 8B B7 C8 05 00 00 89 34 D1 89 74 D1 04 EB 19 8B 76 04 89 74 "
    "D1 04 EB 10 39 34 D1 75 0B 8B 0E 8B B7 D0 05 00 00 89 0C D6 8B 30 FF 8F CC 05 00 00 8B 48 04 6A 10 50 89 31 8B "
    "48 04 89 4E 04 E8 CC 07 0A 00 8B 45 08 83 C4 08 EB 11 39 42 34 75 0A C7 41 04 00 00 00 00 8B 45 08 8B 36 3B B7 "
    "C8 05 00 00 0F 85 31 FF FF FF";
bool g_vdOn = false, g_vdVerify = false;
std::vector<GdNode*> g_vdNodes; // the vob map's nodes in its order, as left by the last sweep
const uint8_t* g_vdApi = nullptr;
bool g_vdKnown = false;
int g_vdCalls = 0, g_vdFast = 0, g_vdBuilt = 0, g_vdErased = 0, g_vdCleared = 0, g_vdChecked = 0, g_vdMismatch = 0;
double g_vdMs = 0;

inline uint32_t GdFnv4(const void* key) {
    const uint32_t v = (uint32_t)(uintptr_t)key;
    uint32_t h = (0x811C9DC5u ^ (v & 0xFF)) * 0x1000193u;
    h = (h ^ ((v >> 8) & 0xFF)) * 0x1000193u;
    h = (h ^ ((v >> 16) & 0xFF)) * 0x1000193u;
    return (h ^ (v >> 24)) * 0x1000193u;
}

// erase one entry as GD3D11's inlined std::unordered_map::erase (+0x637E8..+0x6387A); returns the node after it
GdNode* GdVdErase(uint8_t* api, GdNode* node) {
    const uint32_t idx = GdFnv4(node->key) & *(const uint32_t*)(api + 0x5DC);
    GdNode** b = *(GdNode***)(api + 0x5D0) + 2 * idx; // {first, last} of the bucket
    if (b[1] == node) {
        if (b[0] == node) {
            GdNode* head = *(GdNode**)(api + 0x5C8);
            b[0] = head;
            b[1] = head;
        } else {
            b[1] = node->prev;
        }
    } else if (b[0] == node) {
        b[0] = node->next;
    }
    GdNode* next = node->next;
    --*(uint32_t*)(api + 0x5CC);
    node->prev->next = next;
    next->prev = node->prev;
    g_gdDelete(node, 0x10);
    return next;
}

// GD3D11's walk from node n on
void GdVdWalk(uint8_t* api, const void* visual, GdNode* n) {
    while (n != *(GdNode* const*)(api + 0x5C8)) {
        uint8_t* vi = n->value;
        uint8_t* info = *(uint8_t**)(vi + 4);
        if (info) {
            if (*(const void* const*)(info + 0x34) == visual) *(uint8_t**)(vi + 4) = nullptr;
            n = n->next;
            continue;
        }
        if (vi) ((vdtor_t)(*(void***)vi)[0])(vi, 1);
        n = GdVdErase(api, n);
    }
}

// the copy of the vob map's list, checked (or made by one walk); false: not usable
bool GdVdReady(uint8_t* api) {
    GdNode* head = *(GdNode**)(api + 0x5C8);
    const uint32_t size = *(const uint32_t*)(api + 0x5CC);
    std::vector<GdNode*>& v = g_vdNodes;
    if (g_vdKnown && g_vdApi == api && v.size() == size && GdChainIs(head, (const void* const*)v.data(), v.size()))
        return true;
    g_vdKnown = false;
    v.clear();
    v.reserve(size + 256);
    for (GdNode* n = head->next; n != head; n = n->next) {
        if (v.size() >= size) return false; // not the count the map has
        v.push_back(n);
    }
    if (v.size() != size) return false;
    g_vdApi = api;
    g_vdKnown = true;
    g_vdBuilt++;
    return true;
}

// test runs: the copy compared with a walk of the list
void GdVdCompare(uint8_t* api) {
    GdNode* head = *(GdNode**)(api + 0x5C8);
    size_t i = 0;
    bool same = true;
    for (GdNode* n = head->next; n != head; n = n->next, i++)
        if (i >= g_vdNodes.size() || g_vdNodes[i] != n) same = false;
    if (i != g_vdNodes.size()) same = false;
    g_vdChecked++;
    if (!same) g_vdMismatch++;
}

// called from GD3D11 at +0x637B7 (stub: visual, GothicAPI)
void __stdcall GdVdSweep(uint8_t* api, const void* visual) {
    const int64_t t = NowTicks();
    g_vdCalls++;
    GdNode* const head = *(GdNode**)(api + 0x5C8);
    const bool check = g_vdVerify || GdCheckAfter();
    if (!GdWindow() || !GdVdReady(api)) {
        g_vdKnown = false;
        GdVdWalk(api, visual, head->next);
        g_vdMs += MsSince(t);
        return;
    }
    if (check) GdVdCompare(api);
    g_vdFast++;
    std::vector<GdNode*>& v = g_vdNodes;
    const size_t n = v.size();
    size_t out = 0;
    for (size_t i = 0; i < n; i++) {
        GdNode* node = v[i];
        uint8_t* vi = node->value;
        uint8_t* info = *(uint8_t**)(vi + 4);
        if (info) {
            if (*(const void* const*)(info + 0x34) == visual) {
                *(uint8_t**)(vi + 4) = nullptr;
                g_vdCleared++;
            }
            v[out++] = node;
            continue;
        }
        if (vi) ((vdtor_t)(*(void***)vi)[0])(vi, 1);
        const bool same = *(const uint32_t*)(api + 0x5CC) == n - (i - out); // the destructor left the map alone
        GdNode* next = GdVdErase(api, node);
        g_vdErased++;
        if (!same || next != (i + 1 < n ? v[i + 1] : head)) { // (not seen): on as GD3D11
            g_vdKnown = false;
            GdVdWalk(api, visual, next);
            g_vdMs += MsSince(t);
            return;
        }
    }
    v.resize(out);
    if (check) GdVdCompare(api);
    g_vdMs += MsSince(t);
}

// FNV-1a over a module's bytes [rva, rva + len) as they are in its file: every relocated address (the module's own
// relocation table) taken back to the base the file was linked for (the loader writes the base it used into the
// header, so it is given here). 0 if not readable. (Ranges are whole functions: no address reaches over their ends.)
const uint32_t kGdLinkBase = 0x10000000; // g2a_avx2.dll's image base in its file
uint32_t ModCodeSum(const uint8_t* base, uint32_t rva, uint32_t len, uint32_t linkBase = kGdLinkBase) {
    if (!Readable(base + rva, len)) return 0;
    std::vector<uint8_t> b(base + rva, base + rva + len);
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const uint32_t delta = (uint32_t)(uintptr_t)base - linkBase;
    const IMAGE_DATA_DIRECTORY d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (delta && d.VirtualAddress && d.Size && Readable(base + d.VirtualAddress, d.Size)) {
        for (uint32_t off = 0; off + sizeof(IMAGE_BASE_RELOCATION) <= d.Size;) {
            const IMAGE_BASE_RELOCATION* br = (const IMAGE_BASE_RELOCATION*)(base + d.VirtualAddress + off);
            if (br->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION) || off + br->SizeOfBlock > d.Size) break;
            if (br->VirtualAddress < rva + len && br->VirtualAddress + 0x1000 > rva) {
                const uint16_t* e = (const uint16_t*)(br + 1);
                const uint32_t n = (br->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / 2;
                for (uint32_t i = 0; i < n; i++) {
                    if ((e[i] >> 12) != IMAGE_REL_BASED_HIGHLOW) continue;
                    const uint32_t at = br->VirtualAddress + (e[i] & 0xFFF);
                    if (at < rva || at + 4 > rva + len) continue;
                    uint32_t v;
                    memcpy(&v, &b[at - rva], 4);
                    v -= delta;
                    memcpy(&b[at - rva], &v, 4);
                }
            }
            off += br->SizeOfBlock;
        }
    }
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < len; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}
struct GdFnSum {
    const char* name;
    uint32_t rva, len, fnv;
};

// 21. WorldConverter::IndexVertices (+0xFBDC0; ecx: the vertices (ExVertexStruct, 0x2C bytes: position +0, texture
// coordinates +0x18), edx: their number, then on the stack (the caller pops them) std::vector<ExVertexStruct>& and
// std::vector<unsigned short>&, both empty). GD3D11's own: a std::map<ExVertexStruct, int> - for each vertex
// _Find_lower_bound (+0xFD940) and, not there, the same search again and _Insert_node (+0x2A470); its order (+0xFBC90)
// takes x, y, z, u, v in turn, the first that differs by more than 0.001 (+0x123C84) decides; the index pushed (as
// unsigned short) is the node's value, a new vertex the next number. Then std::set<std::tuple<ushort, ushort, ushort>>
// of the triples (in order (first, second, third)), the indices cleared and the set written back; the vertices
// resized to the map's size and each node's vertex put at its value. Called from ConvertWorldMesh (+0xF7196) and one
// other place (+0xF6465).
const uint32_t kGdIvFn = 0xFBDC0, kGdIvSite1 = 0xF7196, kGdIvSite2 = 0xF6465, kGdIvEps = 0x123C84,
               kGdIvAbs = 0x1245A0, kGdNew = 0x103CFA;
const GdFnSum kGdIvFns[] = {
    { "IndexVertices", 0xFBDC0, 0x56B, 0x1CAA3BFA },      { "its vertex order", 0xFBC90, 0x121, 0x16E8901A },
    { "its lower bound", 0xFD940, 0x146, 0x7DD64F0F },    { "its triangle set", 0xFD300, 0x122, 0xCFCD8FA0 },
    { "the tree insert", 0x2A470, 0x1EE, 0xF9368350 },    { "the index allocation", 0x5A330, 0x4F, 0x1EE0649F },
    { "the vertex allocation", 0x2AC60, 0x52, 0x8071B3F5 }, { "operator new", 0x103CFA, 0x30, 0xA483C44A },
    { "the vertex resize", 0x27590, 0xE4, 0xC1E836C7 },  { "the index push_back", 0xFD430, 0xEC, 0xB2C03902 },
};
struct GdVec { // MSVC's std::vector
    uint8_t* first;
    uint8_t* last;
    uint8_t* end;
};
const uint32_t kIvStride = gdindex::kStride;
void*(__cdecl* g_gdNew)(size_t) = nullptr; // GD3D11's operator new
uintptr_t g_gdIvOrig = 0;
bool g_ivOn = false, g_ivVerify = false;
volatile LONG g_ivBusy = 0; // g_iv in use
gdindex::Work g_iv;
int g_ivCalls = 0, g_ivFast = 0, g_ivOrig = 0, g_ivChecked = 0, g_ivMismatch = 0;
int64_t g_ivVerts = 0;
double g_ivMs = 0;

// std::allocator<T>::allocate as in GD3D11 (+0x5A330, +0x2AC60): from 4096 bytes on aligned to 32 by hand, the block's
// own address just before
uint8_t* GdAllocate(size_t bytes) {
    if (!bytes) return nullptr;
    if (bytes < 0x1000) return (uint8_t*)g_gdNew(bytes);
    const uintptr_t raw = (uintptr_t)g_gdNew(bytes + 0x23);
    uint8_t* p = (uint8_t*)((raw + 0x23) & ~(uintptr_t)0x1F);
    ((uintptr_t*)p)[-1] = raw;
    return p;
}
// a finished indexing: the vertex (place in the list) of each value, the triangles
struct IvResult {
    uint32_t nodes, tris;
    const uint32_t* first;
    const uint64_t* tri;
};
inline IvResult IvOf(const gdindex::Work& w) { return { w.nodes, w.tris, w.first.data() + 1, w.tri.data() }; }

// the result into GD3D11's two vectors
void IvPut(const uint8_t* in, uint32_t n, const IvResult& r, GdVec* outV, GdVec* outI) {
    const uint32_t capI = gdindex::Growth(n);
    uint16_t* pi = (uint16_t*)GdAllocate((size_t)capI * 2);
    for (uint32_t k = 0; k < r.tris; k++) {
        const uint64_t x = r.tri[k];
        pi[3 * k] = (uint16_t)(x >> 32);
        pi[3 * k + 1] = (uint16_t)(x >> 16);
        pi[3 * k + 2] = (uint16_t)x;
    }
    outI->first = (uint8_t*)pi;
    outI->last = (uint8_t*)(pi + (size_t)r.tris * 3);
    outI->end = (uint8_t*)(pi + capI);
    uint8_t* pv = GdAllocate((size_t)r.nodes * kIvStride);
    for (uint32_t k = 0; k < r.nodes; k++)
        memcpy(pv + (size_t)k * kIvStride, in + (size_t)r.first[k] * kIvStride, kIvStride);
    outV->first = pv;
    outV->last = outV->end = pv + (size_t)r.nodes * kIvStride;
}
// test runs: GD3D11's own result (in the vectors) against this one
bool IvSame(const uint8_t* in, uint32_t n, const IvResult& r, const GdVec* outV, const GdVec* outI) {
    const uint32_t capI = gdindex::Growth(n), nu = r.tris, m = r.nodes;
    const char* what = nullptr;
    uint32_t at = 0;
    if ((size_t)(outV->last - outV->first) != (size_t)m * kIvStride) {
        what = "vertex count";
        at = (uint32_t)((outV->last - outV->first) / kIvStride);
    } else if (outV->end != outV->last) {
        what = "vertex capacity";
    } else if ((size_t)(outI->last - outI->first) != (size_t)nu * 6) {
        what = "index count";
        at = (uint32_t)((outI->last - outI->first) / 2);
    } else if ((size_t)(outI->end - outI->first) != (size_t)capI * 2) {
        what = "index capacity";
        at = (uint32_t)((outI->end - outI->first) / 2);
    }
    for (uint32_t k = 0; !what && k < m; k++)
        if (memcmp(outV->first + (size_t)k * kIvStride, in + (size_t)r.first[k] * kIvStride, kIvStride)) {
            what = "vertex";
            at = k;
        }
    const uint16_t* gi = (const uint16_t*)outI->first;
    for (uint32_t k = 0; !what && k < nu; k++) {
        const uint64_t x = r.tri[k];
        if (gi[3 * k] != (uint16_t)(x >> 32) || gi[3 * k + 1] != (uint16_t)(x >> 16) || gi[3 * k + 2] != (uint16_t)x) {
            what = "triangle";
            at = k;
        }
    }
    if (what && g_ivMismatch < 5)
        Log("GD3D11 vertex indexing check: %u vertices -> %u / %u triangles: first difference: %s %u", n, m, nu, what,
            at);
    return !what;
}

// GD3D11's own, from C++ (fastcall: ecx, edx, then the two it takes from the stack)
__declspec(naked) void __fastcall IvOrig(const uint8_t*, uint32_t, GdVec*, GdVec*) {
    __asm {
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        mov eax, g_gdIvOrig
        call eax
        add esp, 8
        ret 8
    }
}

inline bool IvEmpty(const GdVec* outV, const GdVec* outI) {
    return outV && outI && !outV->first && !outV->last && !outV->end && !outI->first && !outI->last && !outI->end;
}

void __fastcall IvRun(const uint8_t* in, uint32_t n, GdVec* outV, GdVec* outI) {
    g_ivCalls++;
    if (!g_ivOn || !IvEmpty(outV, outI) || !in || !n || n % 3 || n > 0x1000000 ||
        InterlockedExchange(&g_ivBusy, 1) != 0) {
        g_ivOrig++;
        IvOrig(in, n, outV, outI);
        return;
    }
    const int64_t t = NowTicks();
    gdindex::Index(g_iv, in, n);
    const IvResult r = IvOf(g_iv);
    if (g_ivVerify) {
        IvOrig(in, n, outV, outI); // the game goes on with GD3D11's own
        g_ivChecked++;
        if (!IvSame(in, n, r, outV, outI)) g_ivMismatch++;
    } else {
        IvPut(in, n, r, outV, outI);
        g_ivFast++;
    }
    g_ivVerts += n;
    g_ivMs += MsSince(t);
    InterlockedExchange(&g_ivBusy, 0);
}

// called instead of +0xFBDC0 (the caller's ecx, edx and two arguments on the stack, which it pops itself)
__declspec(naked) void h_GdIndexVertices() {
    __asm {
        _emit 0xC5
        _emit 0xF8
        _emit 0x77 // vzeroupper (GD3D11 is the AVX2 build, the code here SSE)
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        call IvRun
        ret
    }
}

// 21, ahead: ConvertWorldMesh first fills the vertex list of every section's material (TriangleFanToList, called at
// +0xF7038 with the list) and only then indexes them, one after the other (+0xF7196); each result depends only on
// its own list. The lists filled are noted; at the first indexing call all of them are indexed at once on several
// threads, with a check sum over what the indexing reads (x, y, z, u, v of every vertex). A call whose list is still
// there with that length and sum gets its result from there; any other is indexed then (as above).
struct IvJob {
    const uint8_t* in = nullptr;
    uint32_t n = 0, nodes = 0, tris = 0;
    uint64_t sum = 0;
    std::vector<uint32_t> first; // the vertex of each value
    std::vector<uint64_t> tri;
    bool ok = false, used = false;
};
const uint32_t kGdFanSite = 0xF7038, kGdFanFn = 0xF7BD0;
uintptr_t g_gdFanOrig = 0;
bool g_ivAheadOn = false;
std::vector<GdVec*> g_ivLists; // filled by ConvertWorldMesh since its last indexing
GdVec* g_ivRecent[256];        // (each noted once)
std::vector<IvJob> g_ivJobs;
std::vector<uint32_t> g_ivOrder; // jobs, longest first
std::unordered_map<const uint8_t*, uint32_t> g_ivJobOf;
uint32_t g_ivJobsLeft = 0;
volatile LONG g_ivNextJob = 0;
int g_ivAheadLists = 0, g_ivAheadUsed = 0, g_ivAheadStale = 0, g_ivAheadThreads = 0, g_ivAheadRuns = 0;
double g_ivAheadMs = 0;

// CRC32C (SSE 4.2) over x, y, z, u, v of every vertex, in four chains
uint64_t IvSum(const uint8_t* in, uint32_t n) {
    uint32_t a = 0x9E3779B9u, b = 0x7F4A7C15u, c = 0x85EBCA6Bu, d = 0xC2B2AE35u;
    uint32_t i = 0;
    for (; i + 4 <= n; i += 4) {
        const uint32_t* v0 = (const uint32_t*)(in + (size_t)i * kIvStride);
        const uint32_t* v1 = (const uint32_t*)((const uint8_t*)v0 + kIvStride);
        const uint32_t* v2 = (const uint32_t*)((const uint8_t*)v1 + kIvStride);
        const uint32_t* v3 = (const uint32_t*)((const uint8_t*)v2 + kIvStride);
        static const int f[5] = { 0, 1, 2, 6, 7 };
        for (int k = 0; k < 5; k++) {
            a = _mm_crc32_u32(a, v0[f[k]]);
            b = _mm_crc32_u32(b, v1[f[k]]);
            c = _mm_crc32_u32(c, v2[f[k]]);
            d = _mm_crc32_u32(d, v3[f[k]]);
        }
    }
    for (; i < n; i++) {
        const uint32_t* v = (const uint32_t*)(in + (size_t)i * kIvStride);
        a = _mm_crc32_u32(_mm_crc32_u32(_mm_crc32_u32(_mm_crc32_u32(_mm_crc32_u32(a, v[0]), v[1]), v[2]), v[6]), v[7]);
    }
    return (uint64_t)(a ^ _rotl(c, 16)) << 32 | (b ^ _rotl(d, 16) ^ n);
}

void IvJobsClear() {
    std::vector<IvJob>().swap(g_ivJobs);
    std::vector<uint32_t>().swap(g_ivOrder);
    std::unordered_map<const uint8_t*, uint32_t>().swap(g_ivJobOf);
    g_ivJobsLeft = 0;
}

void IvJobsWork() {
    gdindex::Work w;
    w.eps = g_iv.eps;
    for (;;) {
        const LONG i = InterlockedIncrement(&g_ivNextJob) - 1;
        if (i >= (LONG)g_ivOrder.size()) break;
        IvJob& j = g_ivJobs[g_ivOrder[i]];
        try {
            gdindex::Index(w, j.in, j.n);
            j.nodes = w.nodes;
            j.tris = w.tris;
            j.first.assign(w.first.begin() + 1, w.first.begin() + 1 + w.nodes);
            j.tri.assign(w.tri.begin(), w.tri.begin() + w.tris);
            j.sum = IvSum(j.in, j.n);
            j.ok = true;
        } catch (...) {
            j.ok = false;
        }
    }
}
DWORD WINAPI IvJobMain(void*) {
    IvJobsWork();
    return 0;
}

// all lists noted, indexed now (this thread and helpers)
void IvAhead() {
    const int64_t t = NowTicks();
    std::sort(g_ivLists.begin(), g_ivLists.end());
    g_ivLists.erase(std::unique(g_ivLists.begin(), g_ivLists.end()), g_ivLists.end());
    IvJobsClear();
    for (GdVec* v : g_ivLists) {
        const size_t bytes = (size_t)(v->last - v->first);
        if (!v->first || !bytes || bytes % kIvStride) continue;
        const uint32_t n = (uint32_t)(bytes / kIvStride);
        if (n % 3 || n > 0x1000000) continue;
        g_ivJobs.emplace_back();
        g_ivJobs.back().in = v->first;
        g_ivJobs.back().n = n;
    }
    g_ivLists.clear();
    memset(g_ivRecent, 0, sizeof g_ivRecent);
    if (g_ivJobs.empty()) return;
    g_ivOrder.resize(g_ivJobs.size());
    for (uint32_t i = 0; i < (uint32_t)g_ivOrder.size(); i++) g_ivOrder[i] = i;
    std::sort(g_ivOrder.begin(), g_ivOrder.end(), [](uint32_t x, uint32_t y) { return g_ivJobs[x].n > g_ivJobs[y].n; });
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const int want = std::min<int>(std::min(7, (int)si.dwNumberOfProcessors - 1), (int)g_ivJobs.size() - 1);
    HANDLE th[7];
    int nt = 0;
    g_ivNextJob = 0;
    for (int i = 0; i < want; i++) {
        th[nt] = CreateThread(nullptr, 0, IvJobMain, nullptr, 0, nullptr);
        if (th[nt]) nt++;
    }
    IvJobsWork(); // this thread too
    if (nt) WaitForMultipleObjects(nt, th, TRUE, INFINITE);
    for (int i = 0; i < nt; i++) CloseHandle(th[i]);
    for (uint32_t i = 0; i < (uint32_t)g_ivJobs.size(); i++) {
        if (!g_ivJobs[i].ok) continue;
        g_ivJobOf[g_ivJobs[i].in] = i;
        g_ivJobsLeft++;
    }
    g_ivAheadRuns++;
    g_ivAheadLists += (int)g_ivJobs.size();
    g_ivAheadThreads = nt + 1;
    g_ivAheadMs += MsSince(t);
}

// ConvertWorldMesh's indexing call (+0xF7196)
void __fastcall IvRunWorld(const uint8_t* in, uint32_t n, GdVec* outV, GdVec* outI) {
    const bool main = GetCurrentThreadId() == g_miTid;
    if (g_ivAheadOn && main && !g_ivLists.empty()) IvAhead();
    if (g_ivJobsLeft && main) {
        auto it = g_ivJobOf.find(in);
        if (it != g_ivJobOf.end()) {
            IvJob& j = g_ivJobs[it->second];
            if (!j.used && j.n == n && IvEmpty(outV, outI) && IvSum(in, n) == j.sum) {
                j.used = true;
                g_ivCalls++;
                const int64_t t = NowTicks();
                const IvResult r = { j.nodes, j.tris, j.first.data(), j.tri.data() };
                if (g_ivVerify) {
                    IvOrig(in, n, outV, outI); // the game goes on with GD3D11's own
                    g_ivChecked++;
                    if (!IvSame(in, n, r, outV, outI)) g_ivMismatch++;
                } else {
                    IvPut(in, n, r, outV, outI);
                    g_ivFast++;
                }
                g_ivAheadUsed++;
                g_ivVerts += n;
                g_ivMs += MsSince(t);
                if (--g_ivJobsLeft == 0) IvJobsClear();
                return;
            }
            g_ivAheadStale++;
        }
    }
    IvRun(in, n, outV, outI);
}

__declspec(naked) void h_GdIndexVerticesWorld() {
    __asm {
        _emit 0xC5
        _emit 0xF8
        _emit 0x77 // vzeroupper
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        call IvRunWorld
        ret
    }
}

// ConvertWorldMesh's TriangleFanToList call (+0xF7038; ecx, edx and the list on the stack): the list noted
void __stdcall IvRecord(GdVec* v) {
    if (!g_ivAheadOn || !v || GetCurrentThreadId() != g_miTid) return;
    if (g_ivJobsLeft) IvJobsClear(); // a new ConvertWorldMesh: what the last one left goes
    GdVec*& slot = g_ivRecent[((uintptr_t)v >> 4) & 255];
    if (slot == v) return;
    slot = v;
    g_ivLists.push_back(v);
}
__declspec(naked) void h_GdFanRecord() {
    __asm {
        push ecx
        push edx
        push dword ptr [esp + 12]
        call IvRecord
        pop edx
        pop ecx
        mov eax, g_gdFanOrig
        jmp eax
    }
}

void IvForget() {
    IvJobsClear();
    std::vector<GdVec*>().swap(g_ivLists);
    memset(g_ivRecent, 0, sizeof g_ivRecent);
    if (InterlockedCompareExchange(&g_ivBusy, 1, 0) != 0) return;
    g_iv.Free();
    InterlockedExchange(&g_ivBusy, 0);
}

// 22. the waterfall test (+0xF68A0; ecx: the texture, al: the answer): zCObject::GetObjectName (0x5A9CD0: the zSTRING at
// +0x10 - characters +8, length +0xC) copied into a std::string, each letter through toupper, then "FALL", "SURFACE",
// "STONE", "A0" searched. Called once per polygon from ConvertWorldMesh (+0xF6E69).
const uint32_t kGdTfSite = 0xF6E69;
const GdFnSum kGdTfFn = { "the waterfall test", 0xF68A0, 0x1C2, 0x60FA7D61 };
typedef bool(__fastcall* gdtf_t)(void*);
gdtf_t g_gdTf = nullptr;
struct TfEntry {
    std::string name;
    bool answer;
};
std::unordered_map<const void*, TfEntry> g_tfMemo;
bool g_tfOn = false, g_tfVerify = false;
int g_tfCalls = 0, g_tfHits = 0, g_tfChecked = 0, g_tfMismatch = 0;

bool __fastcall h_GdTexFlag(void* tex) {
    if (!tex || GetCurrentThreadId() != g_miTid) return g_gdTf(tex);
    const uint8_t* s = (const uint8_t*)tex + 0x10;
    const char* p = *(const char* const*)(s + 8);
    const uint32_t len = *(const uint32_t*)(s + 0xC);
    if (!p) return g_gdTf(tex);
    g_tfCalls++;
    auto it = g_tfMemo.find(tex);
    if (it != g_tfMemo.end() && it->second.name.size() == len && memcmp(it->second.name.data(), p, len) == 0) {
        if (g_tfVerify) {
            const bool r = g_gdTf(tex);
            g_tfChecked++;
            if (r != it->second.answer) g_tfMismatch++;
            return r;
        }
        g_tfHits++;
        return it->second.answer;
    }
    const bool r = g_gdTf(tex);
    TfEntry& e = g_tfMemo[tex];
    e.name.assign(p, len);
    e.answer = r;
    return r;
}

// 23. ConvertWorldMesh's list of one polygon's vertices (a local std::vector<ExVertexStruct> at [ebp-0x90]):
// reserve(vertex count) (+0x74670, called at +0xF6EAA), one emplace_back per vertex (+0x75220, in place while there is
// room), TriangleFanToList reads it, then its destructor (+0x28BD0, called at +0xF707E). The reserve gets a fixed
// block of SaveBoost's instead of the heap (the same capacity, so the same in-place emplace_backs, every byte written
// by them), the destructor gives it back. Main thread only, up to 64 vertices; anything else: GD3D11's own.
const uint32_t kGdPolyResSite = 0xF6EAA, kGdPolyFreeSite = 0xF707E;
const GdFnSum kGdPolyFns[] = {
    { "vertex list reserve", 0x74670, 0xAE, 0x3672A2AB },
    { "vertex list destructor", 0x28BD0, 0x56, 0xEC322AE6 },
    { "vertex list emplace_back", 0x75220, 0x41, 0x5FDB5E92 },
};
const uint32_t kPolyMax = 64;
alignas(64) uint8_t g_polyBuf[kPolyMax * kIvStride];
uintptr_t g_gdPolyRes = 0, g_gdPolyFree = 0;
bool g_polyOn = false, g_polyBusy = false;
int64_t g_polyFast = 0, g_polyOrig = 0;

void __fastcall PolyReserve(GdVec* v, uint32_t n) {
    if (g_polyOn && !g_polyBusy && v && !v->first && !v->last && !v->end && n && n <= kPolyMax &&
        GetCurrentThreadId() == g_miTid) {
        g_polyBusy = true;
        v->first = v->last = g_polyBuf;
        v->end = g_polyBuf + (size_t)n * kIvStride;
        g_polyFast++;
        return;
    }
    g_polyOrig++;
    ((void(__thiscall*)(GdVec*, uint32_t))g_gdPolyRes)(v, n);
}
void __fastcall PolyFree(GdVec* v) {
    if (v && v->first == g_polyBuf) {
        v->first = v->last = v->end = nullptr;
        g_polyBusy = false;
        return;
    }
    ((void(__thiscall*)(GdVec*))g_gdPolyFree)(v);
}
// called instead of reserve (ecx: the vector, the count on the stack, popped here) and of the destructor (ecx)
__declspec(naked) void h_GdPolyReserve() {
    __asm {
        _emit 0xC5
        _emit 0xF8
        _emit 0x77 // vzeroupper
        mov edx, [esp + 4]
        call PolyReserve
        ret 4
    }
}
__declspec(naked) void h_GdPolyFree() {
    __asm {
        _emit 0xC5
        _emit 0xF8
        _emit 0x77 // vzeroupper
        call PolyFree
        ret
    }
}

void GdListsForget() {
    std::vector<GdNode*>().swap(g_vdNodes);
    g_vdKnown = false;
    IvForget();
    std::unordered_map<const void*, TfEntry>().swap(g_tfMemo);
}

// a stub in executable memory: "push ...; call fn; jmp back" (the bytes before the call given)
uint8_t* GdStub(const uint8_t* pre, size_t npre, const void* fn, const uint8_t* mid, size_t nmid, uintptr_t back,
                uintptr_t back2) {
    uint8_t* s = AllocCode(64);
    if (!s) return nullptr;
    uint8_t* p = s;
    memcpy(p, pre, npre);
    p += npre;
    *p = 0xE8;
    const int32_t rc = (int32_t)((uintptr_t)fn - ((uintptr_t)p + 5));
    memcpy(p + 1, &rc, 4);
    p += 5;
    memcpy(p, mid, nmid);
    p += nmid;
    *p = 0xE9;
    const int32_t rb = (int32_t)(back - ((uintptr_t)p + 5));
    memcpy(p + 1, &rb, 4);
    p += 5;
    if (back2) {
        *p = 0xE9;
        const int32_t r2 = (int32_t)(back2 - ((uintptr_t)p + 5));
        memcpy(p + 1, &r2, 4);
        p += 5;
    }
    FlushInstructionCache(GetCurrentProcess(), s, p - s);
    return s;
}

std::string HexJmp(uintptr_t at, const void* to, int pad) { // "E9 rel32" and nops
    const int32_t rel = (int32_t)((uintptr_t)to - (at + 5));
    char b[48];
    sprintf_s(b, "E9 %02X %02X %02X %02X", rel & 0xFF, (rel >> 8) & 0xFF, (rel >> 16) & 0xFF, (rel >> 24) & 0xFF);
    std::string s = b;
    for (int i = 0; i < pad; i++) s += " 90";
    return s;
}

std::string HexCall(uintptr_t at, const void* to) { // "E8 rel32 90"
    const int32_t rel = (int32_t)((uintptr_t)to - (at + 5));
    char b[32];
    sprintf_s(b, "E8 %02X %02X %02X %02X 90", rel & 0xFF, (rel >> 8) & 0xFF, (rel >> 16) & 0xFF, (rel >> 24) & 0xFF);
    return b;
}
std::string HexCall5(uintptr_t at, const void* to) { // "E8 rel32"
    const std::string s = HexCall(at, to);
    return s.substr(0, s.size() - 3);
}

// the first of the functions whose bytes are not the expected ones (nullptr: all as expected)
const GdFnSum* GdChanged(const uint8_t* base, const GdFnSum* f, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (ModCodeSum(base, f[i].rva, f[i].len) != f[i].fnv) return &f[i];
    return nullptr;
}

void GdInstall() {
    const uint8_t* base = nullptr;
    const char* mod = nullptr;
    for (const char* n : kGdNames)
        if ((base = (const uint8_t*)GetModuleHandleA(n)) != nullptr) {
            mod = n;
            break;
        }
    if (!base) return; // no GD3D11
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != kGdStamp || nt->OptionalHeader.SizeOfImage != kGdImage) {
        Log("GD3D11 (%s): another build (time stamp %08X, image size %X) - its point light shadows and material files "
            "left as they are", mod, (unsigned)nt->FileHeader.TimeDateStamp, (unsigned)nt->OptionalHeader.SizeOfImage);
        return;
    }
    g_gdBase = base;
    // 18.
    const uintptr_t site = (uintptr_t)base + kGdLightSite;
    if (ModCodeIs(base, kGdLightLoop, kGdLightLoopCode) && ModCodeIs(base, kGdLightDel, kGdLightDelCode) &&
        ModCodeIs(base, kGdLightDtor, kGdLightDtorCode) && ModCodeIs(base, kGdCubeDel, kGdCubeDelCode) &&
        ModCodeIs(base, kGdBufDel, kGdBufDelCode) && ModCodeIs(base, kGdMeshDel, kGdMeshDelCode) &&
        PeekPtr((uintptr_t)base + kGdLightVtbl) == (uintptr_t)base + kGdLightDel) {
        g_gdlVtbl = base + kGdLightVtbl;
        g_gdlOn = PatchBytes("GD3D11 point light shadows", site, "8B 01 6A 01 FF 10",
                             HexCall(site, (const void*)&h_GdLightDelete).c_str());
        if (g_gdlOn)
            Log("GD3D11 point light shadows: released by a second thread while loading (%s at %p)", mod, base);
    } else {
        Log("GD3D11 point light shadows: other code in %s - left as it is", mod);
    }
    // 19.
    const uintptr_t at = (uintptr_t)base + kGdMiSite, slot = (uintptr_t)base + kGdMiIat;
    const bool code = ModCodeIs(base, kGdMiFn, kGdMiFnCode) &&
                      strcmp((const char*)base + kGdMiDirStr, kGdMiDir) == 0 &&
                      strcmp((const char*)base + kGdMiExtStr, ".mi") == 0 &&
                      strcmp((const char*)base + kGdMiModeStr, "rb") == 0;
    const void* fo = code ? (const void*)PeekPtr(slot) : nullptr;
    HMODULE crt = nullptr;
    if (fo && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 (LPCSTR)fo, &crt) && crt && (const void*)GetProcAddress(crt, "fopen") == fo) {
        g_miErrno = (int*(__cdecl*)())GetProcAddress(crt, "_errno");
        g_miDosErrno = (unsigned long*(__cdecl*)())GetProcAddress(crt, "__doserrno");
    }
    if (code && g_miErrno && g_miDosErrno) {
        char want[32];
        sprintf_s(want, "FF 15 %02X %02X %02X %02X", (unsigned)(slot & 0xFF), (unsigned)((slot >> 8) & 0xFF),
                  (unsigned)((slot >> 16) & 0xFF), (unsigned)((slot >> 24) & 0xFF));
        g_miSlot = slot;
        g_miOn = PatchBytes("GD3D11 material files", at, want, HexCall(at, (const void*)&h_MiFopen).c_str());
        if (g_miOn)
            Log("GD3D11 material files: a .mi file that is not there is answered from a list of the folder while "
                "loading (%s's fopen from %s)", mod, ModuleOf((uintptr_t)fo).c_str());
    } else {
        Log("GD3D11 material files: %s - left as it is",
            code ? "its fopen is not the C runtime's (another hook?)" : "other code in g2a_avx2.dll");
    }
    // 20.
    if (ModCodeIs(base, kGdVdLoop, kGdVdLoopCode) && ModCodeIs(base, kGdOpDelete, kGdOpDeleteCode)) {
        g_gdDelete = (void(__cdecl*)(void*, size_t))(base + kGdOpDelete);
        static const uint8_t pre[] = { 0xFF, 0x75, 0x08, 0x57 }; // push [ebp+8] (the visual); push edi (GothicAPI)
        uint8_t* stub = GdStub(pre, sizeof pre, (const void*)&GdVdSweep, nullptr, 0, (uintptr_t)base + kGdVdCont, 0);
        const uintptr_t at = (uintptr_t)base + kGdVdLoop;
        g_vdOn = stub && PatchBytes("GD3D11 vob map sweep", at, "8B 87 C8 05 00 00", HexJmp(at, stub, 1).c_str());
        if (g_vdOn) Log("GD3D11 vob map: walked through a checked copy of its list while loading (mesh deleted)");
    } else {
        Log("GD3D11 vob map: other code in %s (OnVisualDeleted) - left as it is", mod);
    }
    // 21.
    const GdFnSum* ivBad = GdChanged(base, kGdIvFns, sizeof kGdIvFns / sizeof kGdIvFns[0]);
    const bool ivData = Readable(base + kGdIvEps, 4) && *(const uint32_t*)(base + kGdIvEps) == 0x3A83126Fu &&
                        Readable(base + kGdIvAbs, 8) && *(const uint64_t*)(base + kGdIvAbs) == 0x7FFFFFFFFFFFFFFFull;
    if (!ivBad && ivData) {
        g_gdNew = (void*(__cdecl*)(size_t))(base + kGdNew);
        g_gdIvOrig = (uintptr_t)base + kGdIvFn;
        memcpy(&g_iv.eps, base + kGdIvEps, 4);
        const uintptr_t s1 = (uintptr_t)base + kGdIvSite1, s2 = (uintptr_t)base + kGdIvSite2;
        g_ivOn = PatchBytes("GD3D11 vertex indexing", s1, "E8 25 4C 00 00",
                            HexCall5(s1, (const void*)&h_GdIndexVerticesWorld).c_str());
        const bool second = g_ivOn && PatchBytes("GD3D11 vertex indexing (2)", s2, "E8 56 59 00 00",
                                                 HexCall5(s2, (const void*)&h_GdIndexVertices).c_str());
        // ahead: the lists noted at ConvertWorldMesh's TriangleFanToList call (CRC32C needs SSE 4.2: CPUID 1, ECX 20)
        int cpu[4] = {};
        __cpuid(cpu, 1);
        const uintptr_t fs = (uintptr_t)base + kGdFanSite;
        if (g_ivOn && (cpu[2] & (1 << 20))) {
            g_gdFanOrig = (uintptr_t)base + kGdFanFn;
            g_ivAheadOn = PatchBytes("GD3D11 vertex lists", fs, "E8 93 0B 00 00",
                                     HexCall5(fs, (const void*)&h_GdFanRecord).c_str());
        }
        if (g_ivOn)
            Log("GD3D11 vertex indexing: the static mesh's vertices indexed in one block (the same tree, the same "
                "answers)%s%s", g_ivAheadOn ? ", all lists of a world at once on several threads" : "",
                second ? "" : " - only from ConvertWorldMesh");
    } else {
        Log("GD3D11 vertex indexing: other code in %s (%s) - left as it is", mod,
            ivBad ? ivBad->name : "its tolerance");
    }
    // 22.
    const bool tfName = Readable((const void*)0x5A9CD0, 4) && memcmp((const void*)0x5A9CD0, "\x8D\x41\x10\xC3", 4) == 0;
    if (!GdChanged(base, &kGdTfFn, 1) && tfName) {
        g_gdTf = (gdtf_t)(base + kGdTfFn.rva);
        const uintptr_t s = (uintptr_t)base + kGdTfSite;
        g_tfOn = PatchBytes("GD3D11 waterfall test", s, "E8 32 FA FF FF", HexCall5(s, (const void*)&h_GdTexFlag).c_str());
        if (g_tfOn) Log("GD3D11 waterfall test: the answer kept per texture name");
    } else {
        Log("GD3D11 waterfall test: other code in %s or zCObject::GetObjectName - left as it is", mod);
    }
    // 23. the destructor first (it only gives back SaveBoost's block), then the reserve
    if (const GdFnSum* bad = GdChanged(base, kGdPolyFns, sizeof kGdPolyFns / sizeof kGdPolyFns[0])) {
        Log("GD3D11 polygon vertex lists: other code in %s (%s) - left as it is", mod, bad->name);
    } else {
        g_gdPolyRes = (uintptr_t)base + kGdPolyFns[0].rva;
        g_gdPolyFree = (uintptr_t)base + kGdPolyFns[1].rva;
        const uintptr_t sf = (uintptr_t)base + kGdPolyFreeSite, sr = (uintptr_t)base + kGdPolyResSite;
        if (PatchBytes("GD3D11 polygon vertex list (free)", sf, "E8 4D 1B F3 FF",
                       HexCall5(sf, (const void*)&h_GdPolyFree).c_str()))
            g_polyOn = PatchBytes("GD3D11 polygon vertex list (reserve)", sr, "E8 C1 D7 F7 FF",
                                  HexCall5(sr, (const void*)&h_GdPolyReserve).c_str());
        if (g_polyOn) Log("GD3D11 polygon vertex lists: one fixed block instead of the heap for every polygon");
    }
}

// what parts 18 and 19 did since the last report
void GdReportTo(std::string& s) {
    char buf[320];
    if (g_gdlQueued || g_gdlSync) {
        sprintf_s(buf, "%sGD3D11 point light shadows: %d released by a second thread, %d by the game's thread",
                  s.empty() ? "" : " | ", g_gdlQueued, g_gdlSync);
        s += buf;
        if (g_gdlDrains) {
            sprintf_s(buf, " (at the end of the load %d left for the game's thread, waited %.1f ms)", g_gdlByMain,
                      g_gdlWaitMs);
            s += buf;
        }
        if (g_gdlChecks) {
            const bool bad = g_gdlCheckedDone != g_gdlCheckedQueued || g_gdlLeft;
            sprintf_s(buf, " (checked: %d of %d released when the load ended%s)", g_gdlCheckedDone, g_gdlCheckedQueued,
                      bad ? " - ERROR" : "");
            s += buf;
        } else if (g_gdlLeft) {
            sprintf_s(buf, " (%d not released when the load ended - ERROR)", g_gdlLeft);
            s += buf;
        }
    }
    if (g_miMissing || g_miPresent || g_miOther) {
        sprintf_s(buf, "%sGD3D11 material files: %d not there (folder listed %dx, %d names), %d opened, %d other",
                  s.empty() ? "" : " | ", g_miMissing, g_miLists, g_miFiles, g_miPresent, g_miOther);
        s += buf;
        if (g_miChecked) {
            sprintf_s(buf, " (%d compared with fopen, %d different%s)", g_miChecked, g_miMismatch,
                      g_miMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_vdCalls) {
        sprintf_s(buf, "%sGD3D11 vob map: %d sweeps (%d through the copy, %d copies made, %d entries erased, %d "
                       "cleared, %.1f ms)",
                  s.empty() ? "" : " | ", g_vdCalls, g_vdFast, g_vdBuilt, g_vdErased, g_vdCleared, g_vdMs);
        s += buf;
        if (g_vdChecked) {
            sprintf_s(buf, " (%d compared with a walk of the list, %d different%s)", g_vdChecked, g_vdMismatch,
                      g_vdMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_vdCalls && g_vdKnown) {
        sprintf_s(buf, " (vob map: %u entries)", (unsigned)g_vdNodes.size());
        s += buf;
    }
    if (g_ivCalls) {
        sprintf_s(buf, "%sGD3D11 vertex indexing: %d lists (%lld vertices) in %.1f ms, %d by GD3D11's own",
                  s.empty() ? "" : " | ", g_ivFast + g_ivChecked, (long long)g_ivVerts, g_ivMs, g_ivOrig);
        s += buf;
        if (g_ivAheadRuns) {
            sprintf_s(buf, " (%d lists indexed ahead in %d run(s) on %d threads in %.1f ms, %d used, %d changed since)",
                      g_ivAheadLists, g_ivAheadRuns, g_ivAheadThreads, g_ivAheadMs, g_ivAheadUsed, g_ivAheadStale);
            s += buf;
        }
        if (g_ivChecked) {
            sprintf_s(buf, " (%d compared with GD3D11's own, %d different%s)", g_ivChecked, g_ivMismatch,
                      g_ivMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_tfCalls) {
        sprintf_s(buf, "%sGD3D11 waterfall test: %d calls, %d answered from before", s.empty() ? "" : " | ", g_tfCalls,
                  g_tfHits);
        s += buf;
        if (g_tfChecked) {
            sprintf_s(buf, " (%d compared with GD3D11's own, %d different%s)", g_tfChecked, g_tfMismatch,
                      g_tfMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_polyFast || g_polyOrig) {
        sprintf_s(buf, "%sGD3D11 polygon vertex lists: %lld in the fixed block, %lld from the heap",
                  s.empty() ? "" : " | ", (long long)g_polyFast, (long long)g_polyOrig);
        s += buf;
    }
    g_polyFast = g_polyOrig = 0;
    g_ivCalls = g_ivFast = g_ivOrig = g_ivChecked = g_ivMismatch = 0;
    g_ivAheadLists = g_ivAheadUsed = g_ivAheadStale = g_ivAheadRuns = 0;
    g_ivVerts = 0;
    g_ivMs = g_ivAheadMs = 0;
    g_tfCalls = g_tfHits = g_tfChecked = g_tfMismatch = 0;
    g_vdCalls = g_vdFast = g_vdBuilt = g_vdErased = g_vdCleared = g_vdChecked = g_vdMismatch = 0;
    g_vdMs = 0;
    g_gdlQueued = g_gdlSync = g_gdlByMain = g_gdlLeft = g_gdlDrains = g_gdlChecks = 0;
    g_gdlCheckedQueued = g_gdlCheckedDone = 0;
    if (!g_gdlVerify) InterlockedExchange(&g_gdlDone, 0);
    g_gdlWaitMs = 0;
    g_miMissing = g_miPresent = g_miOther = g_miLists = g_miChecked = g_miMismatch = 0;
}

// what parts 8 and 16 did since the last report (appended to s); the counts start again
void WlReportTo(std::string& s) {
    char buf[384];
    if (g_wlAdded || g_wlRemoved || g_wlAbiCalls || g_wlWalks) {
        sprintf_s(buf, "%sworld lists: %d entries added (%d places looked up, %d found by walking), %d removals, %d "
                  "list(s) read in, %d entries Union_ABi put in (%d calls), walked: %d presence checks, %d neighbours%s%s",
                  s.empty() ? "" : " | ", g_wlAdded, g_wlFound, g_wlSearched, g_wlRemoved, g_wlBuilt, g_wlAdopted,
                  g_wlAbiCalls, g_wlWalks, g_wlPredWalks,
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
    g_wlRemoved = g_wlBuilt = g_wlAdopted = g_wlPredWalks = g_wlTwice = g_wlAbiCalls = 0;
}

// what part 17 did since the last report
void FightReportTo(std::string& s) {
    char buf[192];
    if (g_fightHits || g_fightMisses) {
        sprintf_s(buf, "%sfight animations: %d copied, %d computed by the game", s.empty() ? "" : " | ", g_fightHits,
                  g_fightMisses);
        s += buf;
        if (g_fightChecked) {
            sprintf_s(buf, " (%d compared with the game's own, %d different%s)", g_fightChecked, g_fightMismatch,
                      g_fightMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    g_fightHits = g_fightMisses = g_fightChecked = g_fightMismatch = 0;
}

// the end of the frames after a load ('frames' of them): the index goes, what happened in them into the log
void AfterEnd(int frames) {
    if (g_afterFrames <= 0) return;
    g_afterFrames = 0;
    WlForgetAll(true);
    MiForget();
    GdListsForget();
    g_miCheckAfter = false;
    std::string s;
    WlReportTo(s);
    FightReportTo(s);
    GdReportTo(s);
    if (!s.empty()) Log("  first %d frames after loading: %s", frames, s.c_str());
}

} // namespace

void LoadFastFrame() {
    if (g_afterFrames <= 0 || g_wlLoad > 0) return;
    if (g_afterFrames == 1)
        AfterEnd(kAfterFrames); // the last of them
    else
        g_afterFrames--;
}

void LoadFastKeepEnd() {
    g_keepLibs = false;
    if (!g_keepOn && g_keep.empty()) return;
    g_keepOn = false;
    for (size_t i = 0; i < g_keep.size(); i++) { // the order they were kept in
        Kept k = g_keep[i];
        if (!g_keepSet.erase(k.obj)) continue; // destroyed some other way meanwhile
        int& refs = *(int*)(k.obj + 4);
        if (--refs > 0) {
            g_keptReused++; // the new world uses it
            continue;
        }
        g_keptFreed++;
        k.dtor(k.obj, 1);
    }
    g_keep.clear();
    g_keepSet.clear();
}

void LoadFastModules() {
    if (g_abiTried) return;
    g_abiTried = true;
    PatchAbiLocks();
    PmInstall(); // part 15: zParserExtender is loaded by now
    GdInstall(); // parts 18 and 19: the renderer is loaded by now
    RvCheckHelpers(); // the mods are all loaded by now
}

std::string LoadFastReport() {
    std::string s;
    char buf[256];
    if (g_lcFast || g_lcOrig || g_lcEmpty) {
        sprintf_s(buf, "light cache: cleared %d times (%d of them entry by entry), %d times already empty, %d times by "
                  "the game", g_lcFast, g_lcSlow, g_lcEmpty, g_lcOrig);
        s = buf;
    }
    if (g_kept) {
        sprintf_s(buf, "%smeshes kept while loading: %d, used again %d, released after loading %d", s.empty() ? "" : " | ",
                  g_kept, g_keptReused, g_keptFreed);
        s += buf;
    }
    if (g_npcStayedShrunk) {
        sprintf_s(buf, "%sshrunk NPCs removed without rebuilding: %d", s.empty() ? "" : " | ", g_npcStayedShrunk);
        s += buf;
    }
    if (g_wpCalls) {
        sprintf_s(buf, "%swaypoint lookups: %d", s.empty() ? "" : " | ", g_wpCalls);
        s += buf;
        if (g_wpChecked) {
            sprintf_s(buf, " (%d compared with the game's own search, %d different%s)", g_wpChecked, g_wpMismatch,
                      g_wpMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_wnPut || g_wnGame) {
        sprintf_s(buf, "%sway net: %d waypoints put in through the array, %d by the game", s.empty() ? "" : " | ", g_wnPut,
                  g_wnGame);
        s += buf;
        if (g_wnChecked) {
            sprintf_s(buf, " (%d compared with the game's walk, %d different%s)", g_wnChecked, g_wnMismatch,
                      g_wnMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_rcOut) {
        sprintf_s(buf, "%sray caches: %d taken out at once", s.empty() ? "" : " | ", g_rcOut);
        s += buf;
        if (g_rcChecked) {
            sprintf_s(buf, " (%d compared with the game's walk, %d different%s)", g_rcChecked, g_rcMismatch,
                      g_rcMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_aniHits || g_aniMisses) {
        sprintf_s(buf, "%sanimation tables: %d copied, %d computed by the game", s.empty() ? "" : " | ", g_aniHits,
                  g_aniMisses);
        s += buf;
        if (g_aniChecked) {
            sprintf_s(buf, " (%d compared with the game's own, %d different%s)", g_aniChecked, g_aniMismatch,
                      g_aniMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    FightReportTo(s);
    WlReportTo(s);
    if (g_infoRuns || g_infoOdd) {
        sprintf_s(buf, "%sdialogue infos: %d sorted at once%s", s.empty() ? "" : " | ", g_infoSorted,
                  g_infoOdd ? " - UNEXPECTED LIST CONTENT (left in the game's order)" : "");
        s += buf;
        if (g_infoChecked) {
            sprintf_s(buf, " (%d compared with the game's insertion sort, %d different%s)", g_infoChecked,
                      g_infoMismatch, g_infoMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_rvCalls) {
        sprintf_s(buf, "%sscript variables: %d removed objects, %lld references looked at, %d reset",
                  s.empty() ? "" : " | ", g_rvCalls, (long long)g_rvEntries, g_rvReset);
        s += buf;
        if (g_rvChecked) {
            sprintf_s(buf, " (%d compared with the game's own functions, %d different%s)", g_rvChecked, g_rvMismatch,
                      g_rvMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_saCalls || g_saChecked) {
        sprintf_s(buf, "%sanimation searches: %d (%d through an index, %d indexes made)", s.empty() ? "" : " | ",
                  g_saCalls, g_saIndexed, g_saBuilt);
        s += buf;
        if (g_saChecked) {
            sprintf_s(buf, " (%d compared with the game's own search, %d different%s)", g_saChecked, g_saMismatch,
                      g_saMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_rtHits || g_rtTraced || g_rtWalks) {
        sprintf_s(buf, "%sstatic ray tests: %d answered from before, %d traced by the game, %d stored (%d kept)",
                  s.empty() ? "" : " | ", g_rtHits, g_rtTraced, g_rtStored, (int)g_rtCache.size());
        s += buf;
        if (g_rtFromDisk) {
            sprintf_s(buf, ", %d read from the file", g_rtFromDisk);
            s += buf;
        }
        if (g_rtWalks) {
            sprintf_s(buf, ", static world checked %dx in %.1f ms (%d polygons)", g_rtWalks, g_rtWalkMs, g_rtPolys);
            s += buf;
        }
        if (g_rtDropped) {
            sprintf_s(buf, ", %d dropped (other static world)", g_rtDropped);
            s += buf;
        }
        if (g_rtOdd) {
            sprintf_s(buf, ", %d not stored (UNEXPECTED STATE AFTER THE TRACE)", g_rtOdd);
            s += buf;
        }
        if (g_rtFull) s += ", store full";
        if (g_rtChecked) {
            sprintf_s(buf, " (%d compared with the game's own ray test, %d different%s)", g_rtChecked, g_rtMismatch,
                      g_rtMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    if (g_akSkips || g_akLeft) {
        sprintf_s(buf, "%sascii chunks: %d skipped at once (%lld lines, %.1f MB, %.1f ms), %d skipped by the game",
                  s.empty() ? "" : " | ", g_akSkips, (long long)g_akLines, g_akBytes / 1048576.0, g_akMs, g_akLeft);
        s += buf;
        if (g_akChecked) {
            sprintf_s(buf, " (%d compared with the game's own skip, %d different%s)", g_akChecked, g_akMismatch,
                      g_akMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    g_lcFast = g_lcOrig = g_lcSlow = g_lcEmpty = 0;
    g_kept = g_keptReused = g_keptFreed = 0;
    g_npcStayedShrunk = 0;
    g_wpCalls = g_wpChecked = g_wpMismatch = 0;
    g_wnPut = g_wnGame = g_wnChecked = g_wnMismatch = 0;
    g_rcOut = g_rcChecked = g_rcMismatch = 0;
    g_aniHits = g_aniMisses = g_aniChecked = g_aniMismatch = 0;
    g_infoRuns = g_infoSorted = g_infoChecked = g_infoMismatch = g_infoOdd = 0;
    g_rvCalls = g_rvReset = g_rvChecked = g_rvMismatch = 0;
    g_rvEntries = 0;
    g_saCalls = g_saIndexed = g_saBuilt = g_saChecked = g_saMismatch = 0;
    g_rtHits = g_rtTraced = g_rtStored = g_rtOdd = g_rtDropped = g_rtWalks = g_rtChecked = g_rtMismatch = 0;
    g_rtFromDisk = 0;
    g_rtWalkMs = 0;
    if (g_ucCalls) {
        sprintf_s(buf, "%sunion string order: %lld comparisons through the table", s.empty() ? "" : " | ",
                  (long long)g_ucCalls);
        s += buf;
        if (g_ucChecked) {
            sprintf_s(buf, " (%d compared with Union's own, %d different%s)", g_ucChecked, g_ucMismatch,
                      g_ucMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    g_ucCalls = 0;
    g_ucChecked = g_ucMismatch = 0;
    if (g_pmBuilds || g_pmOneByOne || g_pmLookups || g_pmLookOrig) {
        sprintf_s(buf, "%szParserExtender name map: %d names put in at once (%d entries, %d names twice), %lld lookups "
                  "through the index", s.empty() ? "" : " | ", g_pmNames, g_pmEntries, g_pmSame, (long long)g_pmLookups);
        s += buf;
        if (g_pmOneByOne || g_pmLookOrig) {
            sprintf_s(buf, ", Union's own: %d map(s) one by one, %lld lookups", g_pmOneByOne, (long long)g_pmLookOrig);
            s += buf;
        }
        if (g_pmChecked || g_pmLookChecked) {
            sprintf_s(buf, " (%d entries and %d lookups compared with Union's own, %d / %d different%s)", g_pmChecked,
                      g_pmLookChecked, g_pmMismatch, g_pmLookMismatch,
                      g_pmMismatch || g_pmLookMismatch ? " - ERROR" : "");
            s += buf;
        }
    }
    g_pmBuilds = g_pmNames = g_pmEntries = g_pmSame = g_pmOneByOne = 0;
    g_pmChecked = g_pmMismatch = g_pmLookChecked = g_pmLookMismatch = 0;
    g_pmLookups = g_pmLookOrig = 0;
    g_akSkips = g_akLeft = g_akChecked = g_akMismatch = 0;
    g_akLines = g_akBytes = 0;
    g_akMs = 0;
    AeReportTo(s);
    GdReportTo(s);
    return s;
}

void LoadFastListsBegin() {
    if (g_loadDepth++ == 0) {
        GdlDrain(false); // (nothing is left from the last load)
        SaForget();
        MiForget(); // part 19: the folder is listed again for this load
        GdListsForget(); // parts 20/21: copies of GD3D11's lists only from this load on
        g_miCheckAfter = false;
        g_miTid = GetCurrentThreadId();
        RtLoadBegin();
        AkLoadBegin();
        AeLoadBegin();
        if (o_MML_Dtor) { // part 3: mesh libraries for the whole load
            g_keepTid = GetCurrentThreadId();
            g_keepLibs = true;
        }
        UcLoadBegin();
        WnForget(); // part 26: the net this load reads
        RcForget(); // part 27
        KmInstall();
    }
    RvCheckHelpers();
    if (g_wlLoad++ > 0) return;
    AfterEnd(kAfterFrames - g_afterFrames); // the frames after the previous load end here
    WlForgetAll(false);
}

void LoadFastListsEnd() {
    if (g_loadDepth > 0 && --g_loadDepth == 0) {
        GdlDrain(true); // part 18: every light of the old world is released before the load ends
        SaForget();
        g_miCheckAfter = g_miVerify; // part 19: a test load's frames are compared as well
        g_rtState = RT_IDLE;
        WnForget(); // part 26: lookups walk the list again
        RcForget(); // part 27
        if (g_pmReady) PmLoadEnd();
        g_ucOn = false;
        RtDiskSave();
    }
    if (g_wlLoad <= 0 || --g_wlLoad > 0) return;
    g_afterFrames = kAfterFrames; // the index stays for the first frames (they still change many lists)
    g_checkAfter = g_wlVerify || g_aniVerify;
}

void LoadFastVerify(bool on) {
    g_wpVerify = g_aniVerify = g_wlVerify = g_infoVerify = g_rvVerify = g_saVerify = g_rtVerify = g_akVerify = on;
    g_aeVerify = g_wnVerify = g_rcVerify = on;
    g_ucVerify = g_pmVerify = g_gdlVerify = g_miVerify = g_vdVerify = g_ivVerify = g_tfVerify = on;
}

std::string LoadFastAbiReport() {
    std::string s;
    if (g_abiCalls) {
        char buf[128];
        sprintf_s(buf, "New Balance chest locks: %d call(s), %d chests", g_abiCalls, g_abiChests);
        s = buf;
    }
    g_abiCalls = g_abiChests = 0;
    return s;
}

bool LoadFastInit() {
    bool any = false;
    // 1. NPC caches: "mov edi,[esi+8]" (start the walk at the table end) -> "xor edi,edi; nop" (start at slot 0:
    //    dec edi gives -1, the walk ends at once and the iterator is registered exactly as before)
    any |= PatchBytes("NPC shrink cache lookup", eng::A_SC_OpIndexScan, "8B 7E 08", "31 FF 90");
    any |= PatchBytes("NPC active info cache lookup", eng::A_AC_OpIndexScan, "8B 7E 08", "31 FF 90");
    // 2. light cache: only with the table functions this code assumes (16-byte slots, element at +4, word at +12)
    void** vt = (void**)eng::A_LC_SparseVtbl;
    if (vt[1] == (void*)0x005D66F0 && vt[2] == (void*)0x005D6700 && vt[3] == (void*)0x005D6710 &&
        vt[4] == (void*)0x005D6720 && vt[5] == (void*)0x005D6730 && vt[6] == (void*)0x005D6740 &&
        vt[12] == (void*)0x005D67E0)
        any |= HookFunction("LC_ClearCache", eng::A_LC_ClearCache, PROLOGUE_A, (void*)&h_LC_ClearCache,
                            (void**)&o_LC_ClearCache);
    else
        Log("light cache: unexpected table layout - left as it is");
    // 3. meshes kept while a savegame of the same world is loaded: only where the destructor slots are the game's
    void** pmp = (void**)eng::A_PMP_Vtbl;
    void** mml = (void**)eng::A_MML_Vtbl;
    if (pmp[3] == (void*)eng::A_PMP_VecDtor && mml[3] == (void*)eng::A_MML_VecDtor &&
        HookFunction("G_CacheVisualsIn", eng::A_G_CacheVisualsIn, PROLOGUE_A, (void*)&h_G_CacheVisualsIn,
                     (void**)&o_G_CacheVisualsIn)) {
        bool ok = PatchPointer("zCProgMeshProto destructor", eng::A_PMP_Vtbl + 0xC, (void*)&h_PMP_Dtor,
                               (void**)&o_PMP_Dtor);
        ok &= PatchPointer("zCModelMeshLib destructor", eng::A_MML_Vtbl + 0xC, (void*)&h_MML_Dtor, (void**)&o_MML_Dtor);
        any |= ok;
    } else {
        Log("meshes kept while loading: unexpected destructors - left as it is");
    }
    // 5. NPCs removed with the old world: only with the game's own CleanUp, its two callers and GetModel's class check
    if (CodeIs((const uint8_t*)A_NPC_CleanUp, kCleanUpCode) &&
        CodeIs((const uint8_t*)0x00780BE8, "8B CE E8 21 D8 FA FF") && // oCWorld::DisposeVobs: npc->CleanUp()
        CodeIs((const uint8_t*)0x0072E77C, "8B CE E8 8D FC FF FF") && // ~oCNpc: CleanUp()
        CodeIs((const uint8_t*)0x00738740, "3D 20 89 8D 00"))         // GetModel: cmp eax, zCModel::classDef
        any |= RedirectCall("NPC cleanup: shrunk NPCs not rebuilt", A_CleanUp_GetModelCall, A_NPC_GetModel,
                            (void*)&CleanUpModel);
    else
        Log("NPC cleanup: other code in oCNpc::CleanUp (%s) - left as it is",
            CodeDiff((const uint8_t*)A_NPC_CleanUp, kCleanUpCode).c_str());
    // 6. waypoints by name: only with exactly the game's GetWaypoint (the search repeats it)
    if (CodeIs((const uint8_t*)A_WN_GetWaypoint, kGetWaypointCode))
        any |= HookFunction("WN_GetWaypoint", A_WN_GetWaypoint, "83 EC 10 53 55", (void*)&h_WN_GetWaypoint,
                            (void**)&o_WN_GetWaypoint);
    else
        Log("waypoint search: other code in zCWayNet::GetWaypoint (%s) - left as it is",
            CodeDiff((const uint8_t*)A_WN_GetWaypoint, kGetWaypointCode).c_str());
    // 7. animation tables: only with exactly the game's two functions and the lookups they use
    const bool aniCode = Fnv((const uint8_t*)A_InitAllAnis, kInitAllAnisLen) == kInitAllAnisFnv &&
                         Fnv((const uint8_t*)A_InitFightAnis, kInitFightAnisLen) == kInitFightAnisFnv;
    const bool aniLookups =
        CodeIs((const uint8_t*)0x00612070, "8B 44 24 04 8B 49 64 8B 09 50 E8 11 80 F7 FF 85 C0 75 06 83 C8 FF C2 04") &&
        CodeIs((const uint8_t*)0x006A9810, "8B 41 68 C3") && // zCAIPlayer::GetModel
        CodeIs((const uint8_t*)0x0058A090, "8B 54 24 04 56 8B F1 E8 24 FF FF FF 85 C0 7D 06 33 C0 5E C2 04 00 8B 4E") &&
        CodeIs((const uint8_t*)0x00589FC0, "83 EC 10 8B 41 50 85 C0 53 55 56 8B F2 57 89 74 24 1C 0F 8E A3 00 00 00");
    if (aniCode && aniLookups)
        any |= HookFunction("AniCtrl_InitAllAnis", A_InitAllAnis, PROLOGUE_A, (void*)&h_InitAllAnis,
                            (void**)&o_InitAllAnis);
    else
        Log("animation tables: other code in %s (%s) - left as it is",
            !aniCode ? "oCAniCtrl_Human::InitAllAnis/InitFightAnis" : "the animation lookups",
            CodeDiff((const uint8_t*)A_InitAllAnis, "6A FF 68 EF 87 81 00 64 A1 00 00 00 00").c_str());
    // 17. fight animations alone where part 7 is not (New Balance: Union_ABi has an InitAllAnis of its own, which calls
    //     the game's InitFightAnis for every mode): only with exactly the game's InitFightAnis and the lookups
    if (!o_InitAllAnis) {
        const bool fightCode = Fnv((const uint8_t*)A_InitFightAnis, kInitFightAnisLen) == kInitFightAnisFnv;
        if (fightCode && aniLookups)
            any |= HookFunction("AniCtrl_InitFightAnis", A_InitFightAnis, "6A FF 68 63 89 81 00",
                                (void*)&h_InitFightAnis, (void**)&o_InitFightAnis);
        else
            Log("fight animations: other code in %s (%s) - left as it is",
                !fightCode ? "oCAniCtrl_Human::InitFightAnis" : "the animation lookups",
                CodeDiff((const uint8_t*)A_InitFightAnis, "6A FF 68 63 89 81 00 64 A1 00 00 00 00").c_str());
    }
    // 8. world lists: only with exactly the game's InsertInLists, its three sorted inserts (nodes from the list pool),
    //    their compare functions (which the inline division must match) and the pool's free/alloc. New Balance:
    //    Union_ABi's hook comes first - SaveBoost goes in front of it if it is exactly the known one (WlAbiHook)
    const uint8_t* ins = (const uint8_t*)A_W_InsertInLists;
    const std::string insRest = std::string("?? ?? ?? ?? ?? ") + (kInsertInListsCode + 15); // behind its jump
    bool wlCode = CodeIs(ins, kInsertInListsCode);
    const char* wlWhat = "oCWorld::InsertInLists";
    std::string abiWhy;
    const uint8_t* abiFlag = nullptr;
    if (!wlCode && ins[0] == 0xE9 && CodeIs(ins, insRest.c_str()) && GetModuleHandleA("Union_ABi.dll")) {
        abiFlag = WlAbiHook(JumpTo(ins), abiWhy);
        wlCode = abiFlag != nullptr;
        if (!wlCode) wlWhat = "Union_ABi.dll's hook of InsertInLists";
    }
    for (int k = 0; k < 3 && wlCode; k++) {
        wlCode = CodeIs((const uint8_t*)kWlInsertSort[k], kInsertSortCode) &&
                 RelTarget((uint8_t*)kWlInsertSort[k] + 0xB) == (uint8_t*)A_Pool_Alloc;
        if (!wlCode) wlWhat = "zCListSort::InsertSort";
        else if (!(wlCode = CodeIs((const uint8_t*)kWlCompare[k], kWlCompareCode[k]))) wlWhat = "a list compare function";
    }
    if (wlCode && !(wlCode = CodeIs((const uint8_t*)A_Pool_Free, kPoolFreeCode) &&
                             CodeIs((const uint8_t*)A_Pool_AllocEnd, kPoolAllocEndCode)))
        wlWhat = "zCMemPoolBase";
    if (wlCode && !(wlCode = WlCompareSame(0) && WlCompareSame(1) && WlCompareSame(2)))
        wlWhat = "the compare functions' results";
    if (wlCode) {
        g_abiWlFlag = abiFlag; // before the hook: its first call may come at once
        const bool hooked = HookFunction("World_InsertInLists", A_W_InsertInLists, "56 8B F2 85 F6",
                                         (void*)&h_InsertInLists, (void**)&o_InsertInLists);
        any |= hooked;
        if (!hooked) g_abiWlFlag = nullptr;
        else if (abiFlag)
            Log("world lists: in front of Union_ABi.dll's InsertInLists (its own inserts while it loads a world are "
                "followed)");
        // 16. RemoveFromLists: only with exactly the game's function and those it calls, and only with part 8 (it sees
        //     every node put into the lists). With the D3D11 renderer's hook at its start: behind that hook.
        const uint8_t* rem = (const uint8_t*)A_W_RemoveFromLists;
        const std::string remRest = std::string("?? ?? ?? ?? ?? ?? ") + (kRemoveFromListsCode + 18); // behind 1st
        const bool remHelpers = CodeIs((const uint8_t*)A_ItemListRemove, kItemListRemoveCode) &&
                                CodeIs((const uint8_t*)A_NodeDelVob, kNodeDelVobCode) &&
                                CodeIs((const uint8_t*)A_NodeDelNpc, kNodeDelNpcCode) &&
                                CodeIs((const uint8_t*)A_Obj_Release, kReleaseCode) &&
                                CodeIs((const uint8_t*)A_CheckInheritance, kCheckInhCode);
        if (hooked && remHelpers && CodeIs(rem, kRemoveFromListsCode))
            any |= HookFunction("World_RemoveFromLists", A_W_RemoveFromLists, "64 A1 00 00 00 00",
                                (void*)&h_RemoveFromLists, (void**)&o_RemoveFromLists, kJumpIndirect);
        else if (hooked && remHelpers && rem[0] == 0xE9 && (rem[5] == 0xCC || rem[5] == 0x90) &&
                 CodeIs(rem, remRest.c_str()))
            any |= HookBehindFirst("World_RemoveFromLists", A_W_RemoveFromLists, (void*)&h_RemoveFromLists,
                                   (void**)&o_RemoveFromLists);
        else if (hooked)
            Log("world lists: other code in oCWorld::RemoveFromLists or a function it calls (RemoveFromLists %s) - "
                "objects taken out as the game does",
                CodeDiff((const uint8_t*)A_W_RemoveFromLists, kRemoveFromListsCode).c_str());
    } else {
        Log("world lists: other code in %s (InsertInLists %s%s) - left as it is", wlWhat,
            CodeDiff((const uint8_t*)A_W_InsertInLists, kInsertInListsCode).c_str(), abiWhy.c_str());
    }
    // 9. dialogue infos: only with exactly the game's constructor (its insertion loop) and compare function
    const bool infoCtor = Fnv((const uint8_t*)A_InfoMgr_Ctor, kInfoCtorLen) == kInfoCtorFnv;
    if (infoCtor && CodeIs((const uint8_t*)A_CompareInfos, kCompareInfosCode)) {
        bool ok = HookFunction("InfoMgr_CompareInfos", A_CompareInfos, "8B 44 24 04 85 C0", (void*)&h_CompareInfos,
                               (void**)&o_CompareInfos, kJumpIndirect);
        ok = ok && HookFunction("InfoMgr_Ctor", A_InfoMgr_Ctor, PROLOGUE_A, (void*)&h_InfoMgrCtor,
                                (void**)&o_InfoMgrCtor);
        any |= ok;
    } else if (!infoCtor) {
        Log("dialogue infos: other code in oCInfoManager::oCInfoManager (%s) - left as it is",
            CodeDiff((const uint8_t*)A_InfoMgr_Ctor, "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00").c_str());
    } else {
        Log("dialogue infos: other code in oCInfoManager::CompareInfos (%s) - left as it is",
            CodeDiff((const uint8_t*)A_CompareInfos, kCompareInfosCode).c_str());
    }
    // 10. script variables of a removed object: only with exactly the game's loop and the three functions it calls
    if (CodeIs((const uint8_t*)A_Par_ResetVarRefs, kResetVarRefsCode) && RvHelpersSame()) {
        g_rvOn = HookFunction("Parser_ResetVarRefs", A_Par_ResetVarRefs, "56 57 8B 7C 24 0C", (void*)&h_ResetVarRefs,
                              (void**)&o_ResetVarRefs, kJumpIndirect);
        any |= g_rvOn;
    } else {
        Log("script variables: other code in zCParser::ResetWithVarReferenceList or the symbol functions (%s) - left "
            "as it is", CodeDiff((const uint8_t*)A_Par_ResetVarRefs, kResetVarRefsCode).c_str());
    }
    // 11. animations by name: only with exactly the game's search (checked by part 7 above before this hook)
    if (CodeIs((const uint8_t*)A_MP_SearchAniIndex, kSearchAniIndexCode)) {
        g_saEmpty = *(const uint8_t* const*)A_SAI_NullStr;
        any |= HookFunction("Proto_SearchAniIndex", A_MP_SearchAniIndex, "83 EC 10 8B 41 50",
                            (void*)&h_SearchAniIndex, (void**)&o_SearchAniIndex, kJumpIndirect);
    } else {
        Log("animation search: other code in zCModelPrototype::SearchAniIndex (%s) - left as it is",
            CodeDiff((const uint8_t*)A_MP_SearchAniIndex, kSearchAniIndexCode).c_str());
    }
    // 12. ray tests against the static world: only with exactly the game's functions on the way and its two callers
    bool rtNan = false;
    const std::string rtOther = RtAllChanged(&rtNan);
    if (rtOther.empty()) {
        g_rtNan = rtNan; // part of the file's head: answers of the other ray test code are not used
        for (int i = 0; i < 3; i++)
            g_rtOn |= RedirectCall(kRtCallNames[i], A_RtCalls[i], (uintptr_t)p_TraceRayNearestHit, (void*)&h_RtTrace);
        any |= g_rtOn;
        if (g_rtOn && rtNan)
            Log("static ray tests: with Union.patch's NaN check in zCBspBase::RayIntersection (LOW_FPS_NaN_check, "
                "it only reads the ray)");
    } else {
        Log("static ray tests: other code in %s - left as it is", rtOther.c_str());
    }
    // 13. skipping chunks of ASCII archives: only with exactly the game's SkipChunk and RestoreStringEOL
    if (Fnv((const uint8_t*)A_Arc_SkipChunk, kSkipChunkLen) == kSkipChunkFnv && AkCodeSame()) {
        g_akOn = HookFunction("Arc_SkipChunk", A_Arc_SkipChunk, PROLOGUE_A, (void*)&h_SkipChunk, (void**)&o_SkipChunk, kJumpIndirect);
        any |= g_akOn;
    } else {
        Log("ascii chunks: other code in zCArchiverGeneric::SkipChunk (%s) or RestoreStringEOL (%s) - left as it is",
            ExeDiff(A_Arc_SkipChunk, kSkipChunkLen).c_str(), ExeDiff(A_Arc_RestoreEOL, kRestoreEolLen).c_str());
    }
    // 24./25. ASCII archives: only with exactly the game's functions (each checked on its own)
    AeInstall();
    any |= AeAnyOn();
    // 26. way net: only with exactly the game's functions (KmLib.dll follows at the start of a load, see KmInstall)
    any |= WnInstall();
    // 27. ray caches: only with exactly the game's destructor
    if (Fnv((const uint8_t*)A_RC_Dtor, kRcDtorLen) == kRcDtorFnv)
        any |= HookFunction("RayCache_Dtor", A_RC_Dtor, "A1 9C 2E 98 00 56", (void*)&h_RC_Dtor, (void**)&o_RC_Dtor);
    else
        Log("ray caches: other code in zCRayCache::~zCRayCache (%s) - left as it is",
            ExeDiff(A_RC_Dtor, kRcDtorLen).c_str());
    // 14. Union's string order: only with exactly Shw32.dll's two functions
    UcInstall();
    any |= g_ucReady;
    return any;
}
