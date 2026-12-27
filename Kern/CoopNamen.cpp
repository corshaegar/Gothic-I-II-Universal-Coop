// u306 (P464): Namen der NPCs wie beim Host (docs\COOP-FIXES.md)

namespace GOTHIC_ENGINE {

    // NPCs werden ueber ihre Namen abgeglichen (BuildGlobalNpcList). Was beim Laden schon da war, heisst nach seinem Wegpunkt, was danach dazukam,
    // "<Objekt>-DYNAMIC-<Wegpunkt>-n". Wer einer laufenden Partie beitritt, laedt den Stand des Hosts - fuer ihn war alles "beim Laden da".
    // Erster Testlauf in New Balance (27.12.2026): Die Mod setzt 1,5 min nach dem Beginn einer neuen Partie 670 NPCs ein, danach trat der zweite
    // Held bei. Von 2050 NPCs hiessen nur 1376 auf beiden PCs gleich. Die Pakete des Hosts fuer die anderen fielen weg, und was er toetete, lebte
    // beim Mitspieler weiter. Die Wiederholung alle 30 s (SpawnSend) half nicht, sie nennt nur, was seit dem Start des Servers dazukam.
    // Jetzt fragt der Client nach jedem Laden, und wenn der Host in seine Welt kommt, nach den Namen. Sind alle gleich (Pruefsumme), sagt der Host nur
    // das. Sonst nennt er Name, Instanz, Lage und Leben jedes NPCs, der Client ordnet je Instanz die naechsten einander zu, benennt um und holt
    // Tote, Zustaende und Weltbestand noch einmal. Allgemein (G1/G2)
    struct NamenZeile {
        std::string n, inst;
        zVEC3 pos;
        bool tot;
        oCNpc* npc;
    };

    struct NamenPaar {
        float d;
        int h, k;
    };

    static const int NAMEN_JE_TEIL = 200;    // Zeilen je Paket
    static const int NAMEN_FRAGEN = 15;      // alle 8 s - der Host laedt vielleicht noch
    static const int NAMEN_NEU = 40;         // so viele fehlende NPCs hoechstens anlegen
    static int NamenNr = 0, NamenFragen = 0;
    static long long NamenFrageMs = 0;
    static bool NamenFertig = false;
    static std::vector<std::string> NamenTeile;
    static std::string NamenStand = "noch nicht gefragt";   // Coop-Test

    static std::vector<NamenZeile> NamenSammeln() {
        std::map<oCNpc*, zVEC3> fern;
        CoopSpawnListAll(fern);
        std::vector<NamenZeile> z;
        for (auto* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next) {
            oCNpc* npc = l->data;
            if (StoryNpcSkip(npc) || SummonWesen(npc))   // beschworene Wesen stehen in keinem Spielstand, der Host meldet sie selbst
                continue;
            NamenZeile x;
            x.n = DialogNpcName(npc);
            if (x.n.empty())
                continue;
            x.inst = npc->GetInstanceName().ToChar();
            x.pos = npc->GetPositionWorld();
            if (npc->vobLeafList.GetNum() == 0) {   // nicht in der Welt: die Lage steht in der Spawn-Liste (P439)
                auto f = fern.find(npc);
                if (f != fern.end())
                    x.pos = f->second;
            }
            x.tot = npc->IsDead() != 0;
            x.npc = npc;
            z.push_back(x);
        }
        return z;
    }

    static std::string NamenSumme(const std::vector<NamenZeile>& z) {
        std::vector<std::string> n;
        for (const NamenZeile& x : z)
            n.push_back(x.n);
        std::sort(n.begin(), n.end());
        unsigned h = 2166136261u;
        for (const std::string& s : n)
            for (size_t i = 0; i <= s.size(); i++)   // samt Endzeichen
                h = (h ^ (unsigned char)s.c_str()[i]) * 16777619u;
        return std::to_string(z.size()) + "-" + std::to_string(h);
    }

    // "Name|Instanz|x|y|z|tot" - die Instanz fehlt, wenn der Name damit beginnt
    static std::string NamenText(const NamenZeile& x) {
        char b[80];
        _snprintf(b, sizeof(b), "|%d|%d|%d|%d\n", (int)x.pos.n[0], (int)x.pos.n[1], (int)x.pos.n[2], x.tot ? 1 : 0);
        b[sizeof(b) - 1] = 0;
        return x.n + "|" + (x.n.compare(0, x.inst.size() + 1, x.inst + "-") ? x.inst : std::string()) + b;
    }

    static void NamenLesen(const std::string& text, std::vector<NamenZeile>& z) {
        for (size_t von = 0; von < text.size();) {
            const size_t bis = (std::min)(text.find('\n', von), text.size());
            const std::string s = text.substr(von, bis - von);
            von = bis + 1;
            const size_t a = s.find('|'), b = a == std::string::npos ? a : s.find('|', a + 1);
            int p[4];
            if (!a || b == std::string::npos || sscanf(s.c_str() + b, "|%d|%d|%d|%d", &p[0], &p[1], &p[2], &p[3]) != 4)
                continue;
            NamenZeile x;
            x.n = s.substr(0, a);
            x.inst = b > a + 1 ? s.substr(a + 1, b - a - 1) : x.n.substr(0, x.n.find('-'));
            x.pos = zVEC3((float)p[0], (float)p[1], (float)p[2]);
            x.tot = p[3] != 0;
            x.npc = NULL;
            z.push_back(x);
        }
    }

    // Name ohne Nummer
    static std::string NamenStamm(const std::string& n) { return n.substr(0, n.rfind('-')); }

    // zu[k] = Zeile des Hosts fuer hier[k] oder -1; weg[h] = Zeile des Hosts ist vergeben
    static std::vector<int> NamenZuordnen(const std::vector<NamenZeile>& host, const std::vector<NamenZeile>& hier, std::vector<char>& weg) {
        std::vector<int> zu(hier.size(), -1);
        weg.assign(host.size(), 0);
        std::map<std::string, int> name, stammHost, stammHier;
        for (size_t h = 0; h < host.size(); h++) {
            name[host[h].n] = (int)h;
            stammHost[NamenStamm(host[h].n)]++;
        }
        for (const NamenZeile& x : hier)
            stammHier[NamenStamm(x.n)]++;
        // Derselbe Name gilt, wenn der Host dafuer schon Pakete schickt oder es ihn auf beiden Seiten nur einmal gibt. Sonst sagt die Nummer nichts:
        // Von drei Aasfressern am selben Wegpunkt zaehlt der dritte beim Host fuer sich ("DYNAMIC"), beim Client mit
        for (size_t k = 0; k < hier.size(); k++) {
            auto f = name.find(hier[k].n);
            const std::string s = NamenStamm(hier[k].n);
            if (f != name.end() && host[f->second].inst == hier[k].inst &&
                (CoopHostActiveNames.count(hier[k].n) || (stammHost[s] == 1 && stammHier[s] == 1))) {
                zu[k] = f->second;
                weg[f->second] = 1;
            }
        }
        std::map<std::string, std::pair<std::vector<int>, std::vector<int>>> offen;   // Instanz -> Zeilen des Hosts, hier
        for (size_t h = 0; h < host.size(); h++)
            if (!weg[h])
                offen[host[h].inst].first.push_back((int)h);
        for (size_t k = 0; k < hier.size(); k++)
            if (zu[k] < 0)
                offen[hier[k].inst].second.push_back((int)k);
        for (auto& o : offen) {
            std::vector<NamenPaar> p;
            for (int h : o.second.first)
                for (int k : o.second.second) {
                    const zVEC3& a = host[h].pos;
                    const zVEC3& b = hier[k].pos;
                    float d = GetDistance3D(a.n[0], a.n[1], a.n[2], b.n[0], b.n[1], b.n[2]);
                    if (host[h].tot != hier[k].tot)   // nur einer lebt: lieber ein anderer in der Naehe
                        d += 5000.f;
                    if (host[h].n == hier[k].n)
                        d -= 100.f;
                    p.push_back({ d, h, k });
                }
            std::sort(p.begin(), p.end(), [](const NamenPaar& x, const NamenPaar& y) { return x.d < y.d; });
            for (const NamenPaar& x : p)
                if (!weg[x.h] && zu[x.k] < 0) {
                    zu[x.k] = x.h;
                    weg[x.h] = 1;
                }
        }
        return zu;
    }

    static void NamenUmbenennen(const std::vector<std::pair<oCNpc*, std::string>>& soll) {
        for (auto& s : soll) {
            auto f = UniqueNameToNpcList.find(string(DialogNpcName(s.first).c_str()));
            if (f != UniqueNameToNpcList.end() && f->second == s.first)
                UniqueNameToNpcList.erase(f);
        }
        for (auto& s : soll) {
            const string n(s.second.c_str());
            NpcToUniqueNameList[s.first] = n;
            UniqueNameToNpcList[n] = s.first;
            auto r = SyncNpcs.find(n);   // die Objekte wechseln mit den Namen (P274)
            if (r != SyncNpcs.end() && r->second && r->second->npc)
                r->second->npc = s.first;
        }
    }

    static void NamenAnwenden() {
        std::vector<NamenZeile> host;
        for (const std::string& t : NamenTeile)
            NamenLesen(t, host);
        const std::vector<NamenZeile> hier = NamenSammeln();
        std::vector<char> weg;
        const std::vector<int> zu = NamenZuordnen(host, hier, weg);
        std::set<std::string> vergeben;
        for (const NamenZeile& x : host)
            vergeben.insert(x.n);
        std::vector<std::pair<oCNpc*, std::string>> soll;
        int um = 0, nurHier = 0, frei = 0;
        for (size_t k = 0; k < hier.size(); k++) {
            std::string n = hier[k].n;
            if (zu[k] >= 0) {
                n = host[zu[k]].n;
                SpawnFromHost.insert(n);
                um += n != hier[k].n;
            }
            else {
                nurHier++;
                if (vergeben.count(n))   // so heisst beim Host ein anderer
                    do
                        n = hier[k].inst + "-NURHIER-" + std::to_string(++frei);
                    while (UniqueNameToNpcList.count(string(n.c_str())));
            }
            if (n != hier[k].n)
                soll.push_back({ hier[k].npc, n });
        }
        NamenUmbenennen(soll);
        // Beim Host dazugekommen, waehrend dieser PC lud: anlegen wie seine Meldung (SpawnApply)
        std::vector<int> fehlt;
        std::string text;
        for (size_t h = 0; h < host.size(); h++)
            if (!weg[h]) {
                if (!host[h].tot)
                    fehlt.push_back((int)h);
                if (text.size() < 200)
                    text += (text.empty() ? "" : ", ") + host[h].n + (host[h].tot ? " (tot)" : "");
            }
        if (fehlt.size() <= (size_t)NAMEN_NEU)
            for (int h : fehlt) {
                json e;
                e["n"] = host[h].n;
                e["inst"] = host[h].inst;
                e["x"] = host[h].pos.n[0];
                e["y"] = host[h].pos.n[1];
                e["z"] = host[h].pos.n[2];
                SpawnApply(e);
            }
        char b[420];
        _snprintf(b, sizeof(b), "%d von %d umbenannt, %d nur hier, %d nur beim Host%s%s%s", um, (int)hier.size(), nurHier, (int)std::count(weg.begin(), weg.end(), 0),
            fehlt.empty() ? "" : fehlt.size() <= (size_t)NAMEN_NEU ? " - angelegt" : " - zu viele, nicht angelegt", text.empty() ? "" : ": ", text.c_str());
        b[sizeof(b) - 1] = 0;
        NamenStand = b;
        DialogLog("Namen der NPCs wie beim Host: %s (P464)", b);
        if (!soll.empty() || !fehlt.empty())
            CoopWorldSyncRequestAgain();   // Tote, Zustaende und Bestand galten bisher unbekannten Namen
    }

    // nach dem Laden und immer, wenn der Host in meine Welt kommt
    void CoopNamenNeuFragen(const char* warum) {
        NamenFertig = false;
        NamenFragen = 0;
        NamenFrageMs = GetCurrentMs() + 500;
        NamenTeile.clear();
        NamenStand = std::string("noch keine Antwort des Hosts (") + warum + ")";
    }

    // Client, je Takt
    void CoopNamenPulse() {
        if (ServerThread || !ClientThread || NamenFertig || !NamenErstlaufFertig || NamenFragen >= NAMEN_FRAGEN || GetCurrentMs() < NamenFrageMs ||
            !CoopPlayerInMyWorld("HOST") || IsPlayerTalkingWithAnybody())
            return;
        NamenFrageMs = GetCurrentMs() + 8000;
        NamenTeile.clear();
        json j;
        j["f"] = "namenreq";
        j["k"] = ++NamenNr;
        j["h"] = NamenSumme(NamenSammeln());
        DialogSend(j, SYNC_HOST_EVENT);
        if (++NamenFragen == NAMEN_FRAGEN)
            DialogLog("Namen der NPCs: der Host antwortet nicht (P464)");
    }

    // Host: Frage eines Clients
    void CoopNamenAntwort(const json& e, const std::string& by) {
        if (!NamenErstlaufFertig)
            return;   // der Client fragt wieder
        const std::vector<NamenZeile> z = NamenSammeln();
        json j;
        j["f"] = "namen";
        j["an"] = by;
        j["k"] = e.value("k", 0);
        if (e.value("h", std::string()) == NamenSumme(z)) {
            j["t"] = 0;
            DialogSend(j, SYNC_HOST_EVENT);
            return;
        }
        const size_t teile = (z.size() + NAMEN_JE_TEIL - 1) / NAMEN_JE_TEIL;
        for (size_t t = 0; t < teile; t++) {
            std::string l;
            for (size_t i = t * NAMEN_JE_TEIL; i < z.size() && i < (t + 1) * NAMEN_JE_TEIL; i++)
                l += NamenText(z[i]);
            j["t"] = (int)teile;
            j["l"] = l;
            DialogSend(j, SYNC_HOST_EVENT);
        }
        DialogLog("Namen der NPCs: bei %s heissen einige anders - alle %d gesendet (P464)", by.c_str(), (int)z.size());
    }

    // Client: Antwort des Hosts
    void CoopNamenEmpfang(const json& e) {
        if (NamenFertig || !NamenErstlaufFertig || e.value("an", std::string()) != DialogMe() || e.value("k", 0) != NamenNr)
            return;
        const int teile = e.value("t", 0);
        if (teile > 0) {
            NamenTeile.push_back(e.value("l", std::string()));
            if ((int)NamenTeile.size() < teile)
                return;
            if (IsPlayerTalkingWithAnybody())
                return;   // nach dem Gespraech noch einmal
            NamenAnwenden();
        }
        else {
            NamenStand = "alle gleich";
            DialogLog("Namen der NPCs: alle wie beim Host (P464)");
        }
        NamenFertig = true;
        NamenTeile.clear();
    }
}
