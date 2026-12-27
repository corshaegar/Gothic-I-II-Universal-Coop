namespace GOTHIC_ENGINE {

    bool CoopSlotVobAlive(oCNpc* npc, const void* vob, const char* where);   // u272 (P341): Helpers.cpp
    int CoopDiffHpBase(oCNpc* n);   // v70: CoopDifficulty.cpp - Grundwert skalierter Lebenspunkte (sonst -1)
    bool CoopNbActive();   // u299 (NB18): Mods\ModNewBalance.cpp

    // u299 (NB18): Gegenstand in einem Slot eines NPCs. Der Zeiger im Slot wird erst geprueft, dann benutzt (GetSlotItem ruft gleich seine vtable)
    oCItem* CoopSlotGegenstand(oCNpc* npc, const char* slot) {
        TNpcSlot* s = npc ? npc->GetInvSlot(zSTRING(slot)) : NULL;
        return s && s->vob && CoopSlotVobAlive(npc, s->vob, "Aussehen") ? zDYNAMIC_CAST<oCItem>(s->vob) : NULL;
    }

    // u299 (NB18): Helm - Slot ZS_HELMET, sonst der angelegte Kopfschutz im Inventar (wie im Coop fuer New Balance von 2023)
    oCItem* CoopHelm(oCNpc* npc) {
        if (oCItem* it = CoopSlotGegenstand(npc, "ZS_HELMET"))
            return it;
#if ENGINE >= Engine_G2
        for (zCListSort<oCItem>* n = npc ? npc->inventory2.inventory.next : NULL; n; n = n->next)
            if (oCItem* it = n->data)
                if (it->mainflag == ITM_CAT_ARMOR && it->wear == ITM_WEAR_HEAD && it->HasFlag(ITM_FLAG_ACTIVE))
                    return it;
#endif
        return NULL;
    }

    // u299 (NB18): was ein Held ausser Ruestung und Waffen sichtbar traegt. Schild und linke Zweitwaffe stecken in ZS_SHIELD, gezogen in
    // ZS_LEFTARM. Skripte einer Mod haengen Gegenstaende an Knochen (EXT_PUTINSLOT: Fackel, Koecher, Trophaeen, Guertelkerze) - nur beim
    // eigenen Helden, an der Figur des Partners liefen sie nie.
    json CoopAussehenLesen(oCNpc* npc) {
        json a;
        oCItem* helm = CoopHelm(npc);
        oCItem* schild = CoopSlotGegenstand(npc, "ZS_SHIELD");
        oCItem* gezogen = CoopSlotGegenstand(npc, "ZS_LEFTARM");
        if (!schild)
            schild = gezogen;
        a["helm"] = std::string(helm ? helm->GetInstanceName().ToChar() : "NULL");
        a["schild"] = std::string(schild ? schild->GetInstanceName().ToChar() : "NULL");
        a["gezogen"] = schild && schild == gezogen ? 1 : 0;
        json teile = json::array();
        for (int i = 0; npc && i < npc->invSlot.GetNumInList() && teile.size() < 16; i++) {
            TNpcSlot* s = npc->invSlot.GetSafe(i);
            if (!s || !s->vob || _strnicmp(s->name.ToChar(), "BIP01", 5) != 0 || !CoopSlotVobAlive(npc, s->vob, "Aussehen"))
                continue;
            if (oCItem* it = zDYNAMIC_CAST<oCItem>(s->vob)) {
                json t = json::array();
                t.push_back(std::string(s->name.ToChar()));
                t.push_back(std::string(it->GetInstanceName().ToChar()));
                teile.push_back(t);
            }
        }
        a["teile"] = teile;
        return a;
    }

    std::string CoopGestaltName();   // u301 (NB26): CoopGestalt.cpp
    int CoopGildeEigen();            // u303 (NB38): CoopGildenwelt.cpp

    class LocalNpc
    {
    public:
        oCNpc* npc;
        string name;
        bool initialized = false;
        bool destroyed = false;
        bool hasModel = false;
        std::list<int> pendingUpdates;
        std::list<PlayerHit> hitsToSync;
        std::list<SpellCast> spellCastsToSync;
        std::vector<int> newAnimIds;
        zCModelAni* lastAnimation = NULL;   // v53: vorher nicht vorbelegt (Reinit las sie ggf. ungesetzt)
        std::vector<std::string> newAniNames;              // v53: Namen in Startreihenfolge (Paket "al")
        zCModelAni* lastAniHistory[MAX_ANIHISTORY] = {};   // v53: Stand von zCModel::aniHistoryList beim letzten Bild
        bool aniHistoryInit = false;
        bool aniNachholen = false;       // u306 (P469): nach Reinit die zuletzt gestartete noch einmal senden (SyncAnimation)
        zCArray<int> pArrOverlays;
        bool haltungNeu = false;         // u303 (P452): eigener Held nach Reinit - die Haltung auch senden, wenn die Liste leer ist
        zVEC3 lastPosition;
        float lastHeading = 0;
        float lastLookX = 0.5f, lastLookY = 0.5f;   // u235 (P280): zuletzt gesendete Kopfdrehung
        int lastWeaponMode;
        int lastSyncHp = -1;
        int lastSyncMaxHp;
        long long lastHpSentMs = 0;   // u263 (P318): eigener Held - HP auch ohne Aenderung alle 5 s
        int lastProtections[8];
        int lastTalents[4];
        int lastBodyState;
        zSTRING lastSpellInstanceName = "NULL";
        zSTRING lastWeapon1Name;
        zSTRING lastWeapon2Name;
        zSTRING lastArmorName;
        zSTRING lastLeftHandInstanceName;
        zSTRING lastRightHandInstanceName;
        json aussehen;                  // u299 (NB18): zuletzt gesendetes Aussehen (SYNC_AUSSEHEN)
        long long lastAussehenMs = 0;
        zSTRING revivedFriend = "";
        long long lastTimeSyncTime = 0;
        oCItem* pItemDropped = NULL;
        oCItem* pItemTaken = NULL;
        bool itemDropReady = false;
        zVEC3 pItemTakenPos;
        bool leadSend = false;   // v72: NPC, den dieser Client im Kampf fuehrt (CoopCombatLead.cpp) - Pakete tragen "lead"
        bool mirrorSend = false; // u46: NPC der Welt eines Clients ohne Host - fuer den Weltprozess des Hosts (Pakete tragen "wpn")

        LocalNpc(oCNpc* _npc, string _name) {
            npc = _npc;
            name = _name;
        }

        void Pulse() {
            if (destroyed) {
                return;
            }

            hasModel = npc && npc->GetModel() && npc->vobLeafList.GetNum() > 0;
 
            this->SyncInitialization();
            //this->SyncBodystate();
            this->SyncPosition();
            this->SyncAngle();
            this->SyncOverlays();
            this->SyncAnimation();
            this->SyncWeaponMode();
            this->SyncAttacks();
            this->SyncSpellCasts();
            this->SyncMagicSetup();
            this->SyncHp();
            

            if (npc == player) {
                this->SyncArmor();
                this->SyncWeapons();
                this->SyncProtection();
                this->SyncTalents();
                this->SyncHand();   // u273 (P343): nur Fackeln (Upstream v60 hatte den Hand-Abgleich ganz aus)
                this->SyncAussehen();   // u299 (NB18): Helm, Schild, Gegenstaende am Koerper

                // u69 (Dauertest u65/u67: Pruefrunde "Spieltag und Uhrzeit gleich" bis 24 Spielminuten auseinander): nach einem
                // gemeinsamen Laden ist der Client spaeter fertig (er holt den Stand vom Host) - seine Uhr stand bis zum naechsten Paket
                // auf der Zeit des Spielstands, und im Gespraech uebernimmt er sie nicht. Alle 60 s waren bei x1 bis 8 Spielminuten, bei
                // schnellerer Spielzeit mehr. Jetzt alle 10 s (das Paket sind drei Zahlen). Allgemein (G1/G2).
                // u83 (Nutzer: "die Uhrzeit des Clients tatsaechlich mit dem Host synchronisieren"): jede Sekunde, mit der genauen
                // Spielzeit (worldTime) - der Client uebernimmt sie, statt dazwischen frei zu laufen (Helpers.cpp CoopApplyHostTime)
                if (ServerThread) {
                    if (CurrentMs > lastTimeSyncTime + 1000) {
                        this->SyncTime();
                        lastTimeSyncTime = CurrentMs;
                    }
                }
            }
        }

        void Reinit() {
            initialized = false;
            lastPosition = NULL;
            lastHeading = 0;
            lastLookX = lastLookY = -1.f;   // u235 (P280): beim naechsten Mal mitsenden
            lastWeaponMode = 0;
            lastSyncHp = -1;
            lastSyncMaxHp = 0;
            lastBodyState = 0;
            lastWeapon1Name = zSTRING();
            lastWeapon2Name = zSTRING();
            lastArmorName = zSTRING();
            lastLeftHandInstanceName = zSTRING();
            lastRightHandInstanceName = zSTRING();
            aussehen = json();   // u299 (NB18): den vollen Stand neu senden
            lastAussehenMs = 0;
            lastSpellInstanceName = "NULL";
            lastTimeSyncTime = 0;
            lastProtections[0] = -1;
            lastProtections[1] = -1;
            lastProtections[2] = -1;
            lastProtections[3] = -1;
            lastProtections[4] = -1;
            lastProtections[5] = -1;
            lastProtections[6] = -1;
            lastProtections[7] = -1;
            lastTalents[0] = 0;
            lastTalents[1] = 0;
            lastTalents[2] = 0;
            lastTalents[3] = 0;
            pItemDropped = NULL;
            itemDropReady = false;
            pItemTaken = NULL;
            pItemTakenPos = zVEC3(0, 0, 0);
            pArrOverlays.DeleteList();
            haltungNeu = npc == player;
            
            aniNachholen = lastAnimation != NULL;   // v53; u306 (P469): gelesen erst in SyncAnimation, sie kann geloescht sein
        }

        // u306 (P469): ein anderer Koerper (verwandelt, zurueckverwandelt, CoopGestalt.cpp) - die bisherigen Animationen gehoeren nicht zu ihm
        void KoerperNeu() {
            lastAnimation = NULL;
            aniHistoryInit = false;
            aniNachholen = false;
            newAnimIds.clear();
            newAniNames.clear();
        }

        void SyncInitialization() {
            if (!initialized) {
                addUpdate(INIT_NPC);
                initialized = true;
            }
        }

        // v55: Name/Aussehen im COOP-Menue geaendert - der Partner uebernimmt sie aus INIT_NPC auch an der stehenden Figur.
        void ResendInit() {
            if (npc == player)
                addUpdate(INIT_NPC);
        }

        // v52: Lage und Blickrichtung hoechstens alle 33 ms (eigener Held) bzw. 50 ms (NPCs) senden. Vorher bei jeder
        // Aenderung, also jedes Bild: ein laufender NPC erzeugte bei 60 Bildern/s 60 Lage-Pakete je Sekunde. Der Empfaenger
        // glaettet und rechnet zwischen den Paketen weiter (RemoteNpc::UpdateNpcPosition). Haelt der NPC an, geht die
        // letzte Lage spaetestens nach einem Takt hinaus (lastPosition bleibt bis zum Senden stehen).
        // Konfiguration: coopSendIntervalHeroMs (33), coopSendIntervalNpcMs (50); 0 = wie bisher jedes Bild.
        long long lastPosSentMs = 0;
        long long lastHeadingSentMs = 0;

        static long long SendIntervalMs(bool hero) {
            static int heroMs = -1, npcMs = -1;
            if (heroMs < 0) {
                heroMs = 33;
                npcMs = 50;
                if (CoopConfig.contains("coopSendIntervalHeroMs") && CoopConfig["coopSendIntervalHeroMs"].is_number_integer())
                    heroMs = CoopConfig["coopSendIntervalHeroMs"].get<int>();
                if (CoopConfig.contains("coopSendIntervalNpcMs") && CoopConfig["coopSendIntervalNpcMs"].is_number_integer())
                    npcMs = CoopConfig["coopSendIntervalNpcMs"].get<int>();
                if (heroMs < 0 || heroMs > 500) heroMs = 33;
                if (npcMs < 0 || npcMs > 500) npcMs = 50;
            }
            return hero ? heroMs : npcMs;
        }

        void SyncPosition()
        {
            zVEC3 playerPos = npc->GetPositionWorld();

            int dist = lastPosition != NULL ?
                GetDistance3D(playerPos.n[0], playerPos.n[1], playerPos.n[2], lastPosition.n[0], lastPosition.n[1], lastPosition.n[2]) :
                999;

            if (dist > 5 && (dist > 300 || CurrentMs - lastPosSentMs >= SendIntervalMs(npc == player)))
            {
                addUpdate(SYNC_POS);
                lastPosition = playerPos;
                lastPosSentMs = CurrentMs;
            }
        };

        void SyncAngle() {
            float currentHeading = GetHeading(npc);
            // u235 (P280, Nutzer: "die köpfe nicht synchornisiert also die schauen in verschiedene richtungen"): die Kopfdrehung
            // (oCAniCtrl_Human lookTargetx/y, 0..1, 0,5 = geradeaus) geht mit - bisher drehte die KI jedes PCs den Kopf selbst, meist zum
            // eigenen Helden
            oCAniCtrl_Human* ac = hasModel ? npc->GetAnictrl() : NULL;
            const float lx = ac ? ac->lookTargetx : 0.5f, ly = ac ? ac->lookTargety : 0.5f;
            const bool kopf = ac && (fabsf(lx - lastLookX) > 0.03f || fabsf(ly - lastLookY) > 0.03f);
            if ((abs(currentHeading - lastHeading) > 3 || kopf) && CurrentMs - lastHeadingSentMs >= SendIntervalMs(npc == player))
            {
                addUpdate(SYNC_HEADING);
                lastHeading = currentHeading;
                lastLookX = lx;
                lastLookY = ly;
                lastHeadingSentMs = CurrentMs;
            }
        }

        // v53: alle seit dem letzten Bild gestarteten Animationen in Startreihenfolge (vorher nur die zuletzt gestartete, und
        // mehrere wurden von hinten verschickt - die aeltere kam zuletzt an und blieb stehen). Treffer-Reaktionen und Drehungen
        // gehen jetzt mit (PlayerAnimation.cpp). Dieselbe Zustands-Animation (S_...) direkt hintereinander nur einmal.
        // v54 (L7, Nutzer nach Test v53: "es sieht so aus, als wuerde sich der Mitspieler drehen, obwohl er fest steht, ausserdem
        // sind die Animationen gar nicht mehr synchron"): Drehungen wieder nicht (wie bis v52). Die Dreh-Animationen laufen in
        // sich selbst weiter (naechste Animation = sie selbst), die Engine des Senders beendet sie mit StopTurnAnis
        // (0x00625A20) - ein Ende steht nicht in aniHistoryList, beim Empfaenger lief die Drehung also endlos weiter und
        // ueberlagerte jede folgende Animation. Die Blickrichtung kommt weiter ueber SYNC_HEADING.
        void SyncAnimation() {
            if (!hasModel) {
                return;
            }
            zCModel* model = npc->GetModel();
            if (!model || !model->aniHistoryList) {
                return;
            }

            zCModelAni* cur[MAX_ANIHISTORY];
            for (int i = 0; i < MAX_ANIHISTORY; i++)
                cur[i] = model->aniHistoryList[i];
            int fresh = CoopAniHistoryNew(lastAniHistory, cur);
            if (!aniHistoryInit) {
                aniHistoryInit = true;
                fresh = 1;   // beim ersten Bild nur die neueste
            }
            if (fresh > 4)
                fresh = 4;
            if (aniNachholen && CoopAniImModell(model, lastAnimation)) {   // nach Reinit
                newAnimIds.push_back(lastAnimation->aniID);
                newAniNames.push_back(std::string(lastAnimation->GetAniName().ToChar()));   // v53
            }
            aniNachholen = false;
            for (int k = MAX_ANIHISTORY - fresh; k < MAX_ANIHISTORY; k++) {
                zCModelAni* ani = cur[k];
                if (!CoopAniImModell(model, ani) || IsAniBlockedForAll(ani) || IsAnimationTurning(ani))   // u306 (P469): erst pruefen, dann lesen
                    continue;
                const zSTRING aniName = ani->GetAniName();
                if (ani == lastAnimation && aniName.Length() > 1 && aniName.ToChar()[0] == 'S' && aniName.ToChar()[1] == '_')
                    continue;
                newAnimIds.push_back(ani->aniID);
                newAniNames.push_back(std::string(aniName.ToChar()));
                lastAnimation = ani;
            }
            for (int i = 0; i < MAX_ANIHISTORY; i++)
                lastAniHistory[i] = cur[i];

            if (newAnimIds.size() > 0)
            {
                lastLoopSentMs = CurrentMs;
                addUpdate(SYNC_ANIMATION);
            }
            else if ((lastAnimation || npc == player) && CurrentMs - lastLoopSentMs >= 5000) {   // u306 (P469): der Held auch nach KoerperNeu
                // u13 (P34, Testlauf u12: Xardas beim Host am Lesepult S_BOOK_S1, beim Partner S_WALK): eine Zustands-Schleife
                // (S_...) geht nur beim Start hinaus. Setzt der Partner den NPC erst spaeter ein (Fern-Abgleich, Spawn), fehlte sie
                // ihm fuer immer. Darum laeuft sie noch, alle 5 s als "loop" - der Empfaenger startet sie nur, wenn sie bei ihm
                // nicht schon laeuft. Allgemein GT.
                lastLoopSentMs = CurrentMs;
                // u262 (P315, Xeres-Volltest ab Minental 14.11., zweimal: zwei Novizen im Smalltalk beim Host "S_WALK", beim Partner
                // "S_RUN" - Stehen im Geh- statt im Laufmodus; ihr Start kam, als der Client sie noch nicht kannte): nach einer Geste
                // (T_DIALOGGESTURE_..) war die zuletzt gestartete Animation keine Schleife, die Schleife darunter lief weiter und ging nie
                // wieder hinaus. Jetzt die laufende Schleife der Grundebene (Ebene 1), sonst wie bisher die zuletzt gestartete. Allgemein GT
                auto isLoop = [](zCModelAni* a) {
                    if (!a)
                        return false;
                    const zSTRING n = a->GetAniName();
                    return n.Length() > 1 && n.ToChar()[0] == 'S' && n.ToChar()[1] == '_';
                };
                zCModelAni* loop = NULL;
                for (int i = 0; i < model->numActiveAnis && i < zMDL_MAX_ANIS_PARALLEL; i++) {
                    zCModelAniActive* a = model->aniChannels[i];
                    if (a && a->protoAni && a->protoAni->layer == 1) {
                        loop = a->protoAni;
                        break;
                    }
                }
                if (!isLoop(loop) || IsAniBlockedForAll(loop))
                    loop = (CoopAniImModell(model, lastAnimation) && isLoop(lastAnimation) && model->IsAniActive(lastAnimation)) ? lastAnimation : NULL;
                if (loop) {
                    loopAniName = loop->GetAniName().ToChar();
                    addUpdate(SYNC_ANIMATION);
                }
            }
        }

        long long lastLoopSentMs = 0;   // u13 (P34)
        std::string loopAniName;        // u13: naechstes SYNC_ANIMATION traegt sie als "loop"

        void SyncWeaponMode() {
            int currentWeaponMode = npc->GetWeaponMode();
            if (currentWeaponMode != lastWeaponMode) {
                addUpdate(SYNC_WEAPON_MODE);
                lastWeaponMode = currentWeaponMode;
            }
        }

        void SyncAttacks() {
            if (hitsToSync.size() > 0) {
                addUpdate(SYNC_ATTACKS);
            }
        }

        void SyncSpellCasts() {
            if (spellCastsToSync.size() > 0) {
                addUpdate(SYNC_SPELL_CAST);
            }
        }

        void SyncHand() {
            auto leftHand = npc->GetLeftHand();
            auto rightHand = npc->GetRightHand();
            // u272 (P341, Absturz-Meldung 15.11. aus Archolos mit u254: "Error: PulseMyself"): ein schon freigegebener Gegenstand in der Hand
            // (Mod-Skripte, Engine) brachte GetInstanceName zum Absturz - erst pruefen; tot wird er aus dem Slot ausgetragen
            if (leftHand && !CoopSlotVobAlive(npc, leftHand, "SyncHand (links)"))
                leftHand = NULL;
            if (rightHand && !CoopSlotVobAlive(npc, rightHand, "SyncHand (rechts)"))
                rightHand = NULL;

            // u273 (P343, Nutzer 15.11.: "das Licht der Fackel des Partners wird nicht angezeigt"; Volltest u272: Figur beim Partner mit leerer
            // linker Hand): nur eine Fackel in der Hand geht zum Partner - Essen, Trinken usw. zeigen seine Animationen, und eine gezogene
            // Waffe darf seine Figur nicht verlieren
            oCItem* leftItem = zDYNAMIC_CAST<oCItem>(leftHand);
            oCItem* rightItem = zDYNAMIC_CAST<oCItem>(rightHand);
            zSTRING leftHandInstanceName = leftItem && leftItem->HasFlag(ITM_FLAG_TORCH) ? leftItem->GetInstanceName() : zSTRING("NULL");
            zSTRING rightHandInstanceName = rightItem && rightItem->HasFlag(ITM_FLAG_TORCH) ? rightItem->GetInstanceName() : zSTRING("NULL");

            if (!leftHandInstanceName.Compare(lastLeftHandInstanceName) || !lastRightHandInstanceName.Compare(rightHandInstanceName)) {
                // u279 (Diagnose zu "Fackel des Mitspielers nicht am korrekten Ort"): in keinem Othello-Log mit u273 lief der Fackel-Abgleich
                static CoopDiagBudget fackelLog = { 0, 0 };
                if (npc == player && CoopDiagAllow(fackelLog, 10))
                    OthelloCompatLog("[%lld s, %s] Fackel: eigener Held - links %s, rechts %s an den Partner (Hand: links %s, rechts %s; P343)",
                        DiagSeconds(), DiagRole(), leftHandInstanceName.ToChar(), rightHandInstanceName.ToChar(),
                        leftItem ? leftItem->GetInstanceName().ToChar() : "-", rightItem ? rightItem->GetInstanceName().ToChar() : "-");
                addUpdate(SYNC_HAND);
                lastLeftHandInstanceName = leftHandInstanceName;
                lastRightHandInstanceName = rightHandInstanceName;
            }
        }

        // u299 (NB18): hoechstens 4-mal je Sekunde nachsehen, nur Aenderungen gehen hinaus
        void SyncAussehen() {
            if (!CoopNbActive() || CurrentMs < lastAussehenMs + 250)
                return;
            lastAussehenMs = CurrentMs;
            const json a = CoopAussehenLesen(npc);
            if (a == aussehen)
                return;
            aussehen = a;
            addUpdate(SYNC_AUSSEHEN);
        }

        void SyncArmor() {
            auto armor = npc->GetEquippedArmor();
            auto armorName = armor ? armor->GetInstanceName().ToChar() : "NULL";

            if (!lastArmorName.Compare(armorName)) {
                addUpdate(SYNC_ARMOR);
                lastArmorName = armorName;
            }
        }

        void SyncOnDropItem()
        {
            if (itemDropReady)
            {
                addUpdate(SYNC_DROPITEM);
            }
        }

        void SyncOnTakeItem()
        {
            if (pItemTaken)
            {
                addUpdate(SYNC_TAKEITEM);
            }
        }

        void SyncWeapons() {
            if (!npc->IsHuman()) {
                return;
            }

            auto weapon1 = npc->GetEquippedMeleeWeapon();
            auto weapon1Name = weapon1 ? weapon1->GetInstanceName() : "NULL";

            auto weapon2 = npc->GetEquippedRangedWeapon();
            auto weapon2Name = weapon2 ? weapon2->GetInstanceName() : "NULL";

            if (!lastWeapon1Name.Compare(weapon1Name) || !lastWeapon2Name.Compare(weapon2Name)) {
                addUpdate(SYNC_WEAPONS);
                
                lastWeapon1Name = weapon1Name;
                lastWeapon2Name = weapon2Name;
            }

        }

        void SyncBodystate() {
            auto bs = npc->GetBodyState();

            if (bs != lastBodyState)
            {
                addUpdate(SYNC_BODYSTATE);
                lastBodyState = bs;
            }
        }

        void SyncOverlays() {
            if ((haltungNeu && hasModel) || !npc->CompareOverlaysArray(pArrOverlays))
            {
                haltungNeu = false;
                addUpdate(SYNC_OVERLAYS);
                pArrOverlays = GetNpcMds(npc);
            }
        }

        void SyncHp() {
            auto currentHp = npc->GetAttribute(NPC_ATR_HITPOINTS);
            auto currentMaxHp = npc->GetAttribute(NPC_ATR_HITPOINTSMAX);

            if (npc && npc->GetObjectName().Compare("BDT_50011_Addon_Raven") && currentHp == 100000) {
                return; // BDT_50011_Addon_Raven souls attack cutscene hack
            }

            // u263 (P318, Othello-Sitzung des Nutzers 14.11.: "Beim Laden wird der Mitspieler mit vollem HP geladen", "Leiche vom
            // Mitspieler ... hat z. B. 4 HP und ist nicht tot obwohl er gestorben ist"): HP gingen nur bei einer Aenderung hinaus. Setzte der
            // Host die Figur nach dem Laden neu ein (Instanz mit vollen HP), blieb dieser Wert stehen, bis sich die HP aenderten; ebenso ein
            // veralteter Wert vor dem Tod. Der eigene Held schickt seine HP jetzt zusaetzlich alle 5 s. Allgemein
            if (currentHp != lastSyncHp || currentMaxHp != lastSyncMaxHp || (npc == player && CurrentMs - lastHpSentMs >= 5000)) {
                addUpdate(SYNC_HP);
                lastHpSentMs = CurrentMs;

                lastSyncHp = currentHp;
                lastSyncMaxHp = currentMaxHp;
            }
        }

        void SyncTalents() {
            int currentTalents[4];

            currentTalents[0] = npc->GetTalentSkill(oCNpcTalent::NPC_TAL_1H);
            currentTalents[1] = npc->GetTalentSkill(oCNpcTalent::NPC_TAL_2H);
            currentTalents[2] = npc->GetTalentSkill(oCNpcTalent::NPC_TAL_BOW);
            currentTalents[3] = npc->GetTalentSkill(oCNpcTalent::NPC_TAL_CROSSBOW);

            for (int i = 0; i < 4; i++) {
                if (currentTalents[i] != lastTalents[i]) {
                    addUpdate(SYNC_TALENTS);
                    break;
                }
            }

            for (int i = 0; i < 4; i++) {
                lastTalents[i] = currentTalents[i];
            }
        }

        void SyncProtection() {
            int currentProtections[8];
            for (int i = 0; i < 8; i++) {
                currentProtections[i] = npc->GetProtectionByIndex(static_cast<oEIndexDamage>(i));
            }

            for (int i = 0; i < 8; i++) {
                if (currentProtections[i] != lastProtections[i]) {
                    addUpdate(SYNC_PROTECTIONS);
                    break;
                }
            }

            for (int i = 0; i < 8; i++) {
                lastProtections[i] = currentProtections[i];
            }
        }

        void SyncMagicSetup() {
            if (!hasModel || lastSyncHp == 0) {
                return;
            }

            if (npc->GetWeaponMode() != NPC_WEAPON_MAG && !lastSpellInstanceName.Compare("NULL")) {
                addUpdate(SYNC_MAGIC_SETUP);
                lastSpellInstanceName = "NULL";
            }

            if (npc->GetWeaponMode() == NPC_WEAPON_MAG)
            {
                oCMag_Book* book = npc->GetSpellBook();
                if (book)
                {
                    int spellID = book->GetSelectedSpellNr();
                    if (spellID >= 0)
                    {
                        oCItem* item = book->GetSpellItem(spellID);
                        // u272 (P341, Absturz-Meldung 15.11. mit u254: Coop-Rune ausgeruestet, beim zweiten Ziehen Absturz): nur lebende Gegenstaende lesen
                        if (item && !CoopSlotVobAlive(npc, item, "Zauberbuch"))
                            item = NULL;
                        if (item)
                        {
                            auto itemName = item->GetInstanceName();
                            if (!itemName.Compare(lastSpellInstanceName)) {
                                addUpdate(SYNC_MAGIC_SETUP);
                                lastSpellInstanceName = itemName;
                            }
                        }
                    }
                }
            }
        }

        void SyncTime() {
            addUpdate(SYNC_TIME);
        }

        void SyncRevived(zSTRING friendName) {
            revivedFriend = friendName;
            addUpdate(SYNC_REVIVED);
        }

        void addUpdate(int type) {
            bool found = std::find(pendingUpdates.begin(), pendingUpdates.end(), type) != pendingUpdates.end();
            if (!found) {
                pendingUpdates.push_back(type);
            }
        }

        void PackUpdate() {
            for each (auto type in pendingUpdates)
            {
                CoopTraceCount(TRACE_SENT, type);
                json j;
                j["type"] = type;
                j["id"] = name;
                if (leadSend)
                    j["lead"] = name;   // v72: der Host setzt "id" sonst auf den Absender (FRIEND_n)
                if (mirrorSend)
                    j["wpn"] = name;    // u46: Spiegel fuer den Weltprozess - der Host setzt "id" daraus und wendet es selbst nie an
                if (const int wk = CoopWorldKey())
                    j["wk"] = wk;       // u29 (P65): Welt des Senders - der Empfaenger wendet Pakete aus einer anderen nicht an
                this->AddUpdatePayload(type, j);
                ReadyToSendJsons.enqueue(j);
            }

            pendingUpdates.clear();
        }

        void AddUpdatePayload(int type, json& j) {
            switch (type)
            {
                case INIT_NPC:
                {
                    j["instanceId"] = parser->GetIndex(npc->GetInstanceName());
                    j["nickname"] = MyNickname;
                    j["hg"] = CoopGildeEigen();   // u303 (NB38): Gilde des Helden - Welt-Inhalte fuer beide Gilden
                    j["x"] = lastPosition.n[0];
                    j["y"] = lastPosition.n[1];
                    j["z"] = lastPosition.n[2];
                    j["bodyTextVarNr"] = MyBodyTextVarNr;
                    j["headVarNr"] = MyHeadVarNr;
                    j["headMesh"] = MyHeadMesh;   // v55: Kopf, Statur, Hautton aus dem COOP-Menue (CoopLook.cpp)
                    j["bodyMesh"] = MyBodyMesh;
                    j["skin"] = MySkin;
                    if (npc == player)
                        j["wn"] = CoopWorldName();   // u29 (P65): Name der Welt fuer Meldungen ("ist in einer anderen Welt: Minental")
                    if (npc == player && !CoopGestaltName().empty())
                        j["gestalt"] = CoopGestaltName();   // u301 (NB26): verwandelt - Instanz des Tiers
                    break;
                }
                case SYNC_POS:
                {
                    j["x"] = lastPosition.n[0];
                    j["y"] = lastPosition.n[1];
                    j["z"] = lastPosition.n[2];
                    break;
                }
                case SYNC_HEADING:
                {
                    j["h"] = lastHeading;
                    j["lx"] = (int)(lastLookX * 100.f + 0.5f);   // u235 (P280): Kopfdrehung in Hundertsteln
                    j["ly"] = (int)(lastLookY * 100.f + 0.5f);
                    break;
                }
                case SYNC_ANIMATION:
                {
                    // v53: alle neuen Animationen in Reihenfolge per Name ("al"), "a" = letzte Nummer wie bisher
                    j["a"] = newAnimIds.empty() ? -1 : newAnimIds.back();
                    auto names = nlohmann::json::array();
                    for (auto& n : newAniNames)
                        names.push_back(n);
                    j["al"] = names;
                    if (!loopAniName.empty()) {   // u13 (P34)
                        j["loop"] = loopAniName;
                        loopAniName.clear();
                    }
                    newAnimIds.clear();
                    newAniNames.clear();
                    break;
                }
                case SYNC_WEAPON_MODE:
                {
                    j["wm"] = lastWeaponMode;
                    break;
                }
                case SYNC_MAGIC_SETUP:
                {
                    j["spell"] = lastSpellInstanceName;
                    break;
                }
                case SYNC_SPELL_CAST:
                {
                    auto casts = nlohmann::json::array();
                    for each (auto sc in spellCastsToSync) {
                        nlohmann::json cast;
                        cast["target"] = sc.targetNpcUniqueName;
                        casts.push_back(cast);
                    }

                    j["casts"] = casts;
                    spellCastsToSync.clear();
                    break;
                }
                case SYNC_ARMOR:
                {
                    j["armor"] = lastArmorName;
                    break;
                }
                case SYNC_WEAPONS:
                {
                    j["w1"] = lastWeapon1Name;
                    j["w2"] = lastWeapon2Name;
                    break;
                }
                case SYNC_HP:
                {
                    j["hp"] = lastSyncHp;
                    j["hp_max"] = lastSyncMaxHp;
                    {
                        const int hb = CoopDiffHpBase(npc);   // v70: Grundwert, wenn "Leben der Gegner" ihn skaliert hat
                        if (hb > 0)
                            j["hb"] = hb;
                    }
                    break;
                }
                case SYNC_BODYSTATE:
                {
                    j["bs"] = lastBodyState;
                    break;
                }
                case SYNC_OVERLAYS:
                {
                    auto overlays = nlohmann::json::array();

                    for (int i = 0; i < pArrOverlays.GetNumInList(); i++)
                    {
                        nlohmann::json overlay;
                        overlay["over"] = pArrOverlays.GetSafe(i);
                        // Name zusaetzlich zur Nummer: Nummern ab 100 sind nur lokal gueltig
                        // (GetMdsIndex), der Empfaenger loest den Namen selbst auf.
                        overlay["name"] = GetMdsByIndex(pArrOverlays.GetSafe(i)).ToChar();
                        overlays.push_back(overlay);
                    }

                    j["overlays"] = overlays;
                    break;
                }
                case SYNC_PROTECTIONS:
                {
                    j["p0"] = lastProtections[0];
                    j["p1"] = lastProtections[1];
                    j["p2"] = lastProtections[2];
                    j["p3"] = lastProtections[3];
                    j["p4"] = lastProtections[4];
                    j["p5"] = lastProtections[5];
                    j["p6"] = lastProtections[6];
                    j["p7"] = lastProtections[7];
                    break;
                }
                case SYNC_TALENTS:
                {
                    j["t0"] = lastTalents[0];
                    j["t1"] = lastTalents[1];
                    j["t2"] = lastTalents[2];
                    j["t3"] = lastTalents[3];
                    break;
                }
                case SYNC_HAND:
                {
                    j["left"] = lastLeftHandInstanceName;
                    j["right"] = lastRightHandInstanceName;
                    break;
                }
                case SYNC_AUSSEHEN:   // u299 (NB18)
                {
                    j["aus"] = aussehen;
                    break;
                }
                case SYNC_TIME:
                {
                    int day, h, m;
                    ogame->GetTime(day, h, m);

                    j["d"] = day;   // u51: Spieltag mit (CoopApplyHostTime, Helpers.cpp)
                    j["h"] = h;
                    j["m"] = m;
                    if (oCWorldTimer* t = ogame->GetWorldTimer())
                        j["t"] = t->worldTime;   // u83: genaue Spielzeit
                    break;
                }
                case SYNC_REVIVED:
                {
                    j["name"] = revivedFriend;
                    revivedFriend = "";
                    break;
                }
                case SYNC_ATTACKS:
                {
                    auto attacks = nlohmann::json::array();
                    for each (auto at in hitsToSync) {
                        nlohmann::json att;
                        att["target"] = at.npcUniqueName;
                        att["damage"] = at.damage;
                        att["isUnconscious"] = at.isUnconscious;
                        att["isDead"] = at.isDead;
                        att["damageMode"] = at.damageMode;
                        attacks.push_back(att);
                    }

                    j["att"] = attacks;
                    hitsToSync.clear();
                    break;
                }
                case SYNC_DROPITEM:
                {
                    if (pItemDropped && itemDropReady)
                    {
                        j["itemDropped"] = pItemDropped->GetInstanceName();
                        j["count"] = pItemDropped->amount;
                        j["flags"] = pItemDropped->flags;
                        j["itemUniqName"] = pItemDropped->GetObjectName();

                        itemDropReady = false;
                    }
                    break;
                }
                case SYNC_TAKEITEM:
                {
                    if (pItemTaken)
                    {
                        j["itemDropped"] = pItemTaken->GetInstanceName();
                        j["count"] = pItemTaken->amount;
                        j["flags"] = pItemTaken->flags;
                        j["uniqName"] = pItemTaken->GetObjectName();
                        j["x"] = pItemTakenPos.n[0];
                        j["y"] = pItemTakenPos.n[1];
                        j["z"] = pItemTakenPos.n[2];

                        pItemTaken->RemoveVobFromWorld();
                        pItemTaken = NULL;
                    }
                    break;
                }
                case DESTROY_NPC:
                {
                    break;
                }
            } 
        }
    };
}