// u299 (NB17): New Balance - die Strafe der Mod fuer Welten, in die der Spielstand noch nicht darf

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // RX_PunishGame (jede Sekunde aus B_GetTime): "Die Goetter bestrafen dich!", der Held ist gelaehmt, Speichern gesperrt, nach 10 s endet das
    // Spiel. Die Bedingungen kennen nur den eigenen Helden und den Stand dieses PCs. Im Coop trifft das Ehrliche: Auf der Ahnen-Insel
    // darf nur die Wassergilde sein (der Partner gehoert oft einer anderen an), und gleich nach dem Laden koennen Quest-Werte des Partners noch
    // fehlen. In diesen Lagen und im Coop-Test (er geht in Kapitel 1 ins Minental) kehrt die Funktion sofort zurueck: Ihr erstes Byte ist dann
    // 60 (Rueckkehr). Sonst steht dort das Byte der Mod, und ihre Regel gilt
    bool CoopSelfTestNah();   // CoopSelfTest.cpp bzw. CoopOhneTests.cpp
    void CoopNbFlaecheInstall();   // u301 (NB24): Mods\ModNewBalanceFlaeche.cpp
    void CoopNbEpPulse();   // u301 (NB25): Mods\ModNewBalanceEp.cpp
    void CoopNbTodVergessen();   // u303 (NB39): Mods\ModNewBalanceZaehler.cpp
    void CoopNbFernInstall();   // u303 (NB41): Mods\ModNewBalanceFern.cpp
    void CoopNbKronePulse();   // u302 (NB37): Mods\ModNewBalanceKrone.cpp

    static const long long CoopNbStrafeFristMs = 30000;   // nach dem Laden einer Welt
    static long long CoopNbWeltSeitMs = 0;

    static int CoopNbWert(const char* name) {
        zCPar_Symbol* s = parser ? parser->GetSymbol(zSTRING(name)) : NULL;
        int v = 0;
        if (s)
            s->GetValue(v, 0);
        return v;
    }

    // Warum die Strafe gerade ruht (NULL = sie gilt)
    static const char* CoopNbStrafeRuht() {
        if (CoopWpIsWorld())   // u302 (NB36, P436)
            return "Weltprozess, er hat keinen eigenen Helden";
        // u302 (NB36, P436, Probe in allen Welten 26.12.): Die Insel der Wassermagier ist die Welt NEWWORLD\MI.ZEN - ANCIENT_ISLAND_ZEN heisst nur die
        // Konstante in den Skripten, bis u301 traf die Regel darum nie. Hat der Spielstand die Insel geoeffnet (das kann nur ein Wassermagier oder
        // Adanos-Krieger), darf jeder Held hin, auch nach dem Laden vor dem Verbinden
        if (CoopWcBase(CoopWorldName()) == "MI.ZEN" && CoopNbWert("RX_AW_ISLANDQUESTSSTARTED") != 0)
            return "Insel der Wassermagier: im Spielstand geoeffnet, auch der Mitspieler darf hin";
        if (!ServerThread && !ClientThread)
            return NULL;
        if (CoopSelfTestNah())
            return "Coop-Test";
        if (GetCurrentMs() < CoopNbWeltSeitMs + CoopNbStrafeFristMs)
            return "gerade geladen, die Quest-Werte des Mitspielers koennen noch fehlen";
        return NULL;
    }

    // u302 (NB36, P436): Ueber die Insel wacht neben dem Skript auch die DLL der Mod. Zwei Stellen wuerfeln dort jede Sekunde und schreiben dann
    // absichtlich auf die Adresse 0, wenn der eigene Held kein Wassermagier oder Adanos-Krieger ist - fuer den Mitspieler ein Absturz nach wenigen
    // Sekunden (Probe 26.12., UNION_ABI.DLL+0x25B6FC). Gesucht wird das Muster, nicht die Adresse, denn sie ist in jeder Fassung der DLL anders:
    // idiv ecx; cmp edx, n; jg +8; xor eax, eax; mov dword ptr [eax], m. Solange die Strafe ruht, springt das jg immer (jmp)
    static void CoopNbFallen(bool ruht) {
        static std::vector<unsigned char*> orte;
        static bool gesucht = false;
        if (!gesucht) {
            unsigned char* base = (unsigned char*)GetModuleHandleA("UNION_ABI.DLL");
            if (!base)
                return;
            gesucht = true;
            const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
            const IMAGE_SECTION_HEADER* teil = IMAGE_FIRST_SECTION(nt);
            for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, teil++) {
                if (!(teil->Characteristics & IMAGE_SCN_MEM_EXECUTE) || teil->Misc.VirtualSize < 32)
                    continue;
                unsigned char* p = base + teil->VirtualAddress;
                for (unsigned char* ende = p + teil->Misc.VirtualSize - 16; p < ende; p++)
                    if (p[0] == 0xF7 && p[1] == 0xF9 && p[2] == 0x83 && p[3] == 0xFA && p[5] == 0x7F && p[6] == 0x08 && p[7] == 0x33 && p[8] == 0xC0 &&
                        p[9] == 0xC7 && p[10] == 0x00 && p[13] == 0 && p[14] == 0)
                        orte.push_back(p + 5);
            }
            OthelloCompatLog("New Balance: %d Sperren in der DLL der Mod gefunden (P436)", (int)orte.size());
        }
        const unsigned char soll = ruht ? 0xEB : 0x7F;
        for (unsigned char* p : orte) {
            DWORD alt = 0;
            if (*p == soll || !VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &alt))
                continue;
            *p = soll;
            VirtualProtect(p, 1, alt, &alt);
            FlushInstructionCache(GetCurrentProcess(), p, 1);
        }
    }

    static void CoopNbStrafe() {
        CoopNbFallen(CoopNbStrafeRuht() != NULL);   // u302 (NB36, P436)
        zCPar_Symbol* s = parser ? parser->GetSymbol(zSTRING("RX_PUNISHGAME")) : NULL;
        if (!s || s->type != zPAR_TYPE_FUNC || (s->flags & zPAR_FLAG_EXTERNAL) || !parser->stack.stack)
            return;
        const int ort = s->single_intdata;
        if (ort < 0 || ort >= parser->stack.stacksize)
            return;
        unsigned char* p = parser->stack.stack + ort;
        static unsigned char echt = 0;   // erstes Byte der Mod
        if (*p != 60)
            echt = *p;
        if (!echt)
            return;
        const char* ruht = CoopNbStrafeRuht();
        const unsigned char soll = ruht ? (unsigned char)60 : echt;
        if (*p == soll)
            return;
        *p = soll;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: die Strafe der Mod fuer gesperrte Welten %s%s%s", DiagSeconds(), DiagRole(),
                ruht ? "ruht (" : "gilt wieder", ruht ? ruht : "", ruht ? ")" : "");
    }

    // Laeuft die Strafe schon? Dann endet nur diese Sitzung, nicht auch die des Mitspielers (CoopDialogSync.cpp, ExitSession)
    bool CoopNbStrafeLaeuft() {
        return CoopNbActive() && CoopNbWert("RX_PUNISHTIMERSTART") != 0;
    }

    void CoopNbArenaPuls();   // u303 (NB43): ModNewBalanceFern.cpp

    void CoopNbPulse() {   // je Bild (UnionHooks.cpp)
        static long long naechst = 0;
        const long long jetzt = GetCurrentMs();
        if (!CoopNbActive() || jetzt < naechst)
            return;
        naechst = jetzt + 250;
        CoopNbStrafe();
        CoopNbEinstPulse();   // u301 (NB23)
        CoopNbEpPulse();   // u301 (NB25)
        CoopNbKronePulse();   // u302 (NB37, P441)
        CoopNbArenaPuls();   // u303 (NB43, P447)
    }

    void CoopNbWeltprozessSperren() {   // u302 (NB36, P436): CoopWorldProcess.cpp
        if (CoopNbActive())
            CoopNbStrafe();
    }

    // u302 (NB36): Testlauf mit -coopziel - sonst oeffnet erst eine lange Quest von Nefarius die Insel. Gespeichert wird im Testlauf nicht
    void CoopNbInselOeffnen() {
        if (!CoopNbActive() || CoopNbWert("RX_AW_ISLANDQUESTSSTARTED") != 0)
            return;
        for (const char* n : { "RX_AW_ISLANDQUESTSSTARTED", "RX_AW_ISLANDISOPENED" })
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(n)))
                s->SetValue(1, 0);
        OthelloCompatLog("New Balance: Insel der Wassermagier fuer den Testlauf geoeffnet");
    }

    void CoopNbWeltGeladen() {   // nach jedem Laden, noch vor dem ersten Spielbild (Plugin.cpp, LoadEnd)
        CoopNbWeltSeitMs = GetCurrentMs();
        CoopNbTodVergessen();   // u303 (NB39)
        if (CoopNbActive()) {
            CoopNbStrafe();
            CoopNbFlaecheInstall();   // u301 (NB24)
            CoopNbFernInstall();   // u303 (NB41)
        }
    }

#else
    // u299 (NB17): ohne New Balance gibt es die Strafe der Mod nicht
    bool CoopNbStrafeLaeuft() {
        return false;
    }

    void CoopNbPulse() {}

    void CoopNbWeltprozessSperren() {}

    void CoopNbInselOeffnen() {}

    void CoopNbWeltGeladen() {}
#endif

} // namespace GOTHIC_ENGINE
