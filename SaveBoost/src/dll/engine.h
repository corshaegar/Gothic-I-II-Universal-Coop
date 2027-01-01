// SaveBoost - engine interface for Gothic II: Night of the Raven, Gothic2.exe 2.6 ("2.6 fix", G2A), and with SB_G1
// defined for Gothic I, GothicMod.exe 1.08k_mod (engine_g1.h: the same names with that executable's values).
// All addresses were taken from the executable's own CodeView symbols (image base 0x400000, no ASLR).
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string>

namespace eng {

#ifdef SB_G1
#include "engine_g1.h"
#else
// ---------------------------------------------------------------- the executable
enum : uint32_t {
    EXE_TIMESTAMP = 0x3F966D87,
    EXE_IMAGESIZE = 0x00752000,
    CODE_LO       = 0x00401000, CODE_HI  = 0x0082E000, // .text
    RDATA_LO      = 0x0082E000, RDATA_HI = 0x008D0000, // .rdata (virtual function tables) and the start of .data
};
#define PAT_CloseSavescreen "56 8B F1 8B 8E 7C 01 00 00" // push esi; mov esi,ecx; mov ecx,[esi+17C]
#define PAT_zERR_Report     PROLOGUE_B
#define PAT_SysEvent        PROLOGUE_B
#define PAT_GM_HandleEvent  PROLOGUE_B
#define PAT_Input_GetInput  "8B 0D 50 16 8D 00 8B 01"    // mov ecx,[zinput]; mov eax,[ecx]

// ---------------------------------------------------------------- functions
enum : uintptr_t {
    // CGameManager
    A_GM_Write_Savegame      = 0x0042A2D0, // void  thiscall(int slot)                         ret 4
    A_GM_Read_Savegame       = 0x0042A040, // void  thiscall(int slot)                         ret 4
    A_GM_HandleEvent         = 0x0042AD50, // int   thiscall(int key)                          ret 4
    A_GM_Menu                = 0x004292D0, // void  thiscall(int saveGame)                     ret 4
    A_GM_MenuEnabled         = 0x0042AAF0, // int   thiscall(int& enabled)                     ret 4
    // oCGame
    A_G_WriteSavegame        = 0x006C5250, // void  thiscall(int slot, int saveGlobals)        ret 8
    A_G_LoadSavegame         = 0x006C67D0, // void  thiscall(int slot, int)                    ret 8
    A_G_ChangeLevel          = 0x006C7290, // void  thiscall(zSTRING const&, zSTRING const&)   ret 8
    A_G_OpenSavescreen       = 0x006C2250, // void  thiscall(bool)                             ret 4
    A_G_CloseSavescreen      = 0x006C2630, // void  thiscall()
    A_G_Render               = 0x006C86A0, // void  thiscall()
    A_G_ShowDebugInfos       = 0x006C7FB0, // void  thiscall()  every frame after the world, before the HUD
    A_PB_SetPercent          = 0x0046EEC0, // void  thiscall(int percent, zSTRING text) zCViewProgressBar   ret 0x18
    A_G_PostSaveGameProcessing = 0x006C51C0, // void thiscall()  oCGame: slot items back, fires, visual FX
    A_G_ClearGameState       = 0x006C5ED0, // void  thiscall()  oCGame: removes the running world before loading
    A_G_LoadWorld            = 0x006C90B0, // void  thiscall(int slot, zSTRING const& world)   ret 8
    A_P_LoadGlobalVars       = 0x00797170, // int   thiscall(zCArchiver&)  zCParser: script variables of SAVEDAT   ret 4
    A_G_CallScriptInit       = 0x006C1F60, // void  thiscall()  oCGame: the scripts' INIT functions after loading
    A_SM_GetElement          = 0x00521A20, // entry* thiscall(char const*, ulong& bucket, ulong value)  GETStringMap<ulong>  ret 0xC
    A_SM_SetAt               = 0x00521400, // ulong thiscall(char const*, ulong* value)  GETStringMap<ulong>  ret 8
    A_SM_Lookup              = 0x00521800, // ulong thiscall(char const*, ulong*& value, ulong index)  ret 0xC
    A_BS_Close               = 0x0051C440, // void  thiscall()  zCArchiverBinSafe::Close (writes the name table, frees it)
    // caches (zCCache / zCSparseArray: open hash table, slots of 16 bytes: key, element, frame, management word with
    // bit 31 = used and the low bits = number of probe sequences through the slot)
    A_LC_ClearCache          = 0x005D6430, // void  thiscall()  zCCache<zCVob const*,zCDynVobLightCacheElement>
    A_LC_ReleaseLights       = 0x005D4FE0, // void  thiscall()  zCDynVobLightCacheElement
    A_LC_MemPool             = 0x00982F14, // zCMemPool<zCDynVobLightCacheElement> zCDynVobLightCacheElement::s_MemPool
    A_LC_SparseVtbl          = 0x00832B44, // the cache's zCSparseArray vtable (SizeIndex 4, SizeData 8, SizeAll 16)
    A_MemPool_Free           = 0x00566680, // void  thiscall(void*)  zCMemPoolBase::Free                       ret 4
    A_SA_Delete              = 0x005EF820, // void  thiscall(void const* key)  zCSparseArrayBase::Delete       ret 4
    // visuals while a savegame of the same world is loaded
    A_G_CacheVisualsIn       = 0x006C62D0, // void  thiscall()  oCGame: keeps the visuals of the world's objects
    A_PMP_Vtbl               = 0x008329CC, // zCProgMeshProto vtable; +0xC: vector deleting destructor 0x005C6C50
    A_PMP_VecDtor            = 0x005C6C50,
    A_MML_Vtbl               = 0x00832438, // zCModelMeshLib vtable; +0xC: vector deleting destructor 0x0057EA40
    A_MML_VecDtor            = 0x0057EA40,
    A_ogame                  = 0x00AB0884, // oCGame* ogame
    A_zCCamera_activeCam     = 0x008D7F94, // zCCamera* zCCamera::activeCam (0 after a load until the first picture)
    A_SC_OpIndexScan         = 0x00760912, // zCCache<oCNpc const*,oCShrinkHelper>::operator[]: mov edi,[esi+8]
    A_AC_OpIndexScan         = 0x007601A2, // zCCache<oCNpc const*,oCNpc::TActiveInfo>::operator[]: mov edi,[esi+8]
    // oCSavegameInfo / oCSavegameManager / oCMenuSavegame
    A_SI_UpdateThumbPic      = 0x004370F0, // void  thiscall(zCTextureConvert*)                ret 4
    A_SM_Init                = 0x00438990, // void  thiscall()
    A_SM_Reinit              = 0x00439070, // void  thiscall()
    A_SM_SetAndWriteSavegame = 0x004390E0, // void  thiscall(int slot, oCSavegameInfo*)        ret 8
    A_SM_CopyToCurrent       = 0x00439310, // void  thiscall(int slot)                         ret 4
    A_SM_CopyFromCurrent     = 0x004394C0, // void  thiscall(int slot)                         ret 4
    A_SM_ClearCurrent        = 0x00439670, // void  thiscall()
    A_SM_GetSlotDirName      = 0x004397B0, // zSTRING thiscall(int slot)  (hidden ret ptr)      ret 8
    A_MS_ScreenInit          = 0x0042F1E0, // void  thiscall()
    // misc engine
    A_zERR_Report            = 0x0044C8D0, // int   thiscall(type,int,zSTRING const&,char,uint,int,char*,char*) ret 0x20
    A_W_SaveWorld            = 0x00627BB0, // int   thiscall(zSTRING const&, mode, int, int)   ret 0x10
    A_SysEvent               = 0x005053E0, // void  cdecl()
    A_Input_GetInput         = 0x007A55C0, // void  cdecl()  main loop, after sysEvent: hands key presses to the handlers
    A_Input_DoEvents         = 0x007A5590, // int   cdecl(int key)  hands one key to the input handlers, topmost first
    A_Opt_ChangeDir          = 0x00465160, // void  thiscall(int)                              ret 4
    A_Opt_GetDirString       = 0x00465260, // zSTRING& thiscall(int)                           ret 4
    A_View_PrintTimedCXY     = 0x007A7FC0, // void  thiscall(zSTRING const&, float, zCOLOR*)   ret 0xC
    // zCView texts (zCView::Print draws immediately: only while a frame is drawn)
    A_View_SetFontColor      = 0x007A9910, // void  thiscall(zCOLOR const&)                    ret 4
    A_View_SetFont           = 0x007A9920, // void  thiscall(zSTRING const&)                   ret 4
    A_View_GetFontName       = 0x007A9960, // zSTRING thiscall()  (hidden ret ptr)              ret 4
    A_View_Print             = 0x007A9A40, // void  thiscall(int x, int y, zSTRING const&)     ret 0xC
    // zCOption (Gothic.ini); WriteInt's last argument 0 = also the value Gothic.ini gets on saving
    A_Opt_WriteInt           = 0x00461E30, // int   thiscall(zSTRING const&, char const*, int, int) ret 0x10
    A_Opt_ReadInt            = 0x00462390, // int   thiscall(zSTRING const&, char const*, int)  ret 0xC
    A_Opt_EntryExists        = 0x00462950, // int   thiscall(zSTRING const&, char const*)       ret 8
    // zCParser / zCMenu
    A_Par_GetSymbol          = 0x007938D0, // zCPar_Symbol* thiscall(zSTRING const&)           ret 4
    A_Menu_Create            = 0x004DABE0, // zCMenu* cdecl(zSTRING const&)
    A_Menu_Run               = 0x004DB9A0, // int   thiscall()
    // visual setters of items and NPCs (virtual, slot 0x50) and their two calls in oCItem/oCNpc::Archive
    A_VOB_ArchivePacked      = 0x005FE9D0, // void  fastcall(zCVob*, zCArchiver&)
    A_IT_SetVisual           = 0x00711910, // void  thiscall(zCVisual*)                        ret 4
    A_NPC_SetVisual          = 0x0072E3F0, // void  thiscall(zCVisual*)                        ret 4
    RA_IT_Archive_Hide       = 0x00713DCB, // return address of SetVisual(NULL) in oCItem::Archive
    RA_IT_Archive_Show       = 0x00713E45, // return address of SetVisual(visual) in oCItem::Archive
    RA_NPC_Archive_Hide      = 0x00746532, // the same in oCNpc::Archive
    RA_NPC_Archive_Show      = 0x00746549,
    A_zSTRING_ctor_cstr      = 0x004010C0, // zSTRING* thiscall(char const*)                   ret 4
    A_op_delete              = 0x00565F60, // void  cdecl(void*)
    // statically linked MSVC6 CRT of Gothic2.exe
    A_crt_fopen              = 0x007D2010,
    A_crt_fwrite             = 0x007D2023,
    A_crt_fseek              = 0x007D1F26,
    A_crt_locktable          = 0x008BE714, // void* _locktable[48]
    // zFILE
    A_zFILE_VDFS_vtbl        = 0x0082F814, // 61 virtual functions
    A_zFILE_FILE_Create      = 0x004439F0,
    A_zFILE_FILE_GetFullPath = 0x00446360, // zSTRING thiscall()  (hidden ret ptr): the path Create() passes to fopen
    // import address table of Gothic2.exe
    A_IAT_ExitProcess        = 0x0082E250,
    A_IAT_TerminateProcess   = 0x0082E160,
    A_IAT_GetUserNameA       = 0x0082E00C, // used by zCArchiverFactory::WriteHeader ("user ..." line)
};

// ---------------------------------------------------------------- global variables
enum : uintptr_t {
    V_gameMan          = 0x008C2958, // CGameManager*
    V_zoptions         = 0x008CD988, // zCOption*
    V_ogame            = 0x00AB0884, // oCGame*
    V_screen           = 0x00AB6468, // zCView*
    V_menuParser       = 0x008D1E68, // zCParser* zCMenu::menuParser (menu scripts, with Union's additions)
    V_s_bUseQuickSave  = 0x008B21D0, // int (oCGame::s_bUseQuickSave), set from Gothic.ini at startup
    V_zinput           = 0x008D1650, // zCInput*
    V_zFILE_physPath   = 0x008C347C, // zSTRING zFILE::s_physPathString: physical directory of the last ChangeDir
    V_SLOT_CURRENT     = 0x0082F2C4, // int const (-1)
    V_SLOT_QUICK       = 0x0082F2C8, // int const (0)
    V_SLOT_MAX         = 0x0082F2D0, // int const (20)
};

// ---------------------------------------------------------------- object layout
enum : uint32_t {
    GM_game             = 0x0C,   // CGameManager -> oCGame*
    GM_savegameManager  = 0x24,   // CGameManager -> oCSavegameManager*
    G_progressBar       = 0x17C,  // oCGame -> zCViewProgressBar*
    W_progressBar       = 0xC4,   // zCWorld -> zCViewProgressBar*
    VOB_visual          = 0xC8,   // zCVob -> zCVisual*
    VOB_bits            = 0x104,  // zCVob -> byte, bit 0 = showVisual (bits 6/7: static/dynamic collision)
    F_writeMode         = 0x04,   // zFILE_FILE -> byte, 1 after Create()
    F_handle            = 0x8C,   // zFILE_FILE -> FILE*
    F_vdfHandle         = 0x29FC, // zFILE_VDFS -> long, VDFS handle (< 0: not open)
    F_vdfResult         = 0x2A00, // zFILE_VDFS -> long, result of the last vdf_ call (Read, Pos, Size, Seek)
    F_vdfEof            = 0x2A04, // zFILE_VDFS -> bool, set when Read got less than asked, cleared by Seek
    A_vdfsInitialized   = 0x008C34C4, // static bool zFILE_VDFS::s_vdfsInitialized
    // virtual function table offsets
    VT_G_GetCamera      = 0x24,
    VT_G_GetWorld       = 0x34,
    VT_F_GetFullPath    = 0x28,
    VT_F_DirCreate      = 0x5C,
    VT_F_Create         = 0x84,
    VT_F_Close          = 0x98,
    VT_F_Pos            = 0xA8,
    VT_F_Seek           = 0xAC,
    VT_F_WriteBuf       = 0xB8,
    VT_F_WriteStr       = 0xC0,
    VT_F_Open           = 0x8C,   // int Open(bool write); Open(zSTRING const&, bool) calls it. 0 = opened
    VT_F_Size           = 0xA4,
    VT_F_ReadBuf        = 0xCC,   // long Read(void*, long)
    VT_F_ReadLine       = 0xC8,   // int Read(char*): one line, '\n' included; Read(zSTRING&) (0xC4) calls it
    A_vdfReadLineInit   = 0x008C1ED0, // char[]: what zFILE_VDFS::Read(char*) copies into the buffer first ("")
    ZFILE_VTBL_ENTRIES  = 61,
    // measuring runs (level change), log
    A_G_Vtbl            = 0x0083C28C, // oCGame's table
    A_G_EnterWorld      = 0x006C96F0,
    W_worldFilename     = 0x6258, // oCWorld -> zSTRING
    G_changeLevel       = 0xD0,   // oCGame -> int: a level change is waiting
    A_W_SearchVobListByClass = 0x00624250, // void thiscall(zCClassDef*, zCArray<zCVob*>&, zCTree<zCVob>*)   ret 0xC
    A_CD_TriggerChangeLevel  = 0x008C2F40, // oCTriggerChangeLevel::classDef
    TCL_level           = 0x168,  // oCTriggerChangeLevel -> zSTRING level name
    TCL_start           = 0x17C,  // oCTriggerChangeLevel -> zSTRING start point
    V_player            = 0x00AB2684, // oCNpc* oCNpc::player
    A_NPC_KillActiveSpells = 0x0073D2B0, // void thiscall()
};
#endif // SB_G1

// ---------------------------------------------------------------- zSTRING (MSVC6 std::string, 0x14 bytes)
struct zSTRING {
    void*    vtbl;
    uint8_t  alloc;
    uint8_t  pad[3];
    char*    ptr;
    uint32_t len;
    uint32_t res;
};
static_assert(sizeof(zSTRING) == 0x14, "zSTRING layout");

inline void ZInit(zSTRING* s, const char* text) {
    ((zSTRING*(__thiscall*)(zSTRING*, const char*))A_zSTRING_ctor_cstr)(s, text);
}
// Releases a zSTRING the same way the engine's inlined destructor does (refcount byte before the text).
inline void ZFree(zSTRING* s) {
    char* p = s->ptr;
    if (p) {
        uint8_t c = (uint8_t)p[-1];
        if (c == 0 || c == 0xFF) ((void(__cdecl*)(void*))A_op_delete)(p - 1);
        else p[-1] = (char)(c - 1);
    }
    s->ptr = nullptr; s->len = 0; s->res = 0;
}
inline std::string ZStd(const zSTRING* s) {
    return (s && s->ptr) ? std::string(s->ptr, s->len) : std::string();
}

template <class T> inline T Read(uintptr_t addr) { return *(T*)addr; }
template <class T> inline T Field(const void* obj, uint32_t off) { return *(T*)((const uint8_t*)obj + off); }
template <class T> inline void SetField(void* obj, uint32_t off, T v) { *(T*)((uint8_t*)obj + off) = v; }
inline void* VFunc(const void* obj, uint32_t off) { return (*(void***)obj)[off / 4]; }

inline void* GameMan()  { return Read<void*>(V_gameMan); }
inline void* Options()  { return Read<void*>(V_zoptions); }
inline void* Game()     { return Read<void*>(V_ogame); }
inline void* Screen()   { return Read<void*>(V_screen); }
inline int SlotQuick()  { return Read<int>(V_SLOT_QUICK); }
inline int SlotMax()    { return Read<int>(V_SLOT_MAX); }
inline int SlotCurrent(){ return Read<int>(V_SLOT_CURRENT); }

inline void* SavegameManager() {
    void* gm = GameMan();
    return gm ? Field<void*>(gm, GM_savegameManager) : nullptr;
}
inline void* GameWorld(void* game) {
    return game ? ((void*(__thiscall*)(void*))VFunc(game, VT_G_GetWorld))(game) : nullptr;
}
inline void* GameCamera(void* game) {
    return game ? ((void*(__thiscall*)(void*))VFunc(game, VT_G_GetCamera))(game) : nullptr;
}
inline void OptChangeDir(int which) {
    ((void(__thiscall*)(void*, int))A_Opt_ChangeDir)(Options(), which);
}
inline std::string SlotDirName(int slot) {
    zSTRING r;
    ((zSTRING*(__thiscall*)(void*, zSTRING*, int))A_SM_GetSlotDirName)(SavegameManager(), &r, slot);
    std::string s = ZStd(&r);
    ZFree(&r);
    return s;
}
// Physical path of a zFILE exactly as zFILE_FILE::Create opens it (the virtual zFILE_VDFS::GetFullPath
// returns a path relative to the game root instead).
inline std::string FileFullPath(void* file) {
    zSTRING r;
    ((zSTRING*(__thiscall*)(void*, zSTRING*))A_zFILE_FILE_GetFullPath)(file, &r);
    std::string s = ZStd(&r);
    ZFree(&r);
    return s;
}
inline void ReinitSavegameManager() {
    void* sm = SavegameManager();
    if (sm) ((void(__thiscall*)(void*))A_SM_Reinit)(sm);
}
inline bool MenuEnabled() {
    int enabled = 0;
    ((int(__thiscall*)(void*, int*))A_GM_MenuEnabled)(GameMan(), &enabled);
    return enabled != 0;
}
// zCInput: KeyPressed (vtable +0x1C) is the current state of a DirectInput key code
inline bool KeyPressed(int dik) {
    void* in = Read<void*>(V_zinput);
    return in && ((int(__thiscall*)(void*, int))VFunc(in, 0x1C))(in, dik) != 0;
}
// zCInputCallback::DoEvents: a key press as the game hands it to its input handlers (game manager, game, console,
// menus, other mods' handlers) - returns 1 if one of them took it
inline int InputDoEvents(int key) { return ((int(__cdecl*)(int))A_Input_DoEvents)(key); }
// ---------------------------------------------------------------- texts on a view (main thread, while a frame is drawn)
// zCOLOR is stored as b, g, r, a: as a 32-bit number 0xAARRGGBB.
inline void ViewSetFont(void* view, const char* font) {
    zSTRING s;
    ZInit(&s, font);
    ((void(__thiscall*)(void*, zSTRING*))A_View_SetFont)(view, &s);
    ZFree(&s);
}
inline std::string ViewFontName(void* view) {
    zSTRING r;
    ((zSTRING*(__thiscall*)(void*, zSTRING*))A_View_GetFontName)(view, &r);
    std::string s = ZStd(&r);
    ZFree(&r);
    return s;
}
inline void ViewSetFontColor(void* view, uint32_t argb) {
    ((void(__thiscall*)(void*, const uint32_t*))A_View_SetFontColor)(view, &argb);
}
inline void ViewPrint(void* view, int x, int y, const char* text) { // virtual coordinates 0..8191
    zSTRING s;
    ZInit(&s, text);
    ((void(__thiscall*)(void*, int, int, zSTRING*))A_View_Print)(view, x, y, &s);
    ZFree(&s);
}

// ---------------------------------------------------------------- Gothic.ini (zoptions, main thread)
inline bool OptExists(const char* sec, const char* name) {
    void* o = Options();
    if (!o) return false;
    zSTRING s;
    ZInit(&s, sec);
    int r = ((int(__thiscall*)(void*, zSTRING*, const char*))A_Opt_EntryExists)(o, &s, name);
    ZFree(&s);
    return r != 0;
}
inline int OptReadInt(const char* sec, const char* name, int def) {
    void* o = Options();
    if (!o) return def;
    zSTRING s;
    ZInit(&s, sec);
    int r = ((int(__thiscall*)(void*, zSTRING*, const char*, int))A_Opt_ReadInt)(o, &s, name, def);
    ZFree(&s);
    return r;
}
inline void OptWriteInt(const char* sec, const char* name, int value) {
    void* o = Options();
    if (!o) return;
    zSTRING s;
    ZInit(&s, sec);
    ((int(__thiscall*)(void*, zSTRING*, const char*, int, int))A_Opt_WriteInt)(o, &s, name, value, 0);
    ZFree(&s);
}

// ---------------------------------------------------------------- menu scripts
// -1: the menu scripts are not loaded yet, 0: no such symbol, 1: the symbol exists (name in upper case)
inline int MenuSymbolState(const char* name) {
    void* par = Read<void*>(V_menuParser);
    if (!par) return -1;
    zSTRING s;
    ZInit(&s, name);
    void* sym = ((void*(__thiscall*)(void*, zSTRING*))A_Par_GetSymbol)(par, &s);
    ZFree(&s);
    return sym ? 1 : 0;
}
// Opens a menu of the menu scripts and returns when the player leaves it (main thread, outside of rendering).
inline void RunMenu(const char* name) {
    zSTRING s;
    ZInit(&s, name);
    void* menu = ((void*(__cdecl*)(zSTRING*))A_Menu_Create)(&s);
    ZFree(&s);
    if (menu) ((int(__thiscall*)(void*))A_Menu_Run)(menu);
}

} // namespace eng
