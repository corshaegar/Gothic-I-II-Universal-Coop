// u302 (NB37): New Balance - Eiskrone, Zepter und Schlaeferhelm gelten fuer beide Helden (docs\COOP-FIXES.md, P441)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // Drei Gegenstaende der Mod setzen beim Anlegen einen Merker, den die Skripte der Gegner lesen: Ohne Eiskrone sind Quarhodron und die Schattenpriester
    // unverwundbar und heilen sich voll, ohne den Helm zaehlt der Sieg ueber den Schlaefer nicht, und Adanos' Bruecke braucht Krone und Zepter. Es gibt sie
    // nur einmal, und den Merker schreiben nur Anlege-Funktionen - der Coop hielt ihn darum fuer einen Heldenwert, er blieb beim Traeger. Rechnete der PC
    // des anderen den Kampf, half die Krone nichts. Dieselbe Luecke hatte der Coop der Mod bis zum 06.08.2023. Jetzt meldet jeder PC, was sein Held davon
    // traegt, und der Merker steht auf beiden PCs, solange ihn einer in derselben Welt traegt
    static const struct {
        const char* merker;
        const char* inst;
    } CoopNbKronen[] = {
        { "CROWNISUP", "G3_ARMOR_HELMET_CRONE" }, { "SCIPISUP", "ITRI_ADANOSGOLDSKIPETR" }, { "SLEEPERSTONE", "ITAR_HELM_G3_06" },
    };
    static const int CoopNbKronenZahl = 3;

    struct CoopNbKroneDort {
        int bits;
        long long ms;
    };
    static std::map<std::string, CoopNbKroneDort> CoopNbKronenDort;   // Mitspieler -> was sein Held davon traegt

    static int CoopNbKroneEigen() {
        int bits = 0;
        for (zCListSort<oCItem>* n = player ? player->inventory2.inventory.next : NULL; n; n = n->next)
            if (n->data && n->data->HasFlag(ITM_FLAG_ACTIVE))
                for (int i = 0; i < CoopNbKronenZahl; i++)
                    if (!strcmp(n->data->GetInstanceName().ToChar(), CoopNbKronen[i].inst))
                        bits |= 1 << i;
        return bits;
    }

    static void CoopNbKroneSetzen(int i, int wert) {
        if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(CoopNbKronen[i].merker)))
            s->SetValue(wert, 0);
    }

    // u303 (NB44, P451, Durchsicht New Balance 26.12.2026): Im Lost Valley verliert jeder Held ohne das Amulett von Ile'Sil jede Sekunde Ausdauer und Mana
    // (HERO_POISONED). Es bekommt nur, wer mit ihm spricht - der Mitspieler litt das ganze Tal lang. Ist das Gespraech gefuehrt (EPICJORNEYSTART ist
    // abgeglichen), bekommt jeder Held sein eigenes, auch in Spielstaenden von vorher. true = eben gegeben
    bool CoopNbAmulettGeben() {
        if (!player || !parser || CoopHeroSwapped() || !CoopNbWert("EPICJORNEYSTART") || CoopNbWert("CURRENTLEVEL") != CoopNbWert("LOSTVALLEY_ZEN"))
            return false;
        const int nr = parser->GetIndex(zSTRING("ITMI_ILISILAMULET"));
        if (nr <= 0 || player->IsInInv(nr, 1))
            return false;
        oCItem* amulett = CreateCoopItem(nr);
        if (!amulett)
            return false;
        player->PutInInv(amulett);
        ChatLog(CoopTr("Ile'Sils Amulett sch\xFCtzt jetzt auch dich vor der Hitze.", "Ile'Sil's amulet now protects you from the heat, too."),
            zCOLOR(255, 200, 80, 255));
        OthelloCompatLog("[%lld s, %s] New Balance: Amulett von Ile'Sil auch fuer den eigenen Helden (P451)", DiagSeconds(), DiagRole());
        return true;
    }

    void CoopNbKronePulse() {   // aus CoopNbPulse, viermal je Sekunde
        static int gemeldet = 0;
        static long long gesendet = 0;
        if (!ServerThread && !ClientThread) {
            CoopNbKronenDort.clear();
            gemeldet = 0;
            return;
        }
        if (!player || !parser || IsLoadingLevel || CoopWpIsWorld())
            return;
        const long long jetzt = GetCurrentMs();
        static long long amulett = 0;   // u303 (NB44): alle 2 s nachsehen, nach dem Geben erst in einer Minute wieder
        if (jetzt >= amulett)
            amulett = jetzt + (CoopNbAmulettGeben() ? 60000 : 2000);
        const int eigen = CoopHeroSwapped() ? gemeldet : CoopNbKroneEigen();   // verwandelt: das Tier hat ein eigenes Inventar
        if (eigen != gemeldet || (eigen && jetzt >= gesendet + 5000)) {
            gemeldet = eigen;
            gesendet = jetzt;
            json j;
            j["type"] = SYNC_NB;
            j["id"] = MyselfId.ToChar();
            j["op"] = "krone";
            j["b"] = eigen;
            ReadyToSendJsons.enqueue(j);
        }
        int dort = 0;
        for (auto it = CoopNbKronenDort.begin(); it != CoopNbKronenDort.end();) {
            if (!it->second.bits || jetzt > it->second.ms + 15000) {
                it = CoopNbKronenDort.erase(it);
                continue;
            }
            if (CoopPlayerInMyWorld(it->first))
                dort |= it->second.bits;
            ++it;
        }
        for (int i = 0; i < CoopNbKronenZahl; i++) {
            const int soll = ((eigen | dort) >> i) & 1;
            if ((CoopNbWert(CoopNbKronen[i].merker) != 0) == (soll != 0))
                continue;
            CoopNbKroneSetzen(i, soll);
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 20))
                OthelloCompatLog("[%lld s, %s] New Balance: %s gilt hier %s: %s (P441)", DiagSeconds(), DiagRole(), CoopNbKronen[i].merker, soll ? "jetzt" : "nicht mehr",
                    (dort >> i) & 1 ? "der Mitspieler traegt den Gegenstand" : soll ? "der eigene Held traegt den Gegenstand" : "keiner traegt den Gegenstand");
        }
    }

    void CoopNbKroneEmpfangen(const json& e, const std::string& id) {   // SYNC_NB (PacketProcessor.cpp)
        if (!CoopNbActive() || CoopWpIsWorld() || !e.contains("op") || !e["op"].is_string() || e["op"].get<std::string>() != "krone")
            return;
        if (e.contains("b") && e["b"].is_number_integer())
            CoopNbKronenDort[id] = { e["b"].get<int>(), GetCurrentMs() };
    }

    // In den Spielstand gehoert nur, was der eigene Held traegt - sonst bliebe die Krone des Mitspielers beim naechsten Laden ohne ihn gueltig
    void CoopNbKroneSpeichern(bool vorher) {   // Plugin.cpp, vor und nach dem Speichern
        static int ausgesetzt = 0;
        const int alt = ausgesetzt;
        ausgesetzt = 0;
        if (!CoopNbActive() || !parser || CoopWpIsWorld())
            return;
        const int eigen = vorher && player && !CoopHeroSwapped() && (ServerThread || ClientThread) ? CoopNbKroneEigen() : -1;
        for (int i = 0; i < CoopNbKronenZahl; i++) {
            if (!vorher && ((alt >> i) & 1))
                CoopNbKroneSetzen(i, 1);
            if (vorher && !((eigen >> i) & 1) && CoopNbWert(CoopNbKronen[i].merker)) {
                CoopNbKroneSetzen(i, 0);
                ausgesetzt |= 1 << i;
            }
        }
    }

    json CoopNbKroneStand() {   // Coop-Test: was der eigene Held traegt und welche Merker hier stehen
        json o;
        std::string w;
        for (int i = 0; i < CoopNbKronenZahl; i++)
            w += CoopNbActive() && CoopNbWert(CoopNbKronen[i].merker) ? "1" : "0";
        o["traegt"] = CoopNbKroneEigen();
        o["merker"] = w;
        return o;
    }

#else
    // u302 (NB37): New Balance ist eine Mod von Gothic 2
    void CoopNbKroneEmpfangen(const json&, const std::string&) {}

    void CoopNbKroneSpeichern(bool) {}

    bool CoopNbAmulettGeben() {   // u303 (NB44)
        return false;
    }

    json CoopNbKroneStand() {
        return json::object();
    }
#endif

} // namespace GOTHIC_ENGINE
