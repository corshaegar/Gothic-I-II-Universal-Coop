// CoopSpeicher.cpp - u304 (P459): der Adressraum des Spiels im Blick
//
// GothicMod.exe (Gothic 1) darf nur 2 GB nutzen, Gothic2.exe mit SystemPack 4 GB. Ist der Adressraum voll, schlaegt irgendwo eine Anforderung fehl
// und das Spiel stuerzt ab oder bleibt stehen (Coop-Test im Alten Lager, 26.12.2026: BinkOpen, dann der Grafiktreiber). Den groessten Brocken, die
// Stapel der Faeden, verkleinert CoopStapel.cpp beim Laden der DLL. Hier: je 30 s der Stand im Log (mit der Bildzeit, CoopDiag.cpp), und wird es
// trotzdem knapp, sagt es der Coop dem Spieler, solange er noch speichern kann. Allgemein G1/G2.

namespace GOTHIC_ENGINE {
    extern "C" void CoopStapelInfo(unsigned* vorher, unsigned* jetzt);   // KB, CoopStapel.cpp

    struct CoopSpeicher {
        unsigned belegt, reserviert, frei, stueck, gesamt;   // MB, stueck = groesstes freies Stueck
    };

    CoopSpeicher CoopSpeicherMessen() {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        unsigned long long belegt = 0, reserviert = 0, frei = 0, stueck = 0;
        BYTE* a = (BYTE*)si.lpMinimumApplicationAddress;
        BYTE* const ende = (BYTE*)si.lpMaximumApplicationAddress;
        MEMORY_BASIC_INFORMATION m;
        while (a < ende && VirtualQuery(a, &m, sizeof(m)) == sizeof(m)) {
            if (m.State == MEM_FREE) {
                frei += m.RegionSize;
                if (m.RegionSize > stueck)
                    stueck = m.RegionSize;
            }
            else if (m.State == MEM_COMMIT)
                belegt += m.RegionSize;
            else
                reserviert += m.RegionSize;
            BYTE* n = (BYTE*)m.BaseAddress + m.RegionSize;
            if (n <= a)
                break;
            a = n;
        }
        CoopSpeicher s;
        s.belegt = (unsigned)(belegt >> 20);
        s.reserviert = (unsigned)(reserviert >> 20);
        s.frei = (unsigned)(frei >> 20);
        s.stueck = (unsigned)(stueck >> 20);
        s.gesamt = (unsigned)(((DWORD)ende - (DWORD)si.lpMinimumApplicationAddress) >> 20) + 1;
        return s;
    }

    bool CoopSpeicherKnapp(const CoopSpeicher& s) {
        return s.frei < 150 || s.stueck < 16;   // beim Einfrieren: 118 MB frei, groesstes Stueck 13 MB
    }

    void CoopSpeicherStart() {
        unsigned vorher = 0, jetzt = 0;
        CoopStapelInfo(&vorher, &jetzt);
        const CoopSpeicher s = CoopSpeicherMessen();
        OthelloCompatLog("Speicher (P459): Adressraum %u MB, davon frei %u MB; Stapel je neuem Faden %u KB, laut Programmdatei %u KB", s.gesamt, s.frei,
            jetzt, vorher);
    }

    static long long SpeicherWarnMs = 0;

    void CoopSpeicherBericht() {   // je 30 s aus CoopFrameProfFrame (CoopDiag.cpp)
        const CoopSpeicher s = CoopSpeicherMessen();
        OthelloCompatLog("[%lld s, %s] Speicher (P459): belegt %u MB, reserviert %u MB, frei %u von %u MB, groesstes Stueck %u MB", DiagSeconds(), DiagRole(),
            s.belegt, s.reserviert, s.frei, s.gesamt, s.stueck);
        if (!CoopSpeicherKnapp(s) || CoopWpIsWorld() || (SpeicherWarnMs && CurrentMs < SpeicherWarnMs + 600000))
            return;
        SpeicherWarnMs = CurrentMs;
        char b[200];
        _snprintf(b, sizeof(b) - 1, CoopTr("Speicher fast voll (noch %u MB frei): bitte speichern und Gothic neu starten.",
            "Memory almost full (%u MB left): please save and restart Gothic."), s.frei);
        b[sizeof(b) - 1] = 0;
        ChatLog(b, zCOLOR(255, 160, 60, 255));
    }
}
