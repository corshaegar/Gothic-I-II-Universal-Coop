// u301 (NB23): New Balance - Einstellungen der Mod, die jeder PC fuer sich liest, mit dem Mitspieler vergleichen (docs\COOP-FIXES.md, P421)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // Die Schwierigkeit eines neuen Spiels steht im Spielstand und ist damit auf beiden PCs gleich. Diese Werte dagegen liest jeder PC im laufenden Spiel aus
    // seiner eigenen Gothic.ini (UNION_ABI.DLL: Einstellungs-Objekt; Skripte: RX_ApplyStagger, RX_UpdateBossSpeed, RX_IsOldQuestsActive,
    // RX_BeliarRage_Options). Sind sie verschieden, rechnet der PC, der den Gegner gerade fuehrt, anders als der andere. Der Coop aendert nichts daran, er
    // sagt es beiden Spielern. Namen wie im Menue der Mod; wofuer es dort keinen Punkt gibt, steht der Name aus der Gothic.ini
    struct CoopNbEinstellung {
        const char* abschnitt;
        const char* name;
        const char* de;
        const char* en;
    };

    static const CoopNbEinstellung CoopNbEinstellungen[] = {
        { "AST", "bToggleHardBosses", "Verbesserte KI der Bosse", "Improved boss AI" },
        { "AST", "bBossSpeed", "Bossgeschwindigkeit um 15% erh\xF6" "ht", "Boss speed +15%" },
        { "AST", "bGlobalStaggerEnabled", "Mechanik zum Bet\xE4" "uben von Gegnern", "Enemy stagger mechanic" },
        { "AST", "bRemoveEmptyBodys", "Gepl\xFC" "nderte Monster verschwinden", "Looted monsters vanish" },
        { "AST", "bSafeHumanBodies", "Leere menschliche Leichen nie entfernen", "Never remove empty human corpses" },
        { "AST", "bOldQuestsAvailable", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_AddDamageReduce", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_HardCurse", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_MonstersExp", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_RegenEnemies", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_SpawnMonsters", NULL, NULL },
        { "BELIARS_RAGE", "RX_BeliarRage_Opt_StaminaReduce", NULL, NULL },
    };

    struct CoopNbEinstPartner {
        json werte;
        std::string nick;
        std::string gezeigt;      // die zuletzt gezeigten Unterschiede
        long long zeit = 0;
    };
    static std::map<std::string, CoopNbEinstPartner> CoopNbEinstPartners;

    static int CoopNbEinstLesen(const CoopNbEinstellung& e) {   // ohne Eintrag 0 wie Menu_ReadInt; die 0 hinten: nichts in der Gothic.ini anlegen
        zCOptionSection* s = zoptions ? zoptions->GetSectionByName(zSTRING(e.abschnitt), 0) : NULL;
        zCOptionEntry* x = s ? zoptions->GetEntryByName(s, zSTRING(e.name), 0) : NULL;
        return x ? atoi(x->varValue.ToChar()) : 0;
    }

    json CoopNbEinstStand() {
        json w;
        if (CoopNbActive())
            for (const CoopNbEinstellung& e : CoopNbEinstellungen)
                w[e.name] = CoopNbEinstLesen(e);
        return w;
    }

    // je Unterschied eine Zeile, leer = gleich; werte: Stand des Mitspielers
    static std::vector<std::string> CoopNbEinstVergleich(const json& werte, const std::string& wer) {
        std::vector<std::string> aus;
        if (!werte.is_object())
            return aus;
        for (const CoopNbEinstellung& e : CoopNbEinstellungen) {
            auto x = werte.find(e.name);
            if (x == werte.end() || !x->is_number_integer())
                continue;
            const int hier = CoopNbEinstLesen(e), dort = x->get<int>();
            if (hier == dort)
                continue;
            const bool schalter = (hier == 0 || hier == 1) && (dort == 0 || dort == 1);
            const std::string h = schalter ? std::string(hier ? CoopTr("Ja", "yes") : CoopTr("Nein", "no")) : std::to_string(hier);
            const std::string d = schalter ? std::string(dort ? CoopTr("Ja", "yes") : CoopTr("Nein", "no")) : std::to_string(dort);
            aus.push_back(std::string(e.de ? CoopTr(e.de, e.en) : e.name) + ": " + CoopTr("hier ", "here ") + h + ", " + wer + " " + d);
        }
        return aus;
    }

    static void CoopNbEinstZeigen(CoopNbEinstPartner& p) {
        if (!player || !screen || IsLoadingLevel || CoopWpIsWorld())
            return;   // beim Laden: das naechste Paket (30 s) holt es nach
        const std::vector<std::string> u = CoopNbEinstVergleich(p.werte, p.nick);
        std::string alles;
        for (const std::string& z : u)
            alles += (alles.empty() ? "" : " | ") + z;
        if (alles == p.gezeigt)
            return;
        p.gezeigt = alles;
        zCOLOR farbe(255, 170, 60, 255);
        if (u.empty())
            ChatLog(CoopTr("Die Mod-Einstellungen sind jetzt gleich.", "The mod settings match now."), farbe);
        else {
            ChatLog(CoopTr("Mod-Einstellungen sind verschieden, bitte im Men\xFC gleich einstellen:",
                "Mod settings differ, please set them alike in the menu:"), farbe);
            for (size_t i = 0; i < u.size() && i < 6; i++)
                ChatLog(string(("  " + u[i]).c_str()), farbe);
        }
        OthelloCompatLog("[%lld s, %s] New Balance: Einstellungen der Mod bei %s %s (P421)", DiagSeconds(), DiagRole(), p.nick.c_str(),
            u.empty() ? "wieder wie hier" : ("anders - " + alles).c_str());
    }

    void CoopNbEinstPulse() {   // aus CoopNbPulse
        static long long naechst = 0, gesendet = 0;
        static std::string zuletzt;
        const long long jetzt = GetCurrentMs();
        if (jetzt < naechst || (!ServerThread && !ClientThread) || CoopWpIsWorld())   // der Weltprozess liest dieselbe Gothic.ini wie der Host
            return;
        naechst = jetzt + 3000;
        const json w = CoopNbEinstStand();
        const std::string s = w.dump();
        const bool neu = s != zuletzt;
        if (!neu && jetzt < gesendet + 30000)
            return;
        zuletzt = s;
        gesendet = jetzt;
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "einst";
        j["nick"] = MyNickname.ToChar();
        j["w"] = w;
        ReadyToSendJsons.enqueue(j);
        if (neu)   // hier im Menue geaendert: gleich neu vergleichen, wenn der Mitspieler noch da ist
            for (auto& p : CoopNbEinstPartners)
                if (jetzt - p.second.zeit < 70000)
                    CoopNbEinstZeigen(p.second);
    }

    void CoopNbEinstEmpfangen(const json& e, const std::string& id) {   // SYNC_NB (PacketProcessor.cpp)
        if (!CoopNbActive() || !e.contains("op") || !e["op"].is_string() || e["op"].get<std::string>() != "einst")
            return;
        if (!e.contains("w") || !e["w"].is_object())
            return;
        CoopNbEinstPartner& p = CoopNbEinstPartners[id];
        p.werte = e["w"];
        p.nick = e.contains("nick") && e["nick"].is_string() && !e["nick"].get<std::string>().empty() ? e["nick"].get<std::string>() : id;
        const long long jetzt = GetCurrentMs();
        if (jetzt - p.zeit > 70000)
            p.gezeigt.clear();   // lange still: neu verbunden, Unterschiede wieder zeigen
        p.zeit = jetzt;
        CoopNbEinstZeigen(p);
    }

    // Coop-Test: beide PCs gleich, und ein geaenderter Wert faellt genau einmal auf
    bool CoopNbEinstPruefen(const json& dort, std::string& d) {
        if (!CoopNbActive())
            return true;
        const std::vector<std::string> u = CoopNbEinstVergleich(dort, "Partner");
        json falsch = CoopNbEinstStand();
        falsch["bBossSpeed"] = CoopNbEinstLesen(CoopNbEinstellungen[1]) ? 0 : 1;
        const size_t n = CoopNbEinstVergleich(falsch, "Partner").size();
        d += "; Einstellungen der Mod: " + std::to_string(dort.is_object() ? dort.size() : 0) + " Werte vom Partner, " + std::to_string(u.size())
            + " verschieden" + (u.empty() ? std::string() : " (" + u[0] + ")") + ", Gegenprobe " + std::to_string(n) + " (soll 1, P421)";
        return dort.is_object() && !dort.empty() && u.empty() && n == 1;
    }

#else
    // u301 (NB23): New Balance ist eine Mod von Gothic 2
    json CoopNbEinstStand() {
        return json();
    }

    void CoopNbEinstEmpfangen(const json&, const std::string&) {}

    bool CoopNbEinstPruefen(const json&, std::string&) {
        return true;
    }
#endif

} // namespace GOTHIC_ENGINE
