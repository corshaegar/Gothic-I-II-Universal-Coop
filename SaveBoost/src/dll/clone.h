// SaveBoost - copy-on-write cloning of the running game process (option 1, "Live-Abbild").
#pragma once
#include <windows.h>
#include <stdint.h>
#include <string>

enum class CloneResult { Parent, Child, Failed };

// Exit codes of the clone process.
enum : DWORD {
    CHILD_OK      = 0x5B000000,
    CHILD_FAIL    = 0x5B000001, // save written incompletely, old savegame kept
    CHILD_CRASH   = 0x5B0000EE, // exception inside the clone
    CHILD_TIMEOUT = 0x5B0000DD, // killed by the watchdog of the game process
};

// Clones the calling process with RtlCloneUserProcess. Only the calling thread exists in the clone.
// Loader, PEB, CRT and heap locks are held during the clone so that the copy starts in a consistent state.
// Returns Child in the new process and Parent (with the process handle) in the game.
CloneResult CloneProcess(HANDLE* process, DWORD* pid, double* ms);

// Ends the current process immediately (no DLL detach notifications, no engine shutdown).
[[noreturn]] void TerminateSelf(DWORD code);

// In the clone (diagnosis): views of the game it did not get, and what an address is in the game process.
void LogCloneSkippedViews();
std::string DescribeGameMemory(uintptr_t addr);
