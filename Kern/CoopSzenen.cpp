// u303 (NB40): Szenen aus Tagesablaeufen - was ein Merker nur einmal zulaesst, macht der schnellere PC fuer beide (docs\COOP-FIXES.md, P444)

namespace GOTHIC_ENGINE {

    // Der Client spielt die Tagesablaeufe der Welt-NPCs mit. Neue Gegner, Gegenstaende und Ausloeser daraus sind bei ihm wirkungslos, denn der Host spielt
    // denselben Ablauf (P231, CoopDialogSync.cpp). Szenen merken sich aber, was schon war:
    //     if (FIRSTWAVEMONSTERSTART == FALSE) { Wld_InsertNpc(...); FIRSTWAVEMONSTERSTART = TRUE; }
    // War der Client schneller, setzte er nichts ein, doch sein Merker kam ueber den Story-Abgleich zum Host - und der uebersprang den Block. Die Welle kam
    // nie, das Ritual der Wassermagier (New Balance) blieb fuer immer stehen. Jetzt erkennt der Client am Skript-Code, dass so ein Aufruf in einem Block mit
    // Merker steht, und bittet den Host darum; die Merker gehen gleich mit. Stehen sie beim Host schon, lief der Block dort bereits, und die Anfrage
    // entfaellt. Aufrufe ohne Merker (gewuerfelte Gegner) bleiben beim Host. Allgemein (G1/G2)
    struct EinmalMerker {
        int platz;   // in DlgIntSlots
        int wert;    // den der Block setzt
    };

    struct EinmalBefehl {
        int pos;
        unsigned char op;
        int arg, feld;
    };

    static std::map<int, std::vector<EinmalMerker>> EinmalStellen;   // Stelle des Aufrufs im Skript-Code -> Merker seines Blocks
    static std::vector<int> EinmalAnfang;                            // Anfaenge aller Funktionen
    static int EinmalSymZahl = -1;
    int CoopTestEinmalJa = 0, CoopTestEinmalNein = 0;                // Coop-Test: angenommene und entfallene Anfragen

    static bool EinmalSetzt(unsigned char op) { return op == 9 || (op >= 19 && op <= 22); }

    // Befehle der Funktion, in der diese Stelle liegt
    static std::vector<EinmalBefehl> EinmalLesen(int ruf) {
        std::vector<EinmalBefehl> b;
        const unsigned char* code = parser->stack.stack;
        const auto e = std::upper_bound(EinmalAnfang.begin(), EinmalAnfang.end(), ruf);
        if (e == EinmalAnfang.begin())
            return b;
        const int bis = e == EinmalAnfang.end() ? parser->stack.stacksize : *e;
        for (int q = *(e - 1); q < bis;) {
            const unsigned char op = code[q];
            const bool lang = op == 61 || op == 62 || op == 64 || op == 65 || op == 67 || op == 75 || op == 76 || op == 80 || op == 245;
            const int len = op == 245 ? 6 : lang ? 5 : 1;
            if (q + len > bis)
                break;
            b.push_back({ q, op, lang ? *(const int*)(code + q + 1) : 0, op == 245 ? code[q + 5] : 0 });
            q += len;
        }
        return b;
    }

    // Feste Zahl: 1 oder eine Konstante wie TRUE
    static bool EinmalZahl(const EinmalBefehl& x, int& wert) {
        if (x.op == 64) {
            wert = x.arg;
            return true;
        }
        zCPar_Symbol* s = x.op == 65 && x.arg >= 0 && x.arg < parser->symtab.table.GetNum() ? parser->symtab.table[x.arg] : NULL;
        if (!s || s->type != zPAR_TYPE_INT || !(s->flags & zPAR_FLAG_CONST))
            return false;
        s->GetValue(wert, 0);
        return true;
    }

    // Merker eines Aufrufs: gemeinsame Ganzzahlen, die eine Bedingung um ihn herum liest und die auf seinem Weg auf eine feste Zahl gesetzt werden. Was die
    // Funktion irgendwo zaehlt oder berechnet, ist kein Merker
    static std::vector<EinmalMerker> EinmalSuchen(int ruf) {
        std::vector<EinmalMerker> out;
        const std::vector<EinmalBefehl> b = EinmalLesen(ruf);
        const int n = (int)b.size(), cnt = parser->symtab.table.GetNum();
        auto wo = [&](int pos) {
            return (int)(std::lower_bound(b.begin(), b.end(), pos, [](const EinmalBefehl& x, int p) { return x.pos < p; }) - b.begin());
        };
        const int hier = wo(ruf);
        struct Zweig { int von, bis, wenn; };   // Befehle von bis ausschliesslich bis, wenn = JUMPF der Bedingung
        std::vector<Zweig> zweige;
        for (int i = 1; i < n; i++) {
            if (b[i].op != 76 || b[i].arg <= b[i].pos)
                continue;
            const int z = wo(b[i].arg);
            zweige.push_back({ i + 1, z, i });
            if (z > i + 1 && b[z - 1].op == 75 && b[z - 1].arg > b[i].arg)   // Sonst-Zweig
                zweige.push_back({ z, wo(b[z - 1].arg), i });
        }
        auto drin = [](const Zweig& z, int k) { return k >= z.von && k < z.bis; };
        for (const Zweig& z : zweige) {
            if (!drin(z, hier))
                continue;
            for (int i = z.wenn - 1; i >= 0 && !EinmalSetzt(b[i].op) && b[i].op != 60 && !(b[i].op >= 70 && b[i].op <= 76); i--) {
                if ((b[i].op != 65 && b[i].op != 245) || b[i].arg < 0 || b[i].arg >= cnt)
                    continue;
                const auto platz = DlgSlotIndex.find(std::make_pair(parser->symtab.table[b[i].arg], b[i].feld));
                if (platz == DlgSlotIndex.end())
                    continue;
                int zahl = 0, wert = 0;
                bool gut = true;
                for (int k = 2; k < n && gut; k++) {
                    if (!EinmalSetzt(b[k].op) || (b[k - 1].op != 65 && b[k - 1].op != 245) || b[k - 1].arg != b[i].arg || b[k - 1].feld != b[i].feld)
                        continue;
                    int w = 0;
                    gut = b[k].op == 9 && EinmalZahl(b[k - 2], w);
                    if (std::any_of(zweige.begin(), zweige.end(), [&](const Zweig& y) { return drin(y, k) && !drin(y, hier); }) || !drin(z, k))
                        continue;   // liegt nicht auf dem Weg des Aufrufs
                    gut = gut && (!zahl || w == wert);
                    zahl++;
                    wert = w;
                }
                if (gut && zahl && std::none_of(out.begin(), out.end(), [&](const EinmalMerker& m) { return m.platz == platz->second; }))
                    out.push_back({ platz->second, wert });
            }
        }
        return out;
    }

    // Anfaenge aller Funktionen lesen, neu nur bei einem anderen Skript
    static void EinmalBereit() {
        if (EinmalSymZahl == parser->symtab.table.GetNum())
            return;
        EinmalSymZahl = parser->symtab.table.GetNum();
        EinmalStellen.clear();
        EinmalAnfang.clear();
        for (int i = 0; i < EinmalSymZahl; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (s && !(s->flags & (zPAR_FLAG_EXTERNAL | zPAR_FLAG_CLASSVAR)) && s->single_intdata >= 0 && s->single_intdata < parser->stack.stacksize &&
                (s->type == zPAR_TYPE_FUNC || s->type == zPAR_TYPE_PROTOTYPE || s->type == zPAR_TYPE_INSTANCE))
                EinmalAnfang.push_back(s->single_intdata);
        }
        std::sort(EinmalAnfang.begin(), EinmalAnfang.end());
    }

    // Merker des laufenden Aufrufs einer Welt-Funktion: [Name, Feld, Wert] je Merker; leer, wenn ihn keiner bewacht
    json CoopEinmalMerker() {
        json j = json::array();
        if (!parser || !parser->stack.stack)
            return j;
        DlgBuildIntSlots();
        EinmalBereit();
        const int ruf = (int)(parser->stack.stackptr - parser->stack.stack) - 5;   // die Lesestelle steht schon hinter dem Aufruf
        if (ruf < 0 || ruf + 5 > parser->stack.stacksize || parser->stack.stack[ruf] != 62)
            return j;
        auto it = EinmalStellen.find(ruf);
        if (it == EinmalStellen.end())
            it = EinmalStellen.insert(std::make_pair(ruf, EinmalSuchen(ruf))).first;
        for (const EinmalMerker& m : it->second) {
            zCPar_Symbol* s = DlgIntSlots[m.platz].sym;
            if (StoryIgnored(s->name.ToChar()) || DlgGuildVars.count(s) || (m.platz < (int)StoryNoisy.size() && StoryNoisy[m.platz]))
                continue;   // diesen Wert gleicht der Coop nicht ab
            j.push_back({ s->name.ToChar(), DlgIntSlots[m.platz].idx, m.wert });
        }
        return j;
    }

    // Host: Anfrage mit Merkern. false, wenn hier schon alle stehen - der Block lief hier bereits. Sonst gelten sie ab jetzt auch hier, der eigene Ablauf
    // ueberspringt den Block. Mehrere Anfragen eines Blocks (vier Zombies einer Welle) haben denselben "lauf"
    bool CoopEinmalAnnehmen(const json& e, const std::string& by) {
        static std::map<std::string, std::pair<int, bool>> letzter;   // Absender -> Lauf, angenommen
        const int lauf = e.contains("lauf") && e["lauf"].is_number_integer() ? e["lauf"].get<int>() : 0;
        const auto l = letzter.find(by);
        if (l != letzter.end() && l->second.first == lauf)
            return l->second.second;
        DlgBuildIntSlots();
        bool bekannt = false, neu = false;
        std::string namen;
        for (const json& m : e["mk"]) {
            if (!m.is_array() || m.size() != 3 || !m[0].is_string() || !m[1].is_number_integer() || !m[2].is_number_integer())
                continue;
            zCPar_Symbol* s = parser ? parser->GetSymbol(zSTRING(m[0].get<std::string>().c_str())) : NULL;
            const int feld = m[1].get<int>(), wert = m[2].get<int>();
            if (!s || !DlgSlotIndex.count(std::make_pair(s, feld)))
                continue;
            bekannt = true;
            namen += (namen.empty() ? "" : ", ") + m[0].get<std::string>();
            int w = 0;
            s->GetValue(w, feld);
            if (w == wert)
                continue;
            s->SetValue(wert, feld);   // der Story-Abgleich schickt es weiter
            neu = true;
        }
        const bool ja = neu || !bekannt;
        letzter[by] = std::make_pair(lauf, ja);
        (ja ? CoopTestEinmalJa : CoopTestEinmalNein)++;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            DialogLog("Host-Ereignis: Anfrage von %s aus einer Szene, Merker %s - %s (P444)", by.c_str(), namen.c_str(),
                ja ? "gilt jetzt auch hier" : "steht hier schon, nicht noch einmal");
        return ja;
    }
}
