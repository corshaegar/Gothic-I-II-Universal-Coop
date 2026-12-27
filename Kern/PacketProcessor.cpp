namespace GOTHIC_ENGINE {
    void CoopLobbyReceiveInGame(json& e, const std::string& id);   // v40: CoopMenuLobby.cpp
    void CoopDiffReceive(json& e, const std::string& id);          // v67: CoopDifficulty.cpp
    bool CoopSelfTestHandles(int type);                            // v107: CoopSelfTest.cpp steht jetzt am Ende von Sources.h
    void CoopSelfTestReceive(json& e, const std::string& id);
    void CoopWpHostFeed(const json& j);                            // u33: CoopWorldProcess.cpp - Figur-Pakete an den Weltprozess (u38: auch Client)
    void CoopTempoReceive(json& e, const std::string& id);         // u181: CoopTempo.cpp
    void CoopLiegenEmpfangen(json& e, const std::string& id);      // u282 (P363): ReviveFriendLoop.cpp
    void CoopNbFlaecheEmpfangen(const json& e, const std::string& id);   // u301 (NB24): Mods\ModNewBalanceFlaeche.cpp
    void CoopNbEpEmpfangen(const json& e, const std::string& id);   // u301 (NB25): Mods\ModNewBalanceEp.cpp
    void CoopNbTodEmpfangen(const json& e, const std::string& id);   // u303 (NB39): Mods\ModNewBalanceZaehler.cpp
    void CoopNbEinstEmpfangen(const json& e, const std::string& id);   // u301 (NB23): Mods\ModNewBalanceEinst.cpp
    void CoopNbKroneEmpfangen(const json& e, const std::string& id);   // u302 (NB37): Mods\ModNewBalanceKrone.cpp
    void CoopNbWirkungEmpfangen(json& e, const std::string& id);   // u299 (NB13): Mods\ModNewBalance.cpp

    // u198 (P209): Der Host spielt ein anderes Spiel (andere Engine oder Mod, CoopGameMismatch in CoopCore.cpp) - Verbindung beenden,
    // bevor sein Stand kommt (im Spiel hier, im Hauptmenue CoopMenuLobby.cpp). Nachfolgende Pakete verwirft die Paketschleife,
    // sobald CoopClientStop gesetzt ist.
    void CoopGameRefused(const std::string& why) {
        static long long lastChatMs = -100000;
        CoopClientStop = 1;
        OthelloCompatLog("[%lld s, %s] Netz: Beitritt abgebrochen (P209) - %s", DiagSeconds(), DiagRole(), why.c_str());
        if (GetCurrentMs() - lastChatMs > 5000) {
            lastChatMs = GetCurrentMs();
            ChatLog(string(why.c_str()), zCOLOR(255, 120, 80, 255));
        }
    }

    void ProcessCoopPacket(json e, ENetEvent packet) {
        auto id = e["id"].get<std::string>();
        auto type = e["type"].get<int>();
        CoopTraceCount(TRACE_RECV, type);
        auto npcToSync = SyncNpcs.count(id.c_str()) ? SyncNpcs[id.c_str()] : NULL;

        if (type == SYNC_PLAYER_NAME) {
            auto connectId = e["connectId"].get<enet_uint32>();

            if (connectId == packet.peer->connectID) {
                std::string name = e["name"].get<std::string>();
                MyselfId = name.c_str();
                std::string why;   // u198 (P209)
                if (ClientThread && !ServerThread && CoopGameMismatch(e, why))
                    CoopGameRefused(why);
            }

            return;
        }

        if (type == PLAYER_DISCONNECT) {
            string name = e["name"].get<std::string>().c_str();
            ChatLog(string::Combine(CoopTr("%s hat die Verbindung getrennt.", "%s disconnected."), name));

            CoopWorldSyncPeerGone(std::string(name.ToChar()));
            CoopDialogSyncPeerGone(std::string(name.ToChar()));
            CoopTruhePeerGone(std::string(name.ToChar()));    // u97
            CoopWorldsPeerGone(std::string(name.ToChar()));   // u29
            removeSyncedNpc(name);
            return;
        }

        if (type == SYNC_LOBBY) {   // v40: Wartephase im Hauptmenue - im Spiel nur "Host spielt schon" beantworten, nie eine Figur anlegen
            CoopLobbyReceiveInGame(e, id);
            return;
        }
        if (type == SYNC_NPC_LEAD) {   // v72: Kampf-Uebergabe (CoopCombatLead.cpp)
            CoopLeadReceive(e, id);
            return;
        }
        if (CoopLeadDropPacket(id)) {   // v72: Client fuehrt diesen NPC selbst - spaete Pakete des Hosts nicht anwenden
            CoopTraceCount(TRACE_SKIPPED, type);
            return;
        }
        if (type == SYNC_COOP_RULES) {   // v67: Schwierigkeitsgrad des Hosts - auch im Hauptmenue und waehrend einer Pause
            CoopDiffReceive(e, id);
            return;
        }
        if (type == SYNC_TEMPO) {   // u181: gemeinsames Spieltempo der Testinstanzen
            CoopTempoReceive(e, id);
            return;
        }

        if (CoopLogShipHandles(type)) {   // v34/v35: Coop-Log des Partners - auch waehrend "Stop world synchronization"
            CoopLogShipReceive(e, id);
            return;
        }
        if (CoopSelfTestHandles(type)) {   // v37: Coop-Testlauf (Frage/Antwort)
            CoopSelfTestReceive(e, id);
            return;
        }
        if (type == SYNC_RESYNC) {   // v39: Client bittet um den vollen Stand (nach Fortsetzen/Laden)
            CoopResyncReceive(e, id);
            return;
        }
        // v17: gemeinsames Speichern/Laden. v76: auch waehrend der Pause - der Client antwortet dann "pausiert" (die Auto-Sicherung
        // des Hosts haengt nicht), und beim Fortsetzen kommen Ladeauftrag und Dateien durch; alles andere uebergeht er dort selbst.
        if (CoopSaveSyncHandles(type)) {
            CoopSaveSyncReceive(e, id);
            return;
        }

        if (IsCoopPaused) {
            return;
        }
        if (type == SYNC_WORLD_CHANGE) {   // u32 (P73): Mitspieler wechselt gemeinsam die Welt (CoopWorlds.cpp)
            CoopWorldChangeReceive(e, id);
            return;
        }

        // Truhen/Gegenstaende gehoeren zu keinem NPC: vor der NPC-Zuordnung abzweigen (sonst legte
        // ein erstes Weltpaket eines Spielers dessen Figur an und loeste Myself->Reinit aus).
        if (type == SYNC_SCHUSS) {   // u279 (P355): Schaupfeil des Partners (CoopWorldSync.cpp)
            CoopSchussEmpfangen(e, id);
            return;
        }
        if (type == SYNC_STUFE) {   // u281 (P361): Stufenaufstieg des Partners (CoopWorldSync.cpp)
            CoopStufeEmpfangen(e, id);
            return;
        }
        if (type == SYNC_LIEGEN) {   // u282 (P363): liegt/steht/auf/tot/esc (ReviveFriendLoop.cpp)
            CoopLiegenEmpfangen(e, id);
            return;
        }
        if (type == SYNC_NB) {   // u299 (NB13): Einfrieren/Betaeuben eines NPC (Mods\ModNewBalance.cpp)
            CoopNbWirkungEmpfangen(e, id);
            CoopNbEinstEmpfangen(e, id);   // u301 (NB23): Einstellungen der Mod
            CoopNbFlaecheEmpfangen(e, id);   // u301 (NB24): Flaechenangriff eines Bosses
            CoopNbEpEmpfangen(e, id);   // u301 (NB25): Quest-Erfahrung ausserhalb von Gespraechen
            CoopNbTodEmpfangen(e, id);   // u303 (NB39): Zaehler aus Todesskripten
            CoopNbKroneEmpfangen(e, id);   // u302 (NB37): Eiskrone, Zepter, Schlaeferhelm
            return;
        }
        if (CoopWorldSyncHandles(type)) {
            CoopWorldSyncReceive(e, id);
            return;
        }
        if (type == SYNC_NPC_DEATH) {   // v41: Todesmeldung des Hosts (auch ausserhalb der Reichweite)
            CoopFarSyncReceive(e, id);
            return;
        }
        if (CoopDialogSyncHandles(type)) {   // v26: Dialoge (Sperre, Zeilen)
            CoopDialogSyncReceive(e, id);
            return;
        }
        if (type == SYNC_SPELL_CAST) {
            //ChatLog(e.dump().c_str());
        }

        // u29 (P65): Paket aus einer anderen Welt nicht anwenden (CoopWorlds.cpp). Kommt ein Spieler in meine Welt, geht mein
        // Stand neu hinaus (INIT_NPC und alles Weitere) - sonst legte er meine Figur erst an, wenn ich mich bewege.
        bool cameIn = false, leftMe = false;
        const bool accepted = CoopWorldsAccept(e, id, type, cameIn, leftMe);
        if (leftMe) {
            // u31 (P72; Testlauf u30: "vom anderen PC gefuehrte NPCs: beim Partner 7"): der Host hat meine Welt verlassen - die NPCs,
            // die er hier fuehrte, behielten ihre RemoteNpc und wurden jedes Bild an ihre letzte Host-Lage gesetzt (standen still).
            // Jetzt: diese Fuehrung endet, die NPCs laufen mit der eigenen KI weiter (CoopClientAlone). Host: Kampf-Uebergaben
            // dieses Clients zurueckholen.
            int dropped = 0;
            if (ClientThread && !ServerThread && id == "HOST") {
                for (auto& s : SyncNpcs)
                    if (s.second && !s.second->destroyed && !IsCoopPlayer(s.first)) {
                        s.second->destroyed = true;
                        dropped++;
                    }
            }
            else if (ServerThread)
                CoopLeadPeerGone(id);
            OthelloCompatLog("[%lld s, %s] Welten: %s hat meine Welt verlassen%s", DiagSeconds(), DiagRole(), id.c_str(),
                dropped ? (" - " + std::to_string(dropped) + " von ihm gefuehrte NPCs laufen hier selbst weiter").c_str() : "");
        }
        if (!accepted) {
            CoopTraceCount(TRACE_SKIPPED, type);
            return;
        }
        if (type == SYNC_TIME) {
            // u31 (P72; Testlauf u30: "Partner 08:51, hier 00:05"): die Uhrzeit des Hosts lief ueber seine Figur (RemoteNpc::UpdateTime)
            // - steht sie nicht in meiner Welt, kam sie nie an. Jetzt hier, unabhaengig von der Figur.
            // u83: genau ("t") und im Gespraech auch, solange es nur eine kleine Korrektur ist (Helpers.cpp)
            if (ClientThread && !ServerThread && id == "HOST" && ogame && e.contains("h") && e.contains("m") &&
                e["h"].is_number_integer() && e["m"].is_number_integer()) {
                const int d = e.contains("d") && e["d"].is_number_integer() ? e["d"].get<int>() : -1, h = e["h"].get<int>(), m = e["m"].get<int>();
                if (!IsPlayerTalkingWithAnybody() || CoopHostTimeSmall(d, h, m))
                    CoopApplyHostTime(d, h, m, "Paket des Hosts", e.contains("t") && e["t"].is_number() ? e["t"].get<float>() : -1.f);
            }
            else if (ServerThread && id != "HOST" && e.contains("req"))   // u204 (P232): Uhr-Anfrage eines Clients (Schlafen, Skript)
                CoopTimeRequestReceive(e, id);
            return;
        }
        if (cameIn) {
            if (Myself)
                Myself->Reinit();
            if (ServerThread)
                for (auto& n : BroadcastNpcs)
                    if (n.second)
                        n.second->Reinit();
            if (ClientThread && !ServerThread && id == "HOST") {
                CoopWorldSyncRequestAgain();   // der Host fuehrt den Bestand dieser Welt - Truhen, Gegenstaende, NPC-Stand neu holen
                CoopNamenNeuFragen("der Host kam in diese Welt");   // u306 (P464)
            }
        }

        if (npcToSync == NULL) {
            if (IsCoopPlayer(id)) {
                npcToSync = addSyncedNpc(id.c_str());
                if (Myself) {
                    Myself->Reinit();
                }
            }
            else {
                // u51 (Befund 4): nur fuer einen NPC, den es hier wirklich gibt (kein NULL-Eintrag)
                auto known = UniqueNameToNpcList.find(string(id.c_str()));
                if (known != UniqueNameToNpcList.end() && known->second)
                    npcToSync = addSyncedNpc(id.c_str());
            }
        }
        CoopDiagPacket(id, IsCoopPlayer(id), npcToSync != NULL);

        if (npcToSync) {
            npcToSync->localUpdates.push_back(e);
        }
    }

    void ProcessServerPacket(ENetEvent packet) {
        switch (packet.type) {
        case ENET_EVENT_TYPE_CONNECT:
        {
            auto playerName = string::Combine("FRIEND_%i", GetFreePlayerId());
            ChatLog(string::Combine(CoopTr("(Server) Neue Verbindung: %s", "(Server) We got a new connection %s"), string(playerName)));
            // v71: auch ins Coop-Log (Test v69: Trennen und Neuverbinden im Spiel standen nur im Chat)
            OthelloCompatLog("[%lld s, %s] Netz: %s hat sich verbunden (Host im Spiel, Ping %u ms)", DiagSeconds(), DiagRole(),
                playerName.ToChar(), (unsigned)packet.peer->roundTripTime);

            json j;
            j["id"] = "HOST";
            j["type"] = SYNC_PLAYER_NAME;
            j["name"] = string(playerName).ToChar();
            j["connectId"] = packet.peer->connectID;
            j["spiel"] = CoopGameKey();        // u198 (P209): Engine und Mod - der Client trennt bei einem anderen Spiel
            j["spielname"] = CoopGameShown();
            ReadyToSendJsons.enqueue(j);

            addSyncedNpc(playerName);
            CoopSaveSyncPeerJoined();

            auto d = new PeerData();
            d->name = playerName;
            packet.peer->data = d;

            if (Myself) {
                Myself->Reinit();
            }
            for each (auto n in BroadcastNpcs)
            {
                n.second->Reinit();
            }
            break;
        }
        case ENET_EVENT_TYPE_RECEIVE:
        {
            auto player = (PeerData*)packet.peer->data;
            if (player == NULL) {   // Peer ohne zugeordnete Daten: Paket verwerfen statt abstuerzen
                enet_packet_destroy(packet.packet);   // v97 (A11)
                break;
            }
            auto dataLenght = packet.packet->dataLength;
            const char* data = (const char*)packet.packet->data;

            std::vector<std::uint8_t> bytesVector;
            for (int i = 0; i < dataLenght; i++) {
                bytesVector.push_back(data[i]);
            }
            // v97 (A11): Der Host gab empfangene ENet-Pakete nie frei (der Client schon, ProcessClientPacket) - jedes Paket eines
            // Mitspielers blieb samt Daten im Speicher, auch jede hochgeladene Spielstanddatei. Die Daten sind kopiert, danach
            // liest niemand mehr packet.packet (ProcessCoopPacket nimmt nur packet.peer). Upstream: Gothic-Workshop 0116d61.
            enet_packet_destroy(packet.packet);
            packet.packet = NULL;

            auto j = json::from_bson(bytesVector);
            // u164 (P171): Paket mit NaN/unendlich verwerfen (Helpers.cpp) - BSON traegt NaN unveraendert, eine NaN-Lage oder -Blickrichtung
            // blieb einem NPC fuer immer (Rueckgabe der Kampf-Uebergabe, Testlauf u152)
            if (!CoopPacketFinite(j, player->name.ToChar()))
                break;
            j["id"] = player->name.ToChar();
            // u46 (P87): NPC der Welt, in der dieser Client ohne Host ist - nur fuer den eigenen Weltprozess (CoopWorldProcess.cpp),
            // hier nie angewendet und nicht weiterverteilt
            if (j.contains("wpn") && j["wpn"].is_string()) {
                j["id"] = j["wpn"].get<std::string>();
                CoopWpHostFeed(j);
                break;
            }
            // v72: Paket eines vom Client gefuehrten NPCs - nur vom Besitzer annehmen, dann mit id = NPC (CoopCombatLead.cpp)
            if (!CoopLeadAcceptPacket(j, std::string(player->name.ToChar())))
                break;

            CoopWpHostFeed(j);   // u33: Figur des Mitspielers auch an den Weltprozess (nur wenn er laeuft und bereit ist)
            ReadyToBeDistributedPackets.enqueue(j);
            ProcessCoopPacket(j, packet);
            SaveNetworkPacket(j.dump(-1, ' ', false, json::error_handler_t::ignore).c_str());
            break;
        }
        case ENET_EVENT_TYPE_DISCONNECT:
        {
            auto remoteNpc = (PeerData*)(packet.peer->data);
            if (remoteNpc == NULL) {   // Abbruch, bevor dem Peer Daten zugeordnet waren
                break;
            }
            ChatLog(string::Combine(CoopTr("%s hat die Verbindung getrennt.", "%s disconnected."), remoteNpc->name));
            OthelloCompatLog("[%lld s, %s] Netz: %s hat die Verbindung getrennt (Host im Spiel)", DiagSeconds(), DiagRole(), remoteNpc->name.ToChar());   // v71
            CoopSaveSyncPeerGone(std::string(remoteNpc->name.ToChar()));   // v71: ausstehende Dateistuecke, Ladeauftrag
            CoopLeadPeerGone(std::string(remoteNpc->name.ToChar()));       // v72: seine NPCs fuehrt wieder der Host

            json j;
            j["id"] = "HOST";
            j["type"] = PLAYER_DISCONNECT;
            j["name"] = string(remoteNpc->name).ToChar();
            ReadyToSendJsons.enqueue(j);

            CoopWorldSyncPeerGone(std::string(remoteNpc->name.ToChar()));
            CoopDialogSyncPeerGone(std::string(remoteNpc->name.ToChar()));
            CoopTruhePeerGone(std::string(remoteNpc->name.ToChar()));    // u97: offene Coop-Truhe wieder frei
            CoopWorldsPeerGone(std::string(remoteNpc->name.ToChar()));   // u29
            CoopSaveSyncPeerLeft();
            removeSyncedNpc(remoteNpc->name);
            packet.peer->data = NULL;
            break;
        }
        }
    }

    void ProcessClientPacket(ENetEvent packet) {
        switch (packet.type) {
        case ENET_EVENT_TYPE_RECEIVE:
        {
            auto dataLenght = packet.packet->dataLength;
            const char* data = (const char*)packet.packet->data;
            std::vector<std::uint8_t> bytesVector;
            for (int i = 0; i < dataLenght; i++) {
                bytesVector.push_back(data[i]);
            }

            auto j = json::from_bson(bytesVector);
            if (!CoopPacketFinite(j, "HOST")) {   // u164 (P171): wie beim Host oben
                enet_packet_destroy(packet.packet);
                break;
            }
            CoopWpHostFeed(j);   // u38: Figur des Hosts (und anderer Clients) auch an den eigenen Weltprozess
            ProcessCoopPacket(j, packet);
            SaveNetworkPacket(j.dump(-1, ' ', false, json::error_handler_t::ignore).c_str());

            CurrentPing = packet.peer->roundTripTime;
            enet_packet_destroy(packet.packet);
            break;
        }
        case ENET_EVENT_TYPE_DISCONNECT:
        {
            ChatLog(CoopTr("Verbindung zum Host verloren.", "Connection to the server lost."));
            break;
        }
        }
    }

    void PacketProcessorLoop() {
        PluginState = "PacketProcessorLoop";
        if (ReadyToBeReceivedPackets.isEmpty()) {
            return;
        }
        const unsigned long waiting = (unsigned long)ReadyToBeReceivedPackets.size();   // v52: Messung (CoopDiag.cpp)
        if (waiting > CoopNetRecvQueueMax)
            CoopNetRecvQueueMax = waiting;

        while (!ReadyToBeReceivedPackets.isEmpty()) {
            auto packet = ReadyToBeReceivedPackets.dequeue();

            // v39: Faden endet (getrennt, Rollenwechsel) - Ereignisse verwerfen, ohne den Peer anzufassen
            const bool ending = (ClientThread && !ServerThread && (CoopClientState >= 3 || CoopClientStop))
                || (ServerThread && (CoopServerStop || CoopServerState == 5));
            if (ending) {
                if (packet.type == ENET_EVENT_TYPE_RECEIVE && packet.packet)
                    enet_packet_destroy(packet.packet);
                continue;
            }

            if (ServerThread) {
                ProcessServerPacket(packet);
            }
            else if (ClientThread)
            {
                ProcessClientPacket(packet);
            }
        }
    }
}