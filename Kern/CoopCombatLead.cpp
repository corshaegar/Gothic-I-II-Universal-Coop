// Supported with union (c) 2020 Union team
// Union SOURCE file

namespace GOTHIC_ENGINE {

    // --- v72: Kampf-Uebergabe - der Client rechnet NPCs, die gegen ihn kaempfen (21.10.2026) --------------------------------
    //
    // Nutzer: "Als naechstes implementiere die Client-Trefferlogik. Also der Client soll den Kampf selbst berechnen, unabhaengig
    // vom Host. Somit haetten wir die beste Trefferlogik." Gewaehlt: Kampf-Uebergabe. Und: "es gab schon vorher Bugs, bei denen
    // der Client gegen Monster kaempfen musste, die beim Host nicht waren - deren Kampflogik wurde bereits vom Client komplett
    // uebernommen. Jetzt muss man das quasi uebertragen auf NPCs/Monster, die wirklich beim Host sind."
    //
    // Bis v71 fuehrte der Host jeden NPC: seine KI entschied beim Host, wann er zuschlaegt, getroffen wurde dort die (verzoegerte)
    // Figur des Clients; erst dann pruefte der Client (v53, CoopHitAuthority.cpp). Beim Client lief fuer die NPC-Kopie keine
    // Kampf-KI (C16), Animationen und Lage kamen vom Host.
    //
    // Jetzt, allgemein (GT): Greift ein vom Host gefuehrter NPC die Figur eines Clients an (Angriffszustand ZS_ATTACK, ZS_MM_ATTACK,
    // ZS_MM_ATTACKMAGE oder ZS_ORC_ATTACK, Gegner = Figur, hoechstens 30 m entfernt), gibt der Host ihn an diesen Client ab:
    // - Host: NPC aus BroadcastNpcs (er sendet ihn nicht mehr), KI angehalten (Auftraege und Zustand geloescht; Kampfzustaende
    //   und eigene Animationen wie beim Client gesperrt - Hooks.cpp), er wird Puppe: RemoteNpc wendet Lage, Blickrichtung,
    //   Animationen, Waffenmodus und HP vom Client an. Paket NPC_LEAD "give" an den Client.
    // - Client: RemoteNpc weg, eigener LocalNpc sendet den NPC (Pakete mit "lead"; der Host prueft den Absender und verteilt sie mit
    //   id = NPC an die anderen). Die eigene KI laeuft (Gegner = eigener Held, Kampfzustand wie beim Host) - Schlaege, Paraden,
    //   Treffer und Schaden rechnet seine Engine, ohne Umweg ueber den Host. Treffer am eigenen Helden meldet er wie bisher
    //   (SYNC_HIT_RESULT); eigene Treffer auf den NPC ebenso (Host spielt sie nach - EP, Bewusstlos, Tod wie bisher).
    // - Rueckgabe ("back" mit Lage, HP, Zustand und Ziel): NPC tot oder bewusstlos (nach 0,6 s, damit die Treffer vorher beim Host
    //   sind), Ziel ist nicht mehr der eigene Held (z. B. vom Host getroffen - wie beim Host mit 2/3 Wahrscheinlichkeit), 2 s kein
    //   Kampfzustand, weiter als 45 m, Pause, oder der NPC ist weg. Der Host setzt die KI mit diesem Ziel fort; ist es die Figur
    //   eines anderen Clients, geht der NPC dorthin weiter. Trennt der Client oder spricht der Host-Held mit dem NPC, holt der
    //   Host ihn zurueck ("take").
    // Abschaltbar: GothicCoopConfig.json "coopCombatLead": false (dann wie v71).

    // Aus Hooks.cpp / PacketProcessor.cpp / Server.cpp / Plugin.cpp / VisibleNpcsUpdater.cpp / CoopDifficulty.cpp
    bool CoopLeadIsRemote(oCNpc* npc);
    bool CoopLeadIsMine(oCNpc* npc);
    void CoopNoWhirl(oCNpc* npc);   // v100 (C21, Hooks.cpp): ZS_ATTACK-Neustart ohne Ueberraschungs-Sprung

    // u293 (P390, Othello-Test u292 19.11.: "Die Gegner greifen den Client nicht an", "der Client kann in Haeuser eindringen und die
    // NPCs reagieren nicht", "NPCs in Betten kann der Client nicht ansprechen"): Gothic fuehrt Reaktionen auf den Spieler nur fuer den
    // eigenen Helden aus (Npc_IsPlayer, Haltung zum Spieler, Raum-Wahrnehmung); beim Host ist der Client nur eine neutrale Figur. Beim
    // Client sperrt GT jede Reaktion, weil der Host den NPC fuehrt (C16, Hooks.cpp) - 430-mal "Kampf-KI hier aus" im Log. Jetzt fragt der
    // Client den Host nach dem NPC ("want"); der Host gibt ihn ab (wie im Kampf), der Client startet genau den gewuenschten Zustand mit
    // OTHER = eigener Held. Die Namensliste gilt in allen Bauten (nur Vergleich).
    bool CoopWpMirroring();   // CoopWorldProcess.cpp
    std::string CoopDialogLockOwner(oCNpc* npc);   // CoopDialogSync.cpp (u293)

    bool CoopLeadWantStateName(const char* n) {
        static const char* list[] = { "ZS_ATTACK", "ZS_MM_ATTACK", "ZS_MM_ATTACKMAGE", "ZS_ORC_ATTACK", "ZS_ASSESSENEMY", "ZS_MM_ASSESSENEMY",
            "ZS_ASSESSFIGHTER", "ZS_PROCLAIMANDPUNISH", "ZS_CLEARROOM", "ZS_OBSERVEINTRUDER", "ZS_WAKEUP", "ZS_CATCHTHIEF",
            "ZS_REACTTOWEAPON", "ZS_MM_THREATENENEMY", "ZS_MM_HUNT" };
        if (!n)
            return false;
        for (const char* s : list)
            if (_stricmp(n, s) == 0)
                return true;
        return false;
    }

#if COOP_BUILD(CombatLead)   // u3: bis u2 nur G1 - Freigabe je Engine in CoopCore.cpp

    struct CoopLeadHostEntry {
        std::string owner;   // FRIEND_n
        oCNpc* npc;
        long long since;
        long long lastMs;    // v98: letztes Lebenszeichen des Besitzers (Paket mit "lead" oder "alive")
    };
    struct CoopLeadMineEntry {
        oCNpc* npc;
        LocalNpc* local;
        long long since;
        long long downSince;   // tot/bewusstlos seit
        long long idleSince;   // ohne Kampfzustand seit
        long long aliveMs;     // v98: zuletzt "alive" an den Host
    };
    static std::map<std::string, CoopLeadHostEntry> CoopLeadsHost;   // Host: NPC-Name -> fuehrender Client
    static std::map<std::string, long long> CoopLeadCooldown;        // Host: NPC-Name -> nicht vor ... wieder abgeben
    static std::map<std::string, CoopLeadMineEntry> CoopLeadsMine;   // Client: selbst gefuehrte NPCs
    static std::set<oCNpc*> CoopLeadRemoteSet, CoopLeadMineSet;       // schnelle Abfrage in den Haken
    // u299 (NB19, 2. Lauf zu zweit, Schritt 104: Treffer 60 -> 55, danach stand das Tier wieder bei 60): Der erste Treffer und die Uebergabe
    // ueberschneiden sich. Das getroffene Tier will sofort reagieren, die Anfrage geht VOR dem Treffer hinaus (gemessen wird er erst zwei
    // Bilder spaeter). Der Host uebergibt mit seinem Stand von vorher und uebergeht den Treffer danach, weil schon der Client fuehrt. Darum
    // merkt sich der Client, was sein letzter Treffer uebrig liess, und nimmt bei der Uebernahme den kleineren Wert
    struct CoopLeadOwnHitEntry {
        int hp;
        long long ms;
    };
    static std::map<std::string, CoopLeadOwnHitEntry> CoopLeadOwnHits;
    static bool CoopLeadCfgRead = false, CoopLeadOn = true;
    static long long CoopLeadNextHostMs = 0, CoopLeadNextMineMs = 0;
    static unsigned long CoopLeadGiven = 0, CoopLeadReturned = 0;
    static const float CoopLeadGiveRange = 3000.f;   // Abstand NPC - Figur beim Abgeben
    static const float CoopLeadKeepRange = 4500.f;   // Abstand NPC - eigener Held, bis der Client zurueckgibt
    static const long long CoopLeadHoldMs = 1500;    // so lange mindestens behalten (ausser tot/bewusstlos/weg)
    // v98 (C18c): Test v97 - der Client lud nach der gemeinsamen Sicherung ("Welt uebernehmen") und vergass dabei seine drei
    // gefuehrten NPCs (CoopLeadClear "Laden"), ohne es dem Host zu sagen. Der Host hielt sie bis zur Trennung fuer "beim
    // Client": Kampf-KI aus, eigene Treffer zurueckgesetzt (die Puppe setzte die HP immer wieder auf den letzten Wert vom
    // Client), Orry lag mit HP 996 bewusstlos und nahm keinen Schaden mehr. Jetzt: beim Vergessen "back"/"take" an den Partner,
    // der Client meldet jeden gefuehrten NPC jede Sekunde ("alive"), und der Host holt ihn nach 5 s ohne Lebenszeichen zurueck.
    static const long long CoopLeadAliveMs = 1000;
    static const long long CoopLeadSilentMs = 5000;
    // v100: K.o.-Wache (CoopKoWatchPulse, unten)
    struct CoopKoWatchEntry { oCNpc* npc; std::string name; long long t0; int stage; };
    static CoopKoWatchEntry CoopKoWatch = { NULL, std::string(), 0, 0 };
    static bool CoopKoWasDown = false;
    // u302 (NB28, P427): Friedensregeln (Ork-Orkruestung, Untotenschild/CONVERTTOUNDEAD, Innos' Auge
    // fuer Drachen) pruefen im Skript NPC_ISPLAYER(OTHER). Beim Host ist die Figur des
    // Mitspielers ein NPC, kein Spieler -- die Regeln greifen nicht, und der NPC greift an.
    // Der Host fragt den PC, der die Figur besitzt, was dessen Held entscheiden wuerde.
    struct CoopLeadPeaceEntry {
        long long gefragt;   // wann die Frage hinausging (0 = keine offen)
        long long ruhe;      // bis wann Ruhe ("friede" r=1)
        long long selbst;    // bis wann der Host selbst urteilt (r=0 / keine Antwort)
        long long lastMs;    // letzte Verwendung (Aufraeumen > 300 Eintraege)
        long long neu;       // u306 (P470): bis wann warten - dort gibt es den NPC noch nicht ("friede" r=2)
        int neuMal;          // u306 (P470): so oft schon gewartet
    };
    static std::map<std::string, CoopLeadPeaceEntry> CoopLeadPeaceMap;   // Host: "NPC|Owner"
    static std::map<std::string, long long> CoopLeadSchau;               // Client: NPC-Name -> ms
    static unsigned long CoopLeadFriedeZahl = 0;
    static CoopDiagBudget CoopLeadPeaceBHost = { 0, 0 }, CoopLeadPeaceBClient = { 0, 0 };
    static std::set<std::string> CoopLeadPeaceGemeldet;                  // Client: NPCs, fuer die schon eine Zeile im Log steht
    bool CoopNbActive();   // Mods\ModNewBalance.cpp

    static void CoopLeadReadConfig() {
        if (CoopLeadCfgRead)
            return;
        CoopLeadCfgRead = true;
        if (CoopConfig.contains("coopCombatLead") && CoopConfig["coopCombatLead"].is_boolean())
            CoopLeadOn = CoopConfig["coopCombatLead"].get<bool>();
        OthelloCompatLog("[%lld s, %s] Kampf-Uebergabe: %s (coopCombatLead)", DiagSeconds(), DiagRole(), CoopLeadOn ? "an" : "aus");
    }

    static void LeadLog(const char* fmt, ...) {
        static CoopDiagBudget budget = { 0, 0 };
        if (!CoopDiagAllow(budget, 60))
            return;
        char buf[700];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] Kampf-Uebergabe: %s", DiagSeconds(), DiagRole(), buf);
    }

    static void LeadSend(json& j) {
        j["type"] = SYNC_NPC_LEAD;
        j["id"] = MyselfId.ToChar();
        CoopTraceCount(TRACE_SENT, SYNC_NPC_LEAD);
        ReadyToSendJsons.enqueue(j);
    }

    // Angriffszustaende, in denen der Host abgibt
    static bool LeadAttackState(const char* n) {
        return n && (_stricmp(n, "ZS_ATTACK") == 0 || _stricmp(n, "ZS_MM_ATTACK") == 0 || _stricmp(n, "ZS_MM_ATTACKMAGE") == 0 ||
            _stricmp(n, "ZS_ORC_ATTACK") == 0);
    }

    // Kampf- und Reaktionszustaende (wie C16, Hooks.cpp) - so lange behaelt der Client den NPC
    // u26 (G2-SKRIPTABGLEICH.md B1): + G2 ZS_REACTTOWEAPON, ZS_MM_THREATENENEMY, ZS_MM_HUNT
    static bool LeadCombatState(const char* n) {
        static const char* list[] = { "ZS_ATTACK", "ZS_ASSESSENEMY", "ZS_ASSESSFIGHTER", "ZS_ASSESSFIGHTERWAIT", "ZS_REACTTODAMAGE",
            "ZS_PROCLAIMANDPUNISH", "ZS_FLEE", "ZS_GOTOFIGHT", "ZS_WATCHFIGHT", "ZS_ORC_WATCHFIGHT", "ZS_BERZERK",
            "ZS_MM_ATTACK", "ZS_MM_ATTACKMAGE", "ZS_MM_ASSESSENEMY", "ZS_MM_FLEE", "ZS_ORC_ATTACK", "ZS_REACTTOWEAPON",
            "ZS_MM_THREATENENEMY", "ZS_MM_HUNT" };
        if (!n)
            return false;
        for (const char* s : list)
            if (_stricmp(n, s) == 0)
                return true;
        return false;
    }

    // u293 (P390): Raum-, Weck-, Dieb- und Gespraechszustaende - so lange behaelt der Client einen uebernommenen NPC zusaetzlich
    static bool LeadReactKeepState(const char* n) {
        static const char* list[] = { "ZS_CLEARROOM", "ZS_OBSERVEINTRUDER", "ZS_WAKEUP", "ZS_CATCHTHIEF", "ZS_TALK" };
        if (!n)
            return false;
        for (const char* s : list)
            if (_stricmp(n, s) == 0)
                return true;
        return false;
    }

    static std::map<std::string, long long> CoopLeadWantMs;   // Client: NPC-Name -> zuletzt angefragt (P390)

    static int LeadAivIndex(const char* name, int fallback) {
        zCPar_Symbol* s = parser ? parser->GetSymbol(name) : NULL;
        int v = fallback;
        if (s)
            s->GetValue(v, 0);
        return (v >= 0 && v < COOP_AIV_MAX) ? v : -1;   // u3: G1 50, G2 100
    }

    // Begleiter und Beschwoerungen des Spielers (AIV_PARTYMEMBER / AIV_MM_PARTYMEMBER) bleiben beim Host
    static bool LeadIsParty(oCNpc* npc) {
        static int aivParty = -2, aivMmParty = -2;
        if (aivParty == -2) {
            aivParty = LeadAivIndex("AIV_PARTYMEMBER", COOP_ENGINE_SWITCH(36, 36, 15, 15));
            aivMmParty = LeadAivIndex("AIV_MM_PARTYMEMBER", COOP_ENGINE_SWITCH(23, 23, -1, -1));   // u16: G2 kennt es nicht (23 = AIV_WAITBEFOREATTACK)
        }
        return (aivParty >= 0 && npc->aiscriptvars[aivParty]) || (aivMmParty >= 0 && npc->aiscriptvars[aivMmParty]);
    }

    static oCNpc* LeadNpcByName(const std::string& n) {
        auto it = UniqueNameToNpcList.find(string(n.c_str()));
        return it != UniqueNameToNpcList.end() ? it->second : NULL;
    }

    // Name fuer das Paket: eigener Held = eigene Kennung, Figuren = Spielername, sonst GT-Name des NPCs
    static std::string LeadNameOf(oCNpc* n) {
        if (!n)
            return std::string();
        if (n == player)
            return std::string(MyselfId.ToChar());
        auto p = PlayerNpcs.find(n);
        if (p != PlayerNpcs.end())
            return std::string(p->second.ToChar());
        auto u = NpcToUniqueNameList.find(n);
        return u != NpcToUniqueNameList.end() ? std::string(u->second.ToChar()) : std::string();
    }

    // Gegenstueck: Spielername/GT-Name -> NPC hier ("HOST" ist beim Host der eigene Held)
    static oCNpc* LeadTargetByName(const std::string& n) {
        if (n.empty())
            return NULL;
        if (n == MyselfId.ToChar())
            return player;
        auto p = PlayerNameToNpc.find(string(n.c_str()));
        if (p != PlayerNameToNpc.end())
            return p->second;
        return LeadNpcByName(n);
    }

    static bool LeadInWorld(oCNpc* npc) {
        return npc && npc->GetHomeWorld() && npc->vobLeafList.GetNum() > 0 && npc->GetModel();
    }

    // u302 (NB28, P427), Host: ein NPC sieht die Figur des Mitspielers - ob er sie in Ruhe laesst,
    // entscheidet der PC der Figur. true = Host urteilt nicht selbst (Original unterdrueckt),
    // false = Original aufrufen wie bisher.
    bool CoopLeadFrageMitspieler(oCNpc* npc, oCNpc* figur) {
        if (!CoopNbActive() || !ServerThread || !CoopLeadOn || !player || IsCoopPaused ||
            IsLoadingLevel || CoopWpMirroring())
            return false;
        if (!npc || npc == player || PlayerNpcs.count(npc))
            return false;
        if (!figur || !PlayerNpcs.count(figur) || figur->IsDead() || figur->IsUnconscious())
            return false;
        const std::string nn = LeadNameOf(npc);
        const std::string owner = LeadNameOf(figur);
        if (nn.empty() || owner.empty() || LeadIsParty(npc))
            return false;
        const std::string key = nn + "|" + owner;
        if (CoopLeadsHost.count(nn))
            return true;   // NPC schon beim Client -- dort entscheidet er selbst
        auto it = CoopLeadPeaceMap.find(key);
        long long now = CurrentMs;
        if (it != CoopLeadPeaceMap.end()) {
            CoopLeadPeaceEntry& e = it->second;
            e.lastMs = now;
            if (now < e.selbst)
                return false;
            if (now < e.ruhe || now < e.neu)
                return true;
            if (e.gefragt && now - e.gefragt < 1500)
                return true;
            if (e.gefragt) {   // keine Antwort bekommen
                e.selbst = now + 10000;
                e.gefragt = 0;
                if (CoopDiagAllow(CoopLeadPeaceBHost, 20))
                    OthelloCompatLog("[%lld s, %s] Friedensregel: %s sieht %s, von dort keine Antwort - der Host rechnet 10 s selbst (P427)",
                        DiagSeconds(), DiagRole(), nn.c_str(), owner.c_str());
                return false;
            }
        }
        else if (CoopLeadPeaceMap.size() > 300) {
            for (auto ri = CoopLeadPeaceMap.begin(); ri != CoopLeadPeaceMap.end();) {
                if (now - ri->second.lastMs > 30000)
                    ri = CoopLeadPeaceMap.erase(ri);
                else
                    ++ri;
            }
        }
        json j;
        j["op"] = "schau";
        j["to"] = owner;
        j["n"] = nn;
        static const int aivFrei = LeadAivIndex("AIV_ENEMYOVERRIDE", -1);   // hier schon freigegeben (0) - gilt dann auch dort
        if (aivFrei >= 0 && !npc->aiscriptvars[aivFrei])
            j["frei"] = 1;
        LeadSend(j);
        CoopLeadPeaceEntry& neu = CoopLeadPeaceMap[key];   // ruhe bleibt stehen (abgelaufen) - nur die erste Antwort kommt ins Log
        neu.gefragt = now;
        neu.lastMs = now;
        return true;
    }

    // RemoteNpc eines NPCs entfernen, ohne den NPC zu loeschen (DESTROY_NPC wuerde ihn aus der Welt nehmen)
    static void LeadDropRemote(const std::string& n) {
        auto s = SyncNpcs.find(string(n.c_str()));
        if (s == SyncNpcs.end())
            return;
        RemoteNpc* r = s->second;
        SyncNpcs.erase(s);
        delete r;
    }

    // Lage hart setzen wie RemoteNpc::UpdateNpcPosition bei grossem Abstand
    static void LeadSetPos(oCNpc* npc, const zVEC3& pos) {
        if ((pos - npc->GetPositionWorld()).LengthApprox() < 50.f)
            return;
        const bool inMove = npc->isInMovementMode != 0;
        if (inMove) {
#if ENGINE >= Engine_G2
            npc->EndMovement(false);   // u3: G2/G2A EndMovement(int) - wie RemoteNpc::UpdateNpcPosition (upstream)
#else
            npc->EndMovement();
#endif
        }
        npc->SetCollDet(FALSE);
        npc->trafoObjToWorld.SetTranslation(pos);
        npc->SetCollDet(TRUE);
        if (inMove)
            npc->BeginMovement();
    }

    bool CoopLeadIsRemote(oCNpc* npc) {
        return npc && ServerThread && CoopLeadRemoteSet.count(npc) != 0;
    }

    bool CoopLeadIsMine(oCNpc* npc) {
        return npc && ClientThread && !ServerThread && CoopLeadMineSet.count(npc) != 0;
    }

    // ===== Host =====================================================================================================

    static void LeadGive(oCNpc* npc, const std::string& n, const std::string& owner, const std::string& st, float dist) {
        CoopLeadsHost[n] = { owner, npc, CurrentMs, CurrentMs };
        CoopLeadRemoteSet.insert(npc);
        auto b = BroadcastNpcs.find(string(n.c_str()));
        if (b != BroadcastNpcs.end()) {
            if (b->second)
                b->second->destroyed = true;
            BroadcastNpcs.erase(b);
        }
        if (!SyncNpcs.count(string(n.c_str())) || !SyncNpcs[string(n.c_str())])
            addSyncedNpc(string(n.c_str()));
        json j;
        j["op"] = "give";
        j["to"] = owner;
        j["n"] = n;
        j["st"] = st;
        j["hp"] = npc->GetAttribute(NPC_ATR_HITPOINTS);
        j["hpmax"] = npc->GetAttribute(NPC_ATR_HITPOINTSMAX);
        j["wm"] = npc->GetWeaponMode();
        LeadSend(j);
        // ab jetzt Puppe: eigene KI anhalten (Kampfzustaende und eigene Animationen sperrt Hooks.cpp)
        npc->GetEM()->KillMessages();
        npc->ClearEM();
        npc->state.ClearAIState();
        CoopLeadGiven++;
        LeadLog("%s an %s uebergeben (%s, %.1f m) - dessen PC rechnet jetzt KI, Schlaege und Treffer", n.c_str(), owner.c_str(),
            st.c_str(), dist / 100.f);
    }

    // Host nimmt den NPC zurueck (ohne Daten vom Client): KI frei, Tagesablauf - die Wahrnehmungen holen ihn ggf. wieder in den Kampf
    static void LeadHostReclaim(std::map<std::string, CoopLeadHostEntry>::iterator it, const char* why, bool tell) {
        const std::string n = it->first;
        const std::string owner = it->second.owner;
        oCNpc* npc = it->second.npc;
        CoopLeadRemoteSet.erase(npc);
        CoopLeadsHost.erase(it);
        CoopLeadCooldown[n] = CurrentMs + 3000;
        LeadDropRemote(n);
        if (tell) {
            json j;
            j["op"] = "take";
            j["to"] = owner;
            j["n"] = n;
            LeadSend(j);
        }
        if (npc && LeadNpcByName(n) == npc && !npc->IsDead() && !npc->IsUnconscious()) {
            npc->GetEM()->KillMessages();
            npc->ClearEM();
            npc->state.ClearAIState();
        }
        LeadLog("%s von %s zurueckgeholt (%s)", n.c_str(), owner.c_str(), why);
    }

    static void LeadHostPulse() {
        if (CurrentMs < CoopLeadNextHostMs)
            return;
        CoopLeadNextHostMs = CurrentMs + 200;
        // bestehende: NPC noch da, Besitzer noch verbunden, Host-Held spricht nicht mit ihm?
        for (auto it = CoopLeadsHost.begin(); it != CoopLeadsHost.end();) {
            oCNpc* npc = it->second.npc;
            if (LeadNpcByName(it->first) != npc) {
                CoopLeadRemoteSet.erase(npc);
                LeadLog("%s nicht mehr in der Welt - Fuehrung durch %s endet", it->first.c_str(), it->second.owner.c_str());
                json j;
                j["op"] = "take";
                j["to"] = it->second.owner;
                j["n"] = it->first;
                LeadSend(j);
                LeadDropRemote(it->first);
                it = CoopLeadsHost.erase(it);
                continue;
            }
            if (!PlayerNameToNpc.count(string(it->second.owner.c_str()))) {
                auto next = std::next(it);
                LeadHostReclaim(it, "Figur des Besitzers fehlt", true);
                it = next;
                continue;
            }
            if (IsPlayerTalkingWithNpc(npc) || CoopNpcInDialogWithPlayer(npc)) {
                auto next = std::next(it);
                LeadHostReclaim(it, "Host-Held spricht mit ihm", true);
                it = next;
                continue;
            }
            if (CurrentMs - it->second.lastMs > CoopLeadSilentMs) {   // v98 (C18c)
                auto next = std::next(it);
                LeadHostReclaim(it, "seit 5 s kein Lebenszeichen vom Client", true);
                it = next;
                continue;
            }
            ++it;
        }
        if (!CoopLeadOn)
            return;
        // neue: vom Host gefuehrte NPCs im Angriff auf eine Figur
        struct Cand { oCNpc* npc; std::string n, owner, st; float dist; };
        std::vector<Cand> cands;
        for (auto& kv : BroadcastNpcs) {
            LocalNpc* ln = kv.second;
            oCNpc* npc = ln ? ln->npc : NULL;
            if (!npc || ln->destroyed || npc->IsDead() || npc->IsUnconscious() || !LeadInWorld(npc))
                continue;
            oCNpc* en = npc->enemy;
            if (!en || !PlayerNpcs.count(en) || en->IsDead() || en->IsUnconscious())
                continue;
            const char* st = npc->state.curState.name.ToChar();
            if (!LeadAttackState(st) || LeadIsParty(npc) || IsPlayerTalkingWithNpc(npc) || CoopNpcInDialogWithPlayer(npc))
                continue;
            string key = kv.first;   // Schluessel ist const, ToChar nicht
            const std::string n = key.ToChar();
            auto cd = CoopLeadCooldown.find(n);
            if (cd != CoopLeadCooldown.end() && cd->second > CurrentMs)
                continue;
            const float dist = (npc->GetPositionWorld() - en->GetPositionWorld()).LengthApprox();
            if (dist > CoopLeadGiveRange)
                continue;
            cands.push_back({ npc, n, std::string(PlayerNpcs[en].ToChar()), std::string(st), dist });
        }
        for (auto& c : cands)
            LeadGive(c.npc, c.n, c.owner, c.st, c.dist);
    }

    static void LeadHostBack(json& e, const std::string& id, const std::string& n) {
        auto it = CoopLeadsHost.find(n);
        if (it == CoopLeadsHost.end() || it->second.owner != id)
            return;
        oCNpc* npc = it->second.npc;
        const long long held = CurrentMs - it->second.since;
        CoopLeadsHost.erase(it);
        CoopLeadRemoteSet.erase(npc);
        LeadDropRemote(n);
        CoopLeadReturned++;
        const std::string why = e.contains("why") && e["why"].is_string() ? e["why"].get<std::string>() : std::string("-");
        const bool notHere = why == "nicht hier";
        CoopLeadCooldown[n] = CurrentMs + (notHere ? 5000 : 1500);
        if (!npc || LeadNpcByName(n) != npc) {
            LeadLog("%s von %s zurueck (%s) - hier nicht mehr in der Welt", n.c_str(), id.c_str(), why.c_str());
            return;
        }
        const bool dead = e.contains("dead") && e["dead"].is_number() && e["dead"].get<int>() != 0;
        const bool unc = e.contains("unc") && e["unc"].is_number() && e["unc"].get<int>() != 0;
        if (e.contains("x") && e["x"].is_number() && e.contains("y") && e.contains("z"))
            LeadSetPos(npc, zVEC3(e["x"].get<float>(), e["y"].get<float>(), e["z"].get<float>()));
        if (e.contains("h") && e["h"].is_number()) {
            npc->ResetRotationsWorld();
            npc->RotateWorldY(e["h"].get<float>());
        }
        if (!npc->IsDead() && e.contains("hp") && e["hp"].is_number() && e.contains("hpmax") && e["hpmax"].is_number()) {
            const int hp = e["hp"].get<int>(), hpmax = e["hpmax"].get<int>();
            if (hpmax > 0)
                npc->SetAttribute(NPC_ATR_HITPOINTSMAX, hpmax);
            if (hp > 0)
                npc->SetAttribute(NPC_ATR_HITPOINTS, hp);
        }
        const std::string st = e.contains("st") && e["st"].is_string() ? e["st"].get<std::string>() : std::string();
        const std::string en = e.contains("en") && e["en"].is_string() ? e["en"].get<std::string>() : std::string();
        const char* how = "Tagesablauf";
        if (dead) {
            if (!npc->IsDead())
                CoopKillNoXp(npc, NULL, "beim fuehrenden Client gestorben");   // Treffer mit EP kamen vorher als Nachspielen
            how = "tot";
        }
        else if (unc) {
            if (!npc->IsUnconscious() && !npc->IsDead()) {
                npc->SetWeaponMode2(NPC_WEAPON_NONE);
                CoopStopMobUse(npc, "vor dem K.o. (Rueckgabe)");   // v74 (RemoteNpc.cpp)
                npc->DropUnconscious(1, npc);   // ohne Taeter - EP kamen mit dem nachgespielten Treffer
                // u291 (P385, Nutzer 18.11.: "Lefty hat keinen Dialog, obwohl es normalerweise einen geben sollte"): Othellos ZS_UNCONSCIOUS
                // setzt AIV_WASDEFEATEDBYSC nur, wenn OTHER der Spieler oder ein Partymitglied ist - hier ist der Taeter der NPC selbst, der
                // Dialog (z. B. DIA_Lefty_PERM) verlangt den Wert aber. Besiegte ein Coop-Held den NPC (Ziel aus dem Paket, sonst der
                // fuehrende Client), den Wert setzen; keine Erfahrungspunkte (die kamen mit dem nachgespielten Treffer)
                static int aivBesiegt = -2;
                if (aivBesiegt == -2)
                    aivBesiegt = LeadAivIndex("AIV_WASDEFEATEDBYSC", 19);
                oCNpc* besieger = LeadTargetByName(en);
                if (!besieger && en.empty())
                    besieger = LeadTargetByName(id);
                if (aivBesiegt >= 0 && besieger && (besieger == player || PlayerNpcs.count(besieger))) {
                    const int vorher = npc->aiscriptvars[aivBesiegt];
                    npc->aiscriptvars[aivBesiegt] = 1;
                    LeadLog("%s: AIV_WASDEFEATEDBYSC (%d) von %d auf %d gesetzt - besiegt von %s (P385)", n.c_str(), aivBesiegt, vorher,
                        npc->aiscriptvars[aivBesiegt], en.empty() ? id.c_str() : en.c_str());
                }
            }
            how = "bewusstlos";
        }
        else if (!npc->IsDead() && !npc->IsUnconscious()) {
            npc->GetEM()->KillMessages();
            npc->ClearEM();
            oCNpc* target = LeadTargetByName(en);
            if (target && target != npc && !target->IsDead() && LeadCombatState(st.c_str())) {
                if (npc->IsHuman())
                    npc->SetTmpAttitude(NPC_ATT_HOSTILE);
                npc->SetEnemy(target);
                CoopNoWhirl(npc);   // v100 (C21)
                npc->state.StartAIState(zSTRING(LeadAttackState(st.c_str()) ? st.c_str() : (npc->IsHuman() ? "ZS_ATTACK" : "ZS_MM_ATTACK")),
                    FALSE, 0, 0.f, FALSE);
                how = "Kampf geht beim Host weiter";
            }
            else
                npc->state.ClearAIState();
        }
        LeadLog("%s von %s zurueck nach %.1f s (%s; Ziel %s, %s) - %s", n.c_str(), id.c_str(), held / 1000.f, why.c_str(),
            en.empty() ? "-" : en.c_str(), st.empty() ? "-" : st.c_str(), how);
    }

    // u293 (P390), Host: ein Client bittet um einen NPC, der auf seinen Helden reagieren will - abgeben, wenn er frei ist
    static void LeadHostWant(json& e, const std::string& id, const std::string& n) {
        const std::string st = e.contains("st") && e["st"].is_string() ? e["st"].get<std::string>() : std::string();
        oCNpc* npc = LeadNpcByName(n);
        {   // u302 (NB28, P427): das ist auch die Antwort auf eine offene Frage
            const std::string pk = n + "|" + id;
            auto pi = CoopLeadPeaceMap.find(pk);
            if (pi != CoopLeadPeaceMap.end()) {
                pi->second.gefragt = 0;
                pi->second.ruhe = 0;
            }
        }
        oCNpc* fig = NULL;
        {
            auto f = PlayerNameToNpc.find(string(id.c_str()));
            if (f != PlayerNameToNpc.end())
                fig = f->second;
        }
        const char* nein = NULL;
        float dist = 0.f;
        if (!CoopLeadOn)
            nein = "Kampf-Uebergabe aus";
        else if (!CoopLeadWantStateName(st.c_str()))
            nein = "kein Reaktionszustand";
        else if (!npc || !LeadInWorld(npc) || npc == player || PlayerNpcs.count(npc))
            nein = "NPC nicht hier";
        else if (!fig || fig->IsDead() || fig->IsUnconscious())
            nein = "Figur nicht da oder am Boden";
        else if (npc->IsDead() || npc->IsUnconscious())
            nein = "NPC liegt";
        else if (CoopLeadsHost.count(n))
            nein = "schon bei einem Client";
        else {
            auto cd = CoopLeadCooldown.find(n);
            if (cd != CoopLeadCooldown.end() && cd->second > CurrentMs)
                nein = "gerade zurueckgegeben";
        }
        if (!nein && LeadIsParty(npc))
            nein = "Begleiter";
        if (!nein && (IsPlayerTalkingWithNpc(npc) || CoopNpcInDialogWithPlayer(npc)))
            nein = "Host spricht mit ihm";
        if (!nein) {
            const std::string owner = CoopDialogLockOwner(npc);
            if (!owner.empty() && owner != id)
                nein = "spricht mit einem anderen";
        }
        if (!nein && LeadAttackState(npc->state.curState.name.ToChar()) && npc->enemy && npc->enemy != fig && !npc->enemy->IsDead() &&
            !npc->enemy->IsUnconscious())
            nein = "kaempft gegen einen anderen";
        if (!nein) {
            dist = (npc->GetPositionWorld() - fig->GetPositionWorld()).LengthApprox();
            if (dist > CoopLeadKeepRange)
                nein = "zu weit von der Figur";
        }
        if (nein) {
            static CoopDiagBudget budgetNein = { 0, 0 };
            if (CoopDiagAllow(budgetNein, 20))
                OthelloCompatLog("[%lld s, %s] Reaktion: %s auf %s (%s) abgelehnt - %s (P390)", DiagSeconds(), DiagRole(), n.c_str(), id.c_str(),
                    st.c_str(), nein);
            // u302 (NB28, P427): Er wuerde den Mitspieler angreifen, kann ihm aber nicht uebergeben werden - dann rechnet der Host kurz selbst,
            // sonst liesse der NPC ihn in Ruhe, solange der Grund besteht
            auto pi = CoopLeadPeaceMap.find(n + "|" + id);
            if (pi != CoopLeadPeaceMap.end())
                pi->second.selbst = CurrentMs + 3000;
            return;
        }
        if (npc->GetInteractMob() || npc->interactItem)
            CoopStopMobUse(npc, "Reaktion eines Clients (P390)");
        LeadGive(npc, n, id, st, dist);
        static CoopDiagBudget budgetJa = { 0, 0 };
        if (CoopDiagAllow(budgetJa, 30))
            OthelloCompatLog("[%lld s, %s] Reaktion: %s reagiert auf %s (%s) - an %s uebergeben (P390)", DiagSeconds(), DiagRole(), n.c_str(),
                id.c_str(), st.c_str(), id.c_str());
    }

    // Host, aus ProcessServerPacket: Paket eines Clients mit "lead" - nur vom Besitzer, dann mit id = NPC weiterverteilen.
    // false = verwerfen.
    bool CoopLeadAcceptPacket(json& j, const std::string& sender) {
        if (!j.contains("lead"))
            return true;
        if (!j["lead"].is_string())
            return false;
        const std::string n = j["lead"].get<std::string>();
        auto it = CoopLeadsHost.find(n);
        if (it == CoopLeadsHost.end() || it->second.owner != sender)
            return false;   // (noch/nicht mehr) nicht von ihm gefuehrt - z. B. letzte Pakete nach der Rueckgabe
        it->second.lastMs = CurrentMs;   // v98 (C18c)
        j["id"] = n;
        j["lb"] = sender;   // Server.cpp: nicht an den Besitzer zurueck
        return true;
    }

    // Host: ein Client ist weg - seine NPCs zurueck
    void CoopLeadPeerGone(const std::string& id) {
        for (auto it = CoopLeadsHost.begin(); it != CoopLeadsHost.end();) {
            if (it->second.owner == id) {
                auto next = std::next(it);
                LeadHostReclaim(it, "Verbindung getrennt", false);
                it = next;
            }
            else
                ++it;
        }
        const std::string ende = "|" + id;   // u302 (NB28, P427)
        for (auto it = CoopLeadPeaceMap.begin(); it != CoopLeadPeaceMap.end();) {
            if (it->first.size() > ende.size() && it->first.compare(it->first.size() - ende.size(), ende.size(), ende) == 0)
                it = CoopLeadPeaceMap.erase(it);
            else
                ++it;
        }
    }

    // ===== Client ===================================================================================================

    static void LeadMineRelease(const std::string& n, const char* why, bool send) {
        auto it = CoopLeadsMine.find(n);
        if (it == CoopLeadsMine.end())
            return;
        CoopLeadMineEntry m = it->second;
        CoopLeadsMine.erase(it);
        CoopLeadMineSet.erase(m.npc);
        oCNpc* npc = m.npc;
        const bool here = npc && LeadNpcByName(n) == npc;
        if (send) {
            if (here && m.local) {   // letzte Lage/HP/Animation vor der Rueckgabe hinaus (gleicher Kanal, gleiche Reihenfolge)
                m.local->Pulse();
                m.local->PackUpdate();
            }
            json j;
            j["op"] = "back";
            j["n"] = n;
            j["why"] = why;
            if (here) {
                const zVEC3 p = npc->GetPositionWorld();
                j["x"] = p.n[0];
                j["y"] = p.n[1];
                j["z"] = p.n[2];
                j["h"] = GetHeading(npc);
                j["hp"] = npc->GetAttribute(NPC_ATR_HITPOINTS);
                j["hpmax"] = npc->GetAttribute(NPC_ATR_HITPOINTSMAX);
                j["wm"] = npc->GetWeaponMode();
                j["st"] = npc->state.curState.name.ToChar();
                j["en"] = LeadNameOf(npc->enemy);
                j["dead"] = npc->IsDead() ? 1 : 0;
                j["unc"] = npc->IsUnconscious() ? 1 : 0;
            }
            LeadSend(j);
        }
        if (m.local) {
            m.local->destroyed = true;
            delete m.local;
        }
        // wieder vom Host gefuehrt: eigene Kampf-KI aus (C16 sperrt sie danach wieder), Lage/Animationen kommen vom Host
        if (here && !npc->IsDead() && !npc->IsUnconscious()) {
            npc->GetEM()->KillMessages();
            npc->ClearEM();
            npc->state.ClearAIState();
        }
        LeadLog("%s an den Host zurueck nach %.1f s (%s)", n.c_str(), (CurrentMs - m.since) / 1000.f, why);
    }

    // u293 (P390): ein geweckter/angesprochener Schlaefer liegt beim Client nur als Animation vom Host im Bett - das Abbild benutzt das
    // Bett nicht selbst (kein interactMob), AI_UseMob(-1) in ZS_WakeUp taete dort nichts. Also Liege-/Sitzanimation beenden, Stehen.
    static void LeadStandFromMobPose(oCNpc* npc) {
        if (!npc || npc->GetInteractMob() || !npc->GetModel() || !npc->GetAnictrl())
            return;
        static const char* teile[] = { "BED", "BENCH", "CHAIR", "THRONE", "SIT", "SLEEP" };
        std::vector<zCModelAni*> anis = GetCurrentAni(npc);
        std::string gefunden;
        std::vector<zCModelAni*> stop;
        for (zCModelAni* ani : anis) {
            if (!ani)
                continue;
            std::string an = ani->aniName.ToChar();
            for (auto& c : an)
                c = (char)toupper((unsigned char)c);
            for (const char* t : teile)
                if (an.find(t) != std::string::npos) {
                    stop.push_back(ani);
                    if (gefunden.empty())
                        gefunden = ani->aniName.ToChar();
                    break;
                }
        }
        if (stop.empty())
            return;
        for (zCModelAni* ani : stop)
            npc->GetModel()->StopAnimation(ani->aniName);
        npc->GetAnictrl()->SearchStandAni(TRUE);
        LeadLog("%s: aus Liege-/Sitzhaltung (%s) auf Stehen gestellt (P390)", LeadNameOf(npc).c_str(), gefunden.c_str());
    }

    static void LeadMineGive(json& e, const std::string& n) {
        oCNpc* npc = LeadNpcByName(n);
        if (CoopLeadsMine.count(n))
            return;
        const char* refuse = NULL;
        if (!CoopLeadOn)
            refuse = "aus";
        else if (!player || IsCoopPaused || IsLoadingLevel)
            refuse = "Pause";   // auch im Hauptmenue/beim Laden - der Host behaelt ihn dann
        else if (!npc || !LeadInWorld(npc))
            refuse = "nicht hier";
        else if (npc->IsDead() || npc->IsUnconscious())
            refuse = "liegt schon";
        if (refuse) {
            json b;
            b["op"] = "back";
            b["n"] = n;
            b["why"] = refuse;
            LeadSend(b);
            LeadLog("%s: Uebergabe abgelehnt (%s)", n.c_str(), refuse);
            return;
        }
        LeadDropRemote(n);   // der Host sendet ihn nicht mehr
        // v108 (Test v108): Stand des Hosts aus der Uebergabe uebernehmen. Ein Treffer des Clients kurz davor ging verloren: der
        // Host zog ihn ab (191 -> 190) und gab den NPC mit HP 190 ab, der Client fuehrte mit seinen 191 weiter.
        const int hpMax = e.contains("hpmax") && e["hpmax"].is_number_integer() ? e["hpmax"].get<int>() : 0;
        int hp = e.contains("hp") && e["hp"].is_number_integer() ? e["hp"].get<int>() : 0;
        auto eigen = CoopLeadOwnHits.find(n);   // u299 (NB19)
        if (eigen != CoopLeadOwnHits.end()) {
            if (CurrentMs - eigen->second.ms < 3000 && eigen->second.hp < hp) {
                LeadLog("%s: Uebergabe mit HP %d ohne den eigenen Treffer davor - weiter mit HP %d (NB19)", n.c_str(), hp, eigen->second.hp);
                hp = eigen->second.hp;
            }
            CoopLeadOwnHits.erase(eigen);
        }
        if (hpMax > 0)
            npc->SetAttribute(NPC_ATR_HITPOINTSMAX, hpMax);
        if (hp > 0)
            npc->SetAttribute(NPC_ATR_HITPOINTS, hp);
        LocalNpc* ln = new LocalNpc(npc, string(n.c_str()));
        ln->Reinit();             // Vorbelegung: Lage, HP und Waffenmodus gehen gleich hinaus
        ln->leadSend = true;
        ln->initialized = true;   // kein INIT_NPC (der NPC steht bei allen schon in der Welt)
        CoopLeadsMine[n] = { npc, ln, CurrentMs, 0, 0, CurrentMs };
        CoopLeadMineSet.insert(npc);
        // eigene KI: Ziel = eigener Held, Angriffszustand wie beim Host
        npc->GetEM()->KillMessages();
        npc->ClearEM();
        std::string st = e.contains("st") && e["st"].is_string() ? e["st"].get<std::string>() : std::string();
        // u293 (P390): Reaktionszustand (Raum, Wecken, Dieb, Beobachten ...) - genau diesen Zustand starten, OTHER = eigener Held
        const bool reakt = !LeadAttackState(st.c_str()) && CoopLeadWantStateName(st.c_str()) && parser && parser->GetIndex(zSTRING(st.c_str())) > 0;
        if (!reakt) {
            if (npc->IsHuman())
                npc->SetTmpAttitude(NPC_ATT_HOSTILE);
            npc->SetEnemy(player);
            if (!LeadAttackState(st.c_str()))
                st = npc->IsHuman() ? "ZS_ATTACK" : "ZS_MM_ATTACK";
            CoopNoWhirl(npc);   // v100 (C21)
            npc->state.StartAIState(zSTRING(st.c_str()), FALSE, 0, 0.f, FALSE);
        }
        else {
            // keine Haltungsaenderung: die Skripte entscheiden selbst (wie im Einzelspiel)
            npc->SetEnemy(player);
            LeadStandFromMobPose(npc);
            zCPar_Symbol* so = parser->GetSymbol(zSTRING("OTHER"));
            zCPar_Symbol* sv = parser->GetSymbol(zSTRING("VICTIM"));
            void* altOther = so ? (void*)so->offset : NULL;
            void* altVictim = sv ? (void*)sv->offset : NULL;
            parser->SetInstance(zSTRING("OTHER"), player);
            parser->SetInstance(zSTRING("VICTIM"), NULL);
            npc->state.StartAIState(zSTRING(st.c_str()), FALSE, 0, 0.f, FALSE);
            if (so)
                parser->SetInstance(zSTRING("OTHER"), altOther);
            if (sv)
                parser->SetInstance(zSTRING("VICTIM"), altVictim);
        }
        LeadLog("fuehre %s jetzt selbst (%s, %.1f m, HP %d) - KI, Schlaege und Treffer rechnet dieser PC%s", n.c_str(), st.c_str(),
            (npc->GetPositionWorld() - player->GetPositionWorld()).LengthApprox() / 100.f, npc->GetAttribute(NPC_ATR_HITPOINTS),
            reakt ? " - Reaktion auf den eigenen Helden (P390)" : "");
    }

    // u299 (NB19): eigener Treffer fertig gemessen (CoopDamage.cpp), der NPC lebt noch. Fuehrt ihn der Client schon und war der Treffer vor der
    // Uebernahme, hat deren Stand ihn ueberschrieben - nachziehen; sonst fuer eine gleich folgende Uebergabe merken
    void CoopLeadOwnHit(oCNpc* npc, int hpBefore, float damage, long long ms) {
        if (!npc || !ClientThread || ServerThread || PlayerNpcs.count(npc))
            return;
        const std::string n = LeadNameOf(npc);
        const int schaden = (int)damage;
        if (n.empty() || schaden <= 0)
            return;
        auto mine = CoopLeadsMine.find(n);
        if (mine != CoopLeadsMine.end()) {
            const int jetzt = npc->GetAttribute(NPC_ATR_HITPOINTS);
            if (ms <= mine->second.since && jetzt > 1 && jetzt > hpBefore - schaden) {
                npc->SetAttribute(NPC_ATR_HITPOINTS, jetzt - schaden > 1 ? jetzt - schaden : 1);
                LeadLog("%s: eigener Treffer (%d) von vor der Uebernahme nachgezogen, HP %d -> %d (NB19)", n.c_str(), schaden, jetzt,
                    npc->GetAttribute(NPC_ATR_HITPOINTS));
            }
            return;
        }
        if (hpBefore - schaden <= 0)
            return;
        if (CoopLeadOwnHits.size() > 64)
            for (auto it = CoopLeadOwnHits.begin(); it != CoopLeadOwnHits.end();)
                it = CurrentMs - it->second.ms > 5000 ? CoopLeadOwnHits.erase(it) : std::next(it);
        CoopLeadOwnHits[n] = { hpBefore - schaden, ms };
    }

    static void LeadMinePulse() {
        // jedes Bild senden - wie der Host seine NPCs (LocalNpc drosselt Lage/Blickrichtung selbst)
        for (auto& kv : CoopLeadsMine) {
            if (kv.second.local && LeadNpcByName(kv.first) == kv.second.npc) {
                kv.second.local->Pulse();
                kv.second.local->PackUpdate();
            }
        }
        if (CurrentMs < CoopLeadNextMineMs)
            return;
        CoopLeadNextMineMs = CurrentMs + 200;
        std::vector<std::pair<std::string, const char*>> back;
        for (auto& kv : CoopLeadsMine) {
            CoopLeadMineEntry& m = kv.second;
            oCNpc* npc = m.npc;
            if (CurrentMs - m.aliveMs >= CoopLeadAliveMs) {   // v98 (C18c): Lebenszeichen, auch wenn sich nichts bewegt
                m.aliveMs = CurrentMs;
                json a;
                a["op"] = "alive";
                a["n"] = kv.first;
                LeadSend(a);
            }
            if (LeadNpcByName(kv.first) != npc || !LeadInWorld(npc)) {
                back.push_back({ kv.first, "nicht mehr in der Welt" });
                continue;
            }
            if (IsCoopPaused || !player) {
                back.push_back({ kv.first, "Pause" });
                continue;
            }
            if (npc->IsDead() || npc->IsUnconscious()) {
                if (!m.downSince)
                    m.downSince = CurrentMs;
                if (CurrentMs - m.downSince >= 600)   // erst die Treffer hinaus (DamageProcessorLoop misst einen Durchlauf spaeter)
                    back.push_back({ kv.first, npc->IsDead() ? "tot" : "bewusstlos" });
                continue;
            }
            const bool hold = CurrentMs - m.since < CoopLeadHoldMs;
            if (!hold && npc->enemy && npc->enemy != player) {
                back.push_back({ kv.first, "anderes Ziel" });
                continue;
            }
            const char* curSt = npc->state.curState.name.ToChar();
            if (!LeadCombatState(curSt) && !LeadReactKeepState(curSt) && !CoopNpcInDialogWithPlayer(npc) && !IsPlayerTalkingWithNpc(npc)) {   // u293 (P390)
                if (!m.idleSince)
                    m.idleSince = CurrentMs;
                if (CurrentMs - m.idleSince >= 2000) {
                    back.push_back({ kv.first, "Kampf vorbei" });
                    continue;
                }
            }
            else
                m.idleSince = 0;
            if (!hold && (npc->GetPositionWorld() - player->GetPositionWorld()).LengthApprox() > CoopLeadKeepRange)
                back.push_back({ kv.first, "zu weit" });
        }
        for (auto& b : back)
            LeadMineRelease(b.first, b.second, true);
    }

    // u293 (P390), Client: ein vom Host gefuehrter NPC will auf den eigenen Helden reagieren (Hooks.cpp sperrt den Zustand) - den Host
    // um den NPC bitten. Je NPC hoechstens alle 2 s.
    void CoopLeadWant(oCNpc* npc, const char* st) {
        CoopLeadReadConfig();
        if (!CoopLeadOn || !ClientThread || ServerThread || !npc || !st || !player || IsCoopPaused || IsLoadingLevel || CoopWpMirroring() ||
            npc == player || PlayerNpcs.count(npc))
            return;
        const std::string n = LeadNameOf(npc);
        if (n.empty() || CoopLeadsMine.count(n))
            return;
        const bool gefragt = CoopLeadSchau.erase(n) > 0;   // u302 (NB28, P427): der Host will es gerade wissen - ohne Wartezeit antworten
        long long& last = CoopLeadWantMs[n];
        if (!gefragt && last && CurrentMs - last < 2000)
            return;
        last = CurrentMs;
        if (CoopLeadWantMs.size() > 256) {
            for (auto it = CoopLeadWantMs.begin(); it != CoopLeadWantMs.end();) {
                if (it->first != n && CurrentMs - it->second > 10000)
                    it = CoopLeadWantMs.erase(it);
                else
                    ++it;
            }
        }
        json j;
        j["op"] = "want";
        j["n"] = n;
        j["st"] = st;
        LeadSend(j);
        LeadLog("%s will auf den eigenen Helden reagieren (%s) - Uebernahme beim Host angefragt (P390)", n.c_str(), st);
    }

    // Client: ein Paket des Hosts fuer einen NPC, den ich fuehre - verwerfen (z. B. letzte Pakete vor der Uebergabe)
    bool CoopLeadDropPacket(const std::string& id) {
        return ClientThread && !ServerThread && CoopLeadsMine.count(id) != 0;
    }

    // Client (Besitzer): eine Figur trifft meinen NPC (nachgespielt). Wie beim Host (Hooks.cpp, Treffer des Host-Helden): mit 2/3
    // Wahrscheinlichkeit wechselt er das Ziel - dann gibt der Client ihn zurueck, und es kaempft, wen er jetzt angreift.
    void CoopLeadHitBy(oCNpc* npc, oCNpc* attacker) {
        if (!CoopLeadIsMine(npc) || !attacker || !PlayerNpcs.count(attacker) || npc->enemy == attacker || npc->IsDead() || npc->IsUnconscious())
            return;
        if (GetRandVal(0, 100) <= 33)
            return;
        if (npc->IsHuman())
            npc->SetTmpAttitude(NPC_ATT_HOSTILE);
        npc->SetEnemy(attacker);
        LeadLog("%s wechselt das Ziel auf %s (von dort getroffen)", LeadNameOf(npc).c_str(), LeadNameOf(attacker).c_str());
    }

    // ===== beide =====================================================================================================

    // u302 (NB28, P427), Client: Der Host fragt, ob einer seiner NPCs den eigenen Helden angreifen wuerde. Die normale Wahrnehmung der Engine
    // laeuft hier mit dem richtigen Helden. Will er angreifen, kommt CoopLeadWant dazwischen und bittet um den NPC, sonst gilt Frieden
    static void LeadSchauAntwort(const std::string& n, int r) {
        json j;
        j["op"] = "friede";
        j["n"] = n;
        j["r"] = r;
        LeadSend(j);
    }

    static void LeadMineSchau(json& e, const std::string& n) {
        if (CoopLeadsMine.count(n))
            return;
        oCNpc* npc = LeadNpcByName(n);
        if (!CoopLeadOn || !player || IsCoopPaused || IsLoadingLevel || (npc && (npc->IsDead() || npc->IsUnconscious()))) {
            LeadSchauAntwort(n, 0);   // kann hier nicht urteilen - der Host rechnet wie bisher
            return;
        }
        // u306 (P470, voller Lauf 27.12.2026): Der Host fragt schon, waehrend ein eben eingesetzter NPC hier erst entsteht oder noch nichts
        // wahrnimmt. Bis u305 hiess auch das 0: der Host rechnete 10 s selbst, und der Untote griff trotz Untotenschild an
        if (!npc || !LeadInWorld(npc) || !npc->HasPerception(NPC_PERC_ASSESSENEMY)) {
            LeadSchauAntwort(n, 2);
            return;
        }
        static const int aivFrei = LeadAivIndex("AIV_ENEMYOVERRIDE", -1);
        if (aivFrei >= 0 && e.contains("frei"))
            npc->aiscriptvars[aivFrei] = 0;
        CoopLeadSchau[n] = CurrentMs;
        npc->AssessEnemy_S(player);
    }

    static void LeadSchauPuls() {
        for (auto it = CoopLeadSchau.begin(); it != CoopLeadSchau.end();) {
            if (CurrentMs - it->second <= 700) {
                ++it;
                continue;
            }
            if (!CoopLeadsMine.count(it->first)) {
                LeadSchauAntwort(it->first, 1);
                if (CoopLeadPeaceGemeldet.insert(it->first).second && CoopDiagAllow(CoopLeadPeaceBClient, 20))
                    OthelloCompatLog("[%lld s, %s] Friedensregel: %s laesst den eigenen Helden in Ruhe - dem Host gemeldet (P427)", DiagSeconds(),
                        DiagRole(), it->first.c_str());
            }
            it = CoopLeadSchau.erase(it);
        }
    }

    void CoopLeadReceive(json& e, const std::string& id) {
        CoopTraceCount(TRACE_RECV, SYNC_NPC_LEAD);
        CoopLeadReadConfig();
        const std::string op = e.contains("op") && e["op"].is_string() ? e["op"].get<std::string>() : std::string();
        const std::string n = e.contains("n") && e["n"].is_string() ? e["n"].get<std::string>() : std::string();
        if (n.empty())
            return;
        if (ServerThread) {
            if (op == "alive") {   // v98 (C18c)
                auto it = CoopLeadsHost.find(n);
                if (it != CoopLeadsHost.end() && it->second.owner == id)
                    it->second.lastMs = CurrentMs;
                return;
            }
            if (op == "want") {   // u293 (P390)
                if (player && !IsLoadingLevel && !IsCoopPaused)
                    LeadHostWant(e, id, n);
                return;
            }
            if (op == "friede") {   // u302 (NB28, P427)
                const std::string owner = id;
                const std::string pk = n + "|" + owner;
                auto pi = CoopLeadPeaceMap.find(pk);
                if (pi == CoopLeadPeaceMap.end())
                    return;
                pi->second.gefragt = 0;
                const int r = e.contains("r") && e["r"].is_number() ? e["r"].get<int>() : 0;
                if (r == 1) {
                    const bool erste = pi->second.ruhe == 0;
                    pi->second.ruhe = CurrentMs + 3000;
                    CoopLeadFriedeZahl++;
                    if (erste && CoopDiagAllow(CoopLeadPeaceBHost, 20))
                        OthelloCompatLog("[%lld s, %s] Friedensregel: %s laesst %s in Ruhe - so entscheidet dessen PC (P427)",
                            DiagSeconds(), DiagRole(), n.c_str(), owner.c_str());
                }
                else if (r == 2 && pi->second.neuMal < 5) {   // u306 (P470): dort noch nicht da - gleich noch einmal fragen, insgesamt hoechstens 5-mal
                    pi->second.neu = CurrentMs + 1000;
                    if (!pi->second.neuMal++ && CoopDiagAllow(CoopLeadPeaceBHost, 20))
                        OthelloCompatLog("[%lld s, %s] Friedensregel: %s gibt es bei %s noch nicht - gleich noch einmal fragen (P470)", DiagSeconds(),
                            DiagRole(), n.c_str(), owner.c_str());
                }
                else {
                    pi->second.selbst = CurrentMs + 10000;
                }
                return;
            }
            if (op == "back" && !e.contains("by") && player && !IsLoadingLevel)
                LeadHostBack(e, id, n);
            return;
        }
        if (!ClientThread)
            return;
        const std::string to = e.contains("to") && e["to"].is_string() ? e["to"].get<std::string>() : std::string();
        if (to != MyselfId.ToChar())
            return;
        if (op == "give")
            LeadMineGive(e, n);
        else if (op == "take")
            LeadMineRelease(n, "vom Host zurueckgeholt", false);
        else if (op == "schau")   // u302 (NB28, P427)
            LeadMineSchau(e, n);
    }

    // Game_Loop (Plugin.cpp), nach dem Senden der eigenen Pakete
    void CoopLeadPulse() {
        CoopLeadReadConfig();
        if (IsLoadingLevel || !player || WorldEditMode)
            return;
        if (ServerThread) {
            if (!IsCoopPaused)
                LeadHostPulse();
        }
        else if (ClientThread) {
            LeadMinePulse();
            LeadSchauPuls();   // u302 (NB28, P427)
        }
    }

    // Ladebeginn, Verbindungs-/Host-Ende: alles vergessen (keine Engine-Aufrufe - die Welt kann schon weg sein)
    void CoopLeadClear(const char* why) {
        if (!CoopLeadsHost.empty() || !CoopLeadsMine.empty())
            OthelloCompatLog("[%lld s, %s] Kampf-Uebergabe: %u abgegebene / %u selbst gefuehrte NPCs vergessen (%s) - Partner benachrichtigt",
                DiagSeconds(), DiagRole(), (unsigned)CoopLeadsHost.size(), (unsigned)CoopLeadsMine.size(), why);
        // v98 (C18c): dem Partner sagen, dass die Fuehrung endet (nur Pakete - der Host nimmt sie in den Tagesablauf zurueck,
        // der Client gibt sie ab). Bis v97 erfuhr er es nie und hielt die NPCs bis zur Trennung fest.
        if (ClientThread && !ServerThread) {
            for (auto& kv : CoopLeadsMine) {
                json b;
                b["op"] = "back";
                b["n"] = kv.first;
                b["why"] = why;
                LeadSend(b);
            }
        }
        else if (ServerThread) {
            for (auto& kv : CoopLeadsHost) {
                json t;
                t["op"] = "take";
                t["to"] = kv.second.owner;
                t["n"] = kv.first;
                LeadSend(t);
            }
        }
        for (auto& kv : CoopLeadsMine)
            if (kv.second.local) {
                kv.second.local->destroyed = true;
                delete kv.second.local;
            }
        CoopLeadsHost.clear();
        CoopLeadsMine.clear();
        CoopLeadRemoteSet.clear();
        CoopLeadMineSet.clear();
        CoopLeadCooldown.clear();
        CoopLeadPeaceMap.clear();   // u302 (NB28, P427)
        CoopLeadSchau.clear();
        CoopLeadPeaceGemeldet.clear();
        CoopKoWatch.npc = NULL;   // v100: K.o.-Wache (unten)
        CoopKoWasDown = false;
    }

    // v100: K.o.-Wache (nur Log). Nutzer (Test v99): "Sarus ist rot, toetet uns aber nicht". Othellos ZS_Attack_End setzt den
    // Todesstoss (AI_FinishingMove) nur, wenn das letzte Ziel (aivar AIV_LASTTARGET, in ZS_Attack_Loop bei jedem stehenden Ziel neu
    // gesetzt) im Zustand ZS_Unconscious liegt und die feste Haltung zu ihm feindlich ist; vorher wechselt ZS_Attack_Loop auf das
    // naechste stehende Ziel (Npc_GetNextTarget - z. B. Goblins oder Molerats in der Naehe). Die Engine (EV_AttackFinish 0x006AC4F9)
    // verlangt am Opfer den Programmzustand -4. Faellt der eigene Held, wird der naechste NPC, der ihn als Gegner hat, 2 s und 6 s
    // danach protokolliert: Zustand, Gegner, letztes Ziel, feste Haltung, und am Helden Zustand und IsInState(-4) - damit der
    // naechste Test zeigt, woran ein ausbleibender Todesstoss liegt. oCNpc_States::IsInState 0x006C4C90, zCPar_Symbol::
    // GetInstanceAdr 0x006F84C0 (Speicherabbild: unveraendert).
    static void CoopKoWatchLog(const char* when) {
        oCNpc* n = CoopKoWatch.npc;
        if (LeadNpcByName(CoopKoWatch.name) != n) {
            OthelloCompatLog("[%lld s, %s] K.o.-Wache %s: %s nicht mehr in der Welt", DiagSeconds(), DiagRole(), when, CoopKoWatch.name.c_str());
            return;
        }
        static int aivLast = -2;
        if (aivLast == -2)
            aivLast = LeadAivIndex("AIV_LASTTARGET", 39);
        char last[96] = "-";
        if (aivLast >= 0 && parser) {
            const int id = n->aiscriptvars[aivLast];
            zCPar_Symbol* s = id > 0 ? parser->GetSymbol(id) : NULL;
            if (s) {
                oCNpc* t = (oCNpc*)s->GetInstanceAdr();
                _snprintf(last, sizeof(last), "%s%s", s->name.ToChar(), t == player ? " (=eigener Held)" : (PlayerNpcs.count(t) ? " (=Figur)" : ""));
                last[sizeof(last) - 1] = 0;
            }
        }
        const std::string en = n->enemy ? (LeadNameOf(n->enemy).empty() ? std::string(n->enemy->GetObjectName().ToChar()) : LeadNameOf(n->enemy)) : std::string("-");
        OthelloCompatLog("[%lld s, %s] K.o.-Wache %s: %s Zustand=%s Gegner=%s letztes Ziel=%s feste Haltung zu mir=%d%s | eigener Held: %s, "
            "Zustand %s (%d), IsInState(-4)=%d, HP %d", DiagSeconds(), DiagRole(), when, CoopKoWatch.name.c_str(),
            n->state.curState.name.ToChar(), en.c_str(), last, n->GetPermAttitude(player),
            CoopLeadIsMine(n) ? " (selbst gefuehrt)" : (CoopLeadIsRemote(n) ? " (fuehrt ein Client)" : ""),
            player->IsDead() ? "tot" : (player->IsUnconscious() ? "bewusstlos" : "steht"), player->state.curState.name.ToChar(),
            player->state.curState.index, player->state.IsInState(-4), player->GetAttribute(NPC_ATR_HITPOINTS));
    }

    // DamageProcessorLoop (Host und Client), jedes Bild
    void CoopKoWatchPulse() {
        if ((!ServerThread && !ClientThread) || !player || IsLoadingLevel || WorldEditMode)
            return;
        const bool down = player->IsUnconscious() != 0 && !player->IsDead();
        if (down && !CoopKoWasDown) {
            oCNpc* best = NULL;
            float bestDist = 1000.f;
            for (auto& kv : NpcToUniqueNameList) {
                oCNpc* n = kv.first;
                if (!n || n == player || PlayerNpcs.count(n) || n->enemy != player || n->IsDead() || n->IsUnconscious())
                    continue;
                const float d = (n->GetPositionWorld() - player->GetPositionWorld()).LengthApprox();
                if (d < bestDist) {
                    bestDist = d;
                    best = n;
                }
            }
            if (best) {
                CoopKoWatch = { best, LeadNameOf(best), CurrentMs, 0 };
                if (CoopKoWatch.name.empty())
                    CoopKoWatch.npc = NULL;
            }
        }
        CoopKoWasDown = down;
        if (!CoopKoWatch.npc)
            return;
        const long long dt = CurrentMs - CoopKoWatch.t0;
        if (CoopKoWatch.stage == 0 && dt >= 2000) {
            CoopKoWatchLog("nach 2 s");
            CoopKoWatch.stage = 1;
        }
        else if (CoopKoWatch.stage == 1 && dt >= 6000) {
            CoopKoWatchLog("nach 6 s");
            CoopKoWatch.npc = NULL;
        }
    }

    // fuer die Netzzeile alle 30 s (CoopDiag.cpp)
    void CoopLeadDiag(std::string& out) {
        char b[160];
        _snprintf(b, sizeof(b), " | Kampf-Uebergabe: %u abgegeben, %u zurueck, jetzt %u beim Client / %u selbst gefuehrt", CoopLeadGiven,
            CoopLeadReturned, (unsigned)CoopLeadsHost.size(), (unsigned)CoopLeadsMine.size());
        b[sizeof(b) - 1] = 0;
        out = b;
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)
    bool CoopLeadIsRemote(oCNpc*) { return false; }
    bool CoopLeadIsMine(oCNpc*) { return false; }
    bool CoopLeadAcceptPacket(json&, const std::string&) { return true; }
    void CoopLeadPeerGone(const std::string&) {}
    bool CoopLeadDropPacket(const std::string&) { return false; }
    void CoopLeadHitBy(oCNpc*, oCNpc*) {}
    void CoopLeadReceive(json&, const std::string&) {}
    void CoopLeadPulse() {}
    void CoopLeadWant(oCNpc*, const char*) {}   // u293 (P390)
    bool CoopLeadFrageMitspieler(oCNpc*, oCNpc*) { return false; }   // u302 (NB28, P427)
    void CoopLeadOwnHit(oCNpc*, int, float, long long) {}   // u299 (NB19)
    void CoopLeadClear(const char*) {}
    void CoopKoWatchPulse() {}
    void CoopLeadDiag(std::string& out) { out.clear(); }
#endif
}
