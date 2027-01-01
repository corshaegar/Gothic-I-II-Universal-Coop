// SaveBoost - faster loading: fixes for engine code that gets slow with many objects.
#pragma once
#include <string>

// Installs the load fixes (called once at start, after the version check). Returns false if none could be installed.
bool LoadFastInit();

// Fixes in other mods' modules (New Balance's Union_ABi.dll); first call only, once the game runs.
void LoadFastModules();

// End of a load (oCGame::LoadSavegame, a level change, CGameManager::Read_Savegame): the meshes kept while loading
// are released. Cheap when nothing is kept.
void LoadFastKeepEnd();

// While a savegame or a level loads (calls may nest): the world's object lists take new objects the faster way.
void LoadFastListsBegin();
void LoadFastListsEnd();

// Every frame (oCGame::Render): the first frames after a load still use the index of the world's lists.
void LoadFastFrame();

// Test runs: the faster searches also ask the game's own and count differences (reported by LoadFastReport).
void LoadFastVerify(bool on);

// What the fixes did since the last call (for the log), empty if nothing.
std::string LoadFastReport();
std::string LoadFastAbiReport(); // the chest lock external of New Balance (runs after a load)

#ifdef SB_G1
// Saving in Gothic I: while set, zCArchiverBinSafe::WriteObject finds out faster whether an object was written before
// (loadfast_g1.cpp, part 31). An archiver that is closed ends its index.
extern bool g_fastWriteObjects;
void LoadFastArcClosed();
#endif
