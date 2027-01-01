// SaveBoost - the engine addresses for Gothic I: GothicMod.exe 1.08k_mod (also used by mods such as Othello). Included by
// engine.h when SB_G1 is defined. Same names as in engine.h; the addresses come from this executable's own CodeView symbols
// (the function with the same decorated name), the layout values and return addresses from its code.
// ---------------------------------------------------------------- the executable
enum : uint32_t {
    EXE_TIMESTAMP = 0x3CCE9C48,
    EXE_IMAGESIZE = 0x0066F000,
    CODE_LO       = 0x00401000, CODE_HI  = 0x007D0000, // .text
    RDATA_LO      = 0x007D0000, RDATA_HI = 0x00828000, // .rdata (virtual function tables)
};
#define PAT_CloseSavescreen "56 8B F1 8B 8E 70 01 00 00" // push esi; mov esi,ecx; mov ecx,[esi+170]
#define PAT_zERR_Report     PROLOGUE_A
#define PAT_SysEvent        "A1 20 F5 86 00 83 EC 24"    // mov eax,[..]; sub esp,24
#define PAT_GM_HandleEvent  "51 53 8B D9 8B 43 0C"       // push ecx; push ebx; mov ebx,ecx; mov eax,[ebx+0C]
#define PAT_Input_GetInput  "8B 0D A0 CC 86 00 8B 01"    // mov ecx,[zinput]; mov eax,[ecx]

// ---------------------------------------------------------------- functions
enum : uintptr_t {
    // CGameManager
    A_GM_Write_Savegame      = 0x00428790, // void  thiscall(int slot)                         ret 4
    A_GM_Read_Savegame       = 0x00428B50, // void  thiscall(int slot)                         ret 4
    A_GM_HandleEvent         = 0x004293C0, // int   thiscall(int key)                          ret 4
    A_GM_Menu                = 0x004279F0, // void  thiscall(int saveGame)                     ret 4
    A_GM_MenuEnabled         = 0x00429140, // int   thiscall(int& enabled)                     ret 4
    // oCGame
    A_G_WriteSavegame        = 0x0063AD80, // void  thiscall(int slot, int saveGlobals)        ret 8
    A_G_LoadSavegame         = 0x0063C2A0, // void  thiscall(int slot, int)                    ret 8
    A_G_ChangeLevel          = 0x0063CD60, // void  thiscall(zSTRING const&, zSTRING const&)   ret 8
    A_G_OpenSavescreen       = 0x00638080, // void  thiscall(bool)                             ret 4
    A_G_CloseSavescreen      = 0x00638460, // void  thiscall()
    A_G_Render               = 0x0063DBE0, // void  thiscall()
    A_G_ShowDebugInfos       = 0x0063D940, // void  thiscall()  every frame after the world, before the HUD
    A_PB_SetPercent          = 0x00469BE0, // void  thiscall(int percent, zSTRING text) zCViewProgressBar   ret 0x18
    A_G_PostSaveGameProcessing = 0x0063ACF0, // void thiscall()  oCGame: slot items back, fires, visual FX
    A_G_ClearGameState       = 0x0063B9E0, // void  thiscall()  oCGame: removes the running world before loading
    A_G_LoadWorld            = 0x0063E530, // void  thiscall(int slot, zSTRING const& world)   ret 8
    A_P_LoadGlobalVars       = 0x006ED8C0, // int   thiscall(zCArchiver&)  zCParser: script variables of SAVEDAT   ret 4
    A_G_CallScriptInit       = 0x00637E50, // void  thiscall()  oCGame: the scripts' INIT functions after loading
    A_SM_GetElement          = 0x00511690, // entry* thiscall(char const*, ulong& bucket, ulong value)  GETStringMap<ulong>  ret 0xC
    A_SM_SetAt               = 0x00510FE0, // ulong thiscall(char const*, ulong* value)  GETStringMap<ulong>  ret 8
    A_SM_Lookup              = 0x00511460, // ulong thiscall(char const*, ulong*& value, ulong index)  ret 0xC
    A_BS_Close               = 0x0050C320, // void  thiscall()  zCArchiverBinSafe::Close (writes the name table, frees it)
    // caches (zCCache / zCSparseArray: open hash table, slots of 16 bytes: key, element, frame, management word with
    // bit 31 = used and the low bits = number of probe sequences through the slot)
    A_LC_ClearCache          = 0x005B0B00, // void  thiscall()  zCCache<zCVob const*,zCDynVobLightCacheElement>
    A_LC_ReleaseLights       = 0x005B0C30, // void  thiscall()  zCDynVobLightCacheElement
    A_LC_MemPool             = 0x008C5EDC, // zCMemPool<zCDynVobLightCacheElement> zCDynVobLightCacheElement::s_MemPool
    A_LC_SparseVtbl          = 0x007D471C, // the cache's zCSparseArray vtable (SizeIndex 4, SizeData 8, SizeAll 16)
    A_MemPool_Free           = 0x0054F320, // void  thiscall(void*)  zCMemPoolBase::Free                       ret 4
    A_SA_Delete              = 0x005C4E40, // void  thiscall(void const* key)  zCSparseArrayBase::Delete       ret 4
    // visuals while a savegame of the same world is loaded
    A_G_CacheVisualsIn       = 0x0063BE00, // void  thiscall()  oCGame: keeps the visuals of the world's objects
    A_PMP_Vtbl               = 0x007D45F4, // zCProgMeshProto vtable; +0xC: vector deleting destructor 0x005A4E00
    A_PMP_VecDtor            = 0x005A4E00,
    A_MML_Vtbl               = 0x007D40C0, // zCModelMeshLib vtable; +0xC: vector deleting destructor 0x005649C0
    A_MML_VecDtor            = 0x005649C0,
    A_ogame                  = 0x008DA6BC, // oCGame* ogame
    A_zCCamera_activeCam     = 0x00873240, // zCCamera* zCCamera::activeCam (0 after a load until the first picture)
    // oCSavegameInfo / oCSavegameManager / oCMenuSavegame
    A_SI_UpdateThumbPic      = 0x00434100, // void  thiscall(zCTextureConvert*)                ret 4
    A_SM_Init                = 0x004355B0, // void  thiscall()
    A_SM_Reinit              = 0x00435B20, // void  thiscall()
    A_SM_SetAndWriteSavegame = 0x00435B90, // void  thiscall(int slot, oCSavegameInfo*)        ret 8
    A_SM_CopyToCurrent       = 0x00435DC0, // void  thiscall(int slot)                         ret 4
    A_SM_CopyFromCurrent     = 0x00435F70, // void  thiscall(int slot)                         ret 4
    A_SM_ClearCurrent        = 0x00436120, // void  thiscall()
    A_SM_GetSlotDirName      = 0x00436260, // zSTRING thiscall(int slot)  (hidden ret ptr)      ret 8
    A_MS_ScreenInit          = 0x0042C890, // void  thiscall()
    // misc engine
    A_zERR_Report            = 0x00448250, // int   thiscall(type,int,zSTRING const&,char,uint,int,char*,char*) ret 0x20
    A_W_SaveWorld            = 0x005F9330, // int   thiscall(zSTRING const&, mode, int, int)   ret 0x10
    A_SysEvent               = 0x004F6AC0, // void  cdecl()
    A_Input_GetInput         = 0x006FB9D0, // void  cdecl()  main loop, after sysEvent: hands key presses to the handlers
    A_Input_DoEvents         = 0x006FB9A0, // int   cdecl(int key)  hands one key to the input handlers, topmost first
    A_Opt_ChangeDir          = 0x0045FB00, // void  thiscall(int)                              ret 4
    A_Opt_GetDirString       = 0x0045FC00, // zSTRING& thiscall(int)                           ret 4
    A_View_PrintTimedCXY     = 0x006FE440, // void  thiscall(zSTRING const&, float, zCOLOR*)   ret 0xC
    // zCView texts (zCView::Print draws immediately: only while a frame is drawn)
    A_View_SetFontColor      = 0x006FFD80, // void  thiscall(zCOLOR const&)                    ret 4
    A_View_SetFont           = 0x006FFD90, // void  thiscall(zSTRING const&)                   ret 4
    A_View_GetFontName       = 0x006FFDD0, // zSTRING thiscall()  (hidden ret ptr)              ret 4
    A_View_Print             = 0x006FFEB0, // void  thiscall(int x, int y, zSTRING const&)     ret 0xC
    // zCOption (Gothic.ini); WriteInt's last argument 0 = also the value Gothic.ini gets on saving
    A_Opt_WriteInt           = 0x0045C950, // int   thiscall(zSTRING const&, char const*, int, int) ret 0x10
    A_Opt_ReadInt            = 0x0045CDB0, // int   thiscall(zSTRING const&, char const*, int)  ret 0xC
    A_Opt_EntryExists        = 0x0045D1F0, // int   thiscall(zSTRING const&, char const*)       ret 8
    // zCParser / zCMenu
    A_Par_GetSymbol          = 0x006EA520, // zCPar_Symbol* thiscall(zSTRING const&)           ret 4
    A_Menu_Create            = 0x004CDFC0, // zCMenu* cdecl(zSTRING const&)
    A_Menu_Run               = 0x004CEC30, // int   thiscall()
    // visual setters of items and NPCs (virtual, slot 0x50) and their two calls in oCItem/oCNpc::Archive
    A_VOB_ArchivePacked      = 0x005D3820, // void  fastcall(zCVob*, zCArchiver&)
    A_IT_SetVisual           = 0x006713D0, // void  thiscall(zCVisual*)                        ret 4
    A_NPC_SetVisual          = 0x0068BEB0, // void  thiscall(zCVisual*)                        ret 4
    RA_IT_Archive_Hide       = 0x0067328B, // return address of SetVisual(NULL) in oCItem::Archive
    RA_IT_Archive_Show       = 0x00673305, // return address of SetVisual(visual) in oCItem::Archive
    RA_NPC_Archive_Hide      = 0x006A2762, // the same in oCNpc::Archive
    RA_NPC_Archive_Show      = 0x006A2779,
    A_zSTRING_ctor_cstr      = 0x004013A0, // zSTRING* thiscall(char const*)                   ret 4
    A_op_delete              = 0x0054EBB0, // void  cdecl(void*)
    // statically linked MSVC6 CRT of GothicMod.exe
    A_crt_fopen              = 0x00778672,
    A_crt_fwrite             = 0x00778685,
    A_crt_fseek              = 0x00778588,
    A_crt_locktable          = 0x0085AA04, // void* _locktable[48]
    // zFILE
    A_zFILE_VDFS_vtbl        = 0x007D172C, // 61 virtual functions
    A_zFILE_FILE_Create      = 0x0043FAE0,
    A_zFILE_FILE_GetFullPath = 0x00442400, // zSTRING thiscall()  (hidden ret ptr): the path Create() passes to fopen
    // import address table of GothicMod.exe
    A_IAT_ExitProcess        = 0x007D0234,
    A_IAT_TerminateProcess   = 0x007D02B0,
    A_IAT_GetUserNameA       = 0x007D0010, // used by zCArchiverFactory::WriteHeader ("user ..." line)
};

// ---------------------------------------------------------------- global variables
enum : uintptr_t {
    V_gameMan          = 0x0085E9E4, // CGameManager*
    V_zoptions         = 0x00869694, // zCOption*
    V_ogame            = 0x008DA6BC, // oCGame*
    V_screen           = 0x008DE1BC, // zCView*
    V_menuParser       = 0x0086D3D8, // zCParser* zCMenu::menuParser (menu scripts, with Union's additions)
    V_zinput           = 0x0086CCA0, // zCInput*
    V_zFILE_physPath   = 0x0085F284, // zSTRING zFILE::s_physPathString: physical directory of the last ChangeDir
    V_SLOT_CURRENT     = 0x007D121C, // int const (-1)
    V_SLOT_QUICK       = 0x007D1070, // int const (0)
    V_SLOT_MAX         = 0x007D1224, // int const (15)
};

// ---------------------------------------------------------------- object layout
enum : uint32_t {
    GM_game             = 0x0C,   // CGameManager -> oCGame*
    GM_savegameManager  = 0x20,   // CGameManager -> oCSavegameManager*
    G_progressBar       = 0x170,  // oCGame -> zCViewProgressBar*
    W_progressBar       = 0xB0,   // zCWorld -> zCViewProgressBar*
    VOB_visual          = 0xB8,   // zCVob -> zCVisual*
    VOB_bits            = 0xE4,  // zCVob -> byte, bit 0 = showVisual (bits 6/7: static/dynamic collision)
    F_writeMode         = 0x04,   // zFILE_FILE -> byte, 1 after Create()
    F_handle            = 0x8C,   // zFILE_FILE -> FILE*
    F_vdfHandle         = 0x29FC, // zFILE_VDFS -> long, VDFS handle (< 0: not open)
    F_vdfResult         = 0x2A00, // zFILE_VDFS -> long, result of the last vdf_ call (Read, Pos, Size, Seek)
    F_vdfEof            = 0x2A04, // zFILE_VDFS -> bool, set when Read got less than asked, cleared by Seek
    A_vdfsInitialized   = 0x0085F2CC, // static bool zFILE_VDFS::s_vdfsInitialized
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
    A_vdfReadLineInit   = 0x0085E104, // char[]: what zFILE_VDFS::Read(char*) copies into the buffer first ("")
    ZFILE_VTBL_ENTRIES  = 61,
    // measuring runs (level change), log
    A_G_Vtbl            = 0x007DCBEC, // oCGame's table
    A_G_EnterWorld      = 0x0063EAD0,
    W_worldFilename     = 0x6240, // oCWorld -> zSTRING
    G_changeLevel       = 0xCC,   // oCGame -> int: a level change is waiting
    A_W_SearchVobListByClass = 0x005F5D40, // void thiscall(zCClassDef*, zCArray<zCVob*>&, zCTree<zCVob>*)   ret 0xC
    A_CD_TriggerChangeLevel  = 0x0085ED88, // oCTriggerChangeLevel::classDef
    TCL_level           = 0x148,  // oCTriggerChangeLevel -> zSTRING level name
    TCL_start           = 0x15C,  // oCTriggerChangeLevel -> zSTRING start point
    V_player            = 0x008DBBB0, // oCNpc* oCNpc::player
    A_NPC_KillActiveSpells = 0x00699EE0, // void thiscall()
};

