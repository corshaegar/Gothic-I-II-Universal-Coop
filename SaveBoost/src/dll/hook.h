// SaveBoost - minimal x86 detours with byte verification.
#pragma once
#include <windows.h>
#include <stdint.h>

// Standard MSVC6 SEH prologues found at the start of the hooked engine functions (13 bytes each, position independent):
#define PROLOGUE_A "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00"   // push -1; push handler; mov eax, fs:[0]
#define PROLOGUE_B "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ??"   // mov eax, fs:[0]; push -1; push handler

// How the start of a hooked function jumps to the detour. Script hook engines (LeGo, part of many mods) copy the first
// 5 to 10 bytes of a function unchanged into a buffer of their own and run them there: a relative jump (E9) would lead to
// nowhere then ("The Chronicles of Myrtana: Archolos" crashed in oCGame::Render at the first frame after every load).
// Both absolute forms work at any place. They take 6 bytes; with a shorter pattern the relative jump is used.
enum HookJump {
    kJumpPushRet,  // push detour; ret - right even if only its first 5 bytes are copied: the copy goes on at the ret
    kJumpIndirect, // jmp [slot] - for functions called very often: the CPU's return prediction stays in step. Only where
                   // no instruction of the original ends after exactly 5 bytes (then 6 or more bytes are copied)
};

// Redirects 'target' to 'detour'. The bytes at 'target' must match 'pattern' (hex bytes, "??" = any);
// they are moved into a trampoline that is returned in *original. Returns false (and changes nothing)
// if the bytes differ, e.g. because another patch already modified the function.
bool HookFunction(const char* name, uintptr_t target, const char* pattern, void* detour, void** original,
                  HookJump jump = kJumpPushRet);

// Replaces a pointer in read-only data (virtual function table or import address table).
bool PatchPointer(const char* name, uintptr_t slot, void* value, void** previous);

// Overwrites code bytes: only if the bytes at 'addr' are exactly 'expect' (hex bytes, same length as 'replace').
bool PatchBytes(const char* name, uintptr_t addr, const char* expect, const char* replace);

// Allocates executable memory for generated code.
uint8_t* AllocCode(size_t size);
