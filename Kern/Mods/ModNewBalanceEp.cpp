// u301 (NB25): New Balance - Quest-Erfahrung ausserhalb von Gespraechen fuer beide Helden (docs\COOP-FIXES.md, P423)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // In Gespraechen teilt der Coop Quest-Erfahrung schon (D11). Ausserhalb bekam sie nur der Held, auf dessen PC das Skript lief: Ausloeser (EVT_*) und die
    // Schleifen der Mod, die jede Sekunde auf beiden PCs laufen - der schnellere setzt den Merker, beim anderen trifft die Bedingung danach nicht mehr zu.
    // Jetzt meldet jeder PC den Zuwachs seines Helden, und der andere schreibt ihn gut, wenn sein Held ihn nicht selbst bekommt. Lesepulte und
    // Runentische, deren Merker je Held gilt, bleiben beim eigenen Helden: Dort liest jeder selbst.
    // u302 (NB33, P433): dazu die verzoegerten Rueckrufe der Mod (RX_CALLBACK_*, 14 mit Erfahrung) - sie laufen nur auf dem PC, der sie bestellt hat
    // u302 (NB36, P435, Proben in allen Welten 26.12.): dazu alles, was es im Spielstand nur einmal gibt, weil der Merker fuer beide gilt - Truhen,
    // Steine und Hebel (am Namensanfang) sowie Quest-Briefe, Tafeln und Pulte (genaue Namen). Bis u301 ging der Mitspieler dort immer leer aus
    static const char* const EpAnfang[] = { "EVT_", "AW_YARK_OPEN_WALL_", "DRUID_SORTIR_", "SCR_", "WC_SCR_OPENCHEST_", "OPEN_ADANOSTEMPELCHEST_",
        "DARKAR_LEVER_MAKER_FUNC_", "RX_NW_TELESTONE_", "RX_RUNESTONE_", "RX_BUTTONFUNC_FINGERS_", "ORCOLDCHESTOPEN_",
        "ON_INSERT", "RX_CALLBACK_", "RX_WATERSOUL_FUNC_", "RX_VULFGAR_BINGO_", "RX_TORBEN_SECRET_" };
    static const char* const EpGenau[] = {
        "BOOKSTAND_AVABUL_S1", "BOOKSTAND_YANUS_PLACE_S1", "EQUIP_ITRI_UNKNOWNRING", "USEADANOSWARRIORHIDDENROOM_S1", "USEADANOSWARRIORMUSHROOM_S1",
        "USEADANOSWARRIORPRIESTLOCK_S1", "USEADANOSWARRIORSTONECENTRALPYRAMID_S1", "USEADANOSWARRIORSTONEMIDDLE_S1", "USEADANOSWARRIORTOMB_S1",
        "USECORNELIUSTAGEBUCH", "USEGREGSLOGBUCH", "USEITWR_ADDON_SUMMONANCIENT_PRIEST", "USEITWR_AW_BEACHSTATUE", "USEITWR_AW_CRYSTALS",
        "USEITWR_AW_FIRSTSTORY", "USEITWR_AW_GROUNDSECRET", "USEITWR_AW_HOTSPRINGS", "USEITWR_AW_MAGICPOWER", "USEITWR_AW_MANAENERGY",
        "USEITWR_AW_SKELETONSTWO", "USEITWR_AW_TABLETBONUS_01", "USEITWR_AW_TELEPORTSTONES", "USEITWR_ITWR_AW_QUESERA", "USEITWR_ITWR_WC_DRUIDTABLET_00",
        "USEITWR_ITWR_WC_DRUIDTABLET_01", "USEITWR_ITWR_WC_DRUIDTABLET_02", "USEITWR_ITWR_WC_DRUIDTABLET_03", "USEITWR_ITWR_WC_DRUIDTABLET_04",
        "USEITWR_ITWR_WC_DRUIDTABLET_05", "USEITWR_ITWR_WC_DRUIDTABLET_06", "USEITWR_ITWR_WC_DRUIDTABLET_07", "USEITWR_SCOUTNATLASTNOTE",
        "USEITWR_WC_DEADPIRATENOTE", "USEITWR_WC_DEEPSHIP", "USER_ITWR_WC_SHIPISLAND_00", "USER_ITWR_WC_SHIPISLAND_01", "USE_ITMI_GOLDDRAGONGORN",
        "USE_ITMI_WC_CHEST", "USE_ITWR_ABOUTNAGDUMGAR_P1", "USE_ITWR_ABOUTNAGDUMGAR_P2", "USE_ITWR_ABOUTNAGDUMGAR_P3", "USE_ITWR_AL_ARENARULES",
        "USE_ITWR_AL_HUNTERNOTE", "USE_ITWR_AL_VASKONOTE", "USE_ITWR_AW_ARMOR", "USE_ITWR_AW_CRABS", "USE_ITWR_AW_CRONOSPLANTSNOTE",
        "USE_ITWR_AW_MAGESHIPCAPTAIN", "USE_ITWR_AW_MAINSHIPCAPITAN", "USE_ITWR_AW_NOTEDALE", "USE_ITWR_AW_PETRE", "USE_ITWR_AW_PIRATEGREG",
        "USE_ITWR_AW_PIRATENOTECAMP", "USE_ITWR_AW_SHIPSTATUESURV", "USE_ITWR_AW_SMALLISLANDSHIP", "USE_ITWR_AW_TABLETBONUS_02", "USE_ITWR_DEXTRAIT",
        "USE_ITWR_DH_SWAMPCAMPLETTER", "USE_ITWR_FALKGRANDFATHER_01", "USE_ITWR_FALKGRANDFATHER_02", "USE_ITWR_FALKGRANDFATHER_03",
        "USE_ITWR_FALKGRANDFATHER_04", "USE_ITWR_FALKGRANDFATHER_FINAL", "USE_ITWR_FALKGRANDFATHER_FINALEXT", "USE_ITWR_GREG_CAPTAIN", "USE_ITWR_HROMANIN_2",
        "USE_ITWR_HROMANIN_3", "USE_ITWR_HROMANIN_4", "USE_ITWR_HROMANIN_5", "USE_ITWR_HROMANIN_6", "USE_ITWR_MONASTERYSECRETLEADOW",
        "USE_ITWR_MOUNTLETTERSTART", "USE_ITWR_NECRONOTECAVE", "USE_ITWR_OLDMAYAARMOR_RECIPE", "USE_ITWR_ORTEGOLETTER", "USE_ITWR_RAVENDUNGEON_LETTER_PART1",
        "USE_ITWR_RAVENDUNGEON_LETTER_PART2", "USE_ITWR_RAVENDUNGEON_LETTER_PART3", "USE_ITWR_SCOUT_ENCODEORDER", "USE_ITWR_STONEYARK",
        "USE_ITWR_STONNOS_01", "USE_ITWR_STONNOS_02", "USE_ITWR_SUMMONSWAMPDEMON", "USE_ITWR_VAMPMAGESECRETSTART", "USE_ITWR_VAMPNOTEBELLA",
        "USE_ITWR_VAMPNOTECASTLEYOUNG", "USE_ITWR_VAMPNOTEFISHING", "USE_ITWR_VAMPNOTEHOWTORELEASE", "USE_ITWR_VAMPNOTEMEETING",
        "USE_ITWR_VAMPNOTEREDDIAMOND", "USE_ITWR_VAMPNOTEREDDIAMOND_GOMEZ", "USE_RAVENSKIDNAPPERMISSION_ADDON", "USE_REZEPTFUERMEGATRANK",
        "USE_XARDASRITUALUSE"
    };
    static const char* const EpSchleifen[] = { "B_GETTIME", "RX_MAIN_CYCLETRIGGER", "HERO_POISONED" };   // aeusserste Funktion, so ruft sie die DLL der Mod
    static const struct {
        const char* quelle;
        int ep;
    } EpPersoenlich[] = {   // Boni fuer eigenes Koennen und eigenen Besitz in den Schleifen
        { "B_GETTIME", 1000 }, { "RX_MAIN_CYCLETRIGGER", 500 }, { "RX_MAIN_CYCLETRIGGER", 50 }, { "HERO_POISONED", 500 }, { "HERO_POISONED", 50 },
    };

    struct EpEintrag {
        std::string quelle;
        int ep;
        long long ms;
    };
    static std::vector<EpEintrag> EpHier;    // eigener Zuwachs, noch nicht mit einer Meldung des Mitspielers verrechnet (20 s)
    static std::vector<EpEintrag> EpOffen;   // Meldung des Mitspielers, wartet 4 s auf denselben eigenen Zuwachs
    static bool EpLaeuft = false;

    static bool EpStreichen(std::vector<EpEintrag>& liste, const std::string& quelle, int ep) {
        for (size_t i = 0; i < liste.size(); i++)
            if (liste[i].ep == ep && liste[i].quelle == quelle) {
                liste.erase(liste.begin() + i);
                return true;
            }
        return false;
    }

    // u302 (NB37, P440, Nachtest 26.12.): Dieselben Rueckrufe und Schleifen legen auch Personen Gegenstaende ins Inventar oder nehmen sie heraus. In
    // Gespraechen teilt der Coop das (P170), hier geschah es nur auf dem PC des Skripts: Zu Beginn des dritten Kapitels fehlten beim Mitspieler
    // die Buecher der Besessenen (Malak, Vino, Bromor), Ehnims Fett und Lesters Axt. Jetzt zaehlt DlgInvExt auch hier mit, und der andere PC holt
    // nach, was er nicht binnen 4 s selbst tut. Die Menge bleibt beim Vergleich aussen vor - die Haendler der Mod wuerfeln ihre Ware je PC
    struct GabeEintrag {
        std::string quelle, npc, inst, welt;
        int d;
        long long ms;
    };
    static std::vector<GabeEintrag> GabeHier;    // selbst getan, noch nicht mit einer Meldung des Mitspielers verrechnet (20 s)
    static std::vector<GabeEintrag> GabeOffen;   // Meldung des Mitspielers, wartet 4 s auf dieselbe eigene

    static bool GabeStreichen(std::vector<GabeEintrag>& liste, const std::string& quelle, const std::string& npc, const std::string& inst) {
        for (size_t i = 0; i < liste.size(); i++)
            if (liste[i].quelle == quelle && liste[i].npc == npc && liste[i].inst == inst) {
                liste.erase(liste.begin() + i);
                return true;
            }
        return false;
    }

    static void GabenMelden(const std::string& quelle, bool senden) {
        json l = json::array();
        std::string text;
        for (const auto& x : NpcInvAussen) {
            if (!x.second || x.first.first.empty())   // gegeben und gleich wieder genommen
                continue;
            if (!GabeStreichen(GabeOffen, quelle, x.first.first, x.first.second))
                GabeHier.push_back({ quelle, x.first.first, x.first.second, std::string(), x.second, GetCurrentMs() });
            l.push_back(json::array({ x.first.first, x.first.second, x.second }));
            if (text.size() < 200)
                text += (text.empty() ? "" : ", ") + x.first.first + " " + (x.second > 0 ? "+" : "") + std::to_string(x.second) + " " + x.first.second;
        }
        NpcInvAussen.clear();
        if (l.empty() || !senden)
            return;
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "gabe";
        j["q"] = quelle;
        j["w"] = CoopWorldName();
        j["l"] = l;
        ReadyToSendJsons.enqueue(j);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] New Balance: Gegenstaende von Personen aus %s an den Mitspieler gemeldet: %s (P440)", DiagSeconds(), DiagRole(),
                quelle.c_str(), text.c_str());
    }

    static void GabenEmpfangen(const json& e) {
        if (!e.contains("q") || !e["q"].is_string() || !e.contains("w") || !e["w"].is_string() || !e.contains("l") || !e["l"].is_array())
            return;
        const std::string quelle = e["q"].get<std::string>(), welt = e["w"].get<std::string>();
        for (const json& x : e["l"]) {
            if (!x.is_array() || x.size() != 3 || !x.at(0).is_string() || !x.at(1).is_string() || !x.at(2).is_number_integer())
                continue;
            const std::string npc = x.at(0).get<std::string>(), inst = x.at(1).get<std::string>();
            if (!GabeStreichen(GabeHier, quelle, npc, inst))
                GabeOffen.push_back({ quelle, npc, inst, welt, x.at(2).get<int>(), GetCurrentMs() });
        }
    }

    static void GabenPulse() {
        const long long jetzt = GetCurrentMs();
        while (!GabeHier.empty() && jetzt > GabeHier.front().ms + 20000)
            GabeHier.erase(GabeHier.begin());
        static std::map<std::string, std::pair<long long, int>> mal;   // Schutz vor einem Hin und Her zweier Schleifen
        while (!GabeOffen.empty() && jetzt >= GabeOffen.front().ms + 4000 && !IsLoadingLevel && DlgInvDepth == 0) {
            const GabeEintrag x = GabeOffen.front();
            GabeOffen.erase(GabeOffen.begin());
            std::pair<long long, int>& m = mal[x.quelle + "|" + x.npc + "|" + x.inst];
            if (jetzt > m.first + 60000)
                m = std::make_pair(jetzt, 0);
            const bool hier = x.welt == CoopWorldName(), oft = ++m.second > 5;
            const int d = hier && !oft ? DlgInvApply(DialogNpcByName(x.npc), x.inst, x.d) : 0;
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                OthelloCompatLog("[%lld s, %s] New Balance: %s %s%d %s aus %s des Mitspielers%s (P440)", DiagSeconds(), DiagRole(), x.npc.c_str(), x.d > 0 ? "+" : "",
                    x.d, x.inst.c_str(), x.quelle.c_str(), !hier ? " - andere Welt" : oft ? " - zu oft, uebergangen" : d ? " uebernommen" : " - hier nicht moeglich");
        }
    }

    static bool EpQuelle(int index) {
        static std::set<int> quellen;
        static bool gelesen = false;
        if (!gelesen) {
            const int n = parser->symtab.table.GetNum();
            if (n <= 0)
                return false;
            gelesen = true;
            for (int i = 0; i < n; i++) {
                zCPar_Symbol* s = parser->symtab.table[i];
                const char* nm = s && s->type == zPAR_TYPE_FUNC ? s->name.ToChar() : NULL;
                bool ja = false;
                for (const char* a : EpAnfang)
                    ja = ja || (nm && !strncmp(nm, a, strlen(a)));
                for (const char* a : EpSchleifen)
                    ja = ja || (nm && !strcmp(nm, a));
                for (const char* a : EpGenau)
                    ja = ja || (nm && !strcmp(nm, a));
                if (ja)
                    quellen.insert(i);
            }
            OthelloCompatLog("New Balance: Quest-Erfahrung aus %d Ausloesern und Schleifen gilt fuer beide Helden (P423)", (int)quellen.size());
        }
        return quellen.count(index) != 0;
    }

    // Vor einer Skriptfunktion (Haken auf zCParser::CallFunc, ModNewBalance.cpp): -1 = nicht messen, sonst die Erfahrung des eigenen Helden.
    // -2 (u302, P440): Ein Ereignis des Mitspielers laeuft hier nach - nichts melden, aber merken, was es Personen gab
    int CoopNbEpVor(int index) {
        if (EpLaeuft || index <= 0 || !player || !parser || !CoopNbActive() || (!ServerThread && !ClientThread) || CoopWpIsWorld() || IsLoadingLevel ||
            DlgInvDepth > 0 || !EpQuelle(index))
            return -1;
        EpLaeuft = true;
        NpcInvAussen.clear();
        NpcInvMit = 1;
        return HostEvApplying > 0 ? -2 : player->experience_points;
    }

    void CoopNbEpNach(int index, int vor) {
        EpLaeuft = false;
        NpcInvMit = 0;
        zCPar_Symbol* s = parser->GetSymbol(index);
        if (!s)
            return;
        const std::string quelle(s->name.ToChar());
        GabenMelden(quelle, vor != -2);
        const int ep = player && vor >= 0 ? player->experience_points - vor : 0;
        if (ep <= 0 || ep > 100000)
            return;
        for (const auto& p : EpPersoenlich)
            if (p.ep == ep && quelle == p.quelle)
                return;
        const bool beide = EpStreichen(EpOffen, quelle, ep);
        if (!beide)
            EpHier.push_back({ quelle, ep, GetCurrentMs() });
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "ep";
        j["q"] = quelle;
        j["n"] = ep;
        ReadyToSendJsons.enqueue(j);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] New Balance: %d Erfahrung aus %s an den Mitspieler gemeldet%s (P423)", DiagSeconds(), DiagRole(), ep,
                quelle.c_str(), beide ? ", er hatte sie auch" : "");
    }

    void CoopNbEpEmpfangen(const json& e, const std::string&) {   // SYNC_NB (PacketProcessor.cpp)
        if (!CoopNbActive() || CoopWpIsWorld() || !e.contains("op") || !e["op"].is_string())
            return;
        if (e["op"].get<std::string>() == "gabe")   // u302 (NB37, P440)
            GabenEmpfangen(e);
        if (e["op"].get<std::string>() != "ep")
            return;
        if (!e.contains("q") || !e["q"].is_string() || !e.contains("n") || !e["n"].is_number_integer())
            return;
        const std::string quelle = e["q"].get<std::string>();
        const int ep = e["n"].get<int>();
        if (ep > 0 && ep <= 100000 && !EpStreichen(EpHier, quelle, ep))
            EpOffen.push_back({ quelle, ep, GetCurrentMs() });
    }

    void CoopNbEpPulse() {   // aus CoopNbPulse
        const long long jetzt = GetCurrentMs();
        if (!ServerThread && !ClientThread) {
            EpHier.clear();
            EpOffen.clear();
            GabeHier.clear();
            GabeOffen.clear();
            return;
        }
        GabenPulse();   // u302 (NB37, P440)
        while (!EpHier.empty() && jetzt > EpHier.front().ms + 20000)
            EpHier.erase(EpHier.begin());
        if (EpOffen.empty() || jetzt < EpOffen.front().ms + 4000 || !player || IsLoadingLevel || DlgInvDepth > 0)
            return;
        const EpEintrag x = EpOffen.front();
        EpOffen.erase(EpOffen.begin());
        const int vor = player->experience_points;
        const bool ok = DialogScriptGiveXP(x.ep);
        if (player->experience_points - vor < x.ep)   // das Skript kuerzt in manchen Spielarten - der Mitspieler hat schon gekuerzt gemeldet
            player->experience_points = vor + x.ep;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] New Balance: %d Erfahrung aus %s des Mitspielers gutgeschrieben%s (P423)", DiagSeconds(), DiagRole(), x.ep,
                x.quelle.c_str(), ok ? "" : ", ohne Skript");
    }

    // Coop-Test: der eigene Held bekommt 10 Erfahrung, als kaeme sie aus einem Ausloeser
    bool CoopNbEpProbe() {
        const int i = parser ? parser->GetIndex(zSTRING("EVT_FIRETEST_01_FUNC_S1")) : -1;
        const int vor = CoopNbEpVor(i);
        if (vor < 0)
            return false;
        DialogScriptGiveXP(10);
        CoopNbEpNach(i, vor);
        return true;
    }

#else
    // u301 (NB25): New Balance ist eine Mod von Gothic 2
    void CoopNbEpEmpfangen(const json&, const std::string&) {}

    bool CoopNbEpProbe() {
        return false;
    }
#endif

} // namespace GOTHIC_ENGINE
