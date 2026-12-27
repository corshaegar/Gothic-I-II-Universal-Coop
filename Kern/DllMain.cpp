#include "UnionAfx.h"
#include <crtversion.h>
#include "OthelloUnlock.cpp"   // v79: Othellos Plugin-Sperre zur Laufzeit abschalten (nur Windows-Aufrufe, laeuft im Lader)
#include "CoopStapel.cpp"      // u304 (P459): kleinere Stapel fuer neue Faeden, wenn das Programm nur 2 GB hat

// u35: setzt der Weltprozess (CoopWorldProcess.cpp) - meldet ein unerwartetes Beenden ueber exit/ExitProcess mit dem Aufrufer
extern "C" void(__cdecl* CoopProcessDetachHook)(int terminating) = 0;

extern "C"

void EnableDraggableWindow() {
    *(int*)0x008D4234 = 1;
}

int __stdcall DllMain(HPLUGIN hModule, DWORD fdwReason, LPVOID lpvReserved)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
    {
        CoopStapelKlein();   // u304 (P459): fuer alle Faeden, die ab jetzt starten
        CoopOthelloUnlockInstall();   // v79: vor HandledWinMain+0x206, wo Othello die geladenen Plugins prueft
        Union.DefineCRTVersion(_VC_CRT_MAJOR_VERSION, _VC_CRT_MINOR_VERSION, _VC_CRT_BUILD_VERSION, _VC_CRT_RBUILD_VERSION);
#ifdef _DEBUG
        EnableDraggableWindow();
#endif
    }
    if (fdwReason == DLL_PROCESS_DETACH)
    {
        if (CoopProcessDetachHook)
            CoopProcessDetachHook(lpvReserved != NULL);
    }
    return True;
}