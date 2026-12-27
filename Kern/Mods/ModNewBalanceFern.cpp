// u303 (NB41): New Balance - Regeln "zu weit weg" gelten erst, wenn kein Held mehr in der Naehe ist (docs\COOP-FIXES.md, P445)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // Einige Skripte der Mod messen jede Sekunde, wie weit der Held von einem Ort weg ist: Wer vor Silver davonlaeuft, hat den Faustkampf verloren und sein
    // Gold dazu, wer die Arena verlaesst, den Arenakampf, und wer Kratuks Kreis verlaesst, verliert je Takt 500 Leben. Das laeuft auf jedem PC mit dem
    // eigenen Helden: War der Mitspieler woanders in derselben Welt, brach sein PC den Kampf des anderen sofort ab oder strafte den eigenen Helden. An
    // diesen Stellen gilt jetzt der Abstand des Helden, der am naechsten ist. Alle anderen Abstaende bleiben, wie sie sind: Was beginnt, wenn ein Held
    // kommt, und was verschwindet, wenn er geht, darf jeder der beiden ausloesen
    struct CoopNbFernRegel {
        const char* funktion;
        const char* ort;   // Wegpunkt; NULL: Abstand zu einem NPC (CoopExtNpcGetDistToNpc, CoopDialogSync.cpp)
        int grenze;
        bool einer;        // trifft nur den naechsten Helden, nicht beide
    };
    static const CoopNbFernRegel CoopNbFernRegeln[] = {
        { "RX_ADDONWORLD_LOOP", "ADW_PIRATECAMP_BEACH_28", 2000, false },   // Faustkampf gegen Silver verloren (bleibt der erste Eintrag)
        { "RX_ARENAFIGHT_LOOP", "WP_AL_448", 5000, false },                 // Arenakampf verloren
        { "ARENALOC_LOOP", NULL, 3000, false },                             // Weg mit Scar abgebrochen
        { "RX_NEWWORLD_LOOP", "NW_FARM3_PATH_04", 1300, true },             // Daemonenjaeger und Vampir greifen den Fluechtenden an
        { "HERO_POISONED", "WDS_LAVA_CASTLEYARD_09", 4000, false },         // die Skelettbrueder fangen von vorn an, oder der Held stirbt
        { "B_GETTIME", "KRATUK", 2000, false },                             // -500 Leben je Takt
        { "B_GETTIME", "LGR_TURM_01_01", 1000, false },                     // das Lagertor im Fort faellt zu
        { "B_GETTIME", "NW_CITY_KILLWAMBO_01", 2300, false },               // nur wer zusieht, darf spaeter zu den Moerdern
        { "ZS_DEAD", "NW_CITY_KILLWAMBO_01", 2300, false },
        { "RX_AW_ISLAND_LOOP", "AW_WP_151", 1500, false },                  // der Held laeuft von selbst zum Tor
        { "AI_ONTICK_AD_BOSS6", NULL, 3000, false },                        // -10 % Leben je Takt
    };
    static const int CoopNbFernZahl = sizeof(CoopNbFernRegeln) / sizeof(CoopNbFernRegeln[0]);
    static CoopNbFernRegel CoopNbFernTest = { "", "", 0, false };   // Coop-Test
    static std::vector<std::pair<int, int>> CoopNbFernStellen;      // Stelle des Aufrufs im Skript-Code, Nummer der Regel
    static int CoopNbFernSymZahl = -1, CoopNbFernTakt = -1, CoopNbFernTrank = 0, CoopNbFernTrankSym = 0;
    static int CoopTestFernTakte = 0;

    static const CoopNbFernRegel& CoopNbFernGib(int r) { return r < CoopNbFernZahl ? CoopNbFernRegeln[r] : CoopNbFernTest; }

    static unsigned char* CoopNbFernTrankCode = NULL;   // Skript-Code, in dem CoopNbFernVor die Stelle geaendert hat

    // Sucht die Aufrufe im Skript-Code: erst die Grenze, dann die beiden Angaben, der Aufruf, der Vergleich
    static void CoopNbFernSuchen() {
        CoopNbFernSymZahl = parser->symtab.table.GetNum();
        CoopNbFernStellen.clear();
        CoopNbFernTrank = 0;
        CoopNbFernTakt = parser->GetIndex(zSTRING("RX_MAIN_CYCLETRIGGER"));
        CoopNbFernTrankSym = parser->GetIndex(zSTRING("RESTOREHEALTH"));
        EinmalBereit();
        const int held = parser->GetIndex(zSTRING("HERO"));
        std::string fehlt;
        for (int r = 0; r < CoopNbFernZahl; r++) {
            const CoopNbFernRegel& regel = CoopNbFernRegeln[r];
            zCPar_Symbol* f = parser->GetSymbol(zSTRING(regel.funktion));
            const int ruf = parser->GetIndex(zSTRING(regel.ort ? "NPC_GETDISTTOWP" : "NPC_GETDISTTONPC"));
            std::vector<EinmalBefehl> b;
            if (f && f->type == zPAR_TYPE_FUNC && !(f->flags & zPAR_FLAG_EXTERNAL))
                b = EinmalLesen(f->single_intdata);
            int da = 0, trank = 0;
            for (size_t i = 0; i < b.size(); i++) {
                if (r == 0 && b[i].op == 65 && b[i].arg == CoopNbFernTrankSym) {
                    CoopNbFernTrank = b[i].pos;
                    trank++;
                }
                int grenze = 0;
                if (i < 3 || i + 1 >= b.size() || b[i].op != 62 || b[i].arg != ruf || !EinmalZahl(b[i - 3], grenze) || grenze != regel.grenze ||
                    (b[i - 2].arg != held && (regel.ort || b[i - 1].arg != held)))
                    continue;
                if (regel.ort) {
                    zCPar_Symbol* s = b[i - 1].arg >= 0 && b[i - 1].arg < CoopNbFernSymZahl ? parser->symtab.table[b[i - 1].arg] : NULL;
                    zSTRING ort;
                    if (!s || s->type != zPAR_TYPE_STRING)
                        continue;
                    s->GetValue(ort, 0);
                    if (strcmp(ort.ToChar(), regel.ort) != 0)
                        continue;
                }
                CoopNbFernStellen.push_back(std::make_pair(b[i].pos, r));
                da++;
            }
            if (r == 0 && trank != 1)
                CoopNbFernTrank = 0;
            if (da != 1)
                fehlt += std::string(fehlt.empty() ? "" : ", ") + regel.funktion + " " + (regel.ort ? regel.ort : "NPC") + " " + std::to_string(da) + "-mal";
        }
        OthelloCompatLog("New Balance: %d von %d Regeln \"zu weit weg\" im Skript gefunden, dort zaehlt der naechste Held (P445)%s%s", (int)CoopNbFernStellen.size(),
            CoopNbFernZahl, fehlt.empty() ? "" : " - nicht genau einmal: ", fehlt.c_str());
    }

    // Regel an der Stelle, die das Skript gerade ausfuehrt, sonst -1
    static int CoopNbFernHier() {
        if (PlayerNpcs.empty() || !player || !parser || zCParser::GetParser() != parser || !CoopNbActive())
            return -1;
        if (CoopNbFernSymZahl != parser->symtab.table.GetNum())
            CoopNbFernSuchen();
        const int stelle = (int)(parser->stack.stackptr - parser->stack.stack) - 5;   // die Lesestelle steht schon hinter dem Aufruf
        for (const auto& s : CoopNbFernStellen)
            if (s.first == stelle)
                return s.second;
        return -1;
    }

    // Der naechste Mitspieler in dieser Welt, wenn er naeher an diesem Ort steht als der eigene Held; sonst NULL
    static oCNpc* CoopNbFernNaeher(const char* ort, int& abstand) {
        zCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
        zCWaypoint* wp = w && w->wayNet ? w->wayNet->GetWaypoint(zSTRING(ort)) : NULL;
        if (!wp)
            return NULL;
        oCNpc* wer = NULL;
        float best = CoopDist(player->GetPositionWorld(), wp->GetPositionWorld());
        for (auto& f : PlayerNpcs) {
            oCNpc* fig = f.first;
            if (!fig || fig == player || fig->IsDead() || fig->homeWorld != player->homeWorld)
                continue;
            const float d = CoopDist(fig->GetPositionWorld(), wp->GetPositionWorld());
            if (d < best) {
                best = d;
                wer = fig;
            }
        }
        abstand = (int)best;
        return wer;
    }

    static CoopParserExternal2 OrigNpcGetDistToWp = NULL;

    static int __cdecl CoopExtNpcGetDistToWp() {
        const int nr = CoopNbFernHier();
        const int r = OrigNpcGetDistToWp ? OrigNpcGetDistToWp() : 0;
        if (nr < 0 || !CoopNbFernGib(nr).ort)
            return r;
        const CoopNbFernRegel& regel = CoopNbFernGib(nr);
        int eigen = 0, abstand = 0;
        parser->GetParameter(eigen);   // Ergebnis des Originals
        oCNpc* wer = CoopNbFernNaeher(regel.ort, abstand);
        if (!wer || abstand >= eigen) {
            parser->SetReturn(eigen);
            return r;
        }
        parser->SetReturn(regel.einer && abstand >= regel.grenze ? regel.grenze - 1 : abstand);
        static std::map<int, long long> gemeldet;
        if (eigen >= regel.grenze && (!gemeldet.count(nr) || CurrentMs > gemeldet[nr] + 60000)) {
            gemeldet[nr] = CurrentMs;
            OthelloCompatLog("[%lld s, %s] New Balance: %s, Abstand zu %s: der eigene Held ist %d m weg, %s nur %d m - die Regel gilt hier nicht (P445)",
                DiagSeconds(), DiagRole(), regel.funktion, regel.ort, eigen / 100, wer->GetObjectName().ToChar(), abstand / 100);
        }
        return r;
    }

    bool CoopNbFernNpc() {   // CoopExtNpcGetDistToNpc (CoopDialogSync.cpp): Regel mit dem Abstand zu einem NPC?
        const int nr = CoopNbFernHier();
        return nr >= 0 && !CoopNbFernGib(nr).ort;
    }

    // u303 (NB43, P447): Am Ausgang einer Arena steht ein Ausloeser, der den Kampf beendet - im Lost Valley gleich vor dem Tor, das sich bei Kampfbeginn
    // schliesst. Wer draussen wartete oder nachkam, beendete damit auf seinem PC den Kampf des Mitspielers: "Verlierer!", und der Gegner verschwand. In der Stadt
    // der Orks scheiterte so der Auftrag. Solange ein Mitspieler noch in der Arena steht, sieht das Skript des Ausloesers keinen Kampf
    struct CoopNbAusgang {
        const char* funktion;
        const char* merker;
        const char* ort;   // Mitte der Arena
        float weite;
    };
    static const CoopNbAusgang CoopNbAusgaenge[] = {
        { "RX_ARENA_EXIT_FUNC", "RX_ARENABATTLESTARTED", "WP_AL_448", 2450.f },       // das Tor steht 24 m vor der Mitte (bleibt der erste Eintrag)
        { "ORC_ARENA_EXIT_ORCCITY", "ARENAFIGHTCHECK", "ORC_CITY_ARENA_01", 2000.f },
        { "ON_TELEPORT_DOWN_ORCCITY", "ARENAFIGHTCHECK", "ORC_CITY_ARENA_01", 2000.f },   // danach teleportiert sie den Helden, das bleibt
    };
    static int CoopNbAusgangWert = 0;

    static zCWaypoint* CoopNbArenaMitte(const CoopNbAusgang& a) {
        zCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
        return w && w->wayNet ? w->wayNet->GetWaypoint(zSTRING(a.ort)) : NULL;
    }

    // Lebender Mitspieler in der Arena, der nicht selbst im Kasten des Ausloesers steht
    static oCNpc* CoopNbInArena(const CoopNbAusgang& a, zCVob* ausloeser) {
        zCWaypoint* wp = CoopNbArenaMitte(a);
        for (auto& f : PlayerNpcs) {
            oCNpc* fig = f.first;
            if (!wp || !fig || fig == player || fig->IsDead() || fig->homeWorld != player->homeWorld)
                continue;
            const zVEC3 p = fig->GetPositionWorld();
            if (CoopDist(p, wp->GetPositionWorld()) > a.weite)
                continue;
            bool draussen = ausloeser != NULL;
            for (int i = 0; draussen && i < 3; i++)
                draussen = p.n[i] >= ausloeser->bbox3D.mins.n[i] && p.n[i] <= ausloeser->bbox3D.maxs.n[i];
            if (!draussen)
                return fig;
        }
        return NULL;
    }

    static void CoopNbArenaHinweis() {
        static long long bis = 0;
        if (CurrentMs < bis)
            return;
        bis = CurrentMs + 60000;
        ChatLog(CoopTr("Dein Mitspieler k\xE4mpft in der Arena. Die Teleport-Rune bringt dich zu ihm.",
            "Your partner is fighting in the arena. The teleport rune takes you there."), zCOLOR(255, 200, 80, 255));
    }

    // Haken auf oCTriggerScript::TriggerTarget (CoopWorldSync.cpp). Rueckgabe: der Merker, der bis CoopNbAusgangNach auf 0 steht
    zCPar_Symbol* CoopNbAusgangVor(oCTriggerScript* ts) {
        if (!ts || !parser || !player || PlayerNpcs.empty() || !CoopNbActive())
            return NULL;
        for (const CoopNbAusgang& a : CoopNbAusgaenge) {
            if (_stricmp(ts->scriptFunc.ToChar(), a.funktion) != 0)
                continue;
            CoopNbAusgangWert = CoopNbWert(a.merker);
            oCNpc* wer = CoopNbAusgangWert ? CoopNbInArena(a, ts) : NULL;
            zCPar_Symbol* merker = wer ? parser->GetSymbol(zSTRING(a.merker)) : NULL;
            if (!merker)
                return NULL;
            int kein = 0;
            merker->SetValue(kein, 0);
            OthelloCompatLog("[%lld s, %s] New Balance: Ausgang der Arena (%s) beruehrt, %s steht noch in der Arena - der Kampf geht weiter (P447)", DiagSeconds(), DiagRole(),
                a.funktion, wer->GetObjectName().ToChar());
            CoopNbArenaHinweis();
            return merker;
        }
        return NULL;
    }

    void CoopNbAusgangNach(zCPar_Symbol* merker) {
        if (merker)
            merker->SetValue(CoopNbAusgangWert, 0);
    }

    // aus CoopNbPulse: Das Tor der Arena schliesst sich hinter dem ersten Helden - wer draussen steht, erfaehrt, wie er hineinkommt
    void CoopNbArenaPuls() {
        static bool kampf = false;
        if (!player || !parser || IsLoadingLevel)
            return;
        const bool jetzt = CoopNbWert("RX_ARENABATTLESTARTED") != 0;
        const CoopNbAusgang& a = CoopNbAusgaenge[0];
        if (jetzt && !kampf && CoopNbInArena(a, NULL) && CoopDist(player->GetPositionWorld(), CoopNbArenaMitte(a)->GetPositionWorld()) > a.weite)
            CoopNbArenaHinweis();
        kampf = jetzt;
    }

    // Heiltrank waehrend des Faustkampfs: RX_ADDONWORLD_LOOP liest den Merker des eigenen Helden und bricht den Kampf ab, "Du hast Traenke verwendet". Steht
    // der Mitspieler naeher an Silver, ist es sein Kampf: Die Schleife liest dann fuer diesen Takt 0 statt des Merkers
    bool CoopNbFernVor(int index) {   // Haken auf zCParser::CallFunc (ModNewBalance.cpp)
        if (index < 0 || !parser || !player || PlayerNpcs.empty() || !CoopNbActive())
            return false;
        if (CoopNbFernSymZahl != parser->symtab.table.GetNum())
            CoopNbFernSuchen();
        if (index != CoopNbFernTakt)
            return false;
        CoopTestFernTakte++;
        int abstand = 0;
        if (!CoopNbFernTrank || parser->stack.stack[CoopNbFernTrank] != 65 || !CoopNbWert("RXQ_PIRATEFIGHTSTART") ||
            !CoopNbFernNaeher(CoopNbFernRegeln[0].ort, abstand))
            return false;
        CoopNbFernTrankCode = parser->stack.stack;
        parser->stack.stack[CoopNbFernTrank] = 64;
        *(int*)(parser->stack.stack + CoopNbFernTrank + 1) = 0;
        return true;
    }

    void CoopNbFernNach() {
        if (!parser || parser->stack.stack != CoopNbFernTrankCode)
            return;
        parser->stack.stack[CoopNbFernTrank] = 65;
        *(int*)(parser->stack.stack + CoopNbFernTrank + 1) = CoopNbFernTrankSym;
    }

    void CoopNbFernInstall() {   // aus CoopNbWeltGeladen
        if (parser)
            HostEvInstallOne("NPC_GETDISTTOWP", OrigNpcGetDistToWp, &CoopExtNpcGetDistToWp);
    }

    // Coop-Test: eine Stelle im Testskript wie eine Regel behandeln (-1 = keine). Rueckgabe: ohne New Balance false
    bool CoopNbFernProbe(int stelle, const char* ort, int grenze) {
        if (!CoopNbActive() || !parser)
            return false;
        if (CoopNbFernSymZahl != parser->symtab.table.GetNum())
            CoopNbFernSuchen();
        CoopNbFernStellen.erase(std::remove_if(CoopNbFernStellen.begin(), CoopNbFernStellen.end(),
            [](const std::pair<int, int>& s) { return s.second >= CoopNbFernZahl; }), CoopNbFernStellen.end());
        if (stelle < 0)
            return true;
        CoopNbFernTest.ort = ort;
        CoopNbFernTest.grenze = grenze;
        CoopNbFernStellen.push_back(std::make_pair(stelle, CoopNbFernZahl));
        return true;
    }

    std::string CoopNbFernStand(bool& gut) {
        gut = (int)CoopNbFernStellen.size() == CoopNbFernZahl && CoopNbFernTrank && CoopTestFernTakte > 0;
        return std::to_string(CoopNbFernStellen.size()) + " von " + std::to_string(CoopNbFernZahl) + " Regeln gefunden, Heiltrank " +
            (CoopNbFernTrank ? "gefunden" : "FEHLT") + ", Takt der Mod " + std::to_string(CoopTestFernTakte) + "-mal gesehen";
    }

#else
    // u303 (NB41): New Balance ist eine Mod von Gothic 2
    zCPar_Symbol* CoopNbAusgangVor(oCTriggerScript*) { return NULL; }   // u303 (NB43)
    void CoopNbAusgangNach(zCPar_Symbol*) {}
    bool CoopNbFernNpc() { return false; }
    bool CoopNbFernProbe(int, const char*, int) { return false; }
    std::string CoopNbFernStand(bool& gut) {
        gut = false;
        return std::string();
    }
#endif

} // namespace GOTHIC_ENGINE
