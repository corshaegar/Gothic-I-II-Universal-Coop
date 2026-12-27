// u303 (NB38, P442): Welt-Inhalte fuer die Gilden beider Helden

namespace GOTHIC_ENGINE {

#if ENGINE >= Engine_G2

    // Beim Kapitelwechsel und beim ersten Betreten einer Welt legen Skriptfunktionen Gegner, Gegenstaende und Tagesablaeufe fuer
    // Gildenquests an, aber nur fuer die Gilde des Helden, auf dessen PC sie laufen (if (hero.guild == GIL_KDF) { Wld_InsertNpc ... }).
    // Danach steht ein gemeinsamer Merker, und der andere PC fuehrt die Funktion nicht mehr aus. Gehoert der Mitspieler einer anderen
    // Gilde an, fehlen ihm seine Aufgaben. Im normalen Gothic 2 sind das in Kapitel 4 bis zu 78 Figuren und 12 Gegenstaende.
    // Solange die Helden verschiedene Gilden haben, rechnen diese Abfragen im Skript-Code mit den Gilden aller verbundenen Helden:
    // Wo der Code hero.guild liest, steht dann die abgefragte Gilde selbst (Vergleich wahr) oder -1 (Vergleich falsch), und braucht
    // es Dann- und Sonst-Zweig, springt das Ende des Dann-Zweigs an den Anfang des Sonst-Zweigs. Geaendert wird nur der Code im
    // Speicher, und er wird zurueckgesetzt, sobald der Grund wegfaellt. Gothic 1 hat keine solchen Funktionen. Ein Kapitel, das vor
    // dem Beitritt des Partners begann, bleibt, wie es ist: Sein Merker steht schon.

    struct GwBefehl {
        int pos;
        unsigned char op;
        int arg;
    };

    struct GwAenderung {
        int pos;
        unsigned char alt[5];
    };

    static std::vector<GwAenderung> GwGeaendert;

    // Laenge eines Befehls wie in DlgGuildCheck (CoopDialogSync.cpp)
    static int GwLen(unsigned char op) {
        if (op == 61 || op == 62 || op == 64 || op == 65 || op == 67 || op == 75 || op == 76 || op == 80)
            return 5;
        if (op == 245)
            return 6;
        return 1;
    }

    // Befehle der Adresse von bis; leer, wenn einer ueber bis hinauslaeuft (Funktion auslassen)
    static std::vector<GwBefehl> GwLesen(int von, int bis) {
        std::vector<GwBefehl> out;
        const unsigned char* code = parser ? parser->stack.stack : NULL;
        const int size = parser ? parser->stack.stacksize : 0;
        if (!code || size <= 0 || von < 0 || bis <= von || bis > size)
            return out;
        for (int q = von; q < bis;) {
            const unsigned char op = code[q];
            const int len = GwLen(op);
            if (q + len > bis)
                return std::vector<GwBefehl>();
            GwBefehl b;
            b.pos = q;
            b.op = op;
            b.arg = len >= 5 ? *(const int*)(code + q + 1) : 0;
            out.push_back(b);
            q += len;
        }
        return out;
    }

    // Aendern: die 5 alten Bytes merken, op und arg schreiben
    static void GwSetzen(int pos, unsigned char op, int arg) {
        unsigned char* code = parser ? parser->stack.stack : NULL;
        const int size = parser ? parser->stack.stacksize : 0;
        if (!code || size <= 0 || pos < 0 || pos + 5 > size)
            return;
        GwAenderung a;
        a.pos = pos;
        memcpy(a.alt, code + pos, 5);
        code[pos] = op;
        *(int*)(code + pos + 1) = arg;
        GwGeaendert.push_back(a);
    }

    // Zuruecksetzen: alle alten Bytes in umgekehrter Reihenfolge zurueckschreiben
    static void GwZurueck() {
        unsigned char* code = parser ? parser->stack.stack : NULL;
        const int size = parser ? parser->stack.stacksize : 0;
        for (size_t i = GwGeaendert.size(); i-- > 0;) {
            const GwAenderung& a = GwGeaendert[i];
            if (!code || size <= 0 || a.pos < 0 || a.pos + 5 > size)
                continue;
            memcpy(code + a.pos, a.alt, 5);
        }
        GwGeaendert.clear();
    }

    // Wert einer Konstante (zPAR_FLAG_CONST, zPAR_TYPE_INT); 0 = keine
    static int GwKonstante(int arg) {
        const int cnt = parser ? parser->symtab.table.GetNum() : 0;
        zCPar_Symbol* s = arg >= 0 && arg < cnt ? parser->symtab.table[arg] : NULL;
        if (!s || !(s->flags & zPAR_FLAG_CONST) || s->type != zPAR_TYPE_INT)
            return 0;
        int v = 0;
        s->GetValue(v, 0);
        return v;
    }

    // Index des Befehls mit der Adresse pos, -1 = keiner
    static int GwIndexDer(const std::vector<GwBefehl>& b, int pos) {
        for (size_t i = 0; i < b.size(); i++)
            if (b[i].pos == pos)
                return (int)i;
        return -1;
    }

    static int GwSymHeld = -1, GwSymGilde = -1;   // HERO und C_NPC.GUILD, einmal je Skriptstand (GwFunktionenFinden)

    // Kern: b[i .. ende) mit den Gilden menge; der eigene Held hat die Gilde eigen
    static void GwBereich(const std::vector<GwBefehl>& b, size_t i, size_t ende, const std::set<int>& menge, int eigen) {
        std::vector<std::pair<int, int>> vergleiche;   // offene Vergleiche mit hero.guild: (Index des Lesens der Gilde, abgefragte Gilde)
        for (; i < b.size() && i < ende;) {
            const GwBefehl& x = b[i];
            // Vergleich: ganze Zahl, HERO, C_NPC.GUILD, ==
            if (i + 3 < b.size() && b[i + 1].op == 80 && b[i + 1].arg == GwSymHeld && b[i + 2].op == 65 && b[i + 2].arg == GwSymGilde &&
                b[i + 3].op == 16) {
                int konstante = 0;
                if (x.op == 64)
                    konstante = x.arg;
                else if (x.op == 65)
                    konstante = GwKonstante(x.arg);
                if (konstante != 0)
                    vergleiche.push_back(std::make_pair((int)i + 2, konstante));
                i += 4;
                continue;
            }
            if (x.op == 76 && !vergleiche.empty()) {
                const int ziel = GwIndexDer(b, x.arg);
                if (ziel < 0 || ziel <= (int)i || ziel > (int)ende) {
                    vergleiche.clear();
                    i++;
                    continue;
                }
                int dannEnde = ziel, sonstEnde = ziel;
                if (ziel > 0 && b[ziel - 1].op == 75) {   // JMP hinter dem Dann-Zweig: es gibt einen Sonst-Zweig
                    const int e = GwIndexDer(b, b[ziel - 1].arg);
                    if (e > ziel && e <= (int)ende) {
                        dannEnde = ziel - 1;
                        sonstEnde = e;
                    }
                }
                bool kapitel = false;   // das Kapitelbild gilt je Held (P60): die ganze Abfrage bleibt, wie sie ist
                for (int q = (int)i; q < dannEnde; q++)
                    if (b[q].op == 62) {
                        const int cnt = parser->symtab.table.GetNum();
                        zCPar_Symbol* s = b[q].arg >= 0 && b[q].arg < cnt ? parser->symtab.table[b[q].arg] : NULL;
                        if (s && !strcmp(s->name.ToChar(), "INTRODUCECHAPTER")) {
                            kapitel = true;
                            break;
                        }
                    }
                if (kapitel) {
                    vergleiche.clear();
                    i = (size_t)sonstEnde;
                    continue;
                }
                std::set<int> hier;   // Gilden der Liste, die in menge liegen
                for (size_t k = 0; k < vergleiche.size(); k++)
                    if (menge.count(vergleiche[k].second))
                        hier.insert(vergleiche[k].second);
                std::set<int> rest = menge;   // rest = menge ohne hier
                for (int g : hier)
                    rest.erase(g);
                for (size_t k = 0; k < vergleiche.size(); k++) {
                    const int g = vergleiche[k].second;
                    const bool soll = menge.count(g) != 0;
                    const bool ist = g == eigen;
                    if (soll && !ist)
                        GwSetzen(b[vergleiche[k].first].pos, 64, g);
                    else if (!soll && ist)
                        GwSetzen(b[vergleiche[k].first].pos, 64, -1);
                }
                if (sonstEnde != ziel && !hier.empty() && !rest.empty())
                    GwSetzen(b[ziel - 1].pos, 75, b[ziel].pos);   // beide Zweige laufen
                const std::set<int> hierMenge = hier.empty() ? menge : hier;
                const std::set<int> restMenge = rest.empty() ? menge : rest;
                GwBereich(b, (size_t)i + 1, (size_t)dannEnde, hierMenge, eigen);
                GwBereich(b, (size_t)ziel, (size_t)sonstEnde, restMenge, eigen);
                vergleiche.clear();
                i = (size_t)sonstEnde;
                continue;
            }
            if (x.op == 60 || x.op == 75 || x.op == 76 || x.op == 9 || (x.op >= 19 && x.op <= 22))
                vergleiche.clear();
            i++;
        }
    }

    // Gilde des eigenen Helden als Mensch (0 = keine oder unklar, dann gilt der letzte gueltige Wert)
    int CoopGildeEigen() {
        static int letzte = 0;
        static int grenze = -1;
        if (grenze < 0 && parser) {   // Gothic 2: 16, New Balance: 21
            int v = 0;
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING("GIL_SEPERATOR_HUM")))
                s->GetValue(v, 0);
            grenze = v > 0 && v < 1000 ? v : 16;
        }
        if (player && !CoopHeroSwapped()) {
            const int g = player->guild;
            if (g == 0)
                letzte = 0;
            else if (g > 0 && g < grenze)
                letzte = g;
        }
        return letzte;
    }

    std::set<int> CoopPeerGilden();   // CoopWorlds.cpp

    // einmal je Skriptstand: die Funktionen, deren Code geprueft und geaendert wird
    static const char* GwExtra[] = { "RX_CALLBACK_SPAWNSEEKERS_3_CHAPTER" };

    struct GwFunktion {
        int start;
        std::string name;
    };

    static std::vector<GwFunktion> GwFunktionen;
    static zCParser* GwStandParser = NULL;
    static unsigned char* GwStandCode = NULL;
    static int GwStandGroesse = 0, GwStandSymbole = 0;

    static void GwFunktionenFinden() {
        GwFunktionen.clear();
        const unsigned char* code = parser ? parser->stack.stack : NULL;
        const int size = parser ? parser->stack.stacksize : 0;
        const int cnt = parser ? parser->symtab.table.GetNum() : 0;
        if (!code || size <= 0 || cnt <= 0)
            return;
        GwSymHeld = parser->GetIndex(zSTRING("HERO"));
        GwSymGilde = parser->GetIndex(zSTRING("C_NPC.GUILD"));
        if (DlgFuncStarts.empty()) {
            for (int i = 0; i < cnt; i++) {
                zCPar_Symbol* s = parser->symtab.table[i];
                if (s && !(s->flags & (zPAR_FLAG_EXTERNAL | zPAR_FLAG_CLASSVAR)) &&
                    (s->type == zPAR_TYPE_FUNC || s->type == zPAR_TYPE_PROTOTYPE || s->type == zPAR_TYPE_INSTANCE) &&
                    s->single_intdata >= 0 && s->single_intdata < size)
                    DlgFuncStarts.push_back(s->single_intdata);
            }
            std::sort(DlgFuncStarts.begin(), DlgFuncStarts.end());
        }
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || s->type != zPAR_TYPE_FUNC || (s->flags & zPAR_FLAG_EXTERNAL) || s->single_intdata < 0 || s->single_intdata >= size)
                continue;
            const std::string n = s->name.ToChar();
            bool gewollt = !strncmp(n.c_str(), "B_ENTER_", 8) || !strncmp(n.c_str(), "ENTER_", 6) ||
                !strncmp(n.c_str(), "B_GIVETRADEINV_", 14);
            for (const char* e : GwExtra)
                if (!strcmp(n.c_str(), e))
                    gewollt = true;
            if (gewollt) {
                GwFunktion f;
                f.start = s->single_intdata;
                f.name = n;
                GwFunktionen.push_back(f);
            }
        }
        std::sort(GwFunktionen.begin(), GwFunktionen.end(), [](const GwFunktion& a, const GwFunktion& b) { return a.start < b.start; });
    }

    static bool GwStandGleich() {
        return GwStandParser == parser && GwStandCode == (parser ? parser->stack.stack : NULL) &&
            GwStandGroesse == (parser ? parser->stack.stacksize : 0) &&
            GwStandSymbole == (parser ? parser->symtab.table.GetNum() : 0);
    }

    static void GwStandMerken() {
        GwStandParser = parser;
        GwStandCode = parser ? parser->stack.stack : NULL;
        GwStandGroesse = parser ? parser->stack.stacksize : 0;
        GwStandSymbole = parser ? parser->symtab.table.GetNum() : 0;
    }

    static long long GwLetzterMs = -100000;
    static std::set<int> GwLetzteMenge;
    static int GwLetzteEigen = -1;
    static int GwGemeldet = -1;         // u303 (NB38): Gilde, die zuletzt im INIT_NPC stand
    static long long GwGemeldetMs = 0;

    // u303 (NB38): weicht die eigene Gilde seit 3 s vom zuletzt gemeldeten Wert ab, INIT_NPC neu senden (wie Plugin.cpp nach
    // CoopLookTakeChanged) - der Partner rechnet damit, fuer welche Gilden die Welt-Inhalte gelten
    static void GwMeldenPulse() {
        if (!(ServerThread || ClientThread) || !Myself)
            return;
        const int eigen = CoopGildeEigen();
        if (GwGemeldet == eigen) {
            GwGemeldetMs = GetCurrentMs();
            return;
        }
        const long long jetzt = GetCurrentMs();
        if (jetzt < GwGemeldetMs + 3000)
            return;
        GwGemeldet = eigen;
        GwGemeldetMs = jetzt;
        Myself->ResendInit();
    }

    void CoopGildenweltPulse() {
        const long long jetzt = GetCurrentMs();
        if (jetzt < GwLetzterMs + 500)
            return;
        GwLetzterMs = jetzt;
        if (!parser || !player || IsLoadingLevel || IsSavingGame || CoopWpIsWorld())
            return;
        GwMeldenPulse();
        std::set<int> menge;
        const int eigen = CoopGildeEigen();
        if (eigen > 0)
            menge.insert(eigen);
        for (int g : CoopPeerGilden())
            if (g > 0)
                menge.insert(g);
        const bool an = (ServerThread || ClientThread) && eigen != 0 && menge.size() > 1;
        if (!GwStandGleich()) {   // Skriptstand geaendert: gemerkte Aenderungen verwerfen, ohne zurueckzuschreiben
            GwGeaendert.clear();
            GwFunktionen.clear();
            GwLetzteMenge.clear();
            GwLetzteEigen = -1;
            GwFunktionenFinden();
            GwStandMerken();
            if (!an)
                return;
        }
        if (!an) {
            if (GwGeaendert.empty())
                return;
            GwZurueck();
            GwLetzteMenge = menge;
            GwLetzteEigen = 0;
            OthelloCompatLog("[%lld s, %s] Gilden: Welt-Inhalte jetzt nur noch fuer die eigene Gilde %d (P442)", DiagSeconds(), DiagRole(), eigen);
            return;
        }
        if (GwLetzteEigen == eigen && GwLetzteMenge == menge)
            return;
        GwZurueck();
        unsigned stellen = 0, funktionen = 0;
        std::string text;
        for (const GwFunktion& f : GwFunktionen) {
            auto nx = std::upper_bound(DlgFuncStarts.begin(), DlgFuncStarts.end(), f.start);
            const int ende = nx == DlgFuncStarts.end() ? parser->stack.stacksize : *nx;
            const std::vector<GwBefehl> b = GwLesen(f.start, ende);
            if (b.empty())
                continue;
            const size_t vorher = GwGeaendert.size();
            GwBereich(b, 0, b.size(), menge, eigen);
            const unsigned n = (unsigned)(GwGeaendert.size() - vorher);
            if (!n)
                continue;
            stellen += n;
            funktionen++;
            if (text.size() < 400)
                text += (text.empty() ? "" : ", ") + f.name + " " + std::to_string(n);
        }
        GwLetzteMenge = menge;
        GwLetzteEigen = eigen;
        std::string gilden;
        for (int g : menge)
            gilden += (gilden.empty() ? "" : "/") + std::to_string(g);
        OthelloCompatLog("[%lld s, %s] Gilden: Welt-Inhalte jetzt fuer Gilde %s - %u Stellen in %u Funktionen angepasst (P442)",
            DiagSeconds(), DiagRole(), gilden.c_str(), stellen, funktionen);
        if (!text.empty())
            OthelloCompatLog("[%lld s, %s] Gilden: %s", DiagSeconds(), DiagRole(), text.c_str());
    }

    json CoopGildenweltStand() {
        json o = json::object();
        json m = json::array();
        const int eigen = CoopGildeEigen();
        if (eigen > 0)
            m.push_back(eigen);
        for (int g : CoopPeerGilden())
            if (g > 0)
                m.push_back(g);
        std::sort(m.begin(), m.end());
        o["eigen"] = eigen;
        o["menge"] = m;
        o["stellen"] = (int)GwGeaendert.size();
        return o;
    }

#else

    void CoopGildenweltPulse() {}
    int CoopGildeEigen() { return 0; }
    json CoopGildenweltStand() { return json::object(); }

#endif
}
