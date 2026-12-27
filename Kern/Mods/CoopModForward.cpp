// New Balance (Clockwork/RvZ-Union-Mod) - Weltfunktionen der Mod weiterleiten (u299, NB10).
//
// New Balance hat eigene Skriptfunktionen, die die Welt veraendern: Objekte einsetzen und entfernen, Tueren und Truhen sperren,
// Truhen fuellen, Uebergaenge aendern. Der Coop kannte sie nicht - die Wirkung blieb auf dem PC, dessen Skript sie aufrufte.
// Welche Funktionen weitergeleitet werden, steht im Profil der Mod ("worldFuncs", Mods\CoopModProfile.h); der Coop haengt sich an
// dieselben Skript-Externals wie bei den Host-Ereignissen (CoopDialogSync.cpp) und leitet sie weiter:
//   - Client: Anfrage an den Host ("weltreq"), der Host fuehrt aus und meldet es allen ("welt");
//   - Host: ausfuehren und an alle melden;
//   - ":host" (nur der Host fuehrt aus, der Client fragt an) und ":truhe" (die normale Truhenmeldung des Coop bleibt stumm).
// Laeuft dieselbe Schleife auf beiden PCs, darf nichts doppelt geschehen: HostEvTwinAllow hebt gleiche Ereignisse beider Seiten
// binnen 3 s auf (wie bei Wld_InsertNpc, Wld_SendTrigger, Wld_RemoveNpc). Allgemein (jede Mod, beide Engines).

#include <deque>
#include <set>
#include <type_traits>

namespace GOTHIC_ENGINE {

    bool CoopNbCallbackForeign();   // u299 (NB11): Mods\ModNewBalance.cpp

#if COOP_BUILD(Dialog)

    // --- u299 (NB10): Weiterleitung ------------------------------------------------------------------------------------
    //
    // Ein Eintrag des Profils ("MOB_CREATEITEMS(sk|i):truhe") bekommt eine eigene C-Funktion ohne Parameter: der Skript-Bytecode
    // ruft ein External mit den Parametern auf dem Datenstapel auf, die Parameterzahl steht nicht im Aufruf. Die Stubs sind eine
    // Template-Folge (CoopForwardStubAt), die dem Bytecode nur die Eintragsnummer zurueckgibt.

    struct CoopForward {
        CoopModWorldFunc f;
        CoopParserExternal2 orig;
        std::deque<std::pair<long long, std::string>> zuletzt;   // Notbremse: (Zeit, Schluessel) der letzten Aufrufe
    };

    static std::vector<CoopForward> ForwardList;
    static std::set<std::string> ForwardZuOft;   // Schluessel, die nicht mehr weitergeleitet werden
    static const int FORWARD_MAX = 64;

    // Je Eintrag eine eigene C-Funktion ohne Parameter (Aufruf: CoopForwardStubAt(n, std::make_integer_sequence<int, FORWARD_MAX>()))
    static int CoopForwardCall(int n);
    template<int N> static int __cdecl CoopForwardStub() { return CoopForwardCall(N); }
    template<int... N> static CoopParserExternal2 CoopForwardStubAt(int n, std::integer_sequence<int, N...>) {
        static const CoopParserExternal2 alle[] = { &CoopForwardStub<N>... };
        return alle[n];
    }

    // u299 (NB10): die Werte als Text fuer den Schluessel (gleiche Ereignisse beider Seiten erkennen)
    static std::string ForwardText(const json& v) {
        if (v.is_string())
            return v.get<std::string>();
        if (v.is_number_integer())
            return std::to_string(v.get<long long>());
        if (v.is_number()) {
            char b[40];
            _snprintf(b, sizeof(b), "%g", v.get<double>());
            b[sizeof(b) - 1] = 0;
            return std::string(b);
        }
        return std::string();
    }

    // u299 (NB10): Schluessel - wie HostEvKey, aber nur die ersten "zaehlt" Werte (Parameter nach einem "|" zaehlen nicht mit)
    static std::string ForwardKey(const std::string& name, const json& p, int zaehlt) {
        std::string werte;
        if (p.is_array())
            for (size_t i = 0; i < p.size() && (int)i < zaehlt; i++)
                werte += (werte.empty() ? "" : ",") + ForwardText(p[i]);
        return HostEvKey("welt", name, werte);
    }

    // u299 (NB10): die Parameter eines Aufrufs vom Stapel lesen, ohne sie zu entfernen. Der letzte Parameter liegt oben; Text,
    // Ganzzahl, Kommazahl und K belegen zwei Plaetze (oben die Art: 0x40 = Wert, 0x41 = Adresse, darunter der Wert), N nur einen
    // (die Symbolnummer, Typ zPAR_TYPE_INSTANCE, offset ist der NPC). plaetze = Summe der belegten Plaetze.
    static bool ForwardLies(const CoopForward& w, json& p, std::string& schluessel, oCNpc*& npc, int& plaetze) {
        npc = NULL;
        plaetze = 0;
        zCParser* cur = zCParser::GetParser();
        if (!cur || cur != parser || !parser)
            return false;
        const int* st = parser->datastack.stack;
        const int sp = parser->datastack.sptr;
        const int spMax = (int)(sizeof(parser->datastack.stack) / sizeof(parser->datastack.stack[0]));
        if (sp < 1 || sp > spMax)
            return false;
        const int n = (int)w.f.sig.size();
        std::vector<json> vals(n);
        int pos = sp;
        for (int i = n - 1; i >= 0; i--) {   // rueckwaerts: der letzte Parameter liegt oben
            const char c = w.f.sig[i];
            if (c == 'N') {
                if (pos < 1)
                    return false;
                const int idx = st[pos - 1];
                zCPar_Symbol* s = idx > 0 ? parser->GetSymbol(idx) : NULL;
                if (!s || s->type != zPAR_TYPE_INSTANCE || !s->offset)
                    return false;
                oCNpc* n2 = (oCNpc*)s->offset;
                // der eigene Held und Figuren der Mitspieler zaehlen als "ohne Namen"
                if (!n2 || n2 == player || IsCoopPlayer(n2->GetObjectName()) || !NpcToUniqueNameList.count(n2))
                    return false;
                vals[i] = DialogNpcName(n2);
                if (vals[i].empty())
                    return false;
                if (!npc)
                    npc = n2;
                pos -= 1;
                plaetze += 1;
                continue;
            }
            if (pos < 2)
                return false;
            const int art = st[pos - 1], wert = st[pos - 2];
            if (c == 'S') {
                if (art != 0x41 || !wert)
                    return false;
                const zSTRING* s = (const zSTRING*)wert;
                const char* t = s->ToChar();
                if (!t)
                    return false;
                vals[i] = std::string(t);   // u302 (NB30): auch leer - RX_EQUIPARMOR(npc, "", 1) zieht die Verkleidung wieder aus
            }
            else {
                int i2 = 0;
                if (art == 0x40)
                    i2 = wert;
                else if (art == 0x41 && wert)
                    i2 = *(const int*)wert;
                else
                    return false;
                if (c == 'K') {
                    zCPar_Symbol* s = i2 > 0 ? parser->GetSymbol(i2) : NULL;
                    const char* t = s ? s->name.ToChar() : NULL;
                    if (!t || !*t)
                        return false;
                    vals[i] = std::string(t);
                }
                else if (c == 'I')
                    vals[i] = i2;
                else {   // 'F': die 4 Bytes eines float
                    float f = 0.f;
                    if (art == 0x40)
                        f = *(const float*)&wert;
                    else
                        f = *(const float*)wert;
                    vals[i] = f;
                }
            }
            pos -= 2;
            plaetze += 2;
        }
        p = json::array();
        for (int i = 0; i < n; i++)
            p.push_back(vals[i]);
        schluessel = ForwardKey(w.f.name, p, w.f.zaehlt);
        return true;
    }

    // u299 (NB10): der eigene Aufruf aus einem Skript
    static int CoopForwardCall(int n) {
        if (n < 0 || n >= (int)ForwardList.size())
            return 0;
        CoopForward& w = ForwardList[n];
        const CoopParserExternal2 orig = w.orig;
        if (!orig || zCParser::GetParser() != parser || HostEvApplying > 0 || !DialogSyncAktiv())
            return orig ? orig() : 0;
        json p;
        std::string schluessel;
        oCNpc* npc = NULL;
        int plaetze = 0;
        if (!ForwardLies(w, p, schluessel, npc, plaetze))
            return orig();
        if (CoopSpellReplayDepth > 0 || CoopNbCallbackForeign()) {   // u299 (NB11): ein Zauber einer Figur wird nachgespielt, oder ein Welt-Rueckruf der Mod laeuft auf dem falschen PC - wirkt beim Zaubernden bzw. beim fuehrenden PC
            parser->datastack.sptr -= plaetze;
            return 0;
        }
        const bool client = ClientThread && !ServerThread;
        if (client && !CoopPlayerInMyWorld("HOST"))
            return orig();   // der Host ist in einer anderen Welt - wie ohne Coop
        if (client && HostEvRoutineSkip(w.f.name.c_str(), schluessel)) {
            parser->datastack.sptr -= plaetze;
            return 0;
        }
        if (w.f.host && client) {
            if (HostEvInDeathScript()) {
                parser->datastack.sptr -= plaetze;
                return 0;
            }
            json j;
            j["f"] = "weltreq";
            j["fn"] = w.f.name;
            j["p"] = p;
            HostEvSend(j);
            parser->datastack.sptr -= plaetze;
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                DialogLog("Weltfunktion %s(%s) beim Client -> Anfrage an den Host (u299 NB10)", w.f.name.c_str(), schluessel.c_str());
            return 0;
        }
        // Notbremse: derselbe Schluessel oft in kurzer Zeit - dann nicht mehr weiterleiten
        const long long jetzt = GetCurrentMs();
        while (!w.zuletzt.empty() && jetzt - w.zuletzt.front().first > 10000)
            w.zuletzt.pop_front();
        w.zuletzt.push_back(std::make_pair(jetzt, schluessel));
        int davon = 0;
        for (auto& q : w.zuletzt)
            if (q.second == schluessel)
                davon++;
        if (davon > 20 && !ForwardZuOft.count(schluessel)) {
            ForwardZuOft.insert(schluessel);
            DialogLog("Weltfunktion %s(%s) %d-mal in 10 s - wird nicht mehr weitergeleitet (u299 NB10)", w.f.name.c_str(),
                schluessel.c_str(), davon);
        }
        if (ForwardZuOft.count(schluessel))
            return orig();
        // dieselbe Schleife auf beiden PCs: der Partner hat dasselbe eben getan, es ist hier schon ausgefuehrt
        if (!HostEvTwinAllow(schluessel, ServerThread ? 0 : 1)) {
            HostEvEinmal = json::array();   // u303 (NB40)
            parser->datastack.sptr -= plaetze;
            return 0;
        }
        if (w.f.truhe)
            WorldSyncApplying++;   // die normale Truhenmeldung bleibt stumm
        const json merker = HostEvEinmal;   // u303 (NB41): was die Funktion im Inneren ausloest, verbraucht die Merker nicht
        const int r = orig();
        HostEvEinmal = merker;
        if (w.f.truhe)
            WorldSyncApplying--;
        if (!w.f.host) {   // ":host" wird beim Host nicht gesendet - neue NPCs meldet der Coop von selbst
            json j;
            j["f"] = ServerThread ? "welt" : "weltreq";
            j["fn"] = w.f.name;
            j["p"] = p;
            HostEvSend(j);
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                DialogLog("Weltfunktion %s(%s) %s (u299 NB10)", w.f.name.c_str(), schluessel.c_str(),
                    ServerThread ? "ausgefuehrt und gemeldet" : "beim Client ausgefuehrt");
        }
        else {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                DialogLog("Weltfunktion %s(%s) beim Host ausgefuehrt (u299 NB10)", w.f.name.c_str(), schluessel.c_str());
        }
        return r;
    }

    // u299 (NB10): einen empfangenen Aufruf ausfuehren. Alles wird vorher geprueft - bei einem Fehler liegt nichts auf dem Stapel.
    static bool ForwardRun(const CoopForward& w, const json& p) {
        static CoopDiagBudget budget = { 0, 0 };
        auto nein = [&](const char* warum) {
            if (CoopDiagAllow(budget, 30))
                DialogLog("Weltfunktion %s nicht ausgefuehrt: %s (u299 NB10)", w.f.name.c_str(), warum);
            return false;
        };
        if (!w.orig || zCParser::GetParser() != parser || !parser)
            return nein("kein eigener Skript-Aufruf moeglich");
        if (!p.is_array() || (int)p.size() != (int)w.f.sig.size())
            return nein("Parameterzahl passt nicht");
        const int n = (int)w.f.sig.size();
        std::vector<int> idx(n, -1);
        std::vector<oCNpc*> npcs(n);
        std::vector<float> floats(n, 0.f);
        std::deque<zSTRING> strs;   // die zSTRINGs muessen bis nach dem Aufruf leben und ihre Adresse behalten
        // das Symbol OTHER wird schon hier gebraucht - es muss vor dem Ausfuehren vorhanden sein
        const int oi = parser->GetIndex(zSTRING("OTHER"));
        zCPar_Symbol* other = oi >= 0 ? parser->GetSymbol(oi) : NULL;
        for (int i = 0; i < n; i++) {
            const char c = w.f.sig[i];
            const json& v = p[i];
            if (c == 'N') {
                if (!other)
                    return nein("das Symbol OTHER fehlt");
                if (!v.is_string())
                    return nein("NPC-Parameter ist kein Text");
                oCNpc* n2 = DialogNpcByName(v.get<std::string>());
                if (!n2)
                    return nein("NPC-Parameter fehlt hier");
                npcs[i] = n2;
                continue;
            }
            if (c == 'S') {
                if (!v.is_string())
                    return nein("Text-Parameter ist kein Text");
                strs.push_back(zSTRING(v.get<std::string>().c_str()));
                continue;
            }
            if (c == 'F') {
                if (!v.is_number())
                    return nein("Zahlen-Parameter ist keine Zahl");
                const float f = v.get<float>();
                floats[i] = f;
                continue;
            }
            if (c == 'K') {   // kommt als Name der Instanz an
                if (!v.is_string())
                    return nein("Instanz-Parameter ist kein Text");
                const std::string nm = v.get<std::string>();
                const int ix = parser->GetIndex(zSTRING(nm.c_str()));
                if (ix < 0)
                    return nein("Instanz-Parameter ist hier nicht bekannt");
                idx[i] = ix;
                continue;
            }
            if (!v.is_number_integer())
                return nein("Zahlen-Parameter ist keine Ganzzahl");
            idx[i] = v.get<int>();
        }
        if (parser->datastack.sptr + 2 * n + 2 > (int)(sizeof(parser->datastack.stack) / sizeof(parser->datastack.stack[0])))
            return nein("kein Platz auf dem Datenstapel");
        // die Parameter in ihrer Reihenfolge auf den Stapel (der letzte Parameter liegt oben)
        size_t strNr = 0;
        void* oldOther = other ? (void*)other->offset : NULL;
        for (int i = 0; i < n; i++) {
            const char c = w.f.sig[i];
            if (c == 'N') {
                parser->SetInstance(zSTRING("OTHER"), npcs[i]);
                parser->datastack.Push(oi);
                continue;
            }
            if (c == 'S')
                DialogPushString(&strs[strNr++]);
            else if (c == 'F') {
                const int bits = *(const int*)&floats[i];
                DialogPushInt(bits);
            }
            else
                DialogPushInt(idx[i]);
        }
        HostEvApplying++;
        if (w.f.truhe)
            WorldSyncApplying++;
        w.orig();
        if (w.f.truhe)
            WorldSyncApplying--;
        HostEvApplying--;
        if (other)
            parser->SetInstance(zSTRING("OTHER"), oldOther);
        return true;
    }

    // u299 (NB10): Host - Anfrage eines Clients ("weltreq"), Client - Meldung des Hosts ("welt")
    void CoopForwardReceive(const json& e, long long spaet) {
        if (!e.contains("fn") || !e["fn"].is_string())
            return;
        const std::string name = e["fn"].get<std::string>();
        const CoopForward* w = NULL;
        for (auto& x : ForwardList)
            if (x.f.name == name)
                w = &x;
        if (!w) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                DialogLog("Weltfunktion %s unbekannt - nicht ausgefuehrt (u299 NB10)", name.c_str());
            return;
        }
        const json& p = e.contains("p") ? e["p"] : json::array();
        const std::string schluessel = ForwardKey(name, p, w->f.zaehlt);
        if (ServerThread) {
            if (!HostEvTwinAllow(schluessel, 1, spaet))
                return;
            if (ForwardRun(*w, p) && !w->f.host) {
                json j;
                j["f"] = "welt";
                j["fn"] = name;
                j["p"] = p;
                HostEvSend(j);
            }
            return;
        }
        if (!ClientThread)
            return;
        if (!HostEvTwinAllow(schluessel, 0))
            return;
        ForwardRun(*w, p);
    }

    const std::vector<std::string>& CoopModWorldFuncs();   // u299 (NB10): Mods\CoopMods.cpp

    // u299 (NB10): die Weltfunktionen des Profils umleiten (HostEvInstall, CoopDialogSync.cpp)
    void CoopForwardInstall() {
        if (!ForwardList.empty() || !parser)
            return;
        const std::vector<std::string>& namen = CoopModWorldFuncs();
        if (namen.empty())
            return;
        ForwardList.reserve(FORWARD_MAX);
        for (const std::string& text : namen) {
            CoopModWorldFunc f;
            if (!CoopModWorldFuncParse(text, f)) {
                DialogLog("Weltfunktion %s im Profil ungueltig - nicht weitergeleitet (u299 NB10)", text.c_str());
                continue;
            }
            zCPar_Symbol* s = parser->GetSymbol(zSTRING(f.name.c_str()));
            if (!s || s->type != zPAR_TYPE_FUNC || !(s->flags & zPAR_FLAG_EXTERNAL) || !s->single_intdata) {
                DialogLog("Weltfunktion %s nicht gefunden - kein Skript-External, nicht weitergeleitet (u299 NB10)", f.name.c_str());
                continue;
            }
            if ((int)ForwardList.size() >= FORWARD_MAX) {
                DialogLog("Weltfunktion %s - hoechstens %d weitergeleitet, der Rest bleibt auf dem eigenen PC (u299 NB10)",
                    f.name.c_str(), FORWARD_MAX);
                continue;
            }
            CoopForward w;
            w.f = f;
            w.orig = (CoopParserExternal2)s->single_intdata;
            const int nummer = (int)ForwardList.size();
            ForwardList.push_back(w);
            HostEvInstallOne(f.name.c_str(), ForwardList[nummer].orig,
                CoopForwardStubAt(nummer, std::make_integer_sequence<int, FORWARD_MAX>()));
            DialogLog("Weltfunktion %s(%s) wird weitergeleitet%s%s (u299 NB10)", f.name.c_str(), f.sig.c_str(), f.host ? ", nur der Host" : "",
                f.truhe ? ", Truheninhalt" : "");
        }
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)

    void CoopForwardInstall() {}
    void CoopForwardReceive(const json&, long long) {}

#endif
}
