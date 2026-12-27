// New Balance (Clockwork/RvZ-Union-Mod) - Mod-Profil COOP_PROFILE_NEWBALANCE (docs\MODULE.md,
// docs\mod-analyse\NewBalance-haken.md). Die Mod startet ohne -game: erkannt an Data\AB_Scripts.vdf (Mods\CoopModList.h).
// u299 (NB1): Die Mod meldet sich nicht von selbst beim Coop - der Coop meldet sich mit Extern_SetMultActive(1, 15) bei ihrer
// DLL an (UNION_ABI.DLL) und stellt ihr danach die Zwoelf Funktionen zur Verfuegung, die sie mit GetProcAddress holt, ohne zu
// pruefen, ob es sie gibt. Fehlt eine oder stuerzt eine ab, stuerzt das Spiel ab. Die Mod sucht ihr Modul mit
// CPlugin::FindModule("NB_Coop.DLL") - der Coop antwortet darauf mit seinem eigenen Modul. Laeuft zusaetzlich das offizielle
// Coop-Plugin der Mod (NB_COOP.DLL), meldet sich der Coop nicht an: beide zusammen funktionieren nicht.

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A

    // --- u299 (NB1): Bruecke zur Mod-DLL ------------------------------------------------------------------------------------
    //
    // Merker fuer die spaeteren Bloecke (Schaden, Einfrieren/Betaeuben, Beschwoerungen) - hier nur gemeldet, nicht gerechnet.
    bool CoopNbSncBlocked = false;
    bool CoopNbEffectBlocked = false;
    bool CoopNbDamageReleased = false;
    bool CoopNbFremd = false;   // das offizielle Coop-Plugin der Mod laeuft mit
    std::string CoopNbVersion;

    static HMODULE CoopNbAbi = NULL;

    // u299 (NB12): gemessener Lebenspunkt-Abzug an einem NPC im letzten Bild (CoopDamage.cpp), -1 wenn keiner
    int CoopDamageLastCut(oCNpc* npc);
    // u299 (NB12): laeuft gerade ein Nachspielen eines Treffers des Mitspielers? (CoopDamage.cpp)
    bool CoopReplayRunning();
    // u299 (NB12): waehrend ein Nachspielen laeuft, sperrt der Coop die SNC-Uebung bei der Mod
    void CoopNbReplay(bool an);

    // u299 (NB7): Zusatzwerte je NPC - die Typen stehen in Mods\CoopMods.cpp, das hier erst spaeter folgt (Sources.h)
    typedef int(__cdecl* CoopNpcExtraGetFn)(oCNpc*, int);
    typedef void(__cdecl* CoopNpcExtraSetFn)(oCNpc*, int, int);
    void CoopNpcExtraAnmelden(CoopNpcExtraGetFn lies, CoopNpcExtraSetFn setz, int zahl);

    // u299 (NB13): Einfrieren/Betaeuben, das die Mod auf diesem PC ausloest
    typedef void(__cdecl* CoopNbSendEffectFn)(oCNpc*, int);
    static CoopNbSendEffectFn CoopNbExternSendFreeze = NULL;
    static CoopNbSendEffectFn CoopNbExternSendStun = NULL;

    // u299 (NB12): auch fuer CoopDamage.cpp, RemoteNpc.cpp und DamageProcessor.cpp benutzbar
    bool CoopNbActive() {
        return CoopNbAbi != NULL;
    }

    // CPlugin::FindModule aus Shw32.dll (Union) - der einzige Weg der Mod, ihr Modul zu finden
    typedef HINSTANCE(__cdecl* CoopNbFindModuleFn)(CStringA);
    static CoopNbFindModuleFn CoopNbFindModuleEcht = NULL;

    // Antwort der Mod auf die Suche nach ihrem Coop-Modul: "NB_Coop.DLL" ist das eigene Modul des Coops
    static HINSTANCE __cdecl CoopNbFindModule(CStringA name) {
        if (name.CompareI("NB_Coop.DLL"))
            return (HINSTANCE)ModuleOf((const void*)&CoopNbFindModule);
        return CoopNbFindModuleEcht ? CoopNbFindModuleEcht(name) : NULL;
    }

    // Jeden Eintrag der Importtabelle dieses Moduls, der auf Unions FindModule zeigt, auf CoopNbFindModule umlenken
    // (Muster: CoopMausIat in CoopMauskaefig.cpp). Rueckgabe: Zahl der umgelenkten Eintraege
    static int CoopNbIat(HMODULE m) {
        BYTE* base = (BYTE*)m;
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
        if (!IsReadableMemory(base, sizeof(IMAGE_DOS_HEADER)) || dos->e_magic != IMAGE_DOS_SIGNATURE)
            return 0;
        IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
        if (!IsReadableMemory(nt, sizeof(IMAGE_NT_HEADERS)) || nt->Signature != IMAGE_NT_SIGNATURE)
            return 0;
        IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress || !dir.Size)
            return 0;
        int n = 0;
        for (IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; imp++) {
            for (IMAGE_THUNK_DATA* t = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk); t->u1.Function; t++) {
                if ((ULONG_PTR)t->u1.Function != (ULONG_PTR)CoopNbFindModuleEcht)
                    continue;
                DWORD alt = 0;
                if (!VirtualProtect(&t->u1.Function, sizeof(t->u1.Function), PAGE_READWRITE, &alt))
                    continue;
                t->u1.Function = (ULONG_PTR)&CoopNbFindModule;
                VirtualProtect(&t->u1.Function, sizeof(t->u1.Function), alt, &alt);
                n++;
            }
        }
        return n;
    }

    static void CoopNbModulPfad(HMODULE m, char* out, size_t n) {
        out[0] = 0;
        if (m && GetModuleFileNameA(m, out, (DWORD)n - 1))
            out[n - 1] = 0;
        else
            _snprintf(out, n, "%p", m);
    }

    // Einmal je Start (CoopModNewBalanceInit): erst alle Module pruefen (NB_COOP.DLL = offizielles Plugin der Mod, dann geht
    // nichts), dann bei UNION_ABI.DLL die Importe umlenken und Extern_SetMultActive(1, 15) aufrufen
    static void CoopNbBruecke() {
        if (CoopNbAbi)
            return;
        if (!CoopNbFindModuleEcht)
            CoopNbFindModuleEcht = (CoopNbFindModuleFn)GetProcAddress(GetModuleHandleA("Shw32.dll"),
                "?FindModule@CPlugin@UnionCore@@SAPAUHINSTANCE__@@VCStringA@Common@@@Z");
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
        if (snap == INVALID_HANDLE_VALUE) {
            OthelloCompatLog("New Balance: Module des Prozesses lassen sich nicht lesen (%lu) - keine Anmeldung bei der Mod-DLL",
                GetLastError());
            return;
        }
        MODULEENTRY32 me;
        me.dwSize = sizeof(me);
        HMODULE abi = NULL;
        bool fremd = false;
        char fremdPfad[MAX_PATH] = "";
        // Erster Durchgang: nur nachsehen, ob ein Modul der Mod mitlaeuft (die Reihenfolge der Module ist beliebig)
        for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me)) {
            if (!_stricmp(me.szModule, "NB_COOP.DLL")) {
                fremd = true;
                CoopNbModulPfad(me.hModule, fremdPfad, sizeof(fremdPfad));
            }
            else if (!_stricmp(me.szModule, "UNION_ABI.DLL"))
                abi = me.hModule;
        }
        if (fremd) {
            CloseHandle(snap);
            CoopNbFremd = true;
            OthelloCompatLog("New Balance: das offizielle Coop-Plugin der Mod laeuft mit (%s) - der Coop meldet sich nicht an, "
                "beide zusammen funktionieren nicht", fremdPfad[0] ? fremdPfad : "?");
            return;
        }
        if (!abi) {
            CloseHandle(snap);
            OthelloCompatLog("New Balance: UNION_ABI.DLL ist nicht geladen - der Coop meldet sich nicht bei der Mod an");
            return;
        }
        // Zweiter Durchgang: die Importe von UNION_ABI.DLL umlenken (nur dieses Modul - es ist der einzige Nutzer von NB_Coop.DLL)
        const int umgeleitet = CoopNbIat(abi);
        CloseHandle(snap);
        char pfad[MAX_PATH] = "";
        CoopNbModulPfad(abi, pfad, sizeof(pfad));
        typedef void(__cdecl* CoopNbSetMultFn)(int, int);
        CoopNbSetMultFn setMult = (CoopNbSetMultFn)GetProcAddress(abi, "Extern_SetMultActive");
        if (!setMult || !CoopNbFindModuleEcht || !umgeleitet) {
            // Die Mod holt ihre Funktionen ohne Pruefung - leere Zeiger aufzurufen waere ein Spielabsturz
            OthelloCompatLog("New Balance: %s - Extern_SetMultActive %s, CPlugin::FindModule %s, Importe umgeleitet %d: der Coop "
                "ruft nichts auf, damit die Mod keine leeren Zeiger anfasst", pfad, setMult ? "da" : "fehlt",
                CoopNbFindModuleEcht ? "da" : "fehlt", umgeleitet);
            return;
        }
        setMult(1, 15);
        CoopNbAbi = abi;
        // u299 (NB7): Zusatzwerte je NPC - 400 Ganzzahlen hinter jedem NPC-Objekt
        {
            CoopNpcExtraGetFn lies = (CoopNpcExtraGetFn)GetProcAddress(abi, "Extern_GetNpcVar");
            CoopNpcExtraSetFn setz = (CoopNpcExtraSetFn)GetProcAddress(abi, "Extern_SetNpcVar");
            if (!lies || !setz)
                OthelloCompatLog("New Balance: Zusatzwerte je NPC - Extern_GetNpcVar %s, Extern_SetNpcVar %s: der Coop liest und "
                    "schreibt sie nicht", lies ? "da" : "fehlt", setz ? "da" : "fehlt");
            else
                CoopNpcExtraAnmelden(lies, setz, 400);
        }
        // u299 (NB13): Einfrieren/Betaeuben auf diesem PC ausloesen
        {
            CoopNbExternSendFreeze = (CoopNbSendEffectFn)GetProcAddress(abi, "Extern_SendFreeze");
            CoopNbExternSendStun = (CoopNbSendEffectFn)GetProcAddress(abi, "Extern_SendStun");
            if (!CoopNbExternSendFreeze || !CoopNbExternSendStun)
                OthelloCompatLog("New Balance: %s - Extern_SendFreeze %s, Extern_SendStun %s: Einfrieren und Betaeuben werden auf "
                    "diesem PC nicht ausgeloest", pfad, CoopNbExternSendFreeze ? "da" : "fehlt", CoopNbExternSendStun ? "da" : "fehlt");
        }
        OthelloCompatLog("New Balance: bei %s mit Extern_SetMultActive(1, 15) angemeldet, %d Import-Eintrag/Eintraege auf "
            "CPlugin::FindModule umgeleitet", pfad, umgeleitet);
    }

    // u299 (NB12): waehrend der Coop einen Treffer des Mitspielers nachspielt, darf die Mod daraus keine SNC-Uebung machen
    void CoopNbReplay(bool an) {
        if (CoopNbActive())
            CoopNbSncBlocked = an;
    }

    // u299 (NB14): Beschwoerungen - die Mod zaehlt ihre eigenen Wesen, die der Coop fuer den Partner anlegt, sollen nicht hinein.
    // Extern_BlockNextSummon setzt einen Merker der Mod; die Funktion besteht nur aus "mov dword ptr [Merker], 1".
    typedef void(__cdecl* CoopNbBlockSummonFn)();
    static CoopNbBlockSummonFn CoopNbExternBlockNextSummon = NULL;
    static int* CoopNbSummonMerker = NULL;
    static bool CoopNbSummonFremdGeholt = false;

    void CoopNbSummonFremd(bool an) {
        if (!CoopNbActive())
            return;
        if (!CoopNbSummonFremdGeholt) {
            CoopNbSummonFremdGeholt = true;
            void* p = (void*)GetProcAddress(CoopNbAbi, "Extern_BlockNextSummon");
            // Bytes: C7 05 <4 Bytes Adresse> 01 00 00 00
            if (p && IsReadableMemory(p, 10)) {
                const unsigned char* b = (const unsigned char*)p;
                if (b[0] == 0xC7 && b[1] == 0x05 && b[6] == 0x01 && b[7] == 0 && b[8] == 0 && b[9] == 0) {
                    int* merker = NULL;
                    memcpy(&merker, b + 2, sizeof(merker));
                    if (merker && IsReadableMemory(merker, sizeof(int))) {
                        CoopNbExternBlockNextSummon = (CoopNbBlockSummonFn)p;
                        CoopNbSummonMerker = merker;
                    }
                }
            }
            if (!CoopNbExternBlockNextSummon)
                OthelloCompatLog("New Balance: Extern_BlockNextSummon hat die erwarteten Bytes nicht - die Z\xE4" "hlung der Mod bleibt "
                    "bestehen (u299 NB14)");
        }
        if (an) {
            if (CoopNbExternBlockNextSummon)
                CoopNbExternBlockNextSummon();
        }
        else if (CoopNbSummonMerker)
            *CoopNbSummonMerker = 0;   // es entstand kein Wesen
    }

    // --- u299 (NB11): Skript-Rueckrufe der Mod, die nur dort wirken, wo der Gegner gerechnet wird --------------------------
    //
    // New Balance ruft fuer Bosse Skriptfunktionen auf, die nach der Instanz heissen: AI_ONTICK_<Instanz> laufend, AI_ONHIT_...,
    // AI_ONGETDAMAGE_... und AI_ONBREAK_... bei Treffern. Sie laufen auf beiden PCs; was sie in der Welt tun (Helfer rufen, Truhen
    // fuellen, NPCs entfernen), geschaehe doppelt oder durcheinander. Weltfunktionen aus so einem Rueckruf wirken darum nur auf dem
    // PC, der diesen Gegner gerade rechnet; alles andere im Rueckruf laeuft weiter auf beiden.

    static std::set<int> NbRueckrufe;      // Symbolnummern der Rueckrufe (AI_ONTICK_, AI_ONHIT_, AI_ONGETDAMAGE_, AI_ONBREAK_)
    static oCNpc* NbRueckrufNpc = NULL;    // NPC (SELF) des Rueckrufs, der gerade laeuft
    static bool NbRueckrufeGelesen = false;
    static std::set<int> NbAnlegen;        // u303 (NB43): Funktionen, die ein Gegenstand als ON_EQUIP oder ON_UNEQUIP hat

    // u299 (NB11): alle Funktionen des Parsers mit einem dieser Namen sammeln (nicht AI_ONDEAD_)
    static void CoopNbRueckrufeLesen() {
        NbRueckrufe.clear();
        if (!parser)
            return;
        const int cnt = parser->symtab.table.GetNum();
        if (cnt <= 0)
            return;   // Symboltabelle noch leer - beim naechsten Rueckruf noch einmal versuchen
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || s->type != zPAR_TYPE_FUNC)
                continue;
            const char* nm = s->name.ToChar();
            if (!nm || !*nm)
                continue;
            if (!strncmp(nm, "AI_ONTICK_", 10) || !strncmp(nm, "AI_ONHIT_", 9) || !strncmp(nm, "AI_ONGETDAMAGE_", 15) ||
                !strncmp(nm, "AI_ONBREAK_", 11))
                NbRueckrufe.insert(i);
        }
        OthelloCompatLog("New Balance: %d Skript-Rueckrufe (AI_ONTICK_/AI_ONHIT_/AI_ONGETDAMAGE_/AI_ONBREAK_) - deren Weltfunktionen "
            "wirken nur dort, wo der Gegner gerechnet wird (u299 NB11)", (int)NbRueckrufe.size());
        NbRueckrufeGelesen = true;   // erst nach dem Lesen, sonst bliebe die Liste fuer immer leer
        NbAnlegen.clear();
        const int an = parser->GetIndex(zSTRING("C_ITEM.ON_EQUIP")), ab = parser->GetIndex(zSTRING("C_ITEM.ON_UNEQUIP"));
        const unsigned char* code = parser->stack.stack;
        int vor = -1;   // zuletzt auf den Stapel gelegt: PUSH f, PUSHVAR C_ITEM.ON_EQUIP, Zuweisung
        for (int q = 0; code && an >= 0 && ab >= 0 && q + 6 <= parser->stack.stacksize;) {
            const unsigned char op = code[q];
            const bool lang = op == 61 || op == 62 || op == 64 || op == 65 || op == 67 || op == 75 || op == 76 || op == 80 || op == 245;
            const int arg = lang ? *(const int*)(code + q + 1) : -1;
            zCPar_Symbol* f = op == 65 && (arg == an || arg == ab) && vor >= 0 && vor < cnt ? parser->symtab.table[vor] : NULL;
            if (f && f->type == zPAR_TYPE_FUNC)
                NbAnlegen.insert(vor);
            vor = op == 64 || op == 65 ? arg : -1;
            q += op == 245 ? 6 : lang ? 5 : 1;
        }
        OthelloCompatLog("New Balance: %d Anlege-Skripte an Gegenstaenden - fuer die Figur des Mitspielers entfallen sie hier (P450)", (int)NbAnlegen.size());
    }

    // u303 (NB43, P450, Durchsicht New Balance 26.12.2026): Wechselt der Mitspieler die Waffe, tut es seine Figur hier auch, und die Engine (hier die DLL der
    // Mod) ruft das Anlege-Skript mit SELF = Figur. Die Skripte der Mod fragen nur SELF.ID == 0 - das gilt auch fuer die Figur - und schreiben dann HERO und
    // die Merker des Helden: Waffenart, Haltung und Boni des eigenen Helden standen danach auf der Waffe des Mitspielers oder auf 0. Traegt er einen Stab der
    // Magier, fragen sie SELF.GUILD - die Figur hat keine Gilde - und toeteten den eigenen Helden (EQUIP_KILLHERO_*). Haltung und Werte der Figur meldet
    // ohnehin der andere PC (SYNC_OVERLAYS, SYNC_PROTECTIONS ...), hier entfaellt das Skript deshalb ganz
    static bool CoopNbFigurLegtAn(int index) {
        static int selbstNr = -1, zahl = -1;   // Nummern statt Zeiger: Neu geladene Skripte koennen gleich viele Symbole haben
        if (zahl != parser->symtab.table.GetNum()) {
            zahl = parser->symtab.table.GetNum();
            selbstNr = parser->GetIndex(zSTRING("SELF"));
        }
        zCPar_Symbol* selbst = selbstNr >= 0 && selbstNr < zahl ? parser->symtab.table[selbstNr] : NULL;
        oCNpc* n = selbst ? (oCNpc*)selbst->offset : NULL;
        if (!n || n == player || index < 0 || index >= zahl || (!ServerThread && !ClientThread))
            return false;
        const bool anlegen = NbAnlegen.count(index) != 0;
        if (!PlayerNpcs.count(n) && !(anlegen && IsCoopPlayer(n->GetObjectName())))   // beim Aufbau der Figur steht sie noch nicht in der Liste
            return false;
        zCPar_Symbol* f = parser->symtab.table[index];
        if (!anlegen) {   // zur Kontrolle: Was laeuft hier sonst noch mit der Figur als SELF? (SELF bleibt auch stehen)
            static std::set<int> gesehen;
            if (gesehen.size() < 60 && gesehen.insert(index).second)
                OthelloCompatLog("New Balance: Skript %s lief hier mit SELF = Figur des Mitspielers", f ? f->name.ToChar() : "?");
            return false;
        }
        CoopTestAnlegenAus++;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: Anlege-Skript %s der Figur %s entfaellt hier (P450)", DiagSeconds(), DiagRole(),
                f ? f->name.ToChar() : "?", n->GetObjectName().ToChar());
        return true;
    }

    // u299 (NB11): laeuft ein Welt-Rueckruf der Mod auf einem PC, der diesen Gegner nicht rechnet?
    bool CoopNbCallbackForeign() {
        if (!NbRueckrufNpc || !CoopNbActive() || (!ServerThread && !ClientThread))
            return false;
        if (ServerThread)
            return CoopLeadIsRemote(NbRueckrufNpc);
        return CoopPlayerInMyWorld("HOST") && !CoopLeadIsMine(NbRueckrufNpc);
    }

    // u299 (NB11): Haken auf zCParser::CallFunc - merkt den NPC des Rueckrufs (SELF) waehrend des Aufrufs. Texte werden als Wert
    // uebergeben, darum reichen 16 Ganzzahlen unveraendert durch
    void* __cdecl zCParser_CallFunc_CoopNb(zCParser* p, int index, int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7,
        int a8, int a9, int a10, int a11, int a12, int a13, int a14, int a15);
    typedef void* (__cdecl* CoopNbCallFuncFn)(zCParser*, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int,
        int, int);
    static CInvoke<void*(__cdecl*)(zCParser*, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int, int)>*
        Ivk_zCParser_CallFunc_CoopNb = NULL;

    // u299 (NB11): der Haken wird erst hier eingehaengt, und nur im Profil New Balance
    static void CoopNbRueckrufHaken() {
        if (Ivk_zCParser_CallFunc_CoopNb)
            return;
        if (!CoopAddr::zCParser_CallFunc) {
            OthelloCompatLog("New Balance: zCParser::CallFunc ist fuer diese Engine nicht bestimmt - die Rueckrufe der Mod bleiben auf "
                "beiden PCs wirksam (u299 NB11)");
            return;
        }
        Ivk_zCParser_CallFunc_CoopNb = new CInvoke<void*(__cdecl*)(zCParser*, int, int, int, int, int, int, int, int, int, int, int, int,
            int, int, int, int, int)>(CoopAddr::zCParser_CallFunc, &zCParser_CallFunc_CoopNb, IVK_AUTO);
        if (!*Ivk_zCParser_CallFunc_CoopNb) {
            delete Ivk_zCParser_CallFunc_CoopNb;
            Ivk_zCParser_CallFunc_CoopNb = NULL;
            OthelloCompatLog("New Balance: Haken auf zCParser::CallFunc (%08X) haengt nicht - die Rueckrufe der Mod bleiben auf beiden "
                "PCs wirksam (u299 NB11)", (unsigned)CoopAddr::zCParser_CallFunc);
            return;
        }
        OthelloCompatLog("New Balance: Haken auf zCParser::CallFunc (%08X) haengt - Welt-Rueckrufe der Mod wirken nur dort, wo der "
            "Gegner gerechnet wird (u299 NB11)", (unsigned)CoopAddr::zCParser_CallFunc);
    }

    // u299 (NB11): ein Objekt mit Destruktor setzt den gemerkten NPC zurueck, auch bei einer Ausnahme
    struct CoopNbRueckrufScope {
        oCNpc* alt;
        explicit CoopNbRueckrufScope(oCNpc* neu) : alt(NbRueckrufNpc) { NbRueckrufNpc = neu; }
        ~CoopNbRueckrufScope() { NbRueckrufNpc = alt; }   // Destruktor setzt den gemerkten NPC zurueck
    };

    // u301 (NB25): Erfahrung des eigenen Helden vor und nach einer Skriptfunktion (Mods\ModNewBalanceEp.cpp)
    int CoopNbEpVor(int index);
    void CoopNbEpNach(int index, int vor);

    struct CoopNbEpScope {
        int index, vor;
        explicit CoopNbEpScope(int i) : index(i), vor(CoopNbEpVor(i)) {}
        ~CoopNbEpScope() {
            if (vor != -1)   // u302 (NB37): auch -2, nur Gegenstaende
                CoopNbEpNach(index, vor);
        }
    };

    // u303 (NB39): Zaehler vor und nach einem Todesskript (Mods\ModNewBalanceZaehler.cpp)
    bool CoopNbTodVor(int index);
    void CoopNbTodNach();

    struct CoopNbTodScope {
        bool an;
        explicit CoopNbTodScope(int i) : an(CoopNbTodVor(i)) {}
        ~CoopNbTodScope() {
            if (an)
                CoopNbTodNach();
        }
    };

    // u303 (NB41): Heiltrank des einen, waehrend der andere gegen Silver boxt (Mods\ModNewBalanceFern.cpp)
    bool CoopNbFernVor(int index);
    void CoopNbFernNach();

    struct CoopNbFernScope {
        bool an;
        explicit CoopNbFernScope(int i) : an(CoopNbFernVor(i)) {}
        ~CoopNbFernScope() {
            if (an)
                CoopNbFernNach();
        }
    };

    void* __cdecl zCParser_CallFunc_CoopNb(zCParser* p, int index, int a0, int a1, int a2, int a3, int a4, int a5, int a6, int a7,
        int a8, int a9, int a10, int a11, int a12, int a13, int a14, int a15) {
        if (!NbRueckrufeGelesen)
            CoopNbRueckrufeLesen();
        if (p && p == parser && CoopNbFigurLegtAn(index))   // u303 (NB43)
            return NULL;
        CoopNbEpScope erfahrung(p == parser ? index : -1);   // u301 (NB25)
        CoopNbTodScope tod(p == parser ? index : -1);        // u303 (NB39)
        CoopNbFernScope fern(p == parser ? index : -1);      // u303 (NB41)
        if (!Ivk_zCParser_CallFunc_CoopNb || p != parser || !NbRueckrufe.count(index))
            return (*Ivk_zCParser_CallFunc_CoopNb)(p, index, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15);
        zCPar_Symbol* self = parser->GetSymbol(zSTRING("SELF"));
        CoopNbRueckrufScope rueckruf(self && self->type == zPAR_TYPE_INSTANCE ? (oCNpc*)self->offset : NULL);
        return (*Ivk_zCParser_CallFunc_CoopNb)(p, index, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15);
    }

    // --- u299 (NB14): Haken auf oCSpawnManager::SummonNpc - Wesen der Mod, die nicht ueber das Skript-External laufen ----------
    void CoopSummonMelden(oCNpc* npc, int inst, const zVEC3& pos, float life);   // CoopDialogSync.cpp
    bool CoopSummonForeign(oCNpc* npc);                                          // CoopDialogSync.cpp
    static CInvoke<oCNpc*(__thiscall*)(oCSpawnManager*, int, const zVEC3&, float)>* Ivk_oCSpawnManager_SummonNpc_CoopNb = NULL;

    oCNpc* __fastcall oCSpawnManager_SummonNpc_CoopNb(oCSpawnManager* _this, void* vtable, int inst, const zVEC3& pos, float life) {
        oCNpc* npc = (*Ivk_oCSpawnManager_SummonNpc_CoopNb)(_this, inst, pos, life);
        if (npc)
            CoopSummonMelden(npc, inst, pos, life);
        return npc;
    }

    static void CoopNbWesenHaken() {
        if (Ivk_oCSpawnManager_SummonNpc_CoopNb || !CoopNbActive())
            return;
        if (!CoopAddr::oCSpawnManager_SummonNpc) {
            OthelloCompatLog("New Balance: oCSpawnManager::SummonNpc ist fuer diese Engine nicht bestimmt - Wesen der Mod werden "
                "nicht gemeldet (u299 NB14)");
            return;
        }
        Ivk_oCSpawnManager_SummonNpc_CoopNb = new CInvoke<oCNpc*(__thiscall*)(oCSpawnManager*, int, const zVEC3&, float)>(
            CoopAddr::oCSpawnManager_SummonNpc, &oCSpawnManager_SummonNpc_CoopNb, IVK_AUTO);
        if (!*Ivk_oCSpawnManager_SummonNpc_CoopNb) {
            delete Ivk_oCSpawnManager_SummonNpc_CoopNb;
            Ivk_oCSpawnManager_SummonNpc_CoopNb = NULL;
            OthelloCompatLog("New Balance: Haken auf oCSpawnManager::SummonNpc (%08X) haengt nicht - Wesen der Mod werden nicht "
                "gemeldet (u299 NB14)", (unsigned)CoopAddr::oCSpawnManager_SummonNpc);
            return;
        }
        OthelloCompatLog("New Balance: Haken auf oCSpawnManager::SummonNpc (%08X) haengt - Wesen der Mod werden gemeldet "
            "(u299 NB14)", (unsigned)CoopAddr::oCSpawnManager_SummonNpc);
    }

    // u299 (NB15): Aufheben des eigenen Helden, wie es die Taste des Coop startet (ReviveFriendLoop.cpp)
    void CoopNbAufhelfen(oCNpc* npc);

    // --- u299 (NB1): die Zwoelf Funktionen, die die Mod holt und ohne Pruefung aufruft ---------------------------------------
    //
    // Alle extern "C" und __cdecl. Auf die uebergebenen NPCs wird hier nicht zugegriffen - die Zeiger duerfen leer sein.
    extern "C" {

        __declspec(dllexport) int __cdecl NB_IsLaunched() {
            return ServerThread || ClientThread ? 1 : 0;
        }

        __declspec(dllexport) int __cdecl NB_IsClient() {
            return ClientThread && !ServerThread ? 1 : 0;
        }

        __declspec(dllexport) int __cdecl NB_CanUseFastMode() {
            return 0;   // der Schnellmodus der Mod (Zeitraffer) ist im Coop gesperrt
        }

        // u299 (NB14): beim Host rechnet die KI aller Wesen - dort immer 0, die Mod schaltet sie bei 1 ab
        __declspec(dllexport) int __cdecl NB_IsNpcRemoteSummon(oCNpc* npc) {
            return ClientThread && !ServerThread && CoopSummonForeign(npc) ? 1 : 0;
        }

        __declspec(dllexport) int __cdecl NB_IsSncDamageBlocked() {
            return CoopNbSncBlocked ? 1 : 0;
        }

        __declspec(dllexport) int __cdecl NB_IsNextEffectBlocked() {
            return CoopNbEffectBlocked ? 1 : 0;
        }

        // u299 (NB12): die Mod hat den Treffer verworfen (ausgewichen, Schild, zu weit weg) und die Schadensbeschreibung geleert
        __declspec(dllexport) void __cdecl NB_NotifyDamageReleased() {
            CoopNbDamageReleased = true;
            static CoopDiagBudget budget = { 0, 0 };
            if (!CoopDiagAllow(budget, 10))
                return;
            OthelloCompatLog("New Balance: NB_NotifyDamageReleased - die Mod hat den Treffer verworfen, es gibt nichts zu melden");
        }

        // u299 (NB12): Schaden, den die Mod ausserhalb eines normalen Treffers abzieht (Magie, Flaeche, Gift, Skripte)
        __declspec(dllexport) void __cdecl NB_AddDamage(int damage, oCNpc* attacker, oCNpc* target, int isDead, int isUnconscious,
                unsigned long damageMode) {
            if (!CoopNbActive() || (!ServerThread && !ClientThread) || IsCoopPaused || !attacker || !target || CoopReplayRunning())
                return;
            // art 4 (Skript-Extern NPC_CHANGEATTRIBUTEEXTRA): die Mod uebergibt dort versehentlich die restlichen Lebenspunkte -
            // dann den gemessenen Abzug aus CoopDamage.cpp nehmen
            float schaden = (float)damage;
            if (damageMode == 4) {
                const int gemessen = CoopDamageLastCut(target);
                if (gemessen >= 0)
                    schaden = (float)gemessen;
            }
            if (schaden < 0.f)
                schaden = 0.f;
            if (schaden == 0.f && !isDead && !isUnconscious)
                return;

            char angreiferName[64], zielName[64];
            CoopDamageLabel(attacker, angreiferName, sizeof(angreiferName));
            CoopDamageLabel(target, zielName, sizeof(zielName));

            // Host: die Figur eines Mitspielers hat den Schaden selbst abgezogen - dessen PC meldet ihn
            if (ServerThread && PlayerNpcs.count(attacker)) {
                if (!target->IsDead()) {
                    const int hpMax = target->GetAttribute(NPC_ATR_HITPOINTSMAX);
                    const int hp = target->GetAttribute(NPC_ATR_HITPOINTS) + (int)schaden;
                    target->SetAttribute(NPC_ATR_HITPOINTS, hp > hpMax ? hpMax : hp);
                }
                static CoopDiagBudget budget = { 0, 0 };
                if (CoopDiagAllow(budget, 20))
                    OthelloCompatLog("[%lld s, %s] New Balance: NB_AddDamage - %s trifft %s mit %.0f (art %lu, tot %d, bewusstlos %d): "
                        "dessen PC meldet den Schaden, HP hier zurueckgesetzt",
                        DiagSeconds(), DiagRole(), angreiferName, zielName, schaden, damageMode, isDead ? 1 : 0, isUnconscious ? 1 : 0);
                return;
            }

            // Client: Schaden anderer meldet der Host
            if (ClientThread && attacker != player)
                return;

            PlayerHit hit;
            hit.npc = target;
            hit.attacker = attacker;
            hit.damage = schaden;
            hit.isUnconscious = isUnconscious ? 1 : 0;
            hit.isDead = isDead != 0 || target->IsDead();
            hit.damageMode = damageMode;
            ReadyToSyncDamages.enqueue(hit);

            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                OthelloCompatLog("[%lld s, %s] New Balance: NB_AddDamage - %s trifft %s mit %.0f (art %lu, tot %d, bewusstlos %d): "
                    "als Treffer gemeldet",
                    DiagSeconds(), DiagRole(), angreiferName, zielName, schaden, damageMode, isDead ? 1 : 0, isUnconscious ? 1 : 0);
        }

        __declspec(dllexport) void __cdecl NB_NotifyNontargetMagic(zCVob* vob) {
            static CoopDiagBudget budget = { 0, 0 };
            if (!CoopDiagAllow(budget, 10))
                return;
            OthelloCompatLog("New Balance: NB_NotifyNontargetMagic Zauber ohne Ziel, Vob %p", vob);
        }

        // u299 (NB13): Einfrieren/Betaeuben - die Mod macht es auf diesem PC selbst, die anderen PCs bekommen es als Paket
        __declspec(dllexport) void __cdecl NB_NotifyUseSpecialEffect(oCNpc* user, oCNpc* target, int kind, int ms) {
            if (!CoopNbActive() || (!ServerThread && !ClientThread) || IsCoopPaused || CoopNbEffectBlocked || CoopReplayRunning())
                return;
            if (!user || !target || user != player)
                return;   // die Mod uebergibt immer den eigenen Helden
            if (target == player || PlayerNpcs.count(target))
                return;   // Helden entscheidet ihr eigener PC
            if (kind != 1 && kind != 2)
                return;
            if (ms < 1 || ms > 600000)
                return;

            auto nm = NpcToUniqueNameList.find(target);
            if (nm == NpcToUniqueNameList.end() || nm->second.IsEmpty())
                return;
            const std::string name(nm->second.ToChar());

            json j;
            j["type"] = SYNC_NB;
            j["id"] = MyselfId.ToChar();
            j["op"] = "wirkung";
            j["ziel"] = name;
            j["art"] = kind;
            j["ms"] = ms;
            ReadyToSendJsons.enqueue(j);

            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 10))
                OthelloCompatLog("[%lld s, %s] New Balance: NB_NotifyUseSpecialEffect - %s wird %s (%d ms), an die anderen PCs "
                    "gemeldet", DiagSeconds(), DiagRole(), name.c_str(), kind == 1 ? "eingefroren" : "betaeubt", ms);
        }

        __declspec(dllexport) void __cdecl NB_SetFullVersion(const char* text) {
            if (!text || !*text)
                return;
            const std::string neu(text);
            if (neu == CoopNbVersion)
                return;   // denselben Text nicht noch einmal melden
            CoopNbVersion = neu;
            OthelloCompatLog("New Balance: Versionstext der Mod: %s", CoopNbVersion.c_str());
        }

        __declspec(dllexport) void __cdecl NB_TryRessurect(oCNpc* npc) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 10))
                OthelloCompatLog("New Balance: NB_TryRessurect Figur %p", npc);
            CoopNbAufhelfen(npc);   // u299 (NB15): dasselbe Aufheben wie die Taste des Coop
        }

    } // extern "C"

    // u299 (NB15): Nach dem Aufstehen raeumt der Coop, was die Mod beim Liegen haengen geblieben ist: Gift, Fluch, Schwaeche,
    // Blutung und die Krankheitswerte - so wie es die Mod selbst in RX_MULT_REVIVEHERO macht
    void CoopNbNachAufhelfen() {
        if (!CoopNbActive() || !parser || !player)
            return;

        zCPar_Symbol* selfSym = parser->GetSymbol(zSTRING("SELF"));
        void* alt = selfSym ? (void*)selfSym->offset : NULL;
        parser->SetInstance(zSTRING("SELF"), player);

        int gab = 0;
        const char* func[] = { "RX_REMOVEPOISON", "RX_REMOVECURSE", "RX_REMOVEWEAKNESS" };
        for (int i = 0; i < 3; i++) {
            const int idx = parser->GetIndex(zSTRING(func[i]));
            if (idx > 0) {
                parser->CallFunc(idx);
                gab++;
            }
        }

        const char* var[] = { "TEMPPLAYERISSICK", "PLAYERISSICK" };
        for (int i = 0; i < 2; i++) {
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(var[i]))) {
                int null = 0;
                s->SetValue(null, 0);
                gab++;
            }
        }

        const char* ext[] = { "STOPPLAYERBLEEDING", "RX_CLEARALLDOTS" };
        for (int i = 0; i < 2; i++) {
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(ext[i]))) {
                if (s->type == zPAR_TYPE_FUNC && s->single_intdata) {
                    ((CoopParserExternal2)s->single_intdata)();
                    gab++;
                }
            }
        }

        parser->SetInstance(zSTRING("SELF"), alt);

        // u303 (NB42, P446): Todes-Merker der Mod. Solange HEROISDEAD steht, setzt B_GETTIME das Leben jede Sekunde auf 0; das Skript selbst loescht ihn nie.
        // HERDIED laesst Bild und Ton des naechsten Todes aus
        int tot = 0;
        const char* merker[] = { "HEROISDEAD", "HERDIED" };
        for (int i = 0; i < 2; i++) {
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(merker[i]))) {
                int v = 0;
                s->GetValue(v, 0);
                if (v) {
                    tot++;
                    v = 0;
                    s->SetValue(v, 0);
                }
            }
        }

        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10))
            OthelloCompatLog("New Balance: nach dem Aufhelfen aufgeraeumt - %d von 7 Dingen vorhanden (Gift, Fluch, Schwaeche, "
                "Krankheitswerte, Blutung, Runen) (u299 NB15), %d Todes-Merker geloescht (P446)", gab, tot);
    }

    bool CoopCallNpcExternal(const char* ext, oCNpc* npc, zSTRING* s, const int* ints, int nInts);   // CoopDialogSync.cpp

    // u300 (P418, Bossprobe 25.12.2026, C0000005 in UNION_ABI+0x31772D): Nach einem Kampf setzt die Mod verletzte NPCs auf eine Heil-Liste
    // (RX_RestoreNpcHealthSlow) und heilt sie, sobald der Held weit weg ist. Wird so ein NPC geloescht, blieb sein Zeiger darauf stehen, der naechste
    // Durchgang griff ins Leere. Verlaesst er die Welt endgueltig (Hooks.cpp, oCWorld::RemoveVob), vorher von der Liste nehmen
    void CoopNbNpcGeht(oCNpc* npc) {
        // auch Tote und voll Geheilte: bis zum naechsten Durchgang der Mod stehen sie noch auf der Liste. Wer nicht darauf steht, wird nur gesucht
        if (!CoopNbActive() || !npc || npc == player || IsLoadingLevel || !parser)
            return;
        CoopCallNpcExternal("RX_RESTORENPCHEALTHSTOP", npc, NULL, NULL, 0);
    }

    // u299 (NB13): SYNC_NB (PacketProcessor.cpp) - Einfrieren/Betaeuben des Partners auf diesem PC ausloesen
    void CoopNbWirkungEmpfangen(json& e, const std::string& id) {
        if (!CoopNbActive() || !CoopPlayerInMyWorld(id))
            return;
        if (!e.contains("op") || !e["op"].is_string() || e["op"].get<std::string>() != "wirkung")
            return;
        if (!e.contains("ziel") || !e["ziel"].is_string())
            return;
        if (!e.contains("art") || !e["art"].is_number_integer() || !e.contains("ms") || !e["ms"].is_number_integer())
            return;
        const int art = e["art"].get<int>();
        const int ms = e["ms"].get<int>();
        if ((art != 1 && art != 2) || ms < 1 || ms > 600000)
            return;
        const std::string ziel = e["ziel"].get<std::string>();
        auto it = UniqueNameToNpcList.find(string(ziel.c_str()));
        oCNpc* npc = it != UniqueNameToNpcList.end() ? it->second : NULL;
        if (!npc || npc->IsDead())
            return;

        // Die Mod meldet die Wirkung nicht zurueck (NB_IsNextEffectBlocked)
        const bool alt = CoopNbEffectBlocked;
        CoopNbEffectBlocked = true;
        if (art == 1 && CoopNbExternSendFreeze)
            CoopNbExternSendFreeze(npc, ms);
        else if (art == 2 && CoopNbExternSendStun)
            CoopNbExternSendStun(npc, ms);
        CoopNbEffectBlocked = alt;

        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10))
            OthelloCompatLog("[%lld s, %s] New Balance: %s meldet %s von %s (%d ms)", DiagSeconds(), DiagRole(), id.c_str(),
                art == 1 ? "Einfrieren" : "Betaeuben", ziel.c_str(), ms);
    }

#else
    // u299 (NB11): New Balance ist eine Mod von Gothic 2 - in der anderen Engine gibt es keine Rueckrufe der Mod
    bool CoopNbCallbackForeign() {
        return false;
    }

    // u299 (NB12): ohne New Balance ist die Bruecke nie angemeldet
    bool CoopNbActive() {
        return false;
    }

    // u299 (NB12): ohne New Balance gibt es keine SNC-Uebung der Mod
    void CoopNbReplay(bool) {}

    // u299 (NB13): ohne New Balance gibt es keine Einfrieren/Betaeuben-Pakete
    void CoopNbWirkungEmpfangen(json&, const std::string&) {}

    // u299 (NB14): ohne New Balance gibt es keine fremden Beschwoerungen
    void CoopNbSummonFremd(bool) {}

    // u299 (NB15): ohne New Balance gibt es nichts nach dem Aufhelfen aufzuraeumen
    void CoopNbNachAufhelfen() {}

    // u300 (P418): ohne New Balance gibt es keine Heil-Liste der Mod
    void CoopNbNpcGeht(oCNpc*) {}

#endif

    // u299 (NB1): einmal je Start (CoopModsInit) - Bruecke zur Mod-DLL und die Partnerfigur
    void CoopModNewBalanceInit() {
#if ENGINE == Engine_G2A
        CoopNbBruecke();
        CoopNbRueckrufeLesen();   // u299 (NB11)
        CoopNbRueckrufHaken();   // u299 (NB11): Skript-Rueckrufe der Mod - Weltfunktionen nur dort, wo der Gegner gerechnet wird
        CoopNbWesenHaken();   // u299 (NB14): Wesen der Mod ausserhalb des Skript-Externs melden
        // Die Skripte der Mod behandeln PC_HEROMUL wie einen Spieler - die Figur des Mitspielers entsteht aus dieser Instanz
        if (parser && parser->GetIndex(zSTRING("PC_HEROMUL")) > 0) {
            FriendInstanceId = "pc_heromul";
            OthelloCompatLog("New Balance: der Parser kennt PC_HEROMUL - die Partnerfigur entsteht daraus, FriendInstanceId ist "
                "pc_heromul");
        }
        else {
            OthelloCompatLog("New Balance: der Parser kennt PC_HEROMUL nicht (oder ist noch nicht geladen) - FriendInstanceId bleibt "
                "%s, die Figur des Mitspielers entsteht nicht aus PC_HEROMUL", FriendInstanceId.ToChar());
        }
        OthelloCompatLog("Mod-Profil New Balance: Fundament %s - Bruecke an UNION_ABI.DLL %s, Partnerfigur %s", COOP_FASSUNG,
            CoopNbActive() ? "angemeldet (Extern_SetMultActive 1, 15)" : CoopNbFremd ? "aus (offizielles Coop-Plugin der Mod laeuft mit)"
                : "aus",
            FriendInstanceId.ToChar());
        // Das offizielle Coop-Plugin der Mod: genau einmal melden
        static bool gewarnt = false;
        if (CoopNbFremd && !gewarnt) {
            gewarnt = true;
            MessageBoxA(NULL, CoopTr("Das offizielle Coop-Plugin von New Balance (NB_COOP.DLL) ist noch aktiv - zusammen mit dem Coop "
                "funktioniert das Spiel nicht. Bitte das Spiel beenden und die Datei Data\\NB_CooperativePlugin.vdf in "
                "NB_CooperativePlugin.vdf.aus umbenennen.",
                "The official co-op plugin of New Balance (NB_COOP.DLL) is still active - together with the co-op the game does not "
                "work. Please quit the game and rename the file Data\\NB_CooperativePlugin.vdf to NB_CooperativePlugin.vdf.aus."),
                "GothicCoop", MB_OK | MB_ICONWARNING | MB_TOPMOST);
        }
#else
        // New Balance ist eine Mod von Gothic 2 - im Spiel von Gothic 1 gibt es davon nichts zu tun
        OthelloCompatLog("Mod-Profil New Balance: New Balance ist eine Mod von Gothic 2, hier laeuft nur das Fundament %s", COOP_FASSUNG);
#endif
    }

    // u299 (NB5): Daten des Profils im Format der Profil-Datei (Mods\CoopModProfile.h) - alle Teile aus
    // Mods\ModNewBalanceProfil.h, beim ersten Aufruf ohne Trennzeichen zusammengefuegt, danach derselbe Text
    const char* CoopModNewBalanceProfile() {
        static std::string profil;
        if (profil.empty()) {
            for (int i = 0; CoopModNewBalanceTeile[i]; i++)
                profil += CoopModNewBalanceTeile[i];
            if (profil.empty())
                OthelloCompatLog("New Balance: Profil-Teile sind leer - das Profil bleibt leer");
        }
        return profil.c_str();
    }

} // namespace GOTHIC_ENGINE
