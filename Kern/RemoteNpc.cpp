namespace GOTHIC_ENGINE {
    // v41: Abgleich ausserhalb der Reichweite (CoopFarSync.cpp)
    bool CoopFollowActive();
    bool CoopFollowNear(const zVEC3& p, float range);
    bool CoopFarFromMe(oCNpc* npc);
    bool CoopDiffXpNoShare();            // v67/v68: CoopDifficulty.cpp
    bool CoopNbActive();                 // u299 (NB12): Mods\ModNewBalance.cpp
    void CoopNbReplay(bool an);          // u299 (NB12): Mods\ModNewBalance.cpp
    void CoopDiffPartnerXpBegin();
    void CoopDiffPartnerXpEnd();
    void CoopDiffHpFromHost(oCNpc* n, int hpMax, int base);   // v70
    // v70 (C17): beim Client spielt die Figur die Treffer-Reaktion des nachgespielten Treffers selbst (Hooks.cpp, StartAni)
    oCNpc* CoopFigureHitAniNpc = NULL;
    bool CoopSpawnInsertAt(oCNpc* npc, const zVEC3& pos);
    void CoopKillNoXp(oCNpc* npc, oCNpc* killer, const char* why);
    void CoopDialogAngriff(oCNpc* npc, const char* von);   // u278 (P354): CoopDialogWatch.cpp
    bool CoopLiegtEigen();                                  // u282 (P363): ReviveFriendLoop.cpp
    void CoopNbNachAufhelfen();                             // u303 (NB42): Mods\ModNewBalance.cpp
    void CoopLiegenWiederbelebt(oCNpc* helfer);
    bool CoopFarKnownDead(const std::string& name);
    bool CoopFarTodWartet(oCNpc* npc, const std::string& name);   // u311 (P505)
    bool CoopSpawnListHas(oCNpc* npc);   // v43

    // u300 (P415, Bossprobe 25.12.2026, Ahiron, Imarah, "ITRU_DARKSPEAR - Kopie hier um ein Stueck verringert"): Rune und Fackel in der Hand
    // eines vom Partner gefuehrten NPCs legt GT selbst an und nimmt sie selbst wieder weg (DoDropVob, RemoveVobFromWorld). Der Host hielt das
    // seit u291 (P383) fuer ein echtes Fallenlassen und liess den Client ein Stueck aus dessen NPC-Kopie nehmen: Der Magier verlor dort bei
    // jedem Zauberwechsel eine Rune, sein Zauberbuch zeigte danach auf einen geloeschten Gegenstand. Solange diese Wache steht, meldet der
    // Welt-Abgleich nichts (WorldSyncApplying, CoopWorldSync.cpp). Allgemein
    void CoopWorldSyncEigene(int d);
    struct CoopEigeneAenderung {
        CoopEigeneAenderung() { CoopWorldSyncEigene(1); }
        ~CoopEigeneAenderung() { CoopWorldSyncEigene(-1); }
    };

    // u300 (P417): einen NPC ohne Weg an eine andere Stelle setzen (vorher in HostEvRunTelePos, CoopDialogSync.cpp)
    static void CoopNpcVersetzen(oCNpc* npc, const zVEC3& p) {
        const bool inMove = npc->isInMovementMode != 0;
        if (inMove) {
#if ENGINE >= Engine_G2
            npc->EndMovement(false);
#else
            npc->EndMovement();
#endif
        }
        npc->SetCollDet(FALSE);
        npc->SetPositionWorld(p);
        npc->SetCollDet(TRUE);
        if (inMove)
            npc->BeginMovement();
    }
    // u307 (P481): Gegenstand, den die Figur des Mitspielers anlegt, ohne Anlege-Skripte. Die Skripte der Mods fragen SELF.ID == 0, das gilt auch fuer die Figur: Ihre Ruestung zaehlte in
    // Archolos bei den Set-Teilen des eigenen Helden mit (SETBONUS_..._COUNT), und dessen Bonus ging beim Ablegen nicht mehr weg. oCNpc::AddItemEffects/RemoveItemEffects rufen das Skript nur
    // bei on_equip/on_unequip > 0. Werte der Figur meldet ohnehin der andere PC; faellt ihr der Gegenstand aus der Hand, verschwindet er (oCNpc_DoDropVob). New Balance: eigener Haken (P450)
    static oCItem* CoopFigurItem(int index) {
        oCItem* it = CreateCoopItem(index);
        if (it && !CoopNbActive())
            it->on_equip = it->on_unequip = 0;
        return it;
    }
    bool CoopSpawnListMove(oCNpc* npc, const zVEC3& pos, const char* why);   // v108: CoopFarSync.cpp
    void CoopFarCountLedInsert();        // v43
    // v53: Treffer-Entscheidung beim getroffenen Client (CoopHitAuthority.cpp)
    void CoopClientSwing(oCNpc* attacker, const char* attackerName, json& a);
    void CoopFightSound(oCNpc* attacker, oCNpc* victim);
    void CoopApplyHitResult(oCNpc* puppet, json& u, const std::string& who);
    bool CoopLeadIsRemote(oCNpc* npc);   // v72/v73: CoopCombatLead.cpp - NPC fuehrt gerade ein Client im Kampf
    // u199 (P216): Nachspielen eines Zaubers ohne Skript-Wirkung (CoopDialogSync.cpp)
    void CoopSpellReplayBegin();
    void CoopSpellReplayEnd(const char* spell);
    void CoopSpellReplayAbort();

    // v74 (Nutzer: "wenn ein NPC etwas macht und der Client ihn niederschlaegt, dann macht beim Host der NPC weiter, z. B. schleifen,
    // kochen"; Test v73: NON_1501 in ZS_COOK und NON_1502 in ZS_SMITH_SHARP nach dem K.o. beim Host mit HP 1 weiter am Mob).
    // Allgemein (G1-Engine): ein echter Treffer beendet die Benutzung eines Mobs/Gegenstands in oCNpc::OnDamage_Anim (0x007443BC:
    // ClearEM 0x006A2610, dann oCNpc::Interrupt(0) 0x00692830 - gibt interactMob/interactItem frei). Das Nachspielen eines K.o.
    // ruft nur DropUnconscious (0x00692C10), und dessen StartAIState unterbricht einen NPC am Mob absichtlich nicht (0x006C5974:
    // nur ohne interactMob/interactItem Interrupt + ClearEM) - der Bewusstlos-Zustand griff nicht, die Mob-Schleife lief weiter.
    // Jetzt vorher wie die Engine beim Treffer. Speicherabbild: Othello legt in Interrupt nur den Aufruf bei +0x64 um
    // (OTHELLO_ABI+0x80D20), Eingang unveraendert; DoDie (0x006934A0) ruft Interrupt selbst - der Tod hatte das Problem nicht.
    static void CoopStopMobUse(oCNpc* n, const char* why) {
        if (!n || (!n->GetInteractMob() && !n->interactItem))
            return;
        const std::string st = n->state.curState.name.ToChar();
        n->ClearEM();
#if ENGINE == Engine_G1
        n->Interrupt(0);
#else
        // G2A geprueft (u1, Gothic2.exe 2.6): OnDamage_Anim ruft ClearEM 0x00678401, dann Interrupt(ebx, ebx) 0x0067840A, ebx = 0
        // (jne bei 0x006783F7). G1A/G2 Classic nicht geprueft.
        n->Interrupt(0, 0);
#endif
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] Mob-Benutzung beendet: %s (%s) - %s", DiagSeconds(), DiagRole(), n->GetObjectName().ToChar(),
                st.c_str(), why);
    }

    // u272 (P339, Nutzer 15.11.: "bei archolos und vielleicht allgemein wird das Licht der Fakel des Partners nicht anzeigt"): die brennende
    // Fackel traegt ihr Licht als Kind-Vob aus der ZEN ihres Aussehens (oCItem::InitByScript). Fehlt dort ein zCVobLight (Mods mit eigenem
    // Fackellicht per Skript nur am eigenen Helden), haengt GT der Fackel in der Hand der Coop-Figur ein eigenes dynamisches Licht an
    bool CoopVobBaumMitLicht(zCTree<zCVob>* node, int tiefe) {
        for (zCTree<zCVob>* c = node ? node->GetFirstChild() : NULL; c; c = c->GetNextChild()) {
            zCVob* v = c->GetData();
            if (v && zDYNAMIC_CAST<zCVobLight>(v))
                return true;
            if (tiefe > 0 && CoopVobBaumMitLicht(c, tiefe - 1))
                return true;
        }
        return false;
    }

    // u273 (P343): nur Fackeln in der Hand der Coop-Figur werden vom Abgleich gesetzt oder entfernt
    static bool CoopIstFackel(oCVob* v) {
        oCItem* it = zDYNAMIC_CAST<oCItem>(v);
        return it && it->HasFlag(ITM_FLAG_TORCH);
    }

    static void CoopFackelLicht(oCItem* it) {
        if (!it || !it->HasFlag(ITM_FLAG_TORCH))
            return;
        zCWorld* w = it->GetHomeWorld();
        const bool licht = CoopVobBaumMitLicht(it->globalVobTreeNode, 3);
        static int gemeldet = 0;
        if (gemeldet < 20) {
            gemeldet++;
            OthelloCompatLog("[%lld s, %s] Fackel der Coop-Figur: %s - %s (P339)", DiagSeconds(), DiagRole(), it->GetInstanceName().ToChar(),
                licht ? "Licht aus der Fackel vorhanden" : w ? "kein Licht - GT haengt eines an" : "nicht in der Welt");
        }
        if (licht || !w || !it->globalVobTreeNode)
            return;
        zCVobLight* l = new zCVobLight();
        l->lightData.isStatic = FALSE;
        l->lightData.lightColor = zCOLOR(255, 170, 90, 255);
        l->SetRange(1000.0f, TRUE);
        l->SetPositionWorld(it->GetPositionWorld());
        w->AddVobAsChild(l, it->globalVobTreeNode);
        l->Release();   // die Welt haelt es; mit der Fackel geht es wieder
    }

    class RemoteNpc
    {
    public:
        string name;
        string playerNickname = "";
        int playerHeadVarNr = 9;       // v55: vorbelegt (vorher ungesetzt bis INIT_NPC)
        int playerBodyTextVarNr = 4;
        std::string playerHeadMesh = "HUM_HEAD_PONY";    // v55: vom Mitspieler gewaehlt (INIT_NPC headMesh/bodyMesh/skin)
        std::string playerBodyMesh = "hum_body_Naked0";
        int playerSkin = -1;                             // -1: Partner ohne v55 - wie bisher DefaultBodyTexColorNr
        oCNpc* npc = NULL;
        bool destroyed = false;
        bool isSpawned = false;
        bool hasNpc = false;
        bool hasModel = false;
        std::string pendingLoop;   // u48: Schleife, die kam, bevor die Figur ein Modell in der Welt hatte (UpdateAnimation)
        std::vector<json> localUpdates;

        zVEC3* lastPositionFromServer = NULL;
        float lastHeadingFromServer = -1;
        int lookXFromServer = -1, lookYFromServer = -1;   // u235 (P280): Kopfdrehung des Senders in Hundertsteln (-1 = keine)
        int lastHpFromServer = -1;
        int lastMaxHpFromServer = -1;
        int lastHpBaseFromServer = -1;     // v108: Grundwert des Maximums ("hb", Leben der Gegner)
        int lastWeaponMode = -1;
        int lastWeapon1 = -1;
        int lastWeapon2 = -1;
        int lastArmor = -1;
        zSTRING lastSpellInstanceName;
        oCItem* spellItem;
        long long nextFollowSpawnMs = 0;   // v41: Figur beim Host wieder einsetzen (Verfolgungspunkt)
        std::map<oCVob*, bool> syncedNpcItems;
        std::string gestalt;                                // u301 (NB26): Instanz des Tiers, solange der Mitspieler verwandelt ist
        json aussehen;                                      // u299 (NB18): zuletzt empfangen (SYNC_AUSSEHEN)
        bool aussehenOffen = false;                         // noch an die Figur zu legen
        std::map<std::string, std::string> aussehenSlots;   // Slots, die dieser Abgleich gefuellt hat -> Instanz
        json haltung;                                       // u303 (P452): zuletzt empfangene Overlays des Mitspielers
        bool haltungOffen = false;                          // noch an die Figur zu legen (neu angelegt oder gerade nicht in der Welt)

        RemoteNpc(string playerName) {
            name = playerName;
        }

        // v52: Glaetten beim Empfaenger. Vorher setzte UpdateNpcPosition jedes Bild hart die zuletzt empfangene Lage: zwischen
        // zwei Paketen stand der NPC, waehrend seine Lauf-Animation ihn vorwaerts schob - beim naechsten Bild zurueck, beim
        // naechsten Paket ein Sprung (Ruckeln, "Gummiband"). Jetzt: Geschwindigkeit aus den letzten beiden Paketen, Ziel = letzte
        // Lage + Geschwindigkeit x Alter (hoechstens 120 ms weiter), angezeigte Lage folgt dem Ziel weich (Zeitkonstante ~65 ms).
        // Grosse Abweichungen (> 3 m, Teleport) weiter hart - u72: erst ab 8 m, 3-8 m mit hoechstens 15 m/s nachgezogen
        // (UpdateNpcPosition). Blickrichtung ebenso ueber den kuerzesten Winkel.
        // Konfiguration coopSmoothRemote (true); false = wie bisher.
        zVEC3 velocityFromServer = zVEC3(0, 0, 0);
        long long lastPosRecvMs = 0;
        long long lastSmoothMs = 0;
        float shownHeading = -1;
        bool slideActive = false;   // u72: laeuft gerade ein Nachziehen von 3-8 m (fuer Zaehler und Meldung)
        bool hardActive = false, stuckLogged = false;   // u74: harter Sprung laeuft (je Abweichung einmal zaehlen), "haengt fest" gemeldet
        long long hardSinceMs = 0;
        // u213 (P251): Lage, die GT zuletzt gesetzt hat (UpdateNpcPosition) - steht eine Puppe im naechsten Bild weit darueber, hat die
        // Engine sie innerhalb eines Bilds hochgeschoben (CheckPuppetRise)
        zVEC3 lastSetPos = zVEC3(0, 0, 0);
        long long lastSetMs = 0;
        long long riseLoggedMs = 0;
        int riseCount = 0;

        static bool SmoothOn() {
            static int on = -1;
            if (on < 0) {
                on = 1;
                if (CoopConfig.contains("coopSmoothRemote") && CoopConfig["coopSmoothRemote"].is_boolean())
                    on = CoopConfig["coopSmoothRemote"].get<bool>() ? 1 : 0;
            }
            return on == 1;
        }

        // v51 (O3): Lage vom Host merken - einmal anlegen, danach ueberschreiben. Vorher legte jedes Positionspaket ein neues
        // zVEC3 an und gab das alte nie frei (Speicher wuchs mit Spielzeit und NPC-Zahl). Den Zeiger haelt niemand fest: alle
        // Leser kopieren den Wert, oCSpawnManager::InsertNpc legt die Lage als Wert im Spawn-Knoten ab (oSSpawnNode::spawnPos).
        void SetLastPositionFromServer(float x, float y, float z) {
            const zVEC3 p(x, y, z);
            const long long now = CurrentMs;
            if (lastPositionFromServer && lastPosRecvMs > 0) {   // v52: Geschwindigkeit fuer das Weiterrechnen
                const long long dt = now - lastPosRecvMs;
                if (dt > 300) {
                    velocityFromServer = zVEC3(0, 0, 0);   // lange nichts gekommen: stand still
                }
                else if (dt >= 10) {
                    // Ankunftszeiten haengen am Bildtakt (Pakete werden je Bild abgearbeitet) - darum mit der vorigen
                    // Geschwindigkeit mitteln. > 15 m/s: Sprung, nicht weiterrechnen.
                    zVEC3 v = (p - *lastPositionFromServer) * (1000.f / (float)dt);
                    if (v.LengthApprox() > 1500.f)
                        velocityFromServer = zVEC3(0, 0, 0);
                    else
                        velocityFromServer = velocityFromServer * 0.4f + v * 0.6f;
                }
                // dt < 10: mehrere Pakete im selben Bild - Geschwindigkeit behalten
            }
            if (lastPositionFromServer)
                *lastPositionFromServer = p;
            else
                lastPositionFromServer = new zVEC3(p);
            lastPosRecvMs = now;
        }

        void Update() {
            if (destroyed) {
                return;
            }

            // u29 (P65): Spieler in einer anderen Welt - seine Figur gehoert nicht in meine (CoopWorlds.cpp)
            if (npc && IsCoopPlayer(name) && !CoopPlayerInMyWorld(std::string(name.ToChar())))
                LeaveWorld();

            UpdateHasNpcAndHasModel();
            //RemoveCoopItemsFromGround();
            RespawnOrDestroyBasedOnDistance();

            if (npc == NULL && UniqueNameToNpcList.count(name) > 0) {
                npc = UniqueNameToNpcList[name];
            }

            // Waehrend der Spieler mit diesem NPC spricht, keine Host-Daten anwenden. Erkennung auch
            // ueber die Dialogverwaltung, nicht nur ueber den Kameramodus (siehe CoopNpcInDialogWithPlayer).
            // u206 (P240): auch beim Gespraechsbeginn (Aufstehen), sonst ueberschreibt der Host das Aufstehen
            if (npc && (IsPlayerTalkingWithNpc(npc) || CoopNpcInDialogWithPlayer(npc) || CoopTalkStarting(npc) || CoopSzeneMit(npc))) {   // u308 (P482): auch wer in der eigenen Szene mitspielt
                CoopDiagUpdateSkipped(zSTRING(name).ToChar(), (int)localUpdates.size());
                return;
            }

            if (IsNpcInTot()) {
                return;
            }

            // Original: for (i = 0; i < localUpdates.size(); i++) - verarbeitet nur die Haelfte,
            // weil size() mit jedem erase() sinkt. Und update["type"].get<int>() wirft
            // json::type_error 302, sobald ein Eintrag beschaedigt ist; die Ausnahme brach die
            // gesamte Aktualisierung des NPCs ab. Beschaedigte Eintraege ueberspringen wir.
            while (!localUpdates.empty())
            {
                auto update = localUpdates.front();
                localUpdates.erase(localUpdates.begin());

                if (!update.is_object() || !update.contains("type") || !update["type"].is_number()) {
                    continue;
                }

                auto type = update["type"].get<int>();
                PluginState = "Updating NPC " + name + " TYPE: " + type;

                // Der oCNpc entsteht erst in UpdateInitialization. Jeder andere Zweig
                // dereferenziert ihn ungeprueft - gemessen stuerzte UpdateOverlays so ab
                // (ApplyOverlaysArray auf this=NULL, Lesen auf 0x60). Ohne npc also
                // ueberspringen; das deckt alle Zweige des switch auf einmal ab.
                if (npc == NULL && type != INIT_NPC && type != SYNC_AUSSEHEN) {   // u299 (NB18): SYNC_AUSSEHEN merkt nur
                    CoopTraceCount(TRACE_SKIPPED, type);
                    continue;
                }
                if (AlsTier() && (type == SYNC_ARMOR || type == SYNC_WEAPONS || type == SYNC_HAND || type == SYNC_AUSSEHEN ||
                    type == SYNC_OVERLAYS || type == SYNC_MAGIC_SETUP))
                    continue;   // u301 (NB26): Ausruestung nicht ans Tier - ist er wieder Mensch, schickt er alles neu
                CoopTraceCount(TRACE_APPLIED, type);

                // Ein einzelnes fehlerhaftes Update (z. B. fehlendes JSON-Feld -> json::type_error)
                // brach frueher den gesamten restlichen Game_Loop dieses Frames ab, still
                // (catch(...) in UnionHooks.cpp). Jetzt: protokollieren, dieses Update verwerfen,
                // weitermachen. Zugriffsfehler (SEH, /EHa) werden protokolliert und weitergereicht.
                try {
                switch (type) {
                case INIT_NPC:
                {
                    UpdateInitialization(update);
                    break;
                }
                case SYNC_POS:
                {
                    UpdatePosition(update);
                    break;
                }
                case SYNC_HEADING:
                {
                    UpdateAngle(update);
                    break;
                }
                case SYNC_ANIMATION:
                {
                    UpdateAnimation(update);
                    break;
                }
                case SYNC_WEAPON_MODE:
                {
                    UpdateWeaponMode(update);
                    break;
                }
                case SYNC_HP:
                {
                    UpdateHp(update);
                    break;
                }
                case SYNC_TALENTS:
                {
                    UpdateTalents(update);
                    break;
                }
                case SYNC_PROTECTIONS:
                {
                    UpdateProtection(update);
                    break;
                }
                case SYNC_ARMOR:
                {
                    UpdateArmor(update);
                    break;
                }
                case SYNC_MAGIC_SETUP:
                {
                    UpdateMagicSetup(update);
                    break;
                }
                case SYNC_HAND: {
                    UpdateHand(update);
                    break;
                }
                case SYNC_AUSSEHEN: {   // u299 (NB18)
                    UpdateAussehen(update);
                    break;
                }
                case SYNC_WEAPONS:
                {
                    UpdateWeapons(update);
                    break;
                }
                case SYNC_SPELL_CAST:
                {
                    UpdateSpellCasts(update);
                    break;
                }
                case SYNC_ATTACKS:
                {
                    UpdateAttacks(update);
                    break;
                }
                case SYNC_HIT_RESULT:   // v53
                {
                    UpdateHitResult(update);
                    break;
                }
                case SYNC_TIME: {
                    UpdateTime(update);
                    break;
                }
                case SYNC_REVIVED: {
                    UpdateRevived(update);
                    break;
                }
                case DESTROY_NPC:
                {
                    DestroyNpc();
                    break;
                }
                case SYNC_BODYSTATE:
                {
                    UpdateBodystate(update);
                    break;
                }
                case SYNC_OVERLAYS:
                {
                    UpdateOverlays(update);
                    break;
                }
                case SYNC_DROPITEM:
                {
                    UpdateDropItem(update);
                    break;
                }
                case SYNC_TAKEITEM:
                {
                    UpdateTakeItem(update);
                    break;
                }

                }
                }
                catch (std::exception& e) {
                    CoopErrorLog("RemoteNpc::Update", e.what(), PluginState.c_str());
                }
                catch (...) {
                    CoopErrorLog("RemoteNpc::Update", "Zugriffsfehler (SEH)", PluginState.c_str());
                    CoopSpellReplayAbort();   // u211 (P246)
                    throw;
                }
            }

            if (aussehenOffen && npc && hasNpc && hasModel && !destroyed) {   // u299 (NB18)
                PluginState = "Aussehen " + name;
                AussehenAnwenden();
            }
            if (haltungOffen && npc && hasNpc && hasModel && !destroyed && !AlsTier()) {   // u303 (P452)
                PluginState = "Haltung " + name;
                HaltungAnwenden(haltung);
            }

            PluginState = "UpdateSyncNpcs";
            UpdateNpcBasedOnLastDataFromServer();
        }

        // v55: Kopf, Statur, Hautton (fehlen bei einem Partner vor v55 - dann wie bisher)
        bool ReadLook(json& update) {
            const std::string head = update.contains("headMesh") && update["headMesh"].is_string() ? update["headMesh"].get<std::string>() : std::string("HUM_HEAD_PONY");
            const std::string body = update.contains("bodyMesh") && update["bodyMesh"].is_string() ? update["bodyMesh"].get<std::string>() : std::string("hum_body_Naked0");
            const int skin = update.contains("skin") && update["skin"].is_number_integer() ? update["skin"].get<int>() : -1;
            const int headNr = update.contains("headVarNr") && update["headVarNr"].is_number_integer() ? update["headVarNr"].get<int>() : playerHeadVarNr;
            const int bodyNr = update.contains("bodyTextVarNr") && update["bodyTextVarNr"].is_number_integer() ? update["bodyTextVarNr"].get<int>() : playerBodyTextVarNr;
            const bool changed = head != playerHeadMesh || body != playerBodyMesh || skin != playerSkin || headNr != playerHeadVarNr || bodyNr != playerBodyTextVarNr;
            playerHeadMesh = head;
            playerBodyMesh = body;
            playerSkin = skin;
            playerHeadVarNr = headNr;
            playerBodyTextVarNr = bodyNr;
            return changed;
        }

        // u301 (NB26): die Figur ist ein Tier (CoopGestalt.cpp)
        bool AlsTier() {
            return !gestalt.empty() && npc && !npc->IsHuman();
        }

        void ApplyLook() {
            if (AlsTier())
                return;
            CoopLookApplyTo(npc, playerHeadMesh, playerHeadVarNr, playerBodyMesh, playerBodyTextVarNr,
                playerSkin >= 0 ? playerSkin : DefaultBodyTexColorNr);
        }

        // u301 (NB26): verwandelt oder wieder Mensch - die Figur aus der neuen Instanz anlegen
        void GestaltWechseln(const json& update) {
            std::string neu = update.contains("gestalt") && update["gestalt"].is_string() ? update["gestalt"].get<std::string>() : std::string();
            if (!neu.empty() && CoopGestaltInstanz(neu) <= 0)
                neu.clear();
            if (neu == gestalt)
                return;
            OthelloCompatLog("[%lld s, %s] Verwandlung: Figur %s ist jetzt %s (P424)", DiagSeconds(), DiagRole(), zSTRING(name).ToChar(),
                neu.empty() ? "wieder ein Mensch" : neu.c_str());
            gestalt = neu;
            lastWeapon1 = lastWeapon2 = lastArmor = lastWeaponMode = -1;   // kommt nach INIT_NPC neu
            aussehen = json();
            haltung = json();   // u303 (P452): ebenso
            haltungOffen = false;
            if (npc) {
                ReinitCoopFriendNpc();
                UpdateHasNpcAndHasModel();
            }
        }

        void UpdateInitialization(json update) {
            if (IsCoopPlayer(name))
                GestaltWechseln(update);   // u301 (NB26)
            if (npc != NULL) {
                // v55 (Nutzer: "das Aussehen, das der Mitspieler waehlt, wird dann auch dementsprechend angezeigt"): Name und
                // Aussehen auch an der schon stehenden Figur uebernehmen (neu gesendet nach dem Laden und nach Aenderungen im Menue).
                if (!IsCoopPlayer(name))
                    return;
                const std::string nick = update.contains("nickname") && update["nickname"].is_string() ? update["nickname"].get<std::string>() : std::string();
                const bool look = ReadLook(update);
                if (!nick.empty() && !(playerNickname == nick.c_str())) {
                    playerNickname = nick.c_str();
                    npc->name[0] = zSTRING(playerNickname.ToChar());
                }
                if (look) {
                    ApplyLook();
                    OthelloCompatLog("[%lld s, %s] Aussehen: Figur %s neu - Kopf %s, Gesicht %d, Statur %s, Koerper %d, Hautton %d",
                        DiagSeconds(), DiagRole(), zSTRING(name).ToChar(), playerHeadMesh.c_str(), playerHeadVarNr, playerBodyMesh.c_str(),
                        playerBodyTextVarNr, (playerSkin >= 0 ? playerSkin : DefaultBodyTexColorNr) + 1);
                }
                return;
            }
            {
                auto x = update["x"].get<float>();
                auto y = update["y"].get<float>();
                auto z = update["z"].get<float>();
                auto nickname = update["nickname"].get<std::string>();

                playerNickname = nickname.c_str();
                ReadLook(update);
                SetLastPositionFromServer(x, y, z);   // v51 (O3)

                if (IsCoopPlayer(name)) {
                    if (!CoopPlayerInMyWorld(std::string(name.ToChar())))
                        return;   // u29: Figur erst, wenn er in meiner Welt ist (sein INIT_NPC kommt dann neu)
                    InitCoopFriendNpc();
                    UpdateHasNpcAndHasModel();
                }
                else if (npc) {
                    ogame->spawnman->InsertNpc(npc, *lastPositionFromServer);
                }
            }
        }

        void UpdatePosition(json update) {
            auto x = update["x"].get<float>();
            auto y = update["y"].get<float>();
            auto z = update["z"].get<float>();

            if (CurrentWorldTOTPosition) {
                auto newPosition = zVEC3(x, y, z);
                auto totPos = *CurrentWorldTOTPosition;
                int dist = GetDistance3D(newPosition.n[0], newPosition.n[1], newPosition.n[2], totPos.n[0], totPos.n[1], totPos.n[2]);
                if (dist < 500) {
                    // u300 (P417, Bossprobe New Balance 25.12.2026, AD_BOSS6): Der Host hat den NPC aus dem Spiel genommen (AI_Teleport nach "TOT", in
                    // New Balance an 125 Stellen). Hier endete nur das Nachfuehren - die Kopie blieb stehen, wo sie war. Jetzt geht sie mit. Allgemein
                    if (!destroyed && npc && npc != player && !IsCoopPlayer(name)) {
                        const float weg = (npc->GetPositionWorld() - newPosition).LengthApprox();
                        if (npc->vobLeafList.GetNum() == 0)
                            CoopSpawnListMove(npc, newPosition, "vom Host nach TOT geschickt");
                        else if (weg > 500.f) {
                            CoopNpcVersetzen(npc, newPosition);
                            static CoopDiagBudget budget = { 0, 0 };
                            if (CoopDiagAllow(budget, 20))
                                OthelloCompatLog("[%lld s, %s] %s: vom Host nach TOT geschickt - hier auch (%.0f m) (P417)", DiagSeconds(), DiagRole(),
                                    name.ToChar(), weg / 100.f);
                        }
                    }
                    SetLastPositionFromServer(x, y, z);   // sonst zieht ihn das Glaetten in diesem Bild noch an die alte Stelle zurueck
                    destroyed = true;
                    return;
                }
            }

            SetLastPositionFromServer(x, y, z);   // v51 (O3)
        }

        void UpdateAngle(json update) {
            auto h = update["h"].get<float>();
            lastHeadingFromServer = h;
            if (update.contains("lx") && update["lx"].is_number_integer() && update.contains("ly") && update["ly"].is_number_integer()) {   // u235 (P280)
                lookXFromServer = update["lx"].get<int>();
                lookYFromServer = update["ly"].get<int>();
            }
            if (hasModel && npc && !SmoothOn() && !(IsCoopPlayer(name) && npc->IsDead())) {   // v52: mit Glaetten setzt UpdateNpcBasedOnLastDataFromServer je Bild; u263 (P318): tote Figur dreht sich nicht
                npc->ResetRotationsWorld();
                npc->RotateWorldY(h);
            }
        }

        // v69 (C15): liegt der NPC hier bewusstlos (Fall/Liegen spielt die eigene Engine, Hooks.cpp), Fall- und Liegeanimationen
        // des Hosts nicht noch einmal starten - er stand sonst kurz auf und fiel erneut. Aufstehen (..._2_STAND) kommt weiter.
        static bool CoopSkipHostLyingAni(oCNpc* n, const char* an) {
            return n && an && !IsCoopPlayer(n->GetObjectName()) && n->IsUnconscious() && strstr(an, "WOUNDED") && !strstr(an, "_2_STAND");
        }

        void UpdateAnimation(json update) {
            // u48: Figur eben erst angelegt (Weltprozess: gemerkter Stand gleich nach INIT_NPC, das Modell steht erst im naechsten
            // Bild in der Welt) - die laufende Schleife fuer das erste Bild mit Modell merken statt sie zu verwerfen
            if (!(hasModel && npc)) {
                if (npc && update.contains("loop") && update["loop"].is_string())
                    pendingLoop = update["loop"].get<std::string>();
                return;
            }
            if (hasModel && npc) {
                zCModel* model = npc->GetModel();
                // u13 (P34): laufende Zustands-Schleife des Senders (alle 5 s) - nur starten, wenn sie hier nicht schon laeuft
                if (update.contains("loop") && update["loop"].is_string()) {
                    const std::string an = update["loop"].get<std::string>();
                    if (!model->IsAnimationActive(zSTRING(an.c_str())) && !CoopSkipHostLyingAni(npc, an.c_str())) {
                        const int id = model->GetAniIDFromAniName(zSTRING(an.c_str()));
                        if (id >= 0) {
                            model->StartAni(id, COOP_MAGIC_NUMBER);
                            static CoopDiagBudget budget = { 0, 0 };
                            if (CoopDiagAllow(budget, 20))
                                OthelloCompatLog("[%lld s, %s] Animation nachgeholt: %s %s (lief beim Sender schon)", DiagSeconds(), DiagRole(),
                                    zSTRING(name).ToChar(), an.c_str());
                        }
                    }
                }
                // v53: alle seit dem letzten Paket gestarteten Animationen in Reihenfolge, per Name - so passt auch ein anderes
                // Overlay (gleicher Name, eigene Nummer im eigenen Modell). Vorher nur eine Nummer je Paket.
                if (update.contains("al") && update["al"].is_array() && !update["al"].empty()) {
                    for (auto& n : update["al"]) {
                        if (!n.is_string())
                            continue;
                        const std::string an = n.get<std::string>();
                        if (CoopSkipHostLyingAni(npc, an.c_str()))
                            continue;
                        // v70 (C17): Treffer-Reaktion der Figur, die hier schon laeuft (nachgespielter Treffer), nicht neu starten
                        if (IsCoopPlayer(name) && (an.find("STUMBLE") != std::string::npos || an.find("GOTHIT") != std::string::npos) &&
                            model->IsAnimationActive(zSTRING(an.c_str())))
                            continue;
                        const int id = model->GetAniIDFromAniName(zSTRING(an.c_str()));
                        if (id >= 0)
                            model->StartAni(id, COOP_MAGIC_NUMBER);
                        else
                            CoopDiagAniUnknown(zSTRING(name).ToChar(), an.c_str());
                    }
                    return;
                }
                auto a = update["a"].get<int>();
                if (a >= 0) {
                    zCModelAni* ani = model->GetAniFromAniID(a);
                    if (ani && CoopSkipHostLyingAni(npc, ani->aniName.ToChar()))
                        return;
                    model->StartAni(a, COOP_MAGIC_NUMBER);
                }
            }
        }

        // v108 (Test v107, beide Richtungen): Bogen gezogen kam bei der Figur als Modus 0 an. Die Figur traegt den Bogen, aber keine
        // Munition - vor dem Bogen-/Armbrust-Modus bekommt sie welche (C_ITEM.munition der Waffe, 50 Stueck, nur Coop-Figuren).
        // Ob Gothic ohne Munition den Modus verweigert, prueft der Testlauf v108 (Antwort "ammo"); der Testschritt gibt dem eigenen
        // Helden ebenfalls Munition, wie beim echten Spielen.
        void EnsureFigureMunition(int wm) {
            if (!npc || !IsCoopPlayer(name) || (wm != NPC_WEAPON_BOW && wm != NPC_WEAPON_CBOW))
                return;
            oCItem* r = npc->GetEquippedRangedWeapon();
            if (!r || r->munition <= 0 || npc->IsInInv(r->munition, 1))
                return;
            oCItem* m = CreateCoopItem(r->munition);
            if (!m)
                return;
            m->amount = 50;
            npc->PutInInv(m);
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 10))
                OthelloCompatLog("[%lld s, %s] Figur %s: Munition %s fuer %s ins Inventar (Fernkampf-Modus %d)", DiagSeconds(), DiagRole(),
                    zSTRING(name).ToChar(), m->GetInstanceName().ToChar(), r->GetInstanceName().ToChar(), wm);
        }

        void UpdateWeaponMode(json update) {
            // u309 (P496): auch ohne Modell merken (der NPC steht weit vom eigenen Helden). Bisher ging "Waffe weg" dann verloren, und er hielt die
            // Waffe noch, wenn man spaeter hinkam. Pulse setzt sie nach, sobald er wieder ein Modell hat
            const int wm = update["wm"].get<int>();
            lastWeaponMode = wm;
            if (hasModel && npc) {
                EnsureFigureMunition(wm);   // v108
                npc->SetWeaponMode2(wm);

                // v68 (C14): bewusstlose/tote NPCs nicht zuruecksetzen. Test v67: "die Animation des einen Gardisten, der
                // angegriffen wurde, war nicht komplett richtig, er hatte sich irgendwie rotiert" - Log Client: GRD_214 nach dem
                // K.o. (HP 1, beim Host ZS_UNCONSCIOUS) hier in ZS_ASSESSENEMY, 191 blockierte Animationen in 4 s. Der Host steckt
                // beim K.o. die Waffe weg (Waffenmodus 0) - dieses Paket loeschte hier den Bewusstlos-Zustand, die eigene KI
                // wollte aufstehen und sich drehen, GT zeigte die Liegeanimation des Hosts.
                if (!IsCoopPlayer(name) && !npc->IsUnconscious() && !npc->IsDead()) {
                    npc->GetEM()->KillMessages();
                    npc->ClearEM();
                    npc->state.ClearAIState();
                }
                else {
                    // if coop friend is changing weapon mode while the game thinks IsUnconscious -> restart AI state
                    if (npc->IsUnconscious()) {
                        npc->GetEM()->KillMessages();
                        npc->ClearEM();
                        npc->state.ClearAIState();
                    }
                }
            }
        }

        void UpdateHp(json update) {
            auto hp = update["hp"].get<int>();
            auto hpMax = update["hp_max"].get<int>();

            if (!IsCoopPlayer(name) && hp == 0) {
                if (hasNpc && npc) {
                    // u311 (P505, voller Lauf in Xeres: der Mitspieler bekam fuer den Molerat keine EP): Kam die Todesmeldung vor diesem Paket an, toetete es den NPC sofort ohne EP, und der
                    // toedliche Treffer fand ihn schon tot. Die Sekunde Vortritt fuer den Treffer (u40) gilt darum auch hier; bis dahin 1 Leben wie ohne Meldung
                    if (!npc->IsDead() && CoopFarKnownDead(std::string(name.ToChar())) && !CoopFarTodWartet(npc, std::string(name.ToChar()))) {
                        // v41: der Host hat diesen Tod gemeldet (z. B. ausserhalb der Reichweite) - nicht mit HP 1 stehen lassen
                        CoopKillNoXp(npc, NULL, "HP 0 vom Host, als tot gemeldet");
                    } else if (!npc->IsDead() && KilledByPlayerNpcNames.count(name) == 0) {
                        npc->SetAttribute(NPC_ATR_HITPOINTS, 1);
                    } else {
                        npc->SetAttribute(NPC_ATR_HITPOINTS, 0);
                    }
                }
                lastHpFromServer = -1;
                return;
            }

            lastHpFromServer = hp;
            lastMaxHpFromServer = hpMax;
            lastHpBaseFromServer = update.contains("hb") && update["hb"].is_number_integer() ? update["hb"].get<int>() : -1;
            if (hasNpc && npc) {
                npc->SetAttribute(NPC_ATR_HITPOINTSMAX, hpMax);   // v108: Maximum zuerst
                npc->SetAttribute(NPC_ATR_HITPOINTS, hp);
                // v70: vom Host skalierte Lebenspunkte ("Leben der Gegner") - Grundwert merken (vor dem Speichern zurueck)
                if (!IsCoopPlayer(name))
                    CoopDiffHpFromHost(npc, hpMax, lastHpBaseFromServer);
            }
        }

        void UpdateTalents(json update) {
            auto t0 = update["t0"].get<int>();
            auto t1 = update["t1"].get<int>();
            auto t2 = update["t2"].get<int>();
            auto t3 = update["t3"].get<int>();

            if (hasNpc && npc) {
                npc->SetTalentSkill(oCNpcTalent::NPC_TAL_1H, t0);
                npc->SetTalentSkill(oCNpcTalent::NPC_TAL_2H, t1);
                npc->SetTalentSkill(oCNpcTalent::NPC_TAL_BOW, t2);
                npc->SetTalentSkill(oCNpcTalent::NPC_TAL_CROSSBOW, t3);
            }
        }

        void UpdateProtection(json update) {
            auto p0 = update["p0"].get<int>();
            auto p1 = update["p1"].get<int>();
            auto p2 = update["p2"].get<int>();
            auto p3 = update["p3"].get<int>();
            auto p4 = update["p4"].get<int>();
            auto p5 = update["p5"].get<int>();
            auto p6 = update["p6"].get<int>();
            auto p7 = update["p7"].get<int>();

            if (hasNpc && npc) {
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(0), p0);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(1), p1);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(2), p2);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(3), p3);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(4), p4);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(5), p5);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(6), p6);
                npc->SetProtectionByIndex(static_cast<oEIndexDamage>(7), p7);
            }
        }

        void UpdateArmor(json update) {
            if (hasNpc && npc) {
                auto armor = update["armor"].get<std::string>();

                auto currentArmor = npc->GetEquippedArmor();
                if (currentArmor) {
                    lastArmor = -1;
                    npc->UnequipItem(currentArmor);
                }

                if (armor != "NULL") {
                    int insIndex = parser->GetIndex(armor.c_str());
                    if (insIndex > 0) {
                        auto newArmor = CoopFigurItem(insIndex);
                        if (newArmor) {
                            lastArmor = insIndex;
                            npc->Equip(newArmor);
                        }
                    }

                }
            }
        }

        void UpdateBodystate(json update) {
            if (hasNpc && npc) {
                auto bs = update["bs"].get<int>();
                npc->SetBodyState(bs);
            }
        }

        void UpdateOverlays(json update) {
            // War unter Gothic 1 zeitweise abgeschaltet ("Lesen auf 0x60" in ApplyOverlaysArray).
            // Das war zCModel::modelProtoList (+0x58) eines NULL-Modells: der Coop-NPC hatte damals
            // wegen Othellos MakeSpellBook-Slot kein Modell (OthelloCompat.cpp). Die Engine-
            // Funktionen dieses Pfads sind unter Othello unveraendert (GetModel 0x695300,
            // ApplyOverlay 0x68AD40, RemoveOverlay 0x68B040). Jetzt mit Modellpruefung aktiv.
            if (!update.contains("overlays") || !update["overlays"].is_array())
                return;
            if (IsCoopPlayer(name)) {
                // u303 (P452): merken. Vorher ging die Haltung verloren, wenn die Figur gerade nicht in der Welt stand (weiter als 45 m
                // weg) oder neu angelegt wurde - dann setzte sie hoechstens noch das Anlege-Skript der Waffe, und das laeuft fuer die
                // Figur nicht mehr (P450).
                haltung = update["overlays"];
                haltungOffen = true;
            }
            HaltungAnwenden(update["overlays"]);
        }

        void HaltungAnwenden(const json& overlays) {
            if (hasNpc && hasModel && npc && npc->GetModel()) {
                haltungOffen = false;
                zCArray<int> overlaysNew;

                for (auto& a : overlays) {
                    // Der Name hat Vorrang: die feste Nummernliste kennt nur Vanilla-Overlays,
                    // Nummern ab 100 vergibt jede Seite selbst (GetMdsIndex).
                    int overlayId = -1;
                    if (a.contains("name") && a["name"].is_string()) {
                        overlayId = GetMdsIndex(zSTRING(a["name"].get<std::string>().c_str()));
                    }
                    else if (a.contains("over") && a["over"].is_number()) {
                        overlayId = a["over"].get<int>();
                    }
                    if (overlayId >= 0)
                        overlaysNew.InsertEnd(overlayId);
                }

                if (!npc->CompareOverlaysArray(overlaysNew))
                {
                    npc->ApplyOverlaysArray(overlaysNew);
                }
            }
        }

        void UpdateMagicSetup(json update) {
            if (hasNpc && hasModel && npc) {
                auto spellInstanceName = update["spell"].get<std::string>();
                oCMag_Book* book = npc->GetSpellBook();
                if (book)
                {
                    auto selectedSpell = book->GetSelectedSpell();
                    if (selectedSpell) {
                        // u146 (P148, Testlauf b107, Host, Dementor, "C0000005 bei Gothic2.exe+0x3A205E ... TYPE: 12"; ebenso u142, u143 beim Client): Der Zauber wurde doppelt freigegeben. DoDropVob nimmt
                        // die aktive Rune ab, oCMag_Book::DeRegister gibt den Zauber dabei frei, und Kill (G2A 0x00485700) gibt ihn am Ende noch einmal frei. Der Block lag danach zweimal in der Freiliste,
                        // der naechste neue Zauber teilte sich den Speicher mit einer anderen Belegung: Spell_Stop las "Zauber-Nummer" 0x554C3FB0, einen Zeiger. Darum eine eigene Referenz fuer Kill
                        selectedSpell->AddRef();
                        auto selectedSpellItem = book->GetSpellItem(selectedSpell);
                        // v97 (A14): kann NULL sein (Upstream: Gothic-Workshop 0a5bb2f); u88 (P112): wie UpdateHand
                        if (selectedSpellItem && CoopSlotVobAlive(npc, selectedSpellItem, "UpdateMagicSetup")) {
                            selectedSpellItem->AddRef();
                            {
                                CoopEigeneAenderung eigene;   // u300 (P415)
                                npc->DoDropVob(selectedSpellItem);
                                if (selectedSpellItem->GetHomeWorld())
                                    selectedSpellItem->RemoveVobFromWorld();
                            }
                            CoopDropRelease(npc, selectedSpellItem, "UpdateMagicSetup");   // u90 (P114)
                        }
                        bool stillInBook = false;
                        for (int i = 0; i < book->spells.GetNumInList(); i++)
                            stillInBook = stillInBook || book->spells[i] == selectedSpell;
                        selectedSpell->Kill();
                        if (stillInBook)
                            selectedSpell->Release();   // die Referenz des Buchs: EmptyList unten gibt nichts frei
                    }

                    // u300 (NB22, P419): Die uebrigen Runen fallen hier nur aus dem Buch. Behielten sie den Merker "angelegt", legte oCNpc::ReadySpell (G2A
                    // 0x006802E0) sie nie wieder ein: Fuehrt dieser PC den Magier spaeter wieder selbst, koennte er seine eigenen Zauber nicht mehr wirken
                    for (int i = 0; i < book->spellitems.GetNumInList(); i++) {
                        oCItem* rest = book->spellitems[i];
                        if (rest && CoopSlotVobAlive(npc, rest, "UpdateMagicSetup (uebrige Runen)"))
                            rest->ClearFlag(ITM_FLAG_ACTIVE);
                    }
                    book->spellitems.EmptyList();
                    book->spells.EmptyList();
                    // u300 (NB22, P414, Bossprobe 25.12.2026, Client, Imarah, "C0000005 bei Gothic2.exe+0x3A205E ... TYPE: 12"): Der Client hatte den Magier
                    // eben selbst gefuehrt, dessen KI hatte im Buch einen hinteren Zauber gewaehlt (spellnr > 0). Danach steht nur noch der eine vom Partner
                    // im Buch: Open ruft Spell_Stop(spellnr) (G2A 0x00477D50), das bei einer Nummer hinter dem Ende einen nie gesetzten Wert als
                    // Zauber nimmt. Darum wie bei einem frischen Buch: Zauber 0. Allgemein (jeder Gegner mit mehreren Zaubern)
                    book->spellnr = 0;
                    book->keys = 0;   // u146 (P148): Register sucht das erste freie Bit; ohne DeRegister liefen sie voll, bei 32 kaeme es aus der Suche nicht mehr heraus
                }

                // u300 (P419): ein Toter bekommt keinen Zauber mehr in die Hand (und keine Rune zum Pluendern)
                if (spellInstanceName.compare("NULL") != 0 && (!npc->IsDead() || IsCoopPlayer(npc->GetObjectName()))) {
                    int insIndex = parser->GetIndex(spellInstanceName.c_str());
                    if (insIndex > 0) {
                        auto spellItem = CreateCoopItem(insIndex);
                        if (spellItem) {
                            npc->DoPutInInventory(spellItem);
                            npc->Equip(spellItem);

                            oCMag_Book* book = npc->GetSpellBook();
                            if (book) {
                                book->Open(0);
                            }
                            CoopNpcBuchMerken(npc);   // u300 (P419)
                        }
                    }
                }
            }
        }

        void UpdateHand(json update) {
            if (!hasModel) {
                return;
            }
            auto leftItem = update["left"].get<std::string>();
            auto rightItem = update["right"].get<std::string>();

            // u88 (P112): erst pruefen, ob der Gegenstand noch lebt (sonst nur aus dem Slot austragen); waehrend DoDropVob und
            // RemoveVobFromWorld eine eigene Referenz - GTs Haken nimmt ihn bei Coop-Figuren schon aus der Welt, bis u87 konnte der
            // zweite Aufruf so an einem freigegebenen Objekt laufen
            auto leftHandItem = npc->GetLeftHand();
            if (leftHandItem && CoopSlotVobAlive(npc, leftHandItem, "UpdateHand (links)") && CoopIstFackel(leftHandItem))   // u273 (P343)
            {
                leftHandItem->AddRef();
                {
                    CoopEigeneAenderung eigene;   // u300 (P415)
                    npc->DoDropVob(leftHandItem);
                    if (leftHandItem->GetHomeWorld())
                        leftHandItem->RemoveVobFromWorld();
                }
                syncedNpcItems.erase(leftHandItem);
                CoopDropRelease(npc, leftHandItem, "UpdateHand (links)");   // u90 (P114): nur freigeben, wenn noch jemand haelt
            }

            if (leftItem != "NULL") {
                int insIndex = parser->GetIndex(leftItem.c_str());
                if (insIndex > 0) {
                    auto newItem = CreateCoopItem(insIndex);
                    if (newItem && !newItem->HasFlag(ITM_FLAG_TORCH)) {   // u273 (P343): nur Fackeln
                        newItem->Release();
                        newItem = NULL;
                    }
                    if (newItem) {
                        syncedNpcItems[newItem] = true;
                        npc->SetLeftHand(newItem);
                        CoopFackelLicht(newItem);   // u272 (P339)
                    }
                }
            }

            auto rightHandItem = npc->GetRightHand();
            if (rightHandItem && CoopSlotVobAlive(npc, rightHandItem, "UpdateHand (rechts)") && CoopIstFackel(rightHandItem))   // u88: wie links; u273 (P343)
            {
                rightHandItem->AddRef();
                {
                    CoopEigeneAenderung eigene;   // u300 (P415)
                    npc->DoDropVob(rightHandItem);
                    if (rightHandItem->GetHomeWorld())
                        rightHandItem->RemoveVobFromWorld();
                }
                syncedNpcItems.erase(rightHandItem);
                CoopDropRelease(npc, rightHandItem, "UpdateHand (rechts)");   // u90 (P114)
            }

            if (rightItem != "NULL") {
                int insIndex = parser->GetIndex(rightItem.c_str());
                if (insIndex > 0) {
                    auto newItem = CreateCoopItem(insIndex);
                    if (newItem && !newItem->HasFlag(ITM_FLAG_TORCH)) {   // u273 (P343): nur Fackeln
                        newItem->Release();
                        newItem = NULL;
                    }
                    if (newItem) {
                        syncedNpcItems[newItem] = true;
                        npc->SetRightHand(newItem);
                        CoopFackelLicht(newItem);   // u272 (P339)
                    }
                }
            }
        }

        // u299 (NB18): Helm, Schild und Gegenstaende am Koerper des Mitspielers - hier nur pruefen und merken, Update legt sie an, sobald die
        // Figur ein Modell hat (auch wieder, wenn sie neu eingesetzt wurde)
        void UpdateAussehen(json update) {
            if (!IsCoopPlayer(name) || !update.contains("aus") || !update["aus"].is_object())
                return;
            const json a = update["aus"];
            auto text = [](const json& t) { return t.is_string() && t.get<std::string>().size() <= 60; };
            if (!a.contains("helm") || !a.contains("schild") || !a.contains("teile") || !text(a["helm"]) || !text(a["schild"]) || !a["teile"].is_array() ||
                a["teile"].size() > 16)
                return;
            for (const json& t : a["teile"])
                if (!t.is_array() || t.size() != 2 || !text(t[0]) || !text(t[1]) || _strnicmp(t[0].get<std::string>().c_str(), "BIP01", 5) != 0)
                    return;
            aussehen = a;
            aussehenOffen = true;
        }

        static oCItem* AussehenNeu(const std::string& instanz) {
            const int i = instanz == "NULL" ? -1 : parser->GetIndex(zSTRING(instanz.c_str()));
            return i > 0 ? CoopFigurItem(i) : NULL;
        }

        // Helm und Schild: ablegen, was die Figur traegt, und das Neue anlegen (wie UpdateArmor)
        void AussehenTauschen(oCItem* alt, const std::string& soll) {
            if ((alt ? std::string(alt->GetInstanceName().ToChar()) : std::string("NULL")) == soll)
                return;
            if (alt)
                npc->UnequipItem(alt);
            if (oCItem* neu = AussehenNeu(soll))
                npc->Equip(neu);
        }

        void AussehenLeeren(const std::string& slot) {
            oCItem* alt = CoopSlotGegenstand(npc, slot.c_str());
            if (!alt)
                return;
            alt->AddRef();
#if ENGINE >= Engine_G2
            npc->RemoveFromSlot(zSTRING(slot.c_str()), 0, TRUE);
#else
            npc->RemoveFromSlot(zSTRING(slot.c_str()), 0);
#endif
            if (alt->GetHomeWorld())
                alt->RemoveVobFromWorld();
            CoopDropRelease(npc, alt, "Aussehen");
        }

        void AussehenAnwenden() {
            aussehenOffen = false;
            if (!npc || !aussehen.is_object())
                return;
            AussehenTauschen(CoopHelm(npc), aussehen["helm"].get<std::string>());
            oCItem* schild = CoopSlotGegenstand(npc, "ZS_SHIELD");   // gezogen steckt er in ZS_LEFTARM - dorthin bringt ihn die Engine selbst
            AussehenTauschen(schild ? schild : CoopSlotGegenstand(npc, "ZS_LEFTARM"), aussehen["schild"].get<std::string>());

            std::map<std::string, std::string> soll;
            for (const json& t : aussehen["teile"])
                soll[t[0].get<std::string>()] = t[1].get<std::string>();
            for (auto it = aussehenSlots.begin(); it != aussehenSlots.end();) {   // nur leeren, was dieser Abgleich gefuellt hat
                auto s = soll.find(it->first);
                if (s != soll.end() && s->second == it->second) {
                    ++it;
                    continue;
                }
                AussehenLeeren(it->first);
                it = aussehenSlots.erase(it);
            }
            for (auto& s : soll) {
                oCItem* da = CoopSlotGegenstand(npc, s.first.c_str());
                if (da && s.second == da->GetInstanceName().ToChar())
                    continue;
                oCItem* neu = AussehenNeu(s.second);
                if (!neu)
                    continue;
                const zSTRING slot(s.first.c_str());
                if (!npc->GetInvSlot(slot))
                    npc->CreateInvSlot(slot);
                npc->PutInSlot(slot, neu, 0);
                CoopFackelLicht(neu);
                aussehenSlots[s.first] = s.second;
            }
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 20))
                OthelloCompatLog("[%lld s, %s] Aussehen von %s: soll %s, Figur %s (NB18)", DiagSeconds(), DiagRole(), zSTRING(name).ToChar(),
                    aussehen.dump(-1, ' ', false, json::error_handler_t::replace).c_str(),
                    CoopAussehenLesen(npc).dump(-1, ' ', false, json::error_handler_t::replace).c_str());
        }

        void UpdateWeapons(json update) {
            if (hasModel && npc) {
                auto weapon1 = update["w1"].get<std::string>();
                auto weapon2 = update["w2"].get<std::string>();

                auto currentWeapon1 = npc->GetEquippedMeleeWeapon();
                auto currentWeapon2 = npc->GetEquippedRangedWeapon();

                if (currentWeapon1) {
                    npc->UnequipItem(currentWeapon1);
                    lastWeapon1 = -1;
                }

                if (currentWeapon2) {
                    npc->UnequipItem(currentWeapon2);
                    lastWeapon2 = -1;
                }

                if (weapon1 != "NULL") {
                    int insIndex = parser->GetIndex(weapon1.c_str());
                    if (insIndex > 0) {
                        auto newWeapon = CoopFigurItem(insIndex);
                        if (newWeapon) {
                            lastWeapon1 = insIndex;
                            npc->Equip(newWeapon);
                            syncedNpcItems[newWeapon] = true;
                        }
                    }

                }

                if (weapon2 != "NULL") {
                    int insIndex = parser->GetIndex(weapon2.c_str());
                    if (insIndex > 0) {
                        auto newWeapon = CoopFigurItem(insIndex);
                        if (newWeapon) {
                            lastWeapon2 = insIndex;
                            npc->Equip(newWeapon);
                            syncedNpcItems[newWeapon] = true;
                        }
                    }

                }
            }
        }

        void UpdateSpellCasts(json update) {
            if (!hasModel) {
                return;
            }

            oCMag_Book* book = npc->GetSpellBook();
            if (book)
            {
                auto selectedSpell = book->GetSelectedSpell();
                if (selectedSpell && !CoopGestaltZauber(selectedSpell->GetSpellID())) {   // u301 (NB26): sonst wuerde der eigene Held zum Tier
                    std::vector<json> casts = update["casts"];
                    for each (auto c in casts) {
                        // u211 (P246): ein Wirken kann den Zauber aus dem Buch nehmen - vor jedem weiteren neu nachsehen
                        selectedSpell = book->GetSelectedSpell();
                        if (!selectedSpell || book->spells.GetNumInList() <= 0)
                            break;
                        auto target = c["target"].get<std::string>();

                        if (!target.empty() && UniqueNameToNpcList.count(target.c_str()) > 0) {
                            book->Spell_Setup(0, npc, UniqueNameToNpcList[target.c_str()]);
                        }
                        else {
                            zCVob* nullVob = NULL;
                            book->Spell_Setup(0, npc, nullVob);
                        }

                        // u199 (P216): die Skripte des Zaubers (SPELL_LOGIC_*, SPELL_CAST_*) laufen hier mit SELF = Figur noch einmal -
                        // ihre Welt-Externals sind waehrenddessen wirkungslos, geaenderte Skript-Werte setzt GT danach zurueck
                        const zSTRING spellName = selectedSpell->GetName();
                        CoopSpellReplayBegin();
                        book->Spell_Invest();
                        book->Spell_Cast();
                        CoopSpellReplayEnd(spellName.ToChar());
                    }
                }
            }
        }

        void UpdateAttacks(json update) {
            std::vector<json> atts = update["att"];
            if (!hasModel) {
                // v53: Schlag eines hier nicht sichtbaren NPCs auf den eigenen Helden - zaehlt nicht (der Client entscheidet)
                for each (auto a in atts) {
                    if (a.contains("swing") && a.contains("target") && a["target"].is_string() &&
                        a["target"].get<std::string>().compare(MyselfId) == 0)
                        CoopClientSwing(NULL, zSTRING(name).ToChar(), a);
                }
                return;
            }

            for each (auto a in atts) {
                auto target = a["target"].get<std::string>();

                // v53: Schlag eines NPCs auf den Helden eines Spielers (Host meldet nur, CoopHitAuthority.cpp). Entscheiden und rechnen
                // tut der getroffene Spieler; Schlaege auf andere Clients gehen hier nichts an (deren Ergebnis kommt als
                // SYNC_HIT_RESULT).
                if (a.contains("swing")) {
                    if (target.compare(MyselfId) == 0)
                        CoopClientSwing(npc, zSTRING(name).ToChar(), a);
                    continue;
                }
                auto damage = a["damage"].get<float>();
                auto isUnconscious = a["isUnconscious"].get<int>();
                auto stillAlive = !a["isDead"].get<bool>();
                auto damageMode = a["damageMode"].get<unsigned long>();

                if (IsCoopPlayer(target) || target.compare(MyselfId) == 0) {
                    CoopDamageIncoming(zSTRING(name).ToChar(), target.c_str(), zSTRING(MyselfId).ToChar(),
                        damage, isUnconscious, stillAlive, CoopBaseLayerAni(player));
                }

                // attack player (client only, eg. wolf attacks player)
                if (target.compare(MyselfId) == 0) {
                    auto targetNpc = player;
                    int health = targetNpc->GetAttribute(NPC_ATR_HITPOINTS);

                    // Othello ersetzt CanParade durch "immer 1" - siehe CoopCanParade (OthelloCompat.cpp).
                    if (CoopCanParade(player->GetAnictrl(), npc)) {
                        CoopDamageReceived(zSTRING(name).ToChar(), "eigener Held (pariert)", 0, health, health);
                        break;
                    }

                    if (isUnconscious && stillAlive) {
                        targetNpc->SetWeaponMode2(NPC_WEAPON_NONE);
                        targetNpc->DropUnconscious(1, npc);
                    }

                    if (stillAlive) {
                        // v40 (C8): HP-Maximum mit hoch, Abzug = Schaden aus dem Paket (CoopDamage.cpp) - sonst zeigte zUtilities
                        // 999999 - Max-HP an
                        CoopReplayHit(targetNpc, npc, damage, COOP_MAGIC_NUMBER, damageMode);
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, health - damage);
                    }
                    else if (!targetNpc->IsDead()) {
                        // v39: sofort sterben wie bei der Figur des anderen Spielers (Zweig darunter: DoDie). Vorher HP 1 +
                        // OnDamage ueber die Ereignis-Warteschlange des Helden - die kam waehrend eines Laufs verzoegert an
                        // (Test v38: "Schaden 1, HP 1 -> 1" viermal, erst der fuenfte Treffer toetete), und beim Host starb die
                        // Figur bei jedem Treffer neu (Todeston). DoDie ist unter Othello umgebogen (OTHELLO_ABI+0x7C3F0, prueft
                        // BOSSBEHAVIOR_CANNOTDIE), GT ruft es fuer Figuren schon so auf.
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, 0);
                        targetNpc->DoDie(npc);
                    }
                    CoopDamageReceived(zSTRING(name).ToChar(), "eigener Held", damage, health,
                        targetNpc->GetAttribute(NPC_ATR_HITPOINTS));

                    break;
                }

                // attack other coop player (client only, eg. wolf attacks host)
                if (IsCoopPlayer(target) && PlayerNameToNpc.count(target.c_str())) {
                    auto targetNpc = PlayerNameToNpc[target.c_str()];
                    int health = targetNpc->GetAttribute(NPC_ATR_HITPOINTS);

                    if (isUnconscious && stillAlive) {
                        targetNpc->SetWeaponMode2(NPC_WEAPON_NONE);
                        targetNpc->DropUnconscious(1, npc);
                    }

                    if (stillAlive) {
                        // v70 (C17): Test v69: "die Animationen des Mitspielers sind noch nicht perfekt, z. B. wenn dieser angegriffen
                        // wird, sieht man nicht die Animation davon". Gothics OnDamage_Anim unterbricht hier die laufende Animation der
                        // Figur und startet die Treffer-Reaktion - die blockierte GT (eigene Animation einer Figur beim Client), so
                        // brach der Treffer die vom Host geschickte Reaktion ab, statt sie zu zeigen. Jetzt spielt die Figur sie selbst
                        // (sofort, von der Engine passend gewaehlt); dieselbe Reaktion vom Host startet UpdateAnimation nicht noch einmal.
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, 999999);
                        CoopFigureHitAniNpc = targetNpc;
                        CoopNbReplay(true);   // u299 (NB12): SNC-Uebung bei der Mod sperren
                        targetNpc->GetEM(false)->OnDamage(targetNpc, npc, 1, damageMode, targetNpc->GetPositionWorld());
                        CoopNbReplay(false);   // u299 (NB12)
                        CoopFigureHitAniNpc = NULL;
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, health);
                    }
                    else {
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, 0);
                        targetNpc->DoDie(npc);
                    }

                    break;
                }

                // attack any world npc (eg. client attacks Moe, Cavalorn attacks goblin, wolf attacks sheep)
                // u51 (Durchsicht u50, Befund 4): find statt operator[] - der legte fuer ein hier unbekanntes Ziel einen NULL-Eintrag an;
                // SpawnApply (CoopDialogSync.cpp) hielt den NPC danach fuer "schon da" und legte den Spawn des Hosts nie an
                auto targetIt = UniqueNameToNpcList.find(string(target.c_str()));
                oCNpc* targetNpc = targetIt != UniqueNameToNpcList.end() ? targetIt->second : NULL;
                if (targetNpc) {
                    int health = targetNpc->GetAttribute(NPC_ATR_HITPOINTS);
                    auto isTalkingWith = IsPlayerTalkingWithNpc(targetNpc);
                    if (isTalkingWith && IsCoopPlayer(name))   // u278 (P354): der Partner greift den NPC an, mit dem ich spreche
                        CoopDialogAngriff(targetNpc, zSTRING(name).ToChar());
                    static int AIV_PARTYMEMBER = GetPartyMemberID();
                    const bool partyAttacker = IsCoopPlayer(npc->GetObjectName()) || npc->aiscriptvars[AIV_PARTYMEMBER] == True;
                    // v41: Ziel gerade in der Welt? (ausserhalb aller Umkreise nimmt der Spawn-Manager NPCs heraus)
                    const bool targetActive = targetNpc->GetHomeWorld() && targetNpc->vobLeafList.GetNum() > 0;
                    // v41 (Nutzer: "fuer die Kills keine EP"): Angreifer ausserhalb der eigenen Reichweite - ohne EP fuer den eigenen Helden.
                    // v67: Reichweite aus dem Schwierigkeitsgrad (CoopFarFromMe); v68: EP-Anteil Partner 0 % = Kills des Partners nie
                    // mit EP, sonst gilt beim Nachspielen allgemein x Partner-Anteil (CoopDiffPartnerXpBegin)
                    const bool noShare = partyAttacker && CoopDiffXpNoShare();
                    const bool farAttacker = partyAttacker && (noShare || CoopFarFromMe(npc) || !targetActive);
                    // v73 (Test v72: "ein paar Gardisten sind direkt gestorben"): fuehrt ein Client den NPC (Kampf-Uebergabe), hat er
                    // den Treffer schon selbst abgezogen und die HP geschickt - oft vor diesem Treffer-Paket. Beim Host zog das
                    // Nachspielen den Schaden ein zweites Mal ab (Log: "HP 52 -> 0" bei 274 Schaden, beim Client HP 52, nicht tot;
                    // Brueckenwache bewusstlos mit HP 1 -> 0). Der Host meldete den Tod, der Client toetete den NPC dann ohne EP.
                    // Jetzt: HP nicht anfassen; Bewusstlos und Tod (EP, Zeugen, ZS_Dead) spielt der Host weiter nach.
                    const bool clientLed = ServerThread && CoopLeadIsRemote(targetNpc);

                    if (isUnconscious && stillAlive && targetActive) {
                        targetNpc->SetWeaponMode2(NPC_WEAPON_NONE);
                        CoopStopMobUse(targetNpc, "vor dem nachgespielten K.o.");   // v74: sonst bleibt er am Mob (kochen, schleifen)

                        if (partyAttacker && !farAttacker) {
                            // v49: Taeter = Figur (vorher der eigene Held). Othellos ZS_Unconscious gibt die EP auch bei
                            // "Partymember besiegt" (other.aivar[AIV_PARTYMEMBER] && C_NpcIsHuman(other)) - die Figur hat den
                            // Merker. Mit dem eigenen Helden als Taeter merkten sich Opfer und Zeugen ihn (NEWS_DEFEAT) und
                            // gingen auf ihn los statt auf den Mitspieler.
                            CoopDiffPartnerXpBegin();   // v68: B_UnconciousXP mit EP-Anteil Partner
                            targetNpc->DropUnconscious(1, npc);
                            CoopDiffPartnerXpEnd();
                        }
                        else if (farAttacker) {
                            // Taeter = Figur, aber ohne Partei-Merker - sonst gaebe Othellos Skript die EP dem eigenen Helden
                            const int pm = npc->aiscriptvars[AIV_PARTYMEMBER];
                            npc->aiscriptvars[AIV_PARTYMEMBER] = 0;
                            targetNpc->DropUnconscious(1, CoopNbActive() ? targetNpc : npc);   // u299 (NB14): ohne EP fuer die Mod
                            npc->aiscriptvars[AIV_PARTYMEMBER] = pm;
                        }
                        else {
                            targetNpc->DropUnconscious(1, npc);
                        }
                    }

                    if (stillAlive) {
                        const int attitudeBefore = (npc && IsCoopPlayer(name)) ? targetNpc->GetAttitude(npc) : -1;
                        if (!isTalkingWith && !isUnconscious && targetActive && !clientLed) {
                            // v40 (C8): die gruene ~999999 kam von zUtilities (HP vorher - nachher, Abzug auf das Maximum gekappt) -
                            // jetzt HP-Maximum mit hoch und Abzug = Schaden aus dem Paket (CoopDamage.cpp)
                            CoopReplayHit(targetNpc, npc, damage, COOP_MAGIC_NUMBER, damageMode);
                            // v36: beim Client sofort zurueck. Vorher blieben die HP bis zum naechsten HP-Paket des Hosts bei ~999999.
                            // Der Host schickt danach den echten Wert.
                            if (!ServerThread)
                                targetNpc->SetAttribute(NPC_ATR_HITPOINTS, health - damage > 1 ? (int)(health - damage) : 1);
                        }
                        if (ServerThread) {
                            if (!clientLed)   // v73: sonst hat der fuehrende Client die HP schon geschickt
                                targetNpc->SetAttribute(NPC_ATR_HITPOINTS, health - damage > 0 ? health - damage : 0);
                            if (IsCoopPlayer(name)) {
                                CoopDamageReceived(zSTRING(name).ToChar(), target.c_str(), damage, health,
                                    targetNpc->GetAttribute(NPC_ATR_HITPOINTS));
                                CoopDiagAttack(target, targetNpc, npc, attitudeBefore);
                            }
                        }
                    }
                    else if (targetNpc->IsDead()) {
                        // v41: schon tot (z. B. Todesmeldung des Hosts kam zuerst) - nicht noch einmal toeten
                    }
                    else if (farAttacker) {
                        // v41: Kill ausserhalb der Reichweite - der NPC stirbt auch hier, aber ohne EP fuer den eigenen Helden
                        CoopKillNoXp(targetNpc, npc, noShare ? "Kill des Mitspielers - Kampf-EP nur fuer den, der toetet" :
                            "Kill des Mitspielers ausserhalb der Reichweite");
                        if (SyncNpcs.count(target.c_str()) > 0 && SyncNpcs[target.c_str()])
                            SyncNpcs[target.c_str()]->lastHpFromServer = -1;
                    }
                    else {
                        // v40 (C8): toedlicher Treffer - HP = Schaden, Abzug = Schaden: zUtilities zeigt den echten Schaden (vorher HP 1)
                        const float killDamage = damage >= 1 ? damage : 1;
                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, (int)(killDamage + 0.5f));

                        if (partyAttacker) {
                            // v41: beim Client nachgespielter Tod - Spawns/Trigger aus ZS_Dead nicht noch einmal an den Host (D13)
                            const bool replay = ClientThread && !ServerThread;
                            if (replay)
                                CoopReplayDeathDepth++;
                            CoopReplayBegin(targetNpc, killDamage);
                            // v49: Taeter = Figur (vorher der eigene Held). ZS_Dead gibt die EP auch fuer menschliche Partymitglieder
                            // (other.aivar[AIV_PARTYMEMBER] && C_NpcIsHuman(other) -> B_DeathXP an hero); Zeugen (ASSESSMURDER,
                            // ASSESSOTHERSDAMAGE) sehen so den Mitspieler als Taeter statt des eigenen Helden.
                            CoopDiffPartnerXpBegin();   // v68: B_DeathXP mit EP-Anteil Partner
                            targetNpc->OnDamage(targetNpc, npc, COOP_MAGIC_NUMBER, damageMode, targetNpc->GetPositionWorld());
                            CoopDiffPartnerXpEnd();
                            CoopReplayEnd();
                            // u299 (NB12): die Mod hat den toedlichen Treffer hier verworfen - er muss toeten
                            if (CoopNbActive() && !targetNpc->IsDead()) {
                                targetNpc->SetAttribute(NPC_ATR_HITPOINTS, 0);
                                targetNpc->DoDie(npc);
                                static CoopDiagBudget nbBudget = { 0, 0 };
                                if (CoopDiagAllow(nbBudget, 20))
                                    OthelloCompatLog("[%lld s, %s] New Balance: toedlicher Treffer von %s auf %s - die Mod hat ihn "
                                        "verworfen, die Figur wird hier getoetet", DiagSeconds(), DiagRole(), name.ToChar(), target.c_str());
                            }
                            if (replay)
                                CoopReplayDeathDepth--;
                        }

                        if (SyncNpcs.count(target.c_str()) > 0) {
                            auto syncedKilledNpc = SyncNpcs[target.c_str()];
                            syncedKilledNpc->lastHpFromServer = -1;
                        }

                        targetNpc->SetAttribute(NPC_ATR_HITPOINTS, 0);
                    }

                    // v53: Treffer des Clients beim Host als Kampfgeraeusch an die Umgebung (CoopHitAuthority.cpp) - die Engine
                    // erzeugt es nur in CreateHit des Angreifers, das Nachspielen ueber OnDamage hatte keins.
                    if (ServerThread && IsCoopPlayer(name) && targetActive)
                        CoopFightSound(npc, targetNpc);
                }
            }
        }

        // v53: Ergebnis eines NPC-Schlags auf den Helden dieses Clients - die Figur spiegelt es (CoopHitAuthority.cpp)
        void UpdateHitResult(json update) {
            if (npc && IsCoopPlayer(name))
                CoopApplyHitResult(npc, update, std::string(zSTRING(name).ToChar()));
        }

        void UpdateTime(json update) {
            auto h = update["h"].get<int>();
            auto m = update["m"].get<int>();
            const int d = update.contains("d") && update["d"].is_number_integer() ? update["d"].get<int>() : -1;
            if (!IsPlayerTalkingWithAnybody() || CoopHostTimeSmall(d, h, m))   // u83: kleine Korrektur auch im Gespraech
                CoopApplyHostTime(d, h, m, "Figur des Hosts",   // u51: mit Spieltag; u83: genau (Helpers.cpp)
                    update.contains("t") && update["t"].is_number() ? update["t"].get<float>() : -1.f);
        }

        void UpdateRevived(json update) {
            auto name = update["name"].get<std::string>();

            if (name.compare(MyselfId) == 0 && CoopLiegtEigen()) {   // u282 (P365): liegt statt tot - ganz normal aufstehen
                CoopLiegenWiederbelebt(npc);
                return;
            }
            if (player->IsDead() && name.compare(MyselfId) == 0) {
                player->StopFaceAni("T_HURT");
                player->SetWeaponMode2(NPC_WEAPON_NONE);
                CoopResetPosSafe(player, player->GetPositionWorld());   // v23: ResetPos-Platz unter Othello umgewidmet (OthelloCompat.cpp)
                player->SetAttribute(NPC_ATR_HITPOINTS, 1);
                // u303 (NB42, P446): Die Funktion von New Balance belebt SELF. SELF war hier, wer zuletzt im Skript dran war: Der bekam 15 % Leben, beim Helden
                // blieb der Todes-Merker der Mod stehen (HEROISDEAD), und B_GETTIME setzte sein Leben nach hoechstens einer Sekunde wieder auf 0
                zCPar_Symbol* selbst = parser->GetSymbol(zSTRING("SELF"));
                void* alt = selbst ? (void*)selbst->offset : NULL;
                parser->SetInstance(zSTRING("SELF"), player);
                parser->CallFuncByName("RX_MULT_REVIVEHERO");
                parser->SetInstance(zSTRING("SELF"), alt);
                CoopNbNachAufhelfen();
                OthelloCompatLog("[%lld s, %s] Wiederbelebt nach echtem Tod: Leben %d (P446)", DiagSeconds(), DiagRole(), player->GetAttribute(NPC_ATR_HITPOINTS));
            }
        }

        void UpdateDropItem(json update) {
            if (!hasModel) {
                return;
            }

            auto itemName = update["itemDropped"].get<std::string>();
            auto count = update["count"].get<int>();
            auto flags = update["flags"].get<int>();
            auto itemUniqName = update["itemUniqName"].get<std::string>();

            int index = parser->GetIndex(itemName.c_str());

            if (index != -1)
            {
                oCItem* item = CreateCoopItem(index);
                
                if (item)
                {
                    item->amount = count;
                    item->SetObjectName(itemUniqName.c_str());

                    npc->DoPutInInventory(item);
                    npc->DoDropVob(item);
                }
            }

        }

        void UpdateTakeItem(json update) {
            if (!hasModel) {
                return;
            }

            auto itemName = update["itemDropped"].get<std::string>();
            auto count = update["count"].get<int>();
            auto flags = update["flags"].get<int>();
            auto x = update["x"].get<float>();
            auto y = update["y"].get<float>();
            auto z = update["z"].get<float>();
            auto uniqName = update["uniqName"].get<std::string>();
            auto itemPos = zVEC3(x, y, z);

            auto pList = CollectVobsInRadius(itemPos, 2500);
            int index = parser->GetIndex(itemName.c_str());

            if (index == -1) {
                return;
            }

            for (int i = 0; i < pList.GetNumInList(); i++)
            {
                if (auto pVob = pList.GetSafe(i))
                {
                    if (auto pItem = pVob->CastTo<oCItem>())
                    {
                        if (pItem->GetInstance() == index && pItem->GetObjectName() == uniqName.c_str())
                        {
                            pItem->RemoveVobFromWorld();
                            break;
                        }
                    }
                }
            }
        }

        // u29 (P65): der Spieler ist in einer anderen Welt - seine Figur aus meiner nehmen. Nach dem eigenen Weltwechsel steht sie
        // in keiner Welt mehr (Gothic hat sie mit der alten entfernt) - dann nur vergessen. Kommt er in meine Welt, legt sein
        // INIT_NPC eine neue an (er schickt es neu, siehe CoopWorlds.cpp).
        void LeaveWorld() {
            if (!npc)
                return;
            oCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
            const bool inWorld = w && npc->GetHomeWorld() == (zCWorld*)w;
            PlayerNpcs.erase(npc);
            PlayerNameToNpc.erase(name);
            if (inWorld)
                CoopDeleteNpc(ogame->spawnman, npc);
            else
                CoopCamNpcGone(npc);
            OthelloCompatLog("[%lld s, %s] Welten: Figur von %s %s (andere Welt)", DiagSeconds(), DiagRole(), zSTRING(name).ToChar(),
                inWorld ? "aus meiner Welt genommen" : "nach dem Weltwechsel nicht wieder eingesetzt");
            npc = NULL;
            isSpawned = false;
            hasNpc = false;
            hasModel = false;
            localUpdates.clear();
        }

        void DestroyNpc() {
            if (npc != NULL) {
                PlayerNpcs.erase(npc);
                PlayerNameToNpc.erase(name);

                CoopDeleteNpc(ogame->spawnman, npc);
                destroyed = true;
                npc = NULL;
            }
        }

        // v52: Blickrichtung weich nachfuehren (kuerzester Winkel, Zeitkonstante ~50 ms); > 150 Grad sofort.
        float SmoothedHeading(float dt) {
            const float target = lastHeadingFromServer;
            if (shownHeading < 0.f || dt <= 0.f) {
                if (shownHeading < 0.f)
                    shownHeading = target;
                return shownHeading;
            }
            const float d = fmodf(target - shownHeading + 540.f, 360.f) - 180.f;
            if (fabsf(d) > 150.f)
                shownHeading = target;
            else
                shownHeading += d * (1.f - expf(-dt * 20.f));
            if (shownHeading < 0.f)
                shownHeading += 360.f;
            if (shownHeading >= 360.f)
                shownHeading -= 360.f;
            return shownHeading;
        }

        void UpdateNpcBasedOnLastDataFromServer() {
            if (npc && hasModel) {
                if (!pendingLoop.empty()) {   // u48 (UpdateAnimation)
                    json u;
                    u["a"] = -1;
                    u["al"] = json::array();
                    u["loop"] = pendingLoop;
                    pendingLoop.clear();
                    UpdateAnimation(u);
                }
                // v52: Zeit seit dem letzten Bild dieses NPCs (fuer das Glaetten), hoechstens 0,1 s
                const long long now = CurrentMs;
                float dt = lastSmoothMs ? (float)(now - lastSmoothMs) / 1000.f : 0.f;
                if (dt > 0.1f)
                    dt = 0.1f;
                lastSmoothMs = now;

                if (lastPositionFromServer) {
                    UpdateNpcPosition(dt);
                }

                // u235 (P280, Nutzer: "die köpfe nicht synchornisiert also die schauen in verschiedene richtungen"): Kopfdrehung wie beim
                // Sender. Blick-Befehle der eigenen KI (EV_LOOKAT, setzen den Kopf jedes Bild neu - meist zum eigenen Helden) hier verwerfen
                if (lookXFromServer >= 0 && lookXFromServer <= 100 && lookYFromServer >= 0 && lookYFromServer <= 100)
                    if (oCAniCtrl_Human* ac = npc->GetAnictrl()) {
                        zCEventManager* em = npc->GetEM(0);
                        for (int i = em ? em->GetNumMessages() - 1 : -1; i >= 0; i--) {
                            oCMsgConversation* m = zDYNAMIC_CAST<oCMsgConversation>(em->GetEventMessage(i));
                            if (m && !m->IsDeleted() && m->subType == oCMsgConversation::EV_LOOKAT)
                                m->Delete();
                        }
                        ac->SetLookAtTarget(lookXFromServer / 100.f, lookYFromServer / 100.f);
                    }

                // v108 (Test v107): kam das HP-Paket, bevor der NPC hier stand (z. B. frisch vom Host erzeugt), setzte dieser Takt nur
                // die HP, nie das Maximum - Molerat 191/127 statt 191/191 ("Leben der Gegner" 150 %). Der erste Treffer des Clients
                // kappte dann auf 127 und meldete 64 Schaden statt 12. Jetzt auch das Maximum, wie die HP.
                if (lastMaxHpFromServer > 0 && lastMaxHpFromServer != npc->GetAttribute(NPC_ATR_HITPOINTSMAX) && !npc->IsDead()) {
                    npc->SetAttribute(NPC_ATR_HITPOINTSMAX, lastMaxHpFromServer);
                    if (!IsCoopPlayer(name))
                        CoopDiffHpFromHost(npc, lastMaxHpFromServer, lastHpBaseFromServer);
                }
                if (lastHpFromServer != -1 && lastHpFromServer != npc->GetAttribute(NPC_ATR_HITPOINTS)) {
                    if (!npc->IsDead() || IsCoopPlayer(name)) {
                        npc->SetAttribute(NPC_ATR_HITPOINTS, lastHpFromServer);
                    }
                }

                if (lastWeaponMode != -1 && lastWeaponMode != npc->GetWeaponMode()) {
                    EnsureFigureMunition(lastWeaponMode);   // v108
                    npc->SetWeaponMode2(lastWeaponMode);
                }

                // u263 (P318, Nutzer 14.11. zu Othello: "Leiche vom Mitspieler kann sich drehen"): eine tote Coop-Figur dreht sich nicht mit
                if (lastHeadingFromServer != -1 && !(IsCoopPlayer(name) && npc->IsDead())) {
                    npc->ResetRotationsWorld();
                    npc->RotateWorldY(SmoothOn() ? SmoothedHeading(dt) : lastHeadingFromServer);
                }

                if (IsCoopPlayer(name)) {
                    static int AIV_PARTYMEMBER = GetPartyMemberID();
                    npc->aiscriptvars[AIV_PARTYMEMBER] = True;
                }
            }
        }

        // u144 (P145, Testlauf b98 auf Irdorath: "FRIEND_1 haengt fest - 1054.8 m neben dem Ziel", "steht -19469/-112398/7634", 340 s lang): Die Physik der Figur lief seit dem
        // Einsetzen und fand keinen Boden. SetPositionWorld setzt nur die Lage, die Geschwindigkeit blieb und wuchs mit der Schwerkraft weiter, zuletzt um 1 km je Bild. Wo eine
        // Partner-Figur steht, sagen die Pakete; eine eigene Fallgeschwindigkeit darf sie nicht haben
        // u212 (P249, Block 2 am 08.11.: beim Client standen Goblins und Maulwurfsratten 0,5 s nach dem harten Setzen 0,7 bis 5 km ueber
        // ihrem Ziel - Archolos GOBBO_WARRIOR y 366991 statt 2985, LoA OLDMOLERAT y 459703 statt -4060, x und z stimmten; "harter
        // Sprung ... war -28351/107312/-48134": zwischen zwei Bildern 1,1 km nach oben): dasselbe wie P145, nur bei NPCs, die der Host
        // fuehrt. Bis u211 hielt GT nur die Geschwindigkeit der Partner-Figur an. Ihre Lage sagen die Pakete des Hosts
        void HoldFigureVelocity() {
            if (!npc->physicsEnabled)
                return;
            zCRigidBody* rb = npc->GetRigidBody();
            if (!rb)
                return;
            if (!IsCoopPlayer(name)) {
                const float speed = rb->v.LengthApprox();
                if (speed > 3000.f) {   // ueber 30 m/s - mehr als ein Sturz in den ersten Sekunden
                    static CoopDiagBudget budget = { 0, 0 };
                    if (CoopDiagAllow(budget, 10))
                        OthelloCompatLog("[%lld s, %s] Glaetten: %s hatte eine eigene Geschwindigkeit von %.0f m/s (y %.0f m/s) - angehalten (P249)",
                            DiagSeconds(), DiagRole(), zSTRING(name).ToChar(), speed / 100.f, rb->v.n[1] / 100.f);
                }
            }
            rb->SetVelocity(zVEC3(0.f, 0.f, 0.f));
        }

        // u213 (P251, Block 3 am 08.11. mit u212): P249 meldete nie eine hohe Geschwindigkeit - und doch stand beim Client ein
        // GOBBO_WARRIOR in Archolos (PART14, am Wasser) 4 min lang immer wieder 0,5 bis 9 km ueber seinem Ziel, in LoA Maulwurfsratten
        // und eine Fleischwanze am Hafen ebenso; x und z genau am Ziel. GT setzt jede Puppe in jedem Bild (Plugin.cpp: SyncNpcs ->
        // Update) - die Engine hob sie also innerhalb eines einzigen Bilds um Kilometer. Woher (Fall- oder Gleitphysik, Wasser,
        // Wurzelbewegung der Animation, Bodenkorrektur), sagen die Quellen nicht eindeutig. Jetzt: steht eine Puppe des Hosts mehr als
        // 30 m ueber der Lage, die GT im vorigen Bild gesetzt hat, meldet GT je NPC und Minute einmal ihren Zustand (Physik und
        // Starrkoerper, Wasserstand, Hoehe ueber dem Boden, Geschwindigkeit der KI und des Modells, Wurzelbewegung, Bildzeit) und nimmt
        // ihr die eigene Physik und jede Geschwindigkeit (Starrkoerper, KI, Modell). Wo sie steht, sagen die Pakete des Hosts
        void CheckPuppetRise(const zVEC3& now) {
            if (!lastSetMs || CurrentMs - lastSetMs > 250)
                return;   // im vorigen Bild nicht gesetzt (Dialog, Laden) - kein Vergleich
            const float rise = now.n[1] - lastSetPos.n[1];
            if (rise < 3000.f)
                return;
            riseCount++;
            const bool phys = npc->physicsEnabled != 0;
            zCRigidBody* rb = phys ? npc->GetRigidBody() : NULL;
            oCAniCtrl_Human* ai = npc->anictrl;
            zCModel* model = npc->GetModel();
            // u214: Bodenebene der Animation aufgeblaeht (Engine-Fehler bei skalierten Modellen, P252 - in G2A schon abgefangen)
            const bool bodenNeu = model && fabsf(model->rootPosLocal.n[1]) > 1000.f;   // u215: ab 10 m (Block 5: 36 m blieben stehen)
            static CoopDiagBudget budget = { 0, 0 };
            if (CurrentMs - riseLoggedMs >= 60000 && CoopDiagAllow(budget, 12)) {
                riseLoggedMs = CurrentMs;
                char rbText[160] = "-", aiText[200] = "-", mdlText[260] = "-";
                if (rb)
                    _snprintf(rbText, sizeof(rbText), "Modus %s, Masse %.0f, v %.0f/%.0f/%.0f, Impuls-y %.0f, Lage-y %.0f", rb->mode ? "Gleiten" : "Fliegen",
                        rb->mass, rb->v.n[0], rb->v.n[1], rb->v.n[2], rb->PLinMom.n[1], rb->xPos.n[1]);
                if (ai)
                    _snprintf(aiText, sizeof(aiText), "Wasser %d, ueber Boden %.0f, Fuesse %.0f, Kopf %.0f, v %.0f/%.0f/%.0f, Fall ab %.0f, Zustand %d/%d",
                        ai->waterLevel, ai->aboveFloor, ai->feetY, ai->headY, ai->velocity.n[0], ai->velocity.n[1], ai->velocity.n[2],
                        ai->fallDownStartY, (int)ai->oldState, (int)ai->state);
                if (model)
                    _snprintf(mdlText, sizeof(mdlText), "fliegt %d, Wurzel %.0f/%.0f/%.0f, v %.0f/%.0f/%.0f, Massstab %d (%.2f), Bodenebene %.0f",
                        (int)model->isFlying, model->vobTrans.n[0], model->vobTrans.n[1], model->vobTrans.n[2], model->modelVelocity.n[0],
                        model->modelVelocity.n[1], model->modelVelocity.n[2], (int)model->modelScaleOn, model->modelScale.n[1],
                        model->rootPosLocal.n[1]);
                rbText[sizeof(rbText) - 1] = aiText[sizeof(aiText) - 1] = mdlText[sizeof(mdlText) - 1] = 0;
                OthelloCompatLog("[%lld s, %s] Glaetten: Puppe %s stand %.1f m ueber der Lage, die GT im vorigen Bild gesetzt hat (%.0f/%.0f/%.0f, vor %lld ms;"
                    " %d. Mal; hier %s, Koerperzustand %d) | Physik %s: %s | KI: %s | Modell: %s | Bildzeit %.0f ms - Physik aus, alle"
                    " Geschwindigkeiten 0%s (P251)", DiagSeconds(), DiagRole(), zSTRING(name).ToChar(), rise / 100.f, lastSetPos.n[0], lastSetPos.n[1],
                    lastSetPos.n[2], CurrentMs - lastSetMs, riseCount, npc->state.curState.name.ToChar(), npc->GetBodyState(), phys ? "an" : "aus",
                    rbText, aiText, mdlText, ztimer ? ztimer->frameTimeFloat : -1.f, bodenNeu ? ", Bodenebene neu aus den Animationen" : "");
            }
            if (rb) {
                rb->SetVelocity(zVEC3(0.f, 0.f, 0.f));
                npc->SetPhysicsEnabled(FALSE);
            }
            if (ai) {
                ai->velocity = zVEC3(0.f, 0.f, 0.f);
                ai->velocityLen2 = 0.f;
                ai->fallDownStartY = lastSetPos.n[1];
                ai->fallDownDistanceY = 0.f;
            }
            if (model) {
                model->ResetVelocity();
                if (bodenNeu)
                    model->RecalcRootPosLocal(TRUE);   // u214: wie zCAIPlayer (zAiPlayer.cpp: "rootPosLocal ... neu berechnet")
            }
        }

        void UpdateNpcPosition(float dt) {
            auto currentPosition = npc->GetPositionWorld();
            if (!IsCoopPlayer(name))
                CheckPuppetRise(currentPosition);   // u213 (P251) - vor HoldFigureVelocity: so stand die Physik nach dem Bild der Engine
            HoldFigureVelocity();
            auto pos = *lastPositionFromServer;
            if (SmoothOn()) {
                // v52: Ziel = letzte Lage + Geschwindigkeit x Alter. Pakete kommen beim Laufen alle 33-50 ms; ist laenger als
                // 0,15 s keins gekommen, steht der NPC (der Sender schickt jede Bewegung ueber 5 cm) - dann nicht weiterrechnen.
                const float age = (float)(CurrentMs - lastPosRecvMs) / 1000.f;
                zVEC3 target = pos;
                if (age >= 0.f && age <= 0.15f)
                    target = pos + velocityFromServer * (age > 0.1f ? 0.1f : age);
                const float err = (target - currentPosition).LengthApprox();
                // u72 (Dauertest u67: beim Client 799 harte Spruenge in 100 min, 671 davon 3-12 m - Blutfliegen, Schafe, NPCs auf
                // ihren Tageswegen): 3-8 m nicht mehr hart setzen, sondern zuegig nachziehen - wie bisher weich, aber hoechstens
                // 15 m/s (5 m in gut 0,3 s statt in einem Bild). Hart erst ab 8 m (Laden, Teleport, neu eingesetzt) und ohne dt
                if (dt > 0.f && err < 800.f) {
                    zVEC3 step = (target - currentPosition) * (1.f - expf(-dt * 15.f));
                    if (err >= 300.f) {
                        const float maxStep = 1500.f * dt, len = step.LengthApprox();
                        if (len > maxStep && len > 0.f)
                            step = step * (maxStep / len);
                        if (!slideActive) {   // je Abweichung einmal zaehlen und melden
                            slideActive = true;
                            CoopSmoothSlides++;
                            CoopDiagSnap(zSTRING(name).ToChar(), err, target, currentPosition, CurrentMs - lastPosRecvMs,
                                npc->state.curState.name.ToChar(), true);
                        }
                    }
                    else
                        slideActive = false;
                    hardActive = false;
                    pos = currentPosition + step;
                    CoopSmoothSteps++;
                }
                else {
                    pos = target;
                    slideActive = false;
                    if (err >= 800.f) {
                        // u74 (Dauerlauf u73: 24 von 48 "harter Sprung" beim Client waren dieselben drei NPCs - Maleth, ein Bauer,
                        // Gerbrandt auf der Bank -, 1-3 s lang jedes Bild, die Lage blieb gleich): je Abweichung einmal zaehlen und
                        // melden; steht er 0,5 s danach noch so weit daneben, greift das Setzen nicht - einmal ausfuehrlich melden
                        if (!hardActive) {
                            hardActive = true;
                            stuckLogged = false;
                            hardSinceMs = CurrentMs;
                            CoopSmoothSnaps++;
                            CoopDiagSnap(zSTRING(name).ToChar(), err, target, currentPosition, CurrentMs - lastPosRecvMs,
                                npc->state.curState.name.ToChar(), false);   // v53: welcher NPC? u72: Paketalter, Zustand
                        }
                        else if (!stuckLogged && CurrentMs > hardSinceMs + 500) {
                            stuckLogged = true;
                            CoopSmoothStuck++;
                            CoopDiagStuck(zSTRING(name).ToChar(), err, target, currentPosition, CurrentMs - hardSinceMs,
                                npc->state.curState.name.ToChar(), npc->GetBodyState(),
                                npc->interactMob ? npc->interactMob->GetObjectName().ToChar() : "-", (int)npc->isInMovementMode,
                                (int)npc->sleepingMode);
                        }
                    }
                    else
                        hardActive = false;
                }
            }
            auto dist = (int)(pos - currentPosition).LengthApprox();

            if (dist < 200) {
                npc->SetCollDet(FALSE);
                npc->SetPositionWorld(pos);
                npc->SetCollDet(TRUE);
                lastSetPos = pos;   // u213 (P251)
                lastSetMs = CurrentMs;

                return;
            }

            bool inMove = npc->isInMovementMode;
            if (inMove) {
#if ENGINE >= Engine_G2
                npc->EndMovement(false);
#else
                npc->EndMovement();
#endif
            }

            // u74: auch weite Spruenge ueber SetPositionWorld (Kollision aus) - bis u73 nur die Matrix (trafoObjToWorld). Die Engine
            // fuehrt eine Bewegung ueber das Kollisionsobjekt des Vobs und schreibt dessen Lage an ihrem Ende zurueck; vermutlich
            // ging der direkte Eintrag dabei verloren (drei NPCs standen nach dem Sprung unveraendert). SetPositionWorld geht ueber
            // diesen Weg und setzt auch Huelle und Zelle der Welt neu
            npc->SetCollDet(FALSE);
            npc->SetPositionWorld(pos);
            npc->SetCollDet(TRUE);
            lastSetPos = pos;   // u213 (P251)
            lastSetMs = CurrentMs;

            if (inMove) {
                npc->BeginMovement();
            }
        }

        void UpdateHasNpcAndHasModel() {
            hasNpc = npc != NULL;
            // GetModel() prueft dasselbe Feld wie InitModel und wuerde an einem
            // unbrauchbaren visual ebenso abstuerzen.
            SanitizeStaleVisual();
            hasModel = npc && npc->GetModel() && npc->vobLeafList.GetNum() > 0;
        }

        void ReinitCoopFriendNpc() {
            if (npc) {
                PlayerNpcs.erase(npc);
                PlayerNameToNpc.erase(name);
                CoopDeleteNpc(ogame->spawnman, npc);
                npc = NULL;
                InitCoopFriendNpc();
            }
        }

        // oCNpc::InitModel (G1: 0x00695020) liest this->visual bedingungslos, sobald es
        // ungleich NULL ist, und ruft dessen erste virtuelle Methode auf:
        //     mov edi,[esi+0xB8] / cmp edi,ebx / je <neu anlegen> / mov eax,[edi] / call [eax]
        // NULL ist also der sichere Wert - dann baut InitModel das Modell frisch auf.
        // Unter stark gepatchten Mods kann ein frisch erzeugter NPC hier aber Muell tragen.
        // Gemessen (Othello 4.4.2.1, 16.10.2026) direkt nach InsertNpc: visual = 0xA6180FE7,
        // nicht zeigerausgerichtet, waehrend die oCNpc-Vtable intakt war - der Wert stand
        // also von Anfang an im Feld und wurde von niemandem geschrieben.
        void SanitizeStaleVisual() {
            if (!npc)
                return;
            if (npc->visual && !LooksLikeLiveVisual(npc->visual)) {
                // Bewusst direkt und nicht ueber SetVisual(NULL): der Zeiger ist bereits
                // unbrauchbar, ein Release darauf wuerde genau den Absturz ausloesen, den
                // wir verhindern wollen. Es geht dabei nichts verloren.
                // Seit OthelloCompat.cpp sollte das nicht mehr vorkommen - die bekannte
                // Quelle des Muells war MakeSpellBook. Tritt es doch auf, wollen wir es wissen.
                OthelloCompatLog("SanitizeStaleVisual: npc=%08X visual=%08X unbrauchbar -> NULL",
                    (unsigned)npc, (unsigned)npc->visual);
                npc->visual = NULL;
            }
        }

        // Kurzbefund nach den ersten Spawns: hat der Coop-NPC ein Modell, und wo steht er?
        void ReportSpawnState(int instanceId) {
            static int reported = 0;
            if (reported >= 5 || !npc)
                return;
            reported++;
            zVEC3 ist = npc->GetPositionWorld();
            zVEC3 soll = lastPositionFromServer ? *lastPositionFromServer : ist;
            OthelloCompatLog("Spawn %s: Instanz %d, npc=%08X visual=%08X model=%08X magbook=%08X,"
                " Soll %.0f %.0f %.0f, Ist %.0f %.0f %.0f",
                zSTRING(name).ToChar(), instanceId, (unsigned)npc, (unsigned)npc->visual,
                (unsigned)npc->GetModel(), (unsigned)npc->GetSpellBook(),
                soll.n[0], soll.n[1], soll.n[2], ist.n[0], ist.n[1], ist.n[2]);
            // Ein Instanz-Symbol zeigt auf das zuletzt damit erzeugte Objekt. Ist die Freund-Instanz
            // PC_HERO, meinen Skripte, die "PC_HERO" ansprechen, danach die Coop-Figur statt des Helden.
            if (zCPar_Symbol* sym = parser->GetSymbol(instanceId)) {
                const unsigned target = (unsigned)sym->offset;
                OthelloCompatLog("  Symbol %s zeigt jetzt auf %08X%s (Coop-Figur %08X, eigener Held %08X)",
                    sym->name.ToChar(), target,
                    target == (unsigned)npc ? " = COOP-FIGUR" : (target == (unsigned)player ? " = eigener Held" : ""),
                    (unsigned)npc, (unsigned)player);
            }
        }

        void InitCoopFriendNpc() {
            int instanceId = GetFriendDefaultInstanceId();
            if (!gestalt.empty())
                instanceId = CoopGestaltInstanz(gestalt);   // u301 (NB26): der Mitspieler ist verwandelt
            if (instanceId <= 0) {
                ChatLog("Invalid NPC instance id.");
                return;
            }
            aussehenOffen = aussehen.is_object();   // u299 (NB18): Helm, Schild und Koerper-Slots wieder anlegen, sobald sie ein Modell hat
            haltungOffen = haltung.is_array();      // u303 (P452): Haltung ebenso
            if (!npc) {
                aussehenSlots.clear();
                npc = dynamic_cast<oCNpc*>(ogame->GetGameWorld()->CreateVob(zTVobType::zVOB_TYPE_NSC, instanceId));
                if (npc == NULL) {   // dynamic_cast fehlgeschlagen: nicht weitermachen
                    ChatLog("CreateVob returned no NPC.");
                    return;
                }
                if (!gestalt.empty())
                    npc->startAIState = npc->daily_routine = 0;   // u301 (NB26): das Tier handelt nicht selbst
            }

            // v41: beim Host mit Verfolgungspunkt auch weit weg einsetzen (InsertNpc prueft sonst den Abstand zum eigenen Helden)
            if (!CoopFollowActive() || !CoopSpawnInsertAt(npc, *lastPositionFromServer))
                ogame->spawnman->InsertNpc(npc, *lastPositionFromServer);
            isSpawned = true;
            npc->name[0] = playerNickname.IsEmpty() ? zSTRING(name) : playerNickname;

            npc->SetObjectName(name);
            npc->SetVobName(name);
            npc->SetVobPresetName(name);

            // MakeSpellBook und UseStandAI sind an feste Engine-Adressen gebunden, die
            // Othello umwidmet. Die Coop*-Varianten pruefen das (OthelloCompat.cpp).
            CoopMakeSpellBook(npc);

            CoopUseStandAI(npc);
            npc->dontWriteIntoArchive = TRUE;
            npc->idx = 69133769;

            SanitizeStaleVisual();
            ApplyLook();   // v55: Kopf, Statur, Hautton wie vom Mitspieler gewaehlt (vorher fest HUM_HEAD_PONY / hum_body_Naked0)
            ReportSpawnState(instanceId);

#if ENGINE >= Engine_G2
            npc->SetHitChance(1, 100);
            npc->SetHitChance(2, 100);
            npc->SetHitChance(3, 100);
            npc->SetHitChance(4, 100);
#endif
            if (lastMaxHpFromServer != -1) {
                npc->SetAttribute(NPC_ATR_HITPOINTSMAX, lastMaxHpFromServer);
            }
            npc->SetAttribute(NPC_ATR_STRENGTH, COOP_MAGIC_NUMBER);
            npc->SetAttribute(NPC_ATR_DEXTERITY, COOP_MAGIC_NUMBER);
            npc->SetAttribute(NPC_ATR_MANA, 10000);
            npc->SetAttribute(NPC_ATR_MANAMAX, 10000);

            auto armor = npc->GetEquippedArmor();
            if (armor) {
                npc->UnequipItem(armor);
            }

            auto weapon1 = npc->GetEquippedMeleeWeapon();
            if (weapon1) {
                npc->UnequipItem(weapon1);
            }

            auto weapon2 = npc->GetEquippedRangedWeapon();
            if (weapon2) {
                npc->UnequipItem(weapon2);
            }

            if (lastWeapon1 > 0) {
                auto weapon = CoopFigurItem(lastWeapon1);
                npc->Equip(weapon);
            }

            if (lastWeapon2 > 0) {
                auto weapon = CoopFigurItem(lastWeapon2);
                npc->Equip(weapon);
            }

            if (lastArmor > 0) {
                auto armor = CoopFigurItem(lastArmor);
                npc->Equip(armor);
            }

            if (lastWeaponMode > 0) {
                npc->SetWeaponMode2(lastWeaponMode);
            }

            if (IsCoopPlayer(name)) {
                static int AIV_PARTYMEMBER = GetPartyMemberID();
                npc->aiscriptvars[AIV_PARTYMEMBER] = True;
            }

            PlayerNpcs[npc] = name;
            PlayerNameToNpc[name] = npc;
        }

        void RemoveCoopItemsFromGround() {
            if (hasNpc && npc && syncedNpcItems.size() > 0) {
                auto rightItem = npc->GetRightHand();
                auto leftItem = npc->GetLeftHand();
                auto currentWeapon1 = npc->GetEquippedMeleeWeapon();
                auto currentWeapon2 = npc->GetEquippedRangedWeapon();

                for (auto syncedItem : syncedNpcItems) {
                    auto item = syncedItem.first;

                    if (!item) {
                        syncedNpcItems.erase(item);
                    }

                    if (item != leftItem && item != rightItem && item != currentWeapon1 && item != currentWeapon2) {
                        item->RemoveVobFromWorld();
                        syncedNpcItems.erase(item);
                    }
                }
            }
        }

        void RespawnOrDestroyBasedOnDistance() {
            if (hasNpc && npc && lastPositionFromServer) {
                auto dist = (int)(*lastPositionFromServer - player->GetPositionWorld()).LengthApprox();

                if (IsCoopPlayer(name)) {
                    if (!CoopPlayerInMyWorld(std::string(name.ToChar())))
                        return;   // u29: nicht einsetzen (Update nimmt die Figur heraus)
                    if (CoopFollowActive()) {
                        // v41 (Verfolgungspunkt, Host): die Figur bleibt immer in der Welt - sonst verwarf UpdateAttacks die Treffer
                        // des Mitspielers ausserhalb der Reichweite und kein NPC um ihn sah ihn. Neuer Versuch hoechstens alle 2 s.
                        const long long now = GetCurrentMs();
                        if ((!isSpawned || !hasModel) && now >= nextFollowSpawnMs) {
                            nextFollowSpawnMs = now + 2000;
                            InitCoopFriendNpc();
                            isSpawned = true;
                        }
                        return;
                    }
                    if (dist > BROADCAST_DISTANCE && isSpawned) {
                        CoopDeleteNpc(ogame->spawnman, npc);
                        isSpawned = false;
                    }
                    if (dist < BROADCAST_DISTANCE && (!isSpawned || !hasModel)) {
                        InitCoopFriendNpc();
                        isSpawned = true;
                    }
                }
                else if (dist > BROADCAST_DISTANCE * 1.5 && !CoopFollowNear(*lastPositionFromServer, BROADCAST_DISTANCE * 1.5f)) {
                    // v41: im Umkreis eines anderen Spielers (Verfolgungspunkt) weiter vom Host fuehren lassen - einsetzen/behalten
                    // erledigt der Spawn-Manager-Haken (CoopFarSync.cpp)
                    destroyed = true;
                    return;
                }
                else if (dist < BROADCAST_DISTANCE && !hasModel) {
                    if (!CoopSpawnListMove(npc, *lastPositionFromServer, "vom Host gefuehrt, in meiner Naehe"))   // v108
                        ogame->spawnman->InsertNpc(npc, *lastPositionFromServer);
                }
                else if (!hasModel && !npc->IsDead() && CoopFollowActive() && CoopFollowNear(*lastPositionFromServer, (float)BROADCAST_DISTANCE)) {
                    // v43: der Host fuehrt den NPC im Umkreis einer Figur, hier ist er nicht in der Welt (z. B. folgt er dem Host,
                    // seine Tagesablauf-Stelle liegt hier weit weg - der Spawn-Manager setzt ihn dann nie ein). An der Lage des
                    // Hosts einsetzen, hoechstens alle 2 s, nicht wenn er in der Spawn-Liste steht (die setzt ihn selbst ein).
                    // v108: steht er in der Spawn-Liste, deren Eintrag an die Lage des Hosts legen (stand er dort falsch, setzte ihn der
                    // Spawn-Manager nie ein - Test v107, Fleischwanze des Hosts)
                    const long long now = GetCurrentMs();
                    if (now >= nextFollowSpawnMs) {
                        nextFollowSpawnMs = now + 2000;
                        if (CoopSpawnListHas(npc))
                            CoopSpawnListMove(npc, *lastPositionFromServer, "vom Host gefuehrt, beim Mitspieler");
                        else if (CoopSpawnInsertAt(npc, *lastPositionFromServer))
                            CoopFarCountLedInsert();
                    }
                }
            }
        }

        bool IsNpcInTot() {
            if (lastPositionFromServer && CurrentWorldTOTPosition && npc && !IsCoopPlayer(name)) {
                auto newPosition = npc->GetPositionWorld();
                auto totPos = *CurrentWorldTOTPosition;
                int dist = GetDistance3D(newPosition.n[0], newPosition.n[1], newPosition.n[2], totPos.n[0], totPos.n[1], totPos.n[2]);
                if (dist < 500) {
                    destroyed = true;
                    return true;
                }
            }

            return false;
        }
    };
}