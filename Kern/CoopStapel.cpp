// CoopStapel.cpp - u304 (P459), u309 (P492): kleinere Stapel fuer neue Faeden (Teil von DllMain.cpp)
//
// Coop-Test Gothic 1 im Alten Lager, 26.12.2026: Beim gemeinsamen Video griff Bink ins Leere (Zugriffsfehler in BinkOpen), danach stand das Spiel
// im Grafiktreiber. Der Adressraum war voll: 118 MB frei, das groesste Stueck 13 MB - CreateThread schlug fehl. Im Kopf der GothicMod.exe stehen
// 8 MB Stapel (GOTHIC.EXE: 1 MB). Windows reserviert sie fuer jeden Faden, der ohne eigene Groesse startet: Von rund 90 Faeden sind das 70
// (GD3D11, Grafiktreiber, Ton, Netz; Prozessor mit 16 Kernen) - 560 MB von den 2 GB, die ein Programm ohne Large-Address-Aware hat.
// Windows liest die Groesse bei jedem CreateThread aus dem Kopf im Speicher: Dort stehen ab jetzt 2 MB (Windows-Vorgabe: 1 MB). Der Hauptfaden
// behaelt seine 8 MB, die Datei auf der Platte bleibt, wie sie ist.
// u309 (P492): auch mit 4 GB. Gothic2.exe hat dieselben 8 MB im Kopf, gemessen waren 750 MB reserviert - grosse Mods (Archolos) kamen damit nach
// ein paar Ladevorgaengen an die Grenze ("Speicher fast voll"). Der Coop-Renderer ab coop13 macht dasselbe noch vor seinen eigenen Faeden.
// Gemessen: 36 Faeden starten nach dieser DLL und sparen gut 200 MB (nach dem Laden 536 statt 313 MB frei). Die beiden Fadengruppen des GD3D11
// (je ein Faden pro Kern) entstehen schon davor und behalten 8 MB - das ginge nur im Renderer selbst.
// Nur Windows-Aufrufe - laeuft im Lader (DLL_PROCESS_ATTACH).

static unsigned CoopStapelVorher = 0, CoopStapelJetzt = 0;   // KB

static void CoopStapelKlein() {
    const DWORD ziel = 2u << 20;
    BYTE* b = (BYTE*)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)b;
    if (!b || dos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(b + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return;
    DWORD* gr = &nt->OptionalHeader.SizeOfStackReserve;
    CoopStapelVorher = CoopStapelJetzt = (unsigned)(*gr >> 10);
    if (*gr <= ziel)
        return;
    DWORD alt = 0;
    if (!VirtualProtect(gr, sizeof(*gr), PAGE_READWRITE, &alt))
        return;
    *gr = ziel;
    VirtualProtect(gr, sizeof(*gr), alt, &alt);
    CoopStapelJetzt = (unsigned)(*gr >> 10);
}

extern "C" void CoopStapelInfo(unsigned* vorher, unsigned* jetzt) {   // KB
    *vorher = CoopStapelVorher;
    *jetzt = CoopStapelJetzt;
}
