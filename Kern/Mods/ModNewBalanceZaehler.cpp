// u303 (NB39): New Balance - Zaehler aus Todesskripten zaehlen jeden Tod auf jedem PC genau einmal (docs\COOP-FIXES.md, P443)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // Stirbt ein NPC, laufen ZS_DEAD und die Rueckrufe AI_ONDEAD_* der Mod auf beiden PCs und zaehlen besiegte Gegner (RX_WC_ENEMYCOUNT += 1). Den Stand
    // schickte ausserdem der Story-Abgleich als festen Wert, einmal je Sekunde. Kam er vor dem Tod selbst an, zaehlte der Empfaenger denselben Tod doppelt;
    // toeteten beide Helden weit voneinander in derselben Sekunde, ging einer verloren; und nach vielen Toden in kurzer Zeit galt der Zaehler als
    // "aendert sich staendig" und wurde gar nicht mehr abgeglichen. Jetzt meldet jeder PC, welcher Tod welchen Zaehler um wie viel aendert. Gezaehlt wird er
    // auf jedem PC genau einmal: durch das eigene Skript oder, solange das nicht lief, durch die Meldung
    struct TodZaehlung {
        std::string wer;   // NPC|Skript
        int nr;            // in TodPlaetze
        int d;
        long long ms;
        bool kommt;        // TodVorweg: der NPC lebt hier noch, sein Todesskript folgt gleich
        bool raus;         // TodVorweg: waehrend eines Todesskripts nicht im Wert enthalten
    };

    struct TodRahmen {
        std::string wer;
        std::vector<int> vor;   // Werte vor dem Skript, Reihenfolge wie TodPlaetze
    };

    static std::vector<TodZaehlung> TodHier;     // das eigene Skript hat gezaehlt, die Meldung des Mitspielers steht aus
    static std::vector<TodZaehlung> TodVorweg;   // nach der Meldung gezaehlt, das eigene Skript steht aus
    static std::vector<TodRahmen> TodStapel;     // laufende Todesskripte - der Tod eines Bosses kann weitere ausloesen
    static std::set<int> TodSkripte;
    static std::vector<int> TodPlaetze;          // die Zaehler: Plaetze in DlgIntSlots
    static int TodSymZahl = -1;

    void CoopNbTodVergessen() {   // nach jedem Laden sind Werte und NPCs andere
        TodHier.clear();
        TodVorweg.clear();
        TodStapel.clear();
    }

    static int TodWert(int nr) {
        int w = 0;
        DlgIntSlots[TodPlaetze[nr]].sym->GetValue(w, 0);
        return w;
    }

    static void TodDazu(int nr, int d) {
        DlgIntSlots[TodPlaetze[nr]].sym->SetValue(TodWert(nr) + d, 0);
    }

    // Nach einer Minute kommt das Gegenstueck nicht mehr (der NPC war beim anderen nicht in der Welt). Nie waehrend eines Skripts: TodBeenden zaehlt nach
    static void TodAufraeumen() {
        const long long alt = GetCurrentMs() - 60000;
        for (std::vector<TodZaehlung>* l : { &TodHier, &TodVorweg })
            l->erase(std::remove_if(l->begin(), l->end(), [&](const TodZaehlung& x) { return x.ms < alt; }), l->end());
    }

    // Werte aus Gildengespraechen gelten je Held, einzelne schliesst die json aus - wie im Story-Abgleich
    static bool TodGilt(int nr) {
        zCPar_Symbol* s = DlgIntSlots[TodPlaetze[nr]].sym;
        return !DlgGuildVars.count(s) && !StoryIgnored(s->name.ToChar());
    }

    static bool TodStreichen(std::vector<TodZaehlung>& liste, const std::string& wer, int nr) {
        for (size_t i = 0; i < liste.size(); i++)
            if (liste[i].nr == nr && liste[i].wer == wer) {
                liste.erase(liste.begin() + i);
                return true;
            }
        return false;
    }

    // Alle Zaehler mit festem Schritt (V += 1, V = V + 1) in ZS_DEAD, AI_ONDEAD_* und allem, was sie aufrufen. Heldenwerte stehen nicht in DlgSlotIndex
    static bool TodLesen() {
        DlgBuildIntSlots();
        if (TodSymZahl == DlgIntSymCount)
            return !TodPlaetze.empty();
        TodSymZahl = DlgIntSymCount;
        CoopNbTodVergessen();
        TodSkripte.clear();
        TodPlaetze.clear();
        const int size = parser->stack.stacksize, cnt = parser->symtab.table.GetNum();
        std::vector<int> anfang, offen;
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || (s->flags & (zPAR_FLAG_EXTERNAL | zPAR_FLAG_CLASSVAR)) || s->single_intdata < 0 || s->single_intdata >= size ||
                (s->type != zPAR_TYPE_FUNC && s->type != zPAR_TYPE_PROTOTYPE && s->type != zPAR_TYPE_INSTANCE))
                continue;
            anfang.push_back(s->single_intdata);
            if (s->type == zPAR_TYPE_FUNC && (!strcmp(s->name.ToChar(), "ZS_DEAD") || !strncmp(s->name.ToChar(), "AI_ONDEAD_", 10))) {
                TodSkripte.insert(i);
                offen.push_back(s->single_intdata);
            }
        }
        std::sort(anfang.begin(), anfang.end());
        std::set<int> da(offen.begin(), offen.end()), plaetze;
        while (!offen.empty()) {
            const int von = offen.back();
            offen.pop_back();
            const auto e = std::upper_bound(anfang.begin(), anfang.end(), von);
            const std::vector<GwBefehl> b = GwLesen(von, e == anfang.end() ? size : *e);
            for (size_t i = 0; i < b.size(); i++) {
                if (b[i].op == 61 && da.insert(b[i].arg).second)
                    offen.push_back(b[i].arg);
                const bool kurz = i >= 2 && (b[i].op == 19 || b[i].op == 20) && b[i - 1].op == 65 && b[i - 2].op == 64;
                const bool lang = i >= 4 && b[i].op == 9 && b[i - 1].op == 65 && b[i - 2].op <= 1 &&
                    ((b[i - 3].op == 65 && b[i - 3].arg == b[i - 1].arg && b[i - 4].op == 64) ||
                        (b[i - 4].op == 65 && b[i - 4].arg == b[i - 1].arg && b[i - 3].op == 64));
                if ((!kurz && !lang) || b[i - 1].arg < 0 || b[i - 1].arg >= cnt)
                    continue;
                const auto p = DlgSlotIndex.find(std::make_pair(parser->symtab.table[b[i - 1].arg], 0));
                if (p != DlgSlotIndex.end())
                    plaetze.insert(p->second);
            }
        }
        TodPlaetze.assign(plaetze.begin(), plaetze.end());
        OthelloCompatLog("New Balance: %d Zaehler in %d Todesskripten - jeder Tod zaehlt auf jedem PC genau einmal (P443)", (int)TodPlaetze.size(),
            (int)TodSkripte.size());
        return !TodPlaetze.empty();
    }

    // Der Vergleichsstand des Story-Abgleichs rueckt mit - er schickt diese Aenderung nicht noch einmal
    static void TodStand(int nr, int d) {
        if ((StoryReady || StoryLevelChange) && TodPlaetze[nr] < (int)StoryBaseInts.size())
            StoryBaseInts[TodPlaetze[nr]] += d;
    }

    static void TodMelden(const std::string& wer, int nr, int d) {
        const char* name = DlgIntSlots[TodPlaetze[nr]].sym->name.ToChar();
        if (TodStreichen(TodVorweg, wer, nr)) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                OthelloCompatLog("[%lld s, %s] New Balance: %s zaehlt %s nicht doppelt, die Meldung des Mitspielers war schneller (P443)", DiagSeconds(),
                    DiagRole(), name, wer.c_str());
            return;
        }
        if (!TodGilt(nr))
            return;
        TodHier.push_back({ wer, nr, d, GetCurrentMs(), false, false });
        TodStand(nr, d);
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "tod";
        j["q"] = wer;
        j["v"] = std::string(name);
        j["n"] = d;
        ReadyToSendJsons.enqueue(j);
    }

    // Vor dem Skript geht zurueck, was nach einer Meldung schon gezaehlt ist: dieser Tod und alle, deren Skript hier noch folgt. So trifft eine Abfrage im
    // Skript (if (N >= 5)) beim richtigen Tod zu. Ferne Tode, deren Skript hier nie laeuft, zaehlen dabei mit
    static void TodBeginnen(const std::string& wer) {
        const bool aussen = TodStapel.empty();
        if (aussen)
            TodAufraeumen();
        for (TodZaehlung& x : TodVorweg)
            if (!x.raus && (x.wer == wer || (aussen && x.kommt && x.ms > GetCurrentMs() - 10000))) {
                x.raus = true;
                TodDazu(x.nr, -x.d);
                for (TodRahmen& r : TodStapel)
                    r.vor[x.nr] -= x.d;
            }
        TodRahmen r;
        r.wer = wer;
        for (int i = 0; i < (int)TodPlaetze.size(); i++)
            r.vor.push_back(TodWert(i));
        TodStapel.push_back(r);
    }

    static void TodBeenden() {
        if (TodStapel.empty())   // im Skript wurde geladen
            return;
        const TodRahmen r = TodStapel.back();
        TodStapel.pop_back();
        for (int i = 0; i < (int)TodPlaetze.size(); i++) {
            const int d = TodWert(i) - r.vor[i];
            if (!d)
                continue;
            for (TodRahmen& x : TodStapel)   // gehoert zu diesem Tod, nicht zu dem, der ihn ausgeloest hat
                x.vor[i] += d;
            if (!r.wer.empty())   // ohne gemeinsamen Namen bleibt es beim Story-Abgleich
                TodMelden(r.wer, i, d);
        }
        if (TodStapel.empty())
            for (TodZaehlung& x : TodVorweg)
                if (x.raus) {
                    x.raus = false;
                    TodDazu(x.nr, x.d);
                }
    }

    // Um jeden Skriptaufruf (Haken auf zCParser::CallFunc, ModNewBalance.cpp). Im eigenen Gespraech geht die Aenderung mit dessen Ergebnis hinaus
    bool CoopNbTodVor(int index) {
        if (index <= 0 || !parser || !CoopNbActive() || (TodSymZahl == parser->symtab.table.GetNum() && !TodSkripte.count(index)) || !DialogSyncAktiv() ||
            CoopWpIsWorld() || !CoopRuleQuests() || DlgInvDepth > 0 || !TodLesen() || !TodSkripte.count(index))
            return false;
        zCPar_Symbol* self = parser->GetSymbol(zSTRING("SELF"));
        oCNpc* npc = self && self->type == zPAR_TYPE_INSTANCE ? (oCNpc*)self->offset : NULL;
        const std::string name = npc ? DialogNpcName(npc) : std::string();
        TodBeginnen(name.empty() ? name : name + "|" + parser->GetSymbol(index)->name.ToChar());
        return true;
    }

    void CoopNbTodNach() {
        TodBeenden();
    }

    void CoopNbTodEmpfangen(const json& e, const std::string&) {   // SYNC_NB (PacketProcessor.cpp)
        if (!CoopNbActive() || !parser || CoopWpIsWorld() || !CoopRuleQuests() || !e.contains("op") || !e["op"].is_string() ||
            e["op"].get<std::string>() != "tod" || !e.contains("q") || !e["q"].is_string() || !e.contains("v") || !e["v"].is_string() ||
            !e.contains("n") || !e["n"].is_number_integer() || !TodLesen())
            return;
        const std::string wer = e["q"].get<std::string>(), name = e["v"].get<std::string>();
        int d = e["n"].get<int>();
        const auto f = DlgSlotIndex.find(std::make_pair(parser->GetSymbol(zSTRING(name.c_str())), 0));
        const auto p = f == DlgSlotIndex.end() ? TodPlaetze.end() : std::find(TodPlaetze.begin(), TodPlaetze.end(), f->second);
        if (d == 0 || abs(d) > 1000 || p == TodPlaetze.end())
            return;
        const int nr = (int)(p - TodPlaetze.begin());
        if (!TodGilt(nr))
            return;
        TodAufraeumen();
        if (TodStreichen(TodHier, wer, nr))   // beide haben denselben Tod selbst gezaehlt
            return;
        if (d < 0 && TodWert(nr) >= 0)   // Restzaehler: hier schon weiter unten als beim Mitspieler
            d = max(d, -TodWert(nr));
        TodDazu(nr, d);
        TodStand(nr, d);
        oCNpc* npc = DialogNpcByName(wer.substr(0, wer.find('|')));
        TodVorweg.push_back({ wer, nr, d, GetCurrentMs(), npc && !npc->IsDead() && FarActiveInWorld(npc), false });
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] New Balance: %s %+d nach Meldung des Mitspielers (%s), jetzt %d (P443)", DiagSeconds(), DiagRole(), name.c_str(), d,
                wer.c_str(), TodWert(nr));
    }

    // Coop-Test: ein gedachter Tod erhoeht den Zaehler der Westkueste, je Name nur einmal. Leerer Name: nur lesen
    int CoopNbTodProbe(const std::string& wer) {
        static std::set<std::string> gewesen;
        zCPar_Symbol* s = parser && CoopNbActive() ? parser->GetSymbol(zSTRING("RX_WC_ENEMYCOUNT")) : NULL;
        int w = -1000;
        if (!s || !TodLesen())
            return w;
        if (!wer.empty() && gewesen.insert(wer).second) {
            TodBeginnen(wer);
            s->GetValue(w, 0);
            s->SetValue(w + 1, 0);
            TodBeenden();
        }
        s->GetValue(w, 0);
        return w;
    }

    void CoopNbTodProbeEnde(int w) {
        if (zCPar_Symbol* s = parser && CoopNbActive() ? parser->GetSymbol(zSTRING("RX_WC_ENEMYCOUNT")) : NULL)
            s->SetValue(w, 0);
    }

#else
    // u303 (NB39): New Balance ist eine Mod von Gothic 2
    void CoopNbTodEmpfangen(const json&, const std::string&) {}

    int CoopNbTodProbe(const std::string&) {
        return -1000;
    }

    void CoopNbTodProbeEnde(int) {}
#endif
}
