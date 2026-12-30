// SaveBoost - minimal x86 detours with byte verification.
#include "hook.h"
#include "util.h"
#include <string.h>
#include <stdlib.h>

static uint8_t* g_codePool = nullptr;
static size_t g_codeUsed = 0;
static const size_t kPoolSize = 64 * 1024;

uint8_t* AllocCode(size_t size) {
    size = (size + 15) & ~size_t(15);
    if (!g_codePool || g_codeUsed + size > kPoolSize) {
        g_codePool = (uint8_t*)VirtualAlloc(nullptr, kPoolSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        g_codeUsed = 0;
        if (!g_codePool) return nullptr;
    }
    uint8_t* p = g_codePool + g_codeUsed;
    g_codeUsed += size;
    return p;
}

static int ParsePattern(const char* pattern, uint8_t* bytes, bool* wild, int max) {
    int n = 0;
    const char* p = pattern;
    while (*p && n < max) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (p[0] == '?' && p[1] == '?') {
            wild[n] = true;
            bytes[n++] = 0;
            p += 2;
        } else {
            char hex[3] = { p[0], p[1], 0 };
            wild[n] = false;
            bytes[n++] = (uint8_t)strtoul(hex, nullptr, 16);
            p += 2;
        }
    }
    return n;
}

static void OwnerName(uintptr_t addr, char* out, size_t size) {
    HMODULE mod = nullptr;
    char path[MAX_PATH] = "unknown code";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)addr, &mod) && mod)
        GetModuleFileNameA(mod, path, MAX_PATH);
    const char* n = strrchr(path, '\\');
    strncpy_s(out, size, n ? n + 1 : path, _TRUNCATE);
}

bool HookFunction(const char* name, uintptr_t target, const char* pattern, void* detour, void** original,
                  HookJump jump) {
    uint8_t expect[32];
    bool wild[32];
    int len = ParsePattern(pattern, expect, wild, 32);
    uint8_t* code = (uint8_t*)target;
    if (code[0] == 0xE9) {
        // Another mod (for example the D3D11 renderer) already put its jump here. SaveBoost goes in front of it:
        // our "original" is that mod's hook, which in turn calls the real function.
        uintptr_t prev = (uintptr_t)code + 5 + *(int32_t*)(code + 1);
        char owner[MAX_PATH];
        OwnerName(prev, owner, sizeof(owner));
        DWORD old;
        if (!VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &old)) {
            Log("HOOK FAILED %s: VirtualProtect (error %lu)", name, GetLastError());
            return false;
        }
        *original = (void*)prev;
        *(int32_t*)(code + 1) = (int32_t)((uintptr_t)detour - ((uintptr_t)code + 5));
        VirtualProtect(code, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), code, 5);
        Log("hook %s @%08X: already hooked by %s - chained in front of it", name, (unsigned)target, owner);
        return true;
    }
    for (int i = 0; i < len; i++) {
        if (!wild[i] && code[i] != expect[i]) {
            char got[3 * 32 + 1] = {};
            for (int k = 0; k < len; k++) sprintf_s(got + 3 * k, 4, "%02X ", code[k]);
            Log("HOOK FAILED %s @%08X: unexpected bytes %s(expected %s)", name, (unsigned)target, got, pattern);
            return false;
        }
    }
    if (len < 5) {
        Log("HOOK FAILED %s: pattern too short", name);
        return false;
    }
    const int slotAt = (len + 5 + 3) & ~3; // behind the trampoline: the detour's address for kJumpIndirect
    uint8_t* tramp = AllocCode(slotAt + 4);
    if (!tramp) {
        Log("HOOK FAILED %s: no memory", name);
        return false;
    }
    memcpy(tramp, code, len);
    tramp[len] = 0xE9;
    *(int32_t*)(tramp + len + 1) = (int32_t)((uintptr_t)code + len - ((uintptr_t)tramp + len + 5));
    FlushInstructionCache(GetCurrentProcess(), tramp, len + 5);

    DWORD old;
    if (!VirtualProtect(code, len, PAGE_EXECUTE_READWRITE, &old)) {
        Log("HOOK FAILED %s: VirtualProtect (error %lu)", name, GetLastError());
        return false;
    }
    *original = tramp;
    int used = 6;
    if (len < 6) { // no room for an absolute jump
        code[0] = 0xE9;
        *(int32_t*)(code + 1) = (int32_t)((uintptr_t)detour - ((uintptr_t)code + 5));
        used = 5;
    } else if (jump == kJumpIndirect) {
        *(uint32_t*)(tramp + slotAt) = (uint32_t)(uintptr_t)detour;
        code[0] = 0xFF;
        code[1] = 0x25;
        *(uint32_t*)(code + 2) = (uint32_t)(uintptr_t)(tramp + slotAt);
    } else {
        code[0] = 0x68;
        *(uint32_t*)(code + 1) = (uint32_t)(uintptr_t)detour;
        code[5] = 0xC3;
    }
    for (int i = used; i < len; i++) code[i] = 0x90;
    VirtualProtect(code, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), code, len);
    return true;
}

bool PatchBytes(const char* name, uintptr_t addr, const char* expect, const char* replace) {
    uint8_t want[32], put[32];
    bool wild[32], wild2[32];
    int n = ParsePattern(expect, want, wild, 32);
    int m = ParsePattern(replace, put, wild2, 32);
    uint8_t* code = (uint8_t*)addr;
    if (n != m || n == 0) {
        Log("PATCH FAILED %s: pattern lengths differ", name);
        return false;
    }
    for (int i = 0; i < n; i++) {
        if (wild[i] || wild2[i] || code[i] != want[i]) {
            char got[3 * 32 + 1] = {};
            for (int k = 0; k < n; k++) sprintf_s(got + 3 * k, 4, "%02X ", code[k]);
            Log("PATCH FAILED %s @%08X: unexpected bytes %s(expected %s)", name, (unsigned)addr, got, expect);
            return false;
        }
    }
    DWORD old;
    if (!VirtualProtect(code, n, PAGE_EXECUTE_READWRITE, &old)) {
        Log("PATCH FAILED %s: VirtualProtect (error %lu)", name, GetLastError());
        return false;
    }
    memcpy(code, put, n);
    VirtualProtect(code, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), code, n);
    return true;
}

bool PatchPointer(const char* name, uintptr_t slot, void* value, void** previous) {
    DWORD old;
    if (!VirtualProtect((void*)slot, 4, PAGE_READWRITE, &old)) {
        Log("PATCH FAILED %s @%08X (error %lu)", name, (unsigned)slot, GetLastError());
        return false;
    }
    if (previous) *previous = *(void**)slot;
    *(void**)slot = value;
    VirtualProtect((void*)slot, 4, old, &old);
    return true;
}
