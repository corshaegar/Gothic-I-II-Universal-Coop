namespace GOTHIC_ENGINE {
    int LastHpBeforeDamage = -1;
    oCNpc::oSDamageDescriptor* LastIgnoredDamDesc = NULL;
    // v67: Schwierigkeitsgrad (CoopDifficulty.cpp) und HP-Abzug skalieren (CoopDamage.cpp)
    float CoopDiffPlayerFactor();
    float CoopDiffEnemyFactor();
    void CoopScaleBegin(oCNpc* target, float factor);
    void CoopScaleEnd();
    bool CoopWpMirroring();   // u46 (P87): CoopWorldProcess.cpp - Weltprozess spiegelt die Welt eines Mitspielers (NPCs sind Puppen)

    // u3: die Kampf-Erweiterungen in dieser Datei (bis u2 nur G1) bilden das Modul HooksExt - Freigabe je Engine in CoopCore.cpp.
    // Sie rufen CoopHitAuthority/CoopCombatLead/CoopDifficulty/CoopDamage - diese Module zusammen freigeben.
#if COOP_BUILD(HooksExt)
    // v36: Treffer einer Coop-Figur beim Host wie einen Treffer des Spielers behandeln. Othello/G1 B_CombatReactToDamage (die
    // Schadensreaktion in ZS_ATTACK) wechselt das Ziel nur bei Npc_IsPlayer(other):
    //   if ((Npc_GetPermAttitude(self, other) == ATT_FRIENDLY || self.npctype == NPCTYPE_FRIEND) && Npc_IsPlayer(other)) return;
    //   if (Npc_IsPlayer(other)) { Npc_SetTempAttitude(self, ATT_HOSTILE); if (Npc_GetAttitude(self, other) <= ATT_ANGRY) Npc_SetTarget(self, other); }
    // Fuer die Coop-Figur ist Npc_IsPlayer falsch - ein NPC, der den Host-Helden angriff, blieb bei ihm. Hier dasselbe fuer die
    // Figur: Haltung zum Spieler (Perm/Typ) statt der Gildenhaltung zur Figur (gil_none, neutral). Monster brauchen das nicht
    // (B_MM_ReactToDamage setzt das Ziel bei jedem Angreifer). Engine: SetEnemy 0x00691A80, GetPermAttitude 0x0068D3C0
    // (Othello liest dort nur das verlegte Gildenfeld), SetTmpAttitude 0x0068D460 - nicht virtuell, Eingaenge unveraendert.
    // v49 (Nutzer: "beim Skelett und NPCs ... entweder nicht reagiert oder den Helden gesucht"; Log Host: ORCBITER und FAKON_LURKER
    // von FRIEND_1 getroffen, Gegner blieb PC_HERO): Monster brauchen es doch. Im Kampf laeuft B_MM_ReactToCombatDamage
    // (G1-Quelle ZS_MM_Master.d: "if (other == hero) Npc_SetTarget(self, other)"; kompiliert vergleicht == bei Instanzen nur die
    // Symbolnummern, Othello-DAT: PUSHINT 1459 / PUSHINT 1456 / == - also nie wahr) - ein Monster, das den Host-Helden angreift,
    // blieb bei ihm. B_MM_ReactToDamage (noch nicht im Kampf) setzt das Ziel dagegen bei jedem Angreifer. Jetzt auch fuer
    // Monster- und Ork-Kampfzustaende (ZS_MM_ATTACK*, ZS_ORC_ATTACK): Ziel = Figur, ausser bei Partymitgliedern/Beschwoerungen
    // des Spielers (AIV_PARTYMEMBER, AIV_MM_PARTYMEMBER).
    static int CoopAivIndex(const char* name, int fallback) {
        zCPar_Symbol* s = parser ? parser->GetSymbol(name) : NULL;
        int v = fallback;
        if (s)
            s->GetValue(v, 0);
        return (v >= 0 && v < COOP_AIV_MAX) ? v : -1;   // u3: G1 50, G2 100
    }

    // u16 (G2): Ersatzwerte nur fuer G1. G2 kennt AIV_MM_PARTYMEMBER nicht (Beschwoerungen tragen AIV_PARTYMEMBER = 15) - der
    // G1-Ersatz 23 waere in G2 AIV_WAITBEFOREATTACK.
    static const int COOP_AIV_PARTY_FALLBACK = COOP_ENGINE_SWITCH(36, 36, 15, 15);
    static const int COOP_AIV_MMPARTY_FALLBACK = COOP_ENGINE_SWITCH(23, 23, -1, -1);

    static void CoopCombatRetarget(oCNpc* npc, oCNpc* figure) {
        static CoopDiagBudget lines = { 0, 0 };   // v50: je Minute statt je Sitzung
        static int aivParty = -2, aivMmParty = -2;
        if (!npc || !figure || npc == player || PlayerNpcs.count(npc) || npc->enemy == figure || npc->IsDead() || npc->IsUnconscious())
            return;
        const char* st = npc->state.curState.name.ToChar();
        const bool human = strcmp(st, "ZS_ATTACK") == 0;
        const bool monster = strncmp(st, "ZS_MM_ATTACK", 12) == 0 || strcmp(st, "ZS_ORC_ATTACK") == 0;   // v49
        if (!human && !monster)
            return;
        if (aivParty == -2) {
            aivParty = CoopAivIndex("AIV_PARTYMEMBER", COOP_AIV_PARTY_FALLBACK);
            aivMmParty = CoopAivIndex("AIV_MM_PARTYMEMBER", COOP_AIV_MMPARTY_FALLBACK);
        }
        if ((aivParty >= 0 && npc->aiscriptvars[aivParty]) || (aivMmParty >= 0 && npc->aiscriptvars[aivMmParty]))
            return;   // Begleiter/Beschwoerungen des Spielers nicht auf den Mitspieler hetzen
        if (human && (npc->GetPermAttitude(player) == NPC_ATT_FRIENDLY || npc->npcType == 3 /* NPCTYPE_FRIEND */))
            return;
        oCNpc* before = npc->enemy;
        if (human)
            npc->SetTmpAttitude(NPC_ATT_HOSTILE);
        npc->SetEnemy(figure);
        if (CoopDiagAllow(lines, 60))
            OthelloCompatLog("[%lld s, %s] Zielwechsel: %s greift jetzt %s an (vorher %s)", DiagSeconds(), DiagRole(),
                npc->GetObjectName().ToChar(), figure->GetObjectName().ToChar(),
                before == player ? "eigener Held" : (before ? before->GetObjectName().ToChar() : "-"));
    }

    // v98 (C20): Nutzer (Test v97): "Manchmal machen die NPCs diese Animation, wenn sie das erste Mal angegriffen werden, aber diese
    // kommt, wenn der Mitspieler sie angreift ... die NPCs sollten normal direkt wechseln". Log Host: NON_1503 (ZS_STANDAROUND) von
    // FRIEND_1 getroffen -> ZS_REACTTODAMAGE (B_WhirlAround: Umdrehen T_SURPRISE_*), dann ZS_ASSESSENEMY, ZS_ASSESSFIGHTER mit dem
    // Host-Helden als Gegner und nach 6 s zurueck in ZS_STANDAROUND - den Mitspieler griff er nie an. Ursache im Skript
    // (G1/Othello ZS_ReactToDamage): nur bei Npc_IsPlayer(other) wird die Haltung feindlich; fuer die Figur (ein NSC) geht es ohne
    // Haltungswechsel nach ZS_AssessEnemy, das sie (gil_none, neutral) nicht angreift. C3 half nur in ZS_ATTACK, denn
    // OnDamage_Hit laeuft vor der Wahrnehmung. Jetzt beim Host: startet ein Mensch ZS_REACTTODAMAGE hoechstens 1 s nach dem Treffer
    // einer Figur (ohne Treffer des Host-Helden dazwischen), startet er stattdessen ZS_ATTACK gegen sie - nach derselben Regel wie
    // C3: nicht bei Begleitern/Beschwoerungen des Spielers, nicht, wenn er dem Spieler freundlich ist (dort sagt auch beim
    // Spieler das Skript erst "Was soll das?"), nicht im Dialog. Engine wie C3/C13 (SetTmpAttitude, SetEnemy, StartAIState).
    struct CoopFigureHitNote { oCNpc* figure; long long ms; };
    static std::map<oCNpc*, CoopFigureHitNote> CoopFigureHits;

    static void CoopNoteFigureHit(oCNpc* npc, oCNpc* figure) {
        if (CoopFigureHits.size() > 256)
            CoopFigureHits.clear();   // nur kurzlebige Merker
        CoopFigureHits[npc] = { figure, CurrentMs };
    }

    static bool CoopFigureHitTurnsHostile(oCNpc* npc) {
        static int aivParty = -2, aivMmParty = -2;
        if (!npc || npc == player || PlayerNpcs.count(npc) || npc->IsDead() || npc->IsUnconscious() || !npc->IsHuman())
            return false;
        if (aivParty == -2) {
            aivParty = CoopAivIndex("AIV_PARTYMEMBER", COOP_AIV_PARTY_FALLBACK);
            aivMmParty = CoopAivIndex("AIV_MM_PARTYMEMBER", COOP_AIV_MMPARTY_FALLBACK);
        }
        if ((aivParty >= 0 && npc->aiscriptvars[aivParty]) || (aivMmParty >= 0 && npc->aiscriptvars[aivMmParty]))
            return false;
        if (npc->GetPermAttitude(player) == NPC_ATT_FRIENDLY || npc->npcType == 3 /* NPCTYPE_FRIEND */)
            return false;
        return !IsPlayerTalkingWithNpc(npc) && !CoopNpcInDialogWithPlayer(npc);
    }

    // v50 (C10): Nutzer (Test v49): "der Mitspieler war ausserhalb der Reichweite und sobald ein NPC angegriffen wurde, haben die
    // anderen nicht mehr reagiert, wenn sie angegriffen wurden". Log Host: VLK_10024_BUDDLER (saegt, ZS_SAW) von FRIEND_1 getroffen -
    // Zustand blieb ZS_SAW, kein Gegner; Bandit, Gardist und Reis-Buddler daneben reagierten. Ursache in Othellos Skript: ZS_SAW
    // baut keine Wahrnehmungen auf (kein B_SetPerception - als einziger Tagesablauf-Zustand, alle ZS_ des DAT geprueft), und
    // oCNpc_States::DoAIState loescht sie bei jedem Zustandswechsel (0x006C5DE8; Othello ersetzt den Aufruf durch
    // OTHELLO_ABI+0x79A40, das zuerst ClearPerception 0x006B78E0 ruft). Ohne PERC_ASSESSDAMAGE tut AssessDamage_S (0x006B5960,
    // aus OnDamage_Script ueber Othellos Vorbau OTHELLO_ABI+0x7E290, der es am Ende immer ruft) nichts - auch im Einzelspiel.
    // Jetzt beim Host: trifft ein Spieler (Host-Held oder Coop-Figur) einen Menschen in einem Tagesablauf-Zustand ohne
    // Schadens-Wahrnehmung, bekommt er sie wie in jedem anderen Arbeitszustand (ObservingPerception: PERC_ASSESSDAMAGE ->
    // ZS_ReactToDamage). OnDamage_Hit laeuft vor OnDamage_Script (oCNpc::OnDamage 0x0073138F/0x007313B0). Zurueck in ZS_SAW
    // ist er wieder taub, bis zum naechsten Treffer. Engine: HasPerception 0x006B7AA0, EnablePerception 0x006B7900,
    // oCNpc_States::IsInRoutine 0x006C6360 - nicht virtuell, unveraendert; IsHuman virtuell +114h -> OTHELLO_ABI+0x89530
    // (gleiche Signatur, liest das verlegte Gildenfeld +0xA34).
    static void CoopEnsureDamagePerception(oCNpc* npc) {
        static int reactFunc = -2;
        static CoopDiagBudget budget = { 0, 0 };
        if (!npc || npc == player || PlayerNpcs.count(npc) || npc->IsDead() || npc->IsUnconscious())
            return;
        if (npc->HasPerception(NPC_PERC_ASSESSDAMAGE) || !npc->state.IsInRoutine() || !npc->IsHuman())
            return;
        // u16 (G2): Wahrnehmungs-Funktion ist in G2 B_AssessDamage (Perception_Set_Normal: Npc_PercEnable(self, PERC_ASSESSDAMAGE,
        // B_AssessDamage)); G1/Othello ZS_ReactToDamage
        if (reactFunc == -2)
            reactFunc = parser ? parser->GetIndex(COOP_ENGINE_SWITCH("ZS_REACTTODAMAGE", "ZS_REACTTODAMAGE", "B_ASSESSDAMAGE", "B_ASSESSDAMAGE")) : -1;
        if (reactFunc < 0)
            return;
        npc->EnablePerception(NPC_PERC_ASSESSDAMAGE, reactFunc);
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Schadens-Wahrnehmung ergaenzt: %s (Zustand %s hatte keine) - reagiert jetzt auf den Treffer",
                DiagSeconds(), DiagRole(), npc->GetObjectName().ToChar(), npc->state.curState.name.ToChar());
    }

    // v100 (C21): Nutzer (Test v99): "es gab immer noch die Animation wie beim ersten Schlag auf einen NPC bei Fokuswechsel mit dem
    // Mitspieler". Log Host (Sarus, 721-754 s): alle 2 s "Kampf-Uebergabe an FRIEND_2" und "zurueck (anderes Ziel; Ziel HOST) -
    // Kampf geht beim Host weiter". Jede Uebergabe startet ZS_ATTACK neu (beim Client LeadMineGive, beim Host LeadHostBack, die
    // Umlenkung C13 ebenso), und Othellos ZS_Attack() ruft zu Beginn B_WhirlAround(self, other): kann der NPC das neue Ziel nicht
    // sehen (es steht hinter ihm - der Mitspieler, der ihn von hinten schlaegt), AI_WhirlAround = Ueberraschungs-Sprung T_SURPRISE_*,
    // sonst AI_TurnToNpc. Im Einzelspiel wechselt ein kaempfender NPC das Ziel ohne Neustart (B_CombatReactToDamage: Npc_SetTarget)
    // und dreht sich einfach. Jetzt: wer ZS_ATTACK wegen einer Uebergabe/Umlenkung neu startet, wird 2 s vorgemerkt; seine naechste
    // EV_WHIRLAROUND-Nachricht wird vor dem Start zu EV_TURNTOVOB (gleiches Ziel - normale Drehung). Der erste Treffer auf einen
    // ruhigen NPC (ZS_ReactToDamage, C20) bleibt wie im Einzelspiel. Engine (Speicherabbild geprueft): oCNpc::EV_WhirlAround
    // 0x0074ED50 und EV_TurnToVob 0x00750210 unveraendert, beide nur aus dem Nachrichten-Verteiler oCNpc::OnMessage (0x006A7463 /
    // 0x006A743C, push msg, ecx = NPC). Allgemein (GT).
    static std::map<oCNpc*, long long> CoopNoWhirlUntil;

    void CoopNoWhirl(oCNpc* npc) {
        if (!npc)
            return;
        if (CoopNoWhirlUntil.size() > 256)
            CoopNoWhirlUntil.clear();   // nur kurzlebige Merker
        CoopNoWhirlUntil[npc] = CurrentMs + 2000;
    }

    int __fastcall oCNpc_EV_WhirlAround_Coop(oCNpc* _this, void* vtable, oCMsgMovement* msg);
    CInvoke<int(__thiscall*)(oCNpc*, oCMsgMovement*)> Ivk_oCNpc_EV_WhirlAround_Coop(CoopAddr::oCNpc_EV_WhirlAround, &oCNpc_EV_WhirlAround_Coop,
        COOP_IVK(HooksExt));
    int __fastcall oCNpc_EV_WhirlAround_Coop(oCNpc* _this, void* vtable, oCMsgMovement* msg) {
        if (_this && msg && !CoopNoWhirlUntil.empty() && msg->subType == oCMsgMovement::EV_WHIRLAROUND && !msg->IsInUse()) {
            auto it = CoopNoWhirlUntil.find(_this);
            if (it != CoopNoWhirlUntil.end()) {
                const bool fresh = it->second >= CurrentMs;
                CoopNoWhirlUntil.erase(it);
                if (fresh && msg->targetVob) {
                    static CoopDiagBudget budget = { 0, 0 };
                    if (CoopDiagAllow(budget, 20))
                        OthelloCompatLog("[%lld s, %s] Zielwechsel ohne Ueberraschungs-Sprung: %s dreht sich zu %s (ZS_ATTACK-Neustart nach "
                            "Uebergabe/Umlenkung)", DiagSeconds(), DiagRole(), _this->GetObjectName().ToChar(),
                            msg->targetVob == player ? "eigenem Helden" : msg->targetVob->GetObjectName().ToChar());
                    msg->subType = oCMsgMovement::EV_TURNTOVOB;
                    return _this->EV_TurnToVob(msg);
                }
            }
        }
        return Ivk_oCNpc_EV_WhirlAround_Coop(_this, msg);
    }

    // v98 (A16): Ladebeginn (Plugin.cpp) - Merker zeigen auf NPCs der alten Welt
    void CoopFigureHitsWorldGone() {
        CoopFigureHits.clear();
        CoopNoWhirlUntil.clear();   // v100 (C21)
    }
#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)
    void CoopFigureHitsWorldGone() {}
    void CoopNoWhirl(oCNpc*) {}
#endif

#if COOP_BUILD(HooksExt)
    // v53: Schaden an der Figur (Puppe) eines Clients fuehrt der Host nicht aus - bei einem NPC als Angreifer meldet er nur den
    // Schlag, entscheiden und rechnen tut der Client (CoopHitAuthority.cpp). Haken am Eingang oCNpc::OnDamage(oSDamageDescriptor&)
    // 0x00730FE0: kein Direktaufrufer; der vtable-Platz 0x007DDFEC zeigt unter Othello auf zNoFriendlyFire+0x3720, das nach
    // seiner Freund-Pruefung hierher weiterreicht. Damit laufen fuer die Puppe weder HP-Abzug noch Zucken, Ton, Blut oder
    // Bewusstlos/Tod - die zeigt sie nur, wenn der Client sie meldet (SYNC_HIT_RESULT). Ohne NPC-Angreifer (Sturz, Umgebung)
    // ebenso nichts: die HP des Helden fuehrt der Client.
    void __fastcall oCNpc_OnDamage_Coop(oCNpc* _this, void* vtable, oCNpc::oSDamageDescriptor& d);
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc::oSDamageDescriptor&)> Ivk_oCNpc_OnDamage_Coop(CoopAddr::oCNpc_OnDamage, &oCNpc_OnDamage_Coop,
        COOP_IVK(HooksExt));
    void CoopLeadSwingReport(oCNpc* attacker, oCNpc* figur, oCNpc::oSDamageDescriptor& d);   // u296 (P403): CoopHitAuthority.cpp
    bool CoopNbGeschossNurGezeigt(const oCNpc::oSDamageDescriptor& d);   // u301 (NB27): Mods/ModNewBalanceFlaeche.cpp
    void __fastcall oCNpc_OnDamage_Coop(oCNpc* _this, void* vtable, oCNpc::oSDamageDescriptor& d) {
        if (_this && _this == player && CoopLiegtEigen())
            return;   // u282 (P363): liegt am Boden statt tot (ReviveFriendLoop.cpp) - kein Schaden, kein zweiter Tod
        if (_this && CoopNbGeschossNurGezeigt(d))
            return;   // u301 (P425): Geschoss eines Bosses, das dieser PC nur zeigt
        // u296 (P402, Nutzer 21.11.: "wenn der Client/Host eine Eiswelle macht, wird man auch selbst als Mitspieler mit eingefroren"): jeder
        // Zauber des Partners wird beim anderen PC mit seiner Figur als Wirker nachgespielt (RemoteNpc::UpdateSpellCasts: Spell_Setup/Invest/
        // Cast). Die Eiswelle trifft dabei den eigenen Helden: oCVisualFX -> EV_DAMAGE_ONCE -> oCNpc::OnDamage -> Effekt -> B_AssessMagic
        // (laut G2-Skript auch fuer den Spieler) -> ZS_MagicFreeze; beim Host zog oCNpc_OnDamage_Hit sogar HP ab. Umgekehrt fror der eigene
        // Zauber die Figur des Partners beim Client ein. Treffer zwischen Coop-Spielern sind jetzt ohne Wirkung (Treffer auf NPCs bleiben)
        if ((ServerThread || ClientThread) && _this && d.pNpcAttacker && d.pNpcAttacker != _this &&
            ((_this == player && PlayerNpcs.count(d.pNpcAttacker)) || (d.pNpcAttacker == player && PlayerNpcs.count(_this)))) {
            static CoopDiagBudget ffBudget = { 0, 0 };
            if (CoopDiagAllow(ffBudget, 10))
                OthelloCompatLog("[%lld s, %s] Freundfeuer: %s trifft %s (Zauber %d, Schadensart %lu) - zwischen Coop-Spielern ohne Wirkung (P402)",
                    DiagSeconds(), DiagRole(), d.pNpcAttacker == player ? "eigener Held" : d.pNpcAttacker->GetObjectName().ToChar(),
                    _this == player ? "eigenen Helden" : _this->GetObjectName().ToChar(), (int)d.nSpellID, (unsigned long)d.enuModeDamage);
            return;
        }
        if (ServerThread && !IsCoopPaused && _this && _this != player && PlayerNpcs.count(_this) && CoopClientHitAuthority()) {
            oCNpc* a = d.pNpcAttacker;
            // v72: ein NPC, den ein Client im Kampf fuehrt, ist hier Puppe - seine Treffer rechnet der Client selbst
            // u296 (P403): Geschosse und Zauber eines solchen NPCs schossen noch vom Host ab, bevor er ihn abgab - die Puppe selbst wirkt
            // beim Host nie, also meldet der Host sie dem Besitzer ebenfalls (der Besitzer rechnet nur, wenn der NPC dort wirklich trifft)
            const bool fern = (d.enuModeWeapon & 4) != 0 || (d.enuModeWeapon & 8) != 0 || d.pFXHit != NULL;
            if (a && a != player && !PlayerNpcs.count(a) && (!CoopLeadIsRemote(a) || fern))
                CoopSwingReport(a, _this, d);
            return;
        }
        // u296 (P403, Nutzer 21.11.: "Die Magie der Gegner macht keinen Schaden, wenn sie den anderen Spieler als Ziel hat"): ein NPC, den
        // dieser Client fuehrt, trifft hier die Figur eines anderen Spielers - die Figur nimmt keinen Schaden, der Getroffene entscheidet
        // (CoopHitAuthority.cpp, CoopLeadSwingReport) und rechnet ueber CoopClientSwing
        if (ClientThread && !ServerThread && !IsCoopPaused && _this && _this != player && PlayerNpcs.count(_this)) {
            oCNpc* a = d.pNpcAttacker;
            if (a && a != player && !PlayerNpcs.count(a) && CoopLeadIsMine(a)) {
                CoopLeadSwingReport(a, _this, d);
                return;
            }
        }
        // u303 (NB42, P446): Abzuege waehrend eines Treffers gehoeren zu ihm - ueber Umfallen oder Tod entscheidet danach wie bisher oCNpc::DoDie
        // u307 (P477): ein Sturz legt den Helden hin wie ein Gegner - hier merken, dass dieser Treffer einer ist
        struct CoopTrefferScope {
            const bool held, vorher;
            CoopTrefferScope(bool h, bool sturz) : held(h), vorher(CoopTrefferSturz) { if (held) { CoopTrefferTiefe++; CoopTrefferSturz = sturz; } }
            ~CoopTrefferScope() { if (held) { CoopTrefferTiefe--; CoopTrefferSturz = vorher; } }
        } treffer(_this && _this == player, (d.enuModeDamage & oETypeDamage::oEDamageType_Fall) != 0);
        Ivk_oCNpc_OnDamage_Coop(_this, d);
    }
#endif

#if COOP_BUILD(HooksExt)
    // v68 (A10): Absturz beim Beenden (Nutzer: "wenn der Host/Client das Game schliesst, kommt es manchmal zu dieser Access
    // Violation" - zwei Bildschirmfotos, beide EIP 0x0062F1D4, Lesen von 0x00000088, EAX/EBX/ECX/EDI/EBP = 0).
    // 0x0062F1D4 = oCAniCtrl_Human::GetWaterLevel mit this = NULL (cmp [esi+0x88], 1). Von 16 Aufrufstellen passt nur
    // oCNpc::DropAllInHand (0x00694362): bei HP > 0 liest es Welt (+0xB8) und Animationssteuerung (+0x9B4, human_ai - wie
    // GetAnictrl 0x00691A00); ohne Welt geht es ueber 0x0069435E (xor edi, edi; mov ecx, ebx) in GetWaterLevel - ohne
    // Pruefung. DropAllInHand rufen nur DoDie und DropUnconscious; GT ruft DropUnconscious an Figuren/NPCs mit HP > 0 (RemoteNpc,
    // CoopHitAuthority), auch wenn die Figur gerade aus der Welt genommen ist (Beenden, Trennen). Dieselbe Luecke hat
    // oCNpc::CheckModelOverlays (0x0068DA20, aus jedem SetAttribute/ChangeAttribute): Mensch mit 1-2 HP -> GetWaterLevel ueber
    // +0x9B4 (0x0068DA8E). Allgemein (Engine-Luecke, von GT ausgeloest). Beide Haken ueberspringen nur genau den Fall, der sonst
    // abstuerzte (keine Animationssteuerung); Speicherabbild: weder Othello noch andere Plugins aendern die drei Funktionen.
    static void CoopCrashGuardLog(const char* where, oCNpc* npc) {
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10))
            OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s ohne Animationssteuerung (HP %d, Welt %s) uebersprungen",
                DiagSeconds(), DiagRole(), where, npc == player ? "eigenem Helden" : npc->GetObjectName().ToChar(),
                npc->attribute[NPC_ATR_HITPOINTS], npc->GetHomeWorld() ? "ja" : "nein");
    }

    bool CoopNbActive();   // Mods/ModNewBalance.cpp
    // u282 (P363): stirbt der eigene Held im Coop durch einen Gegner, legt ReviveFriendLoop.cpp (CoopLiegenStattTod) ihn stattdessen hin
    void __fastcall oCNpc_DoDie_Coop(oCNpc* _this, void* vtable, oCNpc* killer);
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc*)> Ivk_oCNpc_DoDie_Coop(CoopAddr::oCNpc_DoDie, &oCNpc_DoDie_Coop, COOP_IVK(HooksExt));
    void __fastcall oCNpc_DoDie_Coop(oCNpc* _this, void* vtable, oCNpc* killer) {
        if (_this && _this == player && CoopLiegenStattTod(killer))
            return;
        // u299 (NB19, 2. Lauf zu zweit: die Test-Fleischwanze starb nur beim Client, eine Sekunde nachdem ein Schritt sie geschuetzt hatte):
        // wer toetet beim Client einen NPC, den er nicht selbst fuehrt? Nur Protokoll
        if (_this && _this != player && ClientThread && !ServerThread && !CoopLeadIsMine(_this) && NpcToUniqueNameList.count(_this)) {
            const void* ret = _ReturnAddress();
            // u299 (NB20): New Balance laesst den Helden Fleischwanzen zertreten und ruft dafuer DoDie selbst, mit vollem Leben und ohne Treffer. Der Host
            // erfuhr davon nichts: dort lief das Tier weiter, beim Client stand es wieder auf und wurde erneut zertreten. Jetzt geht es als
            // eigener Treffer mit allen Lebenspunkten an den Host
            const int leben = _this->GetAttribute(NPC_ATR_HITPOINTS);
            if (killer == player && leben > 0 && CoopNbActive()) {
                char wer[96];
                CoopModuleOf(ret, wer, sizeof(wer));
                if (!_strnicmp(wer, "UNION_ABI", 9)) {
                    PlayerHit hit;
                    hit.npcUniqueName = NpcToUniqueNameList[_this];
                    hit.npc = _this;
                    hit.attacker = player;
                    hit.damage = (float)leben;
                    hit.hpBefore = leben;
                    hit.hpAtSound = 0;
                    hit.isDead = true;
                    hit.isUnconscious = 0;
                    hit.damageMode = 2;   // DAM_BLUNT
                    hit.dmgTotal = hit.dmgEffective = hit.dmgReal = (float)leben;
                    CoopDamageDefer(hit);
                    static CoopDiagBudget zertreten = { 0, 0 };
                    if (CoopDiagAllow(zertreten, 12))
                        OthelloCompatLog("[%lld s, %s] Von der Mod ohne Treffer getoetet (zertreten): %s (HP %d) - als eigener Treffer an den Host (NB20)",
                            DiagSeconds(), DiagRole(), NpcToUniqueNameList[_this].ToChar(), leben);
                }
            }
            static CoopDiagBudget todZeilen = { 0, 0 };
            if (CoopDiagAllow(todZeilen, 4)) {
                char mod[96];
                CoopModuleOf(ret, mod, sizeof(mod));
                OthelloCompatLog("[%lld s, %s] Tod beim Client: %s (HP %d, Schutz %d), Taeter %s, Aufrufer %s (NB19)", DiagSeconds(), DiagRole(),
                    NpcToUniqueNameList[_this].ToChar(), _this->GetAttribute(NPC_ATR_HITPOINTS), _this->variousFlags,
                    !killer ? "keiner" : killer == player ? "eigener Held" : killer->GetObjectName().ToChar(), mod);
            }
        }
        Ivk_oCNpc_DoDie_Coop(_this, killer);
    }

    // u297 (P408, Nutzer 21.11.: "ich moechte ja, dass der Partner komplett nicht anvisierbar ist, aber es ist ja moeglich"; gemeint: im
    // Kampf gar nicht anvisierbar, nicht nur ohne Name/Balken): P381 (u291) griff nie - Gothic setzt den Fokus in oCNpc::CollectFocusVob,
    // ToggleFocusVob und dem darin gerufenen GetNearestValidVob OHNE SetFocusVob (eingebettet, Binaercode: G2A 0x00733A10 schreibt
    // [esi+9ACh] = focus_vob direkt; G1 0x00690D70 [edi+9E4h]). Alle drei Schleifen filtern ueber den Vob-Typ (zCVob::type; Fokus nur
    // fuer NSC/ITEM/MOB, sonst "default: continue"). Darum zeigt die Fokussuche die Mitspieler-Figuren im Kampf (Modus 1-7, jetzt auch
    // Magie - "komplett") fuer die Dauer des Aufrufs als gewoehnliche Vobs (zVOB_TYPE_NORMAL) und stellt den Typ danach genau zurueck.
    // Wiederbeleben (Shift+F4) und Teleport finden den Partner auch ohne Fokus (naechste Figur). Dazu P381 wieder: SetFocusVob-Haken
    // (Othellos eigene Fokussuche, Kampf-Befehle) und Puls (Fokus, der schon vor dem Ziehen der Waffe auf dem Partner lag - Gothic sucht
    // dann nicht neu: oCAIHuman "NO NEED TO RECOLLECT THE FOCUS")
    static bool CoopFokusSperreKampf() {   // gezogene Waffe, Faeuste oder Magie (Modus 1-7)
        if (!player || !(ServerThread || ClientThread))
            return false;
        const int wm = player->GetWeaponMode();
        return wm >= 1 && wm <= 7;
    }
    static bool CoopFokusIstMitspieler(zCVob* v) {
        oCNpc* n = v ? zDYNAMIC_CAST<oCNpc>(v) : NULL;
        return n && n != player && (PlayerNpcs.count(n) || IsCoopPlayer(n->GetObjectName()));
    }
    // Figuren der Mitspieler fuer die Dauer der Fokussuche ohne NPC-Typ (zVOB_TYPE_NORMAL) - danach genau zurueck
    struct CoopFokusTypTausch {
        std::vector<std::pair<oCNpc*, zTVobType>> alt;
        CoopFokusTypTausch() {
            for (auto& p : PlayerNpcs) {
                oCNpc* n = p.first;
                if (!n || n == player || n->type != zVOB_TYPE_NSC)
                    continue;
                alt.push_back(std::make_pair(n, n->type));
                n->type = zVOB_TYPE_NORMAL;
            }
        }
        ~CoopFokusTypTausch() {
            for (auto& a : alt)
                a.first->type = a.second;
        }
    };
    static void CoopFokusSucheLog(size_t n) {
        static CoopDiagBudget budget = { 0, 0 };
        if (n > 0 && CoopDiagAllow(budget, 3))
            OthelloCompatLog("[%lld s, %s] Fokus: %d Mitspieler-Figur(en) bei der Fokussuche im Kampf ausgeblendet - nicht anvisierbar (P408)",
                DiagSeconds(), DiagRole(), (int)n);
    }
#if ENGINE >= Engine_G2
    void __fastcall oCNpc_CollectFocusVob_Coop(oCNpc* _this, void* vtable, int force);
    CInvoke<void(__thiscall*)(oCNpc*, int)> Ivk_oCNpc_CollectFocusVob_Coop(CoopAddr::oCNpc_CollectFocusVob, &oCNpc_CollectFocusVob_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_CollectFocusVob_Coop(oCNpc* _this, void* vtable, int force) {
        if (_this && _this == player && CoopFokusSperreKampf() && !PlayerNpcs.empty()) {
            CoopFokusTypTausch tausch;
            Ivk_oCNpc_CollectFocusVob_Coop(_this, force);
            CoopFokusSucheLog(tausch.alt.size());
            return;
        }
        Ivk_oCNpc_CollectFocusVob_Coop(_this, force);
    }
#else
    void __fastcall oCNpc_CollectFocusVob_Coop(oCNpc* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCNpc*)> Ivk_oCNpc_CollectFocusVob_Coop(CoopAddr::oCNpc_CollectFocusVob, &oCNpc_CollectFocusVob_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_CollectFocusVob_Coop(oCNpc* _this, void* vtable) {
        if (_this && _this == player && CoopFokusSperreKampf() && !PlayerNpcs.empty()) {
            CoopFokusTypTausch tausch;
            Ivk_oCNpc_CollectFocusVob_Coop(_this);
            CoopFokusSucheLog(tausch.alt.size());
            return;
        }
        Ivk_oCNpc_CollectFocusVob_Coop(_this);
    }
#endif
    void __fastcall oCNpc_ToggleFocusVob_Coop(oCNpc* _this, void* vtable, int dir);
    CInvoke<void(__thiscall*)(oCNpc*, int)> Ivk_oCNpc_ToggleFocusVob_Coop(CoopAddr::oCNpc_ToggleFocusVob, &oCNpc_ToggleFocusVob_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_ToggleFocusVob_Coop(oCNpc* _this, void* vtable, int dir) {
        if (_this && _this == player && CoopFokusSperreKampf() && !PlayerNpcs.empty()) {
            CoopFokusTypTausch tausch;
            Ivk_oCNpc_ToggleFocusVob_Coop(_this, dir);
            CoopFokusSucheLog(tausch.alt.size());
            return;
        }
        Ivk_oCNpc_ToggleFocusVob_Coop(_this, dir);
    }
    void __fastcall oCNpc_SetFocusVob_Coop(oCNpc* _this, void* vtable, zCVob* vob);
    CInvoke<void(__thiscall*)(oCNpc*, zCVob*)> Ivk_oCNpc_SetFocusVob_Coop(CoopAddr::oCNpc_SetFocusVob, &oCNpc_SetFocusVob_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_SetFocusVob_Coop(oCNpc* _this, void* vtable, zCVob* vob) {
        if (_this && _this == player && vob && CoopFokusSperreKampf() && CoopFokusIstMitspieler(vob)) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 5))
                OthelloCompatLog("[%lld s, %s] Fokus: Mitspieler %s mit gezogener Waffe nicht fokussierbar (P381, P408)", DiagSeconds(), DiagRole(),
                    vob->GetObjectName().ToChar());
            Ivk_oCNpc_SetFocusVob_Coop(_this, NULL);
            return;
        }
        Ivk_oCNpc_SetFocusVob_Coop(_this, vob);
    }
    // u291 (P381), u297 (P408): Absicherung je Bild (CoopWorldSyncPulse) - liegt der Fokus oder der Gegner im Kampf doch auf einem Mitspieler
    // (z. B. gesetzt, bevor die Waffe gezogen war), wird er geloescht
    void CoopFokusSperrePuls() {
        if (!player || IsLoadingLevel || !CoopFokusSperreKampf())
            return;
        static CoopDiagBudget budget = { 0, 0 };
        oCNpc* f = player->GetFocusNpc();
        if (CoopFokusIstMitspieler(f)) {
            player->ClearFocusVob();
            if (CoopDiagAllow(budget, 5))
                OthelloCompatLog("[%lld s, %s] Fokus: Mitspieler %s mit gezogener Waffe aus dem Fokus genommen (P381, P408)", DiagSeconds(),
                    DiagRole(), f->GetObjectName().ToChar());
        }
        oCNpc* e = player->enemy;
        if (CoopFokusIstMitspieler(e)) {
            player->SetEnemy(NULL);
            if (CoopDiagAllow(budget, 5))
                OthelloCompatLog("[%lld s, %s] Fokus: Mitspieler %s mit gezogener Waffe aus dem Fokus genommen (P381, P408)", DiagSeconds(),
                    DiagRole(), e->GetObjectName().ToChar());
        }
    }

    // u296 (P404, Nutzer 21.11.: "Ausserdem soll es immer noch moeglich sein, den Mitspieler im Kampf anzuvisieren, es soll einfach nur
    // kein Name etc. erscheinen."): Gothic zeichnet Fokusname und Lebensbalken in oCGame::UpdatePlayerStatus (G1 0x00638F90, G1A
    // 0x0065F4E0, G2 0x00666640, G2A 0x006C3140; G1 und G2A holen den Fokus dort ueber oCNpc::GetFocusVob, Einstiege unveraendert
    // mov eax, fs:[0]). Ist ein Mitspieler im Fokus und der eigene Held hat eine Waffe gezogen (Modus 1-7), loescht der Haken den Fokus
    // nur fuer diesen Aufruf (ohne SetFocusVob, die Referenz bleibt beim Helden). GTs eigene Markierung laesst ihren Namen im Fokus
    // ohnehin weg (P263). u297 (P408): nur noch Absicherung - im Kampf ist der Partner gar nicht mehr Fokus
    static bool CoopFokusOhneAnzeige(zCVob* f) {
        return f && CoopFokusSperreKampf() && CoopFokusIstMitspieler(f);
    }
    void __fastcall oCGame_UpdatePlayerStatus_Coop(oCGame* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCGame*)> Ivk_oCGame_UpdatePlayerStatus_Coop(CoopAddr::oCGame_UpdatePlayerStatus, &oCGame_UpdatePlayerStatus_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCGame_UpdatePlayerStatus_Coop(oCGame* _this, void* vtable) {
        oCNpc* held = player;
        zCVob* f = held ? held->focus_vob : NULL;
        if (!CoopFokusOhneAnzeige(f)) {
            Ivk_oCGame_UpdatePlayerStatus_Coop(_this);
            return;
        }
        held->focus_vob = NULL;   // nur fuer diesen Aufruf, ohne SetFocusVob (Referenz bleibt beim Helden)
        Ivk_oCGame_UpdatePlayerStatus_Coop(_this);
        if (!held->focus_vob)
            held->focus_vob = f;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 5))
            OthelloCompatLog("[%lld s, %s] Fokus: Mitspieler %s im Kampf doch im Fokus - Name und Lebensbalken ausgeblendet (P404, Absicherung zu P408)", DiagSeconds(),
                DiagRole(), f->GetObjectName().ToChar());
    }

    void CoopKoWaffenMerken();   // u291 (P380): ReviveFriendLoop.cpp
    void __fastcall oCNpc_DropAllInHand_Coop(oCNpc* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCNpc*)> Ivk_oCNpc_DropAllInHand_Coop(CoopAddr::oCNpc_DropAllInHand, &oCNpc_DropAllInHand_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_DropAllInHand_Coop(oCNpc* _this, void* vtable) {
        if (_this && !_this->human_ai && _this->attribute[NPC_ATR_HITPOINTS] > 0) {
            CoopCrashGuardLog("DropAllInHand", _this);
            return;
        }
        // u264 (P319, Nutzer 14.11. zu Othello: "Waffe verschwindet beim Mitspieler nach dem Tod"): DoDie und DropUnconscious lassen
        // alles aus den Haenden fallen - beim Client der eigene Held, beim Host die Figur (CoopHitAuthority: DoDie an der Figur). Im
        // Coop steht ein toter Spieler wieder auf (Wiederbeleben), die Waffe lag dann in der Welt bzw. fehlte der Figur. Coop-Spieler
        // (eigener Held und Figuren) behalten jetzt, was sie in den Haenden halten. Allgemein
        if (_this && (ServerThread || ClientThread) && (_this == player || IsCoopPlayer(_this->GetObjectName()))) {
            // u278 (P353, Test Othello u273 16.11.: "Man kann den Bogen manchmal nicht rausholen, obwohl ausgeruestet"): blieb der eigene
            // Held mit gezogenem Bogen liegen (K.o., Tod), hielt er danach Bogen und eingelegten Pfeil weiter in den Haenden - das Ziehen
            // ging nicht mehr (Log Client 420 s: "eigener Held behaelt, was in den Haenden ist (P319)", 428 s: "ZS_RIGHTHAND=ITAMARROW
            // (nicht im Inventar)"). Jetzt steckt der eigene Held die Waffe sofort weg (SetWeaponMode2 wie vor jeder Uebernahme in
            // CoopSaveSync.cpp), ein Geschoss in der anderen Hand geht zurueck ins Inventar. Die Waffe bleibt beim Helden, wie P319 es
            // wollte. Figuren bleiben wie bisher
            if (_this == player) {
                const int wm = _this->GetWeaponMode();
                oCItem* fern = _this->GetEquippedRangedWeapon();
                int geschoss = 0;
                if (fern && (wm == 5 || wm == 6)) {   // Bogen links, Armbrust rechts - das Geschoss liegt in der anderen Hand
                    TNpcSlot* s = _this->GetInvSlot(zSTRING(wm == 5 ? "ZS_RIGHTHAND" : "ZS_LEFTHAND"));
                    oCItem* g = s && s->vob ? zDYNAMIC_CAST<oCItem>(s->vob) : NULL;
                    if (g && g != fern && g->GetInstance() == fern->munition && !CoopInInventory(_this, g)) {
                        g->AddRef();
#if ENGINE >= Engine_G2
                        _this->RemoveFromSlot(s, FALSE, TRUE);
#else
                        _this->RemoveFromSlot(s, FALSE);
#endif
                        _this->PutInInv(g);
                        g->Release();
                        geschoss = 1;
                    }
                }
                if (wm != NPC_WEAPON_NONE)
                    _this->SetWeaponMode2(NPC_WEAPON_NONE);
                // u291 (P380, Nutzer 18.11.: "Waffe sollte ausgeruestet bleiben, auch wenn man KO geht"): ausgeruestete Waffen merken,
                // ReviveFriendLoop.cpp ruestet sie nach dem Aufstehen bei Bedarf wieder aus
                // u296 (P405): erst nach dem Wegstecken - weggesteckt liegt die Waffe wieder in ZS_SWORD/ZS_LONGSWORD bzw. ZS_BOW/ZS_CROSSBOW,
                // nur dort sehen GetEquippedMeleeWeapon/-RangedWeapon sie (in der Hand merkte P380 "Nahkampf nein, Fernkampf nein")
                CoopKoWaffenMerken();
                static CoopDiagBudget wegBudget = { 0, 0 };
                if (CoopDiagAllow(wegBudget, 10))
                    OthelloCompatLog("[%lld s, %s] Tod/K.o.: eigener Held steckt die Waffe weg (Modus %d)%s - nichts faellt (P319, P353)",
                        DiagSeconds(), DiagRole(), wm, geschoss ? ", Geschoss aus der Hand zurueck ins Inventar" : "");
                return;
            }
            static CoopDiagBudget dropBudget = { 0, 0 };
            if (CoopDiagAllow(dropBudget, 10))
                OthelloCompatLog("[%lld s, %s] Tod/K.o.: %s behaelt, was in den Haenden ist (Coop-Spieler, P319)", DiagSeconds(), DiagRole(),
                    _this == player ? "eigener Held" : _this->GetObjectName().ToChar());
            return;
        }
        Ivk_oCNpc_DropAllInHand_Coop(_this);
    }

    // u296 (P405, Nutzer 21.11.: "Die Waffe wird fallen gelassen, sobald man stirbt, sodass man sie nicht ausgeruestet hat - die Waffe soll
    // aber immer ausgeruestet sein."): Gothics ZS_Unconscious (wird auch vom Spieler ausgefuehrt) und ZS_Dead rufen AI_UnequipWeapons(self)
    // (G2-Skripte, mdk\g2); ZS_Unconscious_End ruestet nur NPCs wieder aus. Die Waffen gingen aus den Guertel-/Ruecken-Slots zurueck ins
    // Inventar. Coop-Spieler behalten sie jetzt bei K.o. und Tod: der Haken auf oCNpc::EV_UnequipWeapons erledigt den Auftrag ohne Wirkung.
    // Einstiege G1 (Othello GothicMod.exe) und G2A geprueft (push esi; mov esi, ecx). Skript-Aufrufe im Dialog (G2: Saturas, Rod) laufen
    // weiter, dort steht der Held
    int __fastcall oCNpc_EV_UnequipWeapons_Coop(oCNpc* _this, void* vtable, oCMsgWeapon* msg);
    CInvoke<int(__thiscall*)(oCNpc*, oCMsgWeapon*)> Ivk_oCNpc_EV_UnequipWeapons_Coop(CoopAddr::oCNpc_EV_UnequipWeapons,
        &oCNpc_EV_UnequipWeapons_Coop, COOP_IVK(HooksExt));
    int __fastcall oCNpc_EV_UnequipWeapons_Coop(oCNpc* _this, void* vtable, oCMsgWeapon* msg) {
        if (_this && (ServerThread || ClientThread) && (_this == player || PlayerNpcs.count(_this) || IsCoopPlayer(_this->GetObjectName())) &&
            (_this->IsUnconscious() || _this->IsDead() || (_this == player && CoopLiegtEigen()))) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 10))
                OthelloCompatLog("[%lld s, %s] Waffen: %s bleibt ausgeruestet (K.o./Tod - AI_UnequipWeapons des Skripts uebersprungen, P405)",
                    DiagSeconds(), DiagRole(), _this == player ? "eigener Held" : _this->GetObjectName().ToChar());
            return TRUE;   // Auftrag erledigt
        }
        return Ivk_oCNpc_EV_UnequipWeapons_Coop(_this, msg);
    }

    // u279 (P356, Test Othello u273 16.11.: beim Client 20-mal "Zauberbuch an eigenem Helden mit ungueltigem Vob ... Referenzzaehler <= 0"
    // - das Zauberbuch hielt eine schon geloeschte Rune. P341 ueberspringt sie nur; jeder andere Zugriff der Engine (Zauber waehlen, wirken)
    // liest freigegebenen Speicher - "Teleport-Rune Freund ... nach einer Zeit Access Violation"). Geht eine Rune (Gegenstand ohne Stapel;
    // Spruchrollen stapeln und bleiben aussen vor) des eigenen Helden aus dem Inventar und steht sie noch im Zauberbuch, traegt GT sie
    // vorher dort aus (oCMag_Book::DeRegister) - egal, welcher Weg sie herausnimmt (Uebernahme, Coop-Truhe, Abgleich, Skript)
    oCItem* __fastcall oCNpc_RemoveFromInv_Coop(oCNpc* _this, void* vtable, oCItem* item, int amount);
    CInvoke<oCItem*(__thiscall*)(oCNpc*, oCItem*, int)> Ivk_oCNpc_RemoveFromInv_Coop(CoopAddr::oCNpc_RemoveFromInv, &oCNpc_RemoveFromInv_Coop,
        COOP_IVK(HooksExt));
    oCItem* __fastcall oCNpc_RemoveFromInv_Coop(oCNpc* _this, void* vtable, oCItem* item, int amount) {
        if (_this && _this == player && item && !(item->flags & ITM_FLAG_MULTI)) {
            oCMag_Book* book = _this->GetSpellBook();
            if (book) {
                for (int i = 0; i < book->spellitems.GetNumInList(); i++) {
                    if (book->spellitems[i] != item)
                        continue;
                    book->DeRegister(item);
                    static CoopDiagBudget magBudget = { 0, 0 };
                    if (CoopDiagAllow(magBudget, 10))
                        OthelloCompatLog("[%lld s, %s] Zauberbuch: %s verlaesst das Inventar - vorher aus dem Zauberbuch ausgetragen (P356)",
                            DiagSeconds(), DiagRole(), item->GetInstanceName().ToChar());
                    break;
                }
            }
        }
        return Ivk_oCNpc_RemoveFromInv_Coop(_this, item, amount);
    }

    void __fastcall oCNpc_CheckModelOverlays_Coop(oCNpc* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCNpc*)> Ivk_oCNpc_CheckModelOverlays_Coop(CoopAddr::oCNpc_CheckModelOverlays, &oCNpc_CheckModelOverlays_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_CheckModelOverlays_Coop(oCNpc* _this, void* vtable) {
        if (_this && !_this->human_ai) {
            const int hp = _this->attribute[NPC_ATR_HITPOINTS];
            if (hp > 0 && hp <= 2) {
                CoopCrashGuardLog("CheckModelOverlays", _this);
                return;
            }
        }
        Ivk_oCNpc_CheckModelOverlays_Coop(_this);
    }

    // v101 (A17): Absturz beim Host im Kampf (Test v100, Bildschirmfoto: Access Violation 0x005652E6 = zCModel::GetProgressPercent
    // +0x26, Lesen von 0x00000008, aufgerufen aus OTHELLO_ABI+0x87F29). OTHELLO_ABI+0x87890 ist Othellos Ersatz fuer
    // oCNpc::EV_Strafe (Aufruf aus oCNpc::OnMessage 0x006A7497, Bewegungs-Untertyp 13): beim ersten Durchlauf
    // zCModel::StartAni(ani, 0) (0x005612A0), danach sofort GetProgressPercent(ani). GetProgressPercent(int) (0x005652C0, unveraendert)
    // sucht die laufende Animation und liest ohne Pruefung aus ihr - laeuft sie nicht, Absturz. GT sperrt eigene Animationen
    // einer Puppe (Host: NPC, den ein Client fuehrt; Client: NPC, den der Host fuehrt - zCModel_StartAni unten), die Kampf-KI des
    // NPCs (oCAIHuman::FightMelee 0x00611872, EV_AttackForward/-Left/-Right) legt aber weiter Seitenschritte an. Allgemein (GT +
    // Engine-Luecke; Othello prueft hier ebenso wenig wie Gothic). Jetzt: laeuft die Animation nicht, liefert GetProgressPercent
    // 0 - Othellos Seitenschritt endet dann im naechsten Durchlauf von selbst (0x10088159: GetActiveAni == NULL -> fertig).
    // Ebenso die Fassung mit Namen (0x00565210, unveraendert). GetActiveAni(int) 0x00560D90 unveraendert.
    static void CoopProgressGuardLog(zCModel* model, const char* ani) {
        static CoopDiagBudget budget = { 0, 0 };
        if (!CoopDiagAllow(budget, 10))
            return;
        zCVob* v = model ? model->homeVob : NULL;
        oCNpc* npc = (v && v->GetCharacterClass() == 2) ? (oCNpc*)v : NULL;
        OthelloCompatLog("[%lld s, %s] Absturzschutz: GetProgressPercent(%s) ohne laufende Animation an %s%s - 0 statt Absturz",
            DiagSeconds(), DiagRole(), ani, npc == player ? "eigenem Helden" : (v ? v->GetObjectName().ToChar() : "?"),
            npc && CoopLeadIsRemote(npc) ? " (Puppe, ein Client fuehrt)" : "");
    }

    float __fastcall zCModel_GetProgressPercent_Coop(zCModel* _this, void* vtable, int aniID);
    CInvoke<float(__thiscall*)(zCModel*, int)> Ivk_zCModel_GetProgressPercent_Coop(CoopAddr::zCModel_GetProgressPercent, &zCModel_GetProgressPercent_Coop,
        COOP_IVK(HooksExt));
    float __fastcall zCModel_GetProgressPercent_Coop(zCModel* _this, void* vtable, int aniID) {
        if (_this && !_this->GetActiveAni(aniID)) {
            char id[24];
            _snprintf(id, sizeof(id), "%d", aniID);
            id[sizeof(id) - 1] = 0;
            CoopProgressGuardLog(_this, id);
            return 0.f;
        }
        return Ivk_zCModel_GetProgressPercent_Coop(_this, aniID);
    }

    float __fastcall zCModel_GetProgressPercentName_Coop(zCModel* _this, void* vtable, zSTRING const& name);
    CInvoke<float(__thiscall*)(zCModel*, zSTRING const&)> Ivk_zCModel_GetProgressPercentName_Coop(CoopAddr::zCModel_GetProgressPercentName, &zCModel_GetProgressPercentName_Coop,
        COOP_IVK(HooksExt));
    float __fastcall zCModel_GetProgressPercentName_Coop(zCModel* _this, void* vtable, zSTRING const& name) {
        if (_this) {
            const int id = _this->GetAniIDFromAniName(name);
            if (id < 0 || !_this->GetActiveAni(id)) {
                CoopProgressGuardLog(_this, name.ToChar());
                return 0.f;
            }
        }
        return Ivk_zCModel_GetProgressPercentName_Coop(_this, name);
    }

    // u136 (P133): Absturz des Hosts im Testlauf (G2A, 30.10., C0000005 bei Gothic2.exe+0x300D7F = oCGuilds::GetAttitude +0x3F, Lesen von
    // 0x0C15FFCF, Skriptzeiger in C_NpcIsBotheredByPlayerRoomGuild). INIT_SUB_OLDCAMP gibt den Raeumen EG1, EG4 und HH1 im Kastell die Gilde
    // -1, das Skript fragt Wld_GetGuildAttitude(slf.guild, portalguild) auch dann (portalguild > GIL_NONE steht daneben, Daedalus wertet aber
    // beide Seiten von && aus). GetAttitude prueft nur nach oben (jge) und liest attitude[-1 * size + slf.guild], also 65 Bytes vor der Tabelle;
    // meist Datenmuell, abgestuerzt ist es, als die Tabelle am Anfang eines Speicherbereichs lag (0x0C160010). Nur G2A: G1 hat dieselbe Luecke,
    // aber dort und in Othello gibt kein Skript einem Raum -1 (Adresse 0, kein Haken). Jetzt: negative Gilde wie zu grosse - neutral, was die
    // Engine dort selbst liefert (+0x210). Das Ergebnis aendert nichts am Spiel: das Skript verlangt ohnehin portalguild > GIL_NONE.
    static void CoopGuildGuardLog(int a, int b) {
        static int left = 6;   // in diesen Raeumen fragt das Skript regelmaessig, kein Fehler: nur wenige Zeilen je Sitzung
        if (left <= 0)
            return;
        left--;
        oCPortalRoomManager* pm = ogame ? ogame->GetPortalRoomManager() : NULL;
        OthelloCompatLog("[%lld s, %s] Absturzschutz: Gildenhaltung(%d, %d) ausserhalb der Tabelle - neutral statt Lesen davor (Raum %s, dessen Gilde %d)",
            DiagSeconds(), DiagRole(), a, b, pm && pm->curPlayerPortal ? pm->curPlayerPortal->ToChar() : "-",
            pm && pm->curPlayerRoom ? pm->curPlayerRoom->ownerGuild : 0);
    }

    int __fastcall oCGuilds_GetAttitude_Coop(oCGuilds* _this, void* vtable, int a, int b);
    CInvoke<int(__thiscall*)(oCGuilds*, int, int)> Ivk_oCGuilds_GetAttitude_Coop(CoopAddr::oCGuilds_GetAttitude, &oCGuilds_GetAttitude_Coop,
        CoopAddr::oCGuilds_GetAttitude ? COOP_IVK(HooksExt) : IVK_DISABLED);
    int __fastcall oCGuilds_GetAttitude_Coop(oCGuilds* _this, void* vtable, int a, int b) {
        if (a < 0 || b < 0) {
            CoopGuildGuardLog(a, b);
            return NPC_ATT_NEUTRAL;
        }
        return Ivk_oCGuilds_GetAttitude_Coop(_this, a, b);
    }

    // v105 (A19): Absturz beim Client kurz nach dem Laden (Test v104, "beim ersten Start gab es einen Crash"; Windows-Ereignis
    // 22.10. 22:11:01: GothicMod.exe c0000005 bei +0x1A50F, kein Eintrag in den Coop-Logs). 0x0041A50F = zCCSManager::
    // CreateNewCutscene(zSTRING&) mit this = NULL (mov eax, [ebx]), einziger Aufrufer zCCSPlayer::StartCutscene(zSTRING&, zCVob*)
    // (0x0041CD00, +0xE3: ownerManager +0x60 ohne Pruefung). StartCutscene ruft ueber npc->homeWorld->csPlayer (+0x64) und vtable
    // +0x1C oCNpc_States::DoAIState (0x006C612C, Tagesablauf-Zustand mit Cutscene) und oCNpc_States::StartCutscene (0x006C6450).
    // Ohne Manager ist der Player einer, den zCCSManager::RemovePlayerFromList (0x0041A2F0: SetOwnerManager(NULL)) abgemeldet hat,
    // waehrend die Welt ihn noch haelt - wer ihn abmeldet, ist offen (die Zeile unten zeigt die Umstaende). Ebenso ohne Pruefung:
    // StartOutputUnit (0x0041D2E0, Dialogzeilen) und CreateNewOutputUnit (0x0041D000). Alle drei unveraendert (Speicherabbild).
    // Jetzt: fehlt der Manager, haengt GT den Player der aktuellen Welt wieder an den Cutscene-Manager der Sitzung
    // (zCSession::csMan +0x04, SetOwnerManager 0x0041C840 - nur das Feld) und laesst den Aufruf laufen; geht das nicht (anderer
    // Player, kein Manager), liefert er NULL - wie die Engine, wenn Cutscenes gesperrt sind (DoAIState prueft auf NULL).
    // Allgemein G1 (Engine-Luecke; Ausloeser offen).
    // u192 (P194): Name des Vobs nur lesen, wenn er lesbar ist. Im vollen Coop-Test in Legend of Ahssun kam CreateNewOutputUnit ohne
    // Manager mit Vob 0x1 an (beim Entfernen einer Waffe aus dem Inventar). Die Logzeile hier las dessen Namen und loeste selbst den
    // Zugriffsfehler aus (zSTRING::ToChar, Lesen von 0x19). Der Schutz darunter (NULL statt Start) blieb richtig. Allgemein.
    static void CoopCsVobName(zCVob* vob, char* out, size_t n) {
        __try {
            const char* s = vob->GetObjectName().ToChar();
            _snprintf(out, n, "%s", s ? s : "");
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            _snprintf(out, n, "Vob %p (nicht lesbar)", (void*)vob);
        }
        out[n - 1] = 0;
    }

    static bool CoopCsOwnerCheck(zCCSPlayer* p, const char* what, const char* name, zCVob* vob) {
        if (!p || p->ownerManager)
            return true;
        zCCSManager* man = ogame ? ogame->csMan : NULL;
        zCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
        const bool worldPlayer = w && w->csPlayer == p;
        int listed = 0;
        if (man)
            for (int i = 0; i < man->csPlayerList.GetNum(); i++)
                if (man->csPlayerList[i] == p)
                    listed = 1;
        if (man && worldPlayer)
            p->SetOwnerManager(man);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10)) {
            char vobName[128] = "-";
            if (vob == player && vob)
                _snprintf(vobName, sizeof(vobName), "eigenem Helden");
            else if (vob)
                CoopCsVobName(vob, vobName, sizeof(vobName));   // u192 (P194)
            vobName[sizeof(vobName) - 1] = 0;
            OthelloCompatLog("[%lld s, %s] Absturzschutz: %s(%s) an %s - Cutscene-Player %p ohne Manager (Welt-Player %s, Manager der "
                "Sitzung %p mit %d Playern, darin %s) - %s", DiagSeconds(), DiagRole(), what, name, vobName, (void*)p,
                worldPlayer ? "ja" : "nein", (void*)man, man ? man->csPlayerList.GetNum() : 0, listed ? "ja" : "nein",
                p->ownerManager ? "wieder angehaengt, laeuft" : "nicht gestartet");
        }
        return p->ownerManager != NULL;
    }

    zCCSCutsceneContext* __fastcall zCCSPlayer_StartCutscene_Coop(zCCSPlayer* _this, void* vtable, zSTRING& name, zCVob* vob);
    CInvoke<zCCSCutsceneContext*(__thiscall*)(zCCSPlayer*, zSTRING&, zCVob*)> Ivk_zCCSPlayer_StartCutscene_Coop(CoopAddr::zCCSPlayer_StartCutscene, &zCCSPlayer_StartCutscene_Coop,
        COOP_IVK(HooksExt));
    zCCSCutsceneContext* __fastcall zCCSPlayer_StartCutscene_Coop(zCCSPlayer* _this, void* vtable, zSTRING& name, zCVob* vob) {
        if (!CoopCsOwnerCheck(_this, "StartCutscene", name.ToChar(), vob))
            return NULL;
        return Ivk_zCCSPlayer_StartCutscene_Coop(_this, name, vob);
    }

    zCCSCutsceneContext* __fastcall zCCSPlayer_StartOutputUnit_Coop(zCCSPlayer* _this, void* vtable, int ou, zCVob* vob);
    CInvoke<zCCSCutsceneContext*(__thiscall*)(zCCSPlayer*, int, zCVob*)> Ivk_zCCSPlayer_StartOutputUnit_Coop(CoopAddr::zCCSPlayer_StartOutputUnit, &zCCSPlayer_StartOutputUnit_Coop,
        COOP_IVK(HooksExt));
    zCCSCutsceneContext* __fastcall zCCSPlayer_StartOutputUnit_Coop(zCCSPlayer* _this, void* vtable, int ou, zCVob* vob) {
        char n[16];
        _snprintf(n, sizeof(n), "%d", ou);
        n[sizeof(n) - 1] = 0;
        if (!CoopCsOwnerCheck(_this, "StartOutputUnit", n, vob))
            return NULL;
        return Ivk_zCCSPlayer_StartOutputUnit_Coop(_this, ou, vob);
    }

    zCCSCutsceneContext* __fastcall zCCSPlayer_CreateNewOutputUnit_Coop(zCCSPlayer* _this, void* vtable, int ou, zCVob* vob);
    CInvoke<zCCSCutsceneContext*(__thiscall*)(zCCSPlayer*, int, zCVob*)> Ivk_zCCSPlayer_CreateNewOutputUnit_Coop(CoopAddr::zCCSPlayer_CreateNewOutputUnit, &zCCSPlayer_CreateNewOutputUnit_Coop,
        COOP_IVK(HooksExt));
    zCCSCutsceneContext* __fastcall zCCSPlayer_CreateNewOutputUnit_Coop(zCCSPlayer* _this, void* vtable, int ou, zCVob* vob) {
        char n[16];
        _snprintf(n, sizeof(n), "%d", ou);
        n[sizeof(n) - 1] = 0;
        if (!CoopCsOwnerCheck(_this, "CreateNewOutputUnit", n, vob))
            return NULL;
        return Ivk_zCCSPlayer_CreateNewOutputUnit_Coop(_this, ou, vob);
    }

    // v69 (C16): beim Client keine eigene Kampf-KI fuer NPCs, die der Host fuehrt. Test v68: "der NPC hatte ja schon, waehrend
    // ich auf ihn geschlagen habe, dieses Problem" (dreht sich). Log Client: getroffene NPCs gingen hier in ZS_ASSESSENEMY,
    // ZS_ATTACK, ZS_PROCLAIMANDPUNISH, ZS_WATCHFIGHT (eigene Wahrnehmungen auf den eigenen Treffer und das Kampfgeraeusch), bis zu
    // 228 blockierte Animationen in 4 s, "bewegt 619" - die Kampf-KI dreht den NPC direkt (oCAniCtrl_Human, ohne Animation)
    // gegen die Blickrichtung vom Host; ihre Paraden liessen eigene Treffer hier mit Schaden 0 durchgehen. Beim Host kaempft
    // derselbe NPC schon gegen die Figur (Bestrafung, C9/C13); seine Schlaege auf den Client meldet der Host (C11).
    // Jetzt: oCNpc_States::StartAIState(int, ...) (0x006C5490; Othello hat darin nur den Aufruf von CloseCutscenes bei
    // +0x61 umgelegt, Eingang unveraendert) startet beim Client fuer einen benannten NPC (nicht Held/Figur, nicht tot, nicht im
    // Dialog mit dem Helden) keine Kampf-/Reaktionszustaende aus der Liste - der Auftrag gilt als erledigt (1), der NPC bleibt
    // im alten Zustand, Menschen werden dem Helden gegenueber feindlich (wie B_AssessDamage es setzen wuerde). Tagesablauf
    // (isRtnState), Dialog, Bewusstlos/Tod (Programmzustaende < 0) und alles andere bleiben. Abschaltbar:
    // GothicCoopConfig.json "coopClientNpcCombat": true. Allgemein (GT).
    // u26 (docs\G2-SKRIPTABGLEICH.md B1): dazu die G2-Zustaende ZS_REACTTOWEAPON (Mensch reagiert auf gezogene Waffe/Drohung, aus
    // B_AssessDrawWeapon/B_AssessThreat - wie G1 ZS_AssessFighter), ZS_MM_THREATENENEMY (Monster droht, dann Angriff - wie G1
    // ZS_MM_AssessEnemy) und ZS_MM_HUNT (Monster jagt, aus B_MM_AssessEnemy). In G1 gibt es sie nicht.
    static bool CoopClientCombatStateName(const char* n) {
        static const char* list[] = { "ZS_ATTACK", "ZS_ASSESSENEMY", "ZS_ASSESSFIGHTER", "ZS_ASSESSFIGHTERWAIT", "ZS_REACTTODAMAGE",
            "ZS_PROCLAIMANDPUNISH", "ZS_FLEE", "ZS_GOTOFIGHT", "ZS_WATCHFIGHT", "ZS_ORC_WATCHFIGHT", "ZS_FRIENDLYATTACK", "ZS_BERZERK",
            "ZS_ASSESSDEFEAT", "ZS_ASSESSMURDER", "ZS_ORCSLAVE_ASSESSDAMAGE", "ZS_BABE_FLEE", "ZS_MM_ATTACK", "ZS_MM_ATTACKMAGE",
            "ZS_MM_ASSESSENEMY", "ZS_MM_FLEE", "ZS_ORC_ATTACK", "ZS_REACTTOWEAPON", "ZS_MM_THREATENENEMY", "ZS_MM_HUNT" };
        for (const char* s : list)
            if (_stricmp(n, s) == 0)
                return true;
        return false;
    }

    // u193 (P195): Zustaende, in denen ein Mensch den Ausloeser angreift. Das entspricht dem, was B_AssessDamage, B_Attack oder die
    // Bestrafung setzen. Nur dann wird er beim Client feindlich zum eigenen Helden. Beobachtende Reaktionen (ZS_ASSESSMURDER,
    // ZS_WATCHFIGHT, ZS_REACTTOWEAPON, ZS_ASSESSFIGHTER, Flucht ...) entscheiden erst im Zustand, ob es Feindschaft gibt. Das tut der
    // Host, der den NPC fuehrt, und seine Haltung kommt mit dem Story-Abgleich. Allgemein (G1/G2A).
    static bool CoopClientAttackStateName(const char* n) {
        static const char* list[] = { "ZS_ATTACK", "ZS_REACTTODAMAGE", "ZS_PROCLAIMANDPUNISH", "ZS_ASSESSENEMY" };
        for (const char* s : list)
            if (n && _stricmp(n, s) == 0)
                return true;
        return false;
    }

    // u179 (P182): OTHER (0) bzw. VICTIM (1) des Parsers - der Instanzzeiger, den die Engine vor StartAIState setzt
    static oCNpc* CoopParserNpcSymbol(int which) {
        static zCParser* cacheParser = NULL;
        static zCPar_Symbol* sym[2] = { NULL, NULL };
        if (!parser || which < 0 || which > 1)
            return NULL;
        if (cacheParser != parser) {
            cacheParser = parser;
            sym[0] = parser->GetSymbol(zSTRING("OTHER"));
            sym[1] = parser->GetSymbol(zSTRING("VICTIM"));
        }
        return sym[which] ? (oCNpc*)sym[which]->offset : NULL;
    }

    // u179: Name nur fuer bekannte Figuren (eigener Held, Mitspieler, abgeglichene NPCs) - fremde Zeiger nicht anfassen
    static std::string CoopKnownNpcName(oCNpc* n) {
        if (!n)
            return "-";
        if (n == player)
            return "eigener Held";
        auto p = PlayerNpcs.find(n);
        if (p != PlayerNpcs.end())
            return std::string("Figur ") + p->second.ToChar();
        auto u = NpcToUniqueNameList.find(n);
        if (u != NpcToUniqueNameList.end())
            return u->second.ToChar();
        return "unbekannt";
    }

    // u188 (P189): Gothic II schaltet vor fast jeder Reaktion alle Wahrnehmungen eines NPCs ab: B_Attack, B_AssessFightSound,
    // B_AssessDrawWeapon, B_AssessPlayer, B_AssessDamage, B_MM_AssessEnemy und andere rufen Npc_ClearAIQueue, B_ClearPerceptions
    // und dann AI_StartState(ZS_...). Im Einzelspiel setzt der neue Zustand sie wieder, nach seinem Ende der Tagesablauf. Beim
    // Client sperrt GT diese Zustaende fuer NPCs, die der Host fuehrt (C16, unten). Der NPC blieb im alten Zustand, aber ohne jede
    // Wahrnehmung, oft bis zum naechsten Laden:
    // - Er nahm kein Gespraech mehr an (Testinstanz b19: "AssessTalk_S 0" bei Lord Hagen in ZS_OBSERVEPLAYER, Liste 4).
    // - Er sah den Helden des Clients nicht mehr; Torwachen warnten ihn nicht (Liste 5).
    // Ein Kampf in der Naehe genuegte (B_AssessFightSound -> ZS_WATCHFIGHT gesperrt).
    // Jetzt sichert GT beim Client die Wahrnehmungen eines solchen NPCs vor dem ersten Abschalten (Haken
    // oCNpc::DisablePerception). Startet er den Reaktionszustand nicht, bekommt er sie zurueck. Gothic 1 schaltet nur einzelne
    // Wahrnehmungen ab (B_AssessThreat, B_AssessWarn ...), dort greift es seltener. Allgemein (GT).
    bool CoopPercPuppetHere(oCNpc* npc) {
        return npc && ((ClientThread && !ServerThread && !CoopClientAlone()) || CoopWpMirroring()) && !WorldEditMode && !IsLoadingLevel &&
            npc != player && !PlayerNpcs.count(npc) && NpcToUniqueNameList.count(npc) && !CoopLeadIsMine(npc);
    }

    int CoopPercCount(oCNpc* npc) {
        int n = 0;
        for (int i = 0; npc && i < npc->percActive && i < NPC_PERC_MAX; i++)
            if (npc->percList[i].percID > 0)
                n++;
        return n;
    }

    struct CoopPercSave {
        TNpcPerc list[NPC_PERC_MAX];
        int active;
        long long ms;
    };
    static std::unordered_map<oCNpc*, CoopPercSave> CoopPercSaves;

    void __fastcall oCNpc_DisablePerception_Coop(oCNpc* _this, void* vtable, int percType);
    CInvoke<void(__thiscall*)(oCNpc*, int)> Ivk_oCNpc_DisablePerception_Coop(CoopAddr::oCNpc_DisablePerception, &oCNpc_DisablePerception_Coop,
        COOP_IVK(HooksExt));
    void __fastcall oCNpc_DisablePerception_Coop(oCNpc* _this, void* vtable, int percType) {
        if (_this && _this->HasPerception(percType) && CoopPercPuppetHere(_this)) {
            if (CoopPercSaves.size() > 256) {
                for (auto it = CoopPercSaves.begin(); it != CoopPercSaves.end();)
                    it = CurrentMs - it->second.ms > 10000 ? CoopPercSaves.erase(it) : std::next(it);
            }
            CoopPercSave& s = CoopPercSaves[_this];
            if (CurrentMs - s.ms > 1000) {   // erstes Abschalten einer Folge - B_ClearPerceptions schaltet alle im selben Bild ab
                memcpy(s.list, _this->percList, sizeof(s.list));
                s.active = _this->percActive;
                s.ms = CurrentMs;
            }
        }
        Ivk_oCNpc_DisablePerception_Coop(_this, percType);
    }

    // Gesperrter Reaktionszustand: Wahrnehmungen von vor dem Abschalten zurueck. Nur bei NPCs, die vorher Gespraeche annahmen
    // (Menschen, redende Orks) - Monster fuehrt der Host ohnehin, bei ihnen gaebe es nur eine Schleife aus Abschalten und Sperren.
    static void CoopPercRestore(oCNpc* npc, const char* state) {
        auto it = CoopPercSaves.find(npc);
        if (it == CoopPercSaves.end())
            return;
        const CoopPercSave s = it->second;
        CoopPercSaves.erase(it);
        if (CurrentMs - s.ms > 2000)
            return;
        bool talk = false;
        for (int i = 0; i < s.active && i < NPC_PERC_MAX; i++)
            if (s.list[i].percID == NPC_PERC_ASSESSTALK)
                talk = true;
        if (!talk)
            return;
        int n = 0;
        for (int i = 0; i < s.active && i < NPC_PERC_MAX; i++) {
            const int id = s.list[i].percID;
            if (id > 0 && id < NPC_PERC_MAX && !npc->HasPerception(id)) {
                npc->EnablePerception(id, s.list[i].percFunc);
                n++;
            }
        }
        static CoopDiagBudget budget = { 0, 0 };
        if (n && CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Wahrnehmungen von %s zurueck (%d, %s gesperrt) - nimmt Gespraeche und den eigenen Helden wieder wahr",
                DiagSeconds(), DiagRole(), npc->GetObjectName().ToChar(), n, state);
    }

#if ENGINE == Engine_G2A
    // u302 (NB28, P427): Ein NPC sieht die Figur eines Mitspielers als Feind. Friedensregeln (Orkruestung, Untotenschild, Innos' Auge ...) pruefen
    // Npc_IsPlayer und Werte des Helden - fuer die Figur rechnet das nur ihr eigener PC richtig, er wird gefragt (CoopCombatLead.cpp). Die
    // Engine ruft AssessEnemy_S nur aus PerceptionCheck (0x0075DD30) und wertet die Rueckgabe nicht aus
    bool CoopLeadFrageMitspieler(oCNpc* npc, oCNpc* figur);
    int __fastcall oCNpc_AssessEnemy_S_Coop(oCNpc* _this, void* vtable, oCNpc* enemy);
    CInvoke<int(__thiscall*)(oCNpc*, oCNpc*)> Ivk_oCNpc_AssessEnemy_S_Coop(CoopAddr::oCNpc_AssessEnemy_S, &oCNpc_AssessEnemy_S_Coop, COOP_IVK(HooksExt));
    int __fastcall oCNpc_AssessEnemy_S_Coop(oCNpc* _this, void* vtable, oCNpc* enemy) {
        return CoopLeadFrageMitspieler(_this, enemy) ? 0 : Ivk_oCNpc_AssessEnemy_S_Coop(_this, enemy);
    }
#endif

    void CoopDialogAttackReport(oCNpc* npc, const char* state);   // u291 (P382): CoopDialogSync.cpp
    int __fastcall oCNpc_States_StartAIState_Coop(oCNpc_States* _this, void* vtable, int index, int endOld, int timeBehaviour, float timed, int isRtnState);
    CInvoke<int(__thiscall*)(oCNpc_States*, int, int, int, float, int)> Ivk_oCNpc_States_StartAIState_Coop(CoopAddr::oCNpc_States_StartAIState, &oCNpc_States_StartAIState_Coop,
        COOP_IVK(HooksExt));
    int __fastcall oCNpc_States_StartAIState_Coop(oCNpc_States* _this, void* vtable, int index, int endOld, int timeBehaviour, float timed, int isRtnState) {
        static int allowed = -1;
        if (allowed < 0)
            allowed = (CoopConfig.contains("coopClientNpcCombat") && CoopConfig["coopClientNpcCombat"].is_boolean() &&
                CoopConfig["coopClientNpcCombat"].get<bool>()) ? 1 : 0;
        oCNpc* npc = _this ? _this->npc : NULL;
        // u161 (P168): K.o. mitten in einer Gegenstands-Benutzung. Beim Wechsel in einen neuen Zustand bricht die Engine laufende
        // Befehle nur ab (Interrupt, ClearEM), wenn der NPC weder ein Mobsi noch einen Gegenstand benutzt (G1 0x006C5974, G2A
        // 0x0076CD1A). Faellt der Held beim Trinken um, bleibt EV_UseItemToState in seiner Befehlsliste und wird nie fertig; DoAIState
        // setzt die Ohnmacht aber erst bei leerer Liste ein - der Held wacht nie auf (Testinstanzen u160/b201: beide Helden ueber 30 min
        // bewusstlos; seit u140 alle 14 K.o.s ueber 60 s beim Trinken, ohne Trinken hoechstens 21 s). Darum beim eigenen Helden die
        // Benutzung vorher beenden wie oCNpc::Interrupt (SetInteractItem(NULL) legt den Gegenstand aus der Hand zurueck ins
        // Inventar) - dann bricht die Engine ab wie bei jedem anderen K.o. Allgemein (G1/G2A).
        if (index == NPC_AISTATE_UNCONSCIOUS && !endOld && npc && npc == player && npc->interactItem && !npc->GetInteractMob()) {
            const std::string item = npc->interactItem->GetInstanceName().ToChar();
            npc->SetInteractItem(NULL);
            npc->interactItemCurrentState = -1;
            OthelloCompatLog("[%lld s, %s] K.o. beim Benutzen von %s: Benutzung beendet, damit die Ohnmacht anlaeuft", DiagSeconds(),
                DiagRole(), item.c_str());
        }
        // v72: beim Host fuer einen NPC, den ein Client im Kampf fuehrt (Puppe), dieselbe Sperre (CoopCombatLead.cpp)
        if (ServerThread && !WorldEditMode && !IsLoadingLevel && !isRtnState && index >= 0 && npc && CoopLeadIsRemote(npc) &&
            !npc->IsDead() && parser) {
            zCPar_Symbol* sym = parser->GetSymbol(index);
            const char* name = sym ? sym->name.ToChar() : NULL;
            if (name && CoopClientCombatStateName(name)) {
                static CoopDiagBudget hostBudget = { 0, 0 };
                if (CoopDiagAllow(hostBudget, 20))
                    OthelloCompatLog("[%lld s, %s] Kampf-KI hier aus: %s startet %s nicht (ein Client fuehrt den NPC im Kampf)",
                        DiagSeconds(), DiagRole(), npc->GetObjectName().ToChar(), name);
                return 1;
            }
        }
        // v98 (C20): erster Treffer einer Figur - direkt angreifen statt ZS_REACTTODAMAGE (Umdrehen, dann oft gar nichts)
        if (ServerThread && !WorldEditMode && !IsLoadingLevel && !isRtnState && index >= 0 && npc && parser && !CoopFigureHits.empty()) {
            auto fh = CoopFigureHits.find(npc);
            if (fh != CoopFigureHits.end()) {
                oCNpc* figure = fh->second.figure;
                const bool fresh = CurrentMs - fh->second.ms <= 1000;
                zCPar_Symbol* sym = parser->GetSymbol(index);
                const char* name = sym ? sym->name.ToChar() : NULL;
                if (!fresh)
                    CoopFigureHits.erase(fh);
                else if (name && _stricmp(name, "ZS_REACTTODAMAGE") == 0) {
                    CoopFigureHits.erase(fh);
                    static int attackIndex = -2;
                    if (attackIndex == -2)
                        attackIndex = parser->GetIndex("ZS_ATTACK");
                    if (attackIndex >= 0 && PlayerNpcs.count(figure) && !figure->IsDead() && CoopFigureHitTurnsHostile(npc)) {
                        npc->SetTmpAttitude(NPC_ATT_HOSTILE);
                        npc->SetEnemy(figure);
                        static CoopDiagBudget c20Budget = { 0, 0 };
                        if (CoopDiagAllow(c20Budget, 30))
                            OthelloCompatLog("[%lld s, %s] Erster Treffer: %s greift %s direkt an (statt ZS_REACTTODAMAGE)", DiagSeconds(),
                                DiagRole(), npc->GetObjectName().ToChar(), figure->GetObjectName().ToChar());
                        return Ivk_oCNpc_States_StartAIState_Coop(_this, attackIndex, endOld, timeBehaviour, timed, isRtnState);
                    }
                }
            }
        }
        // v72: den selbst gefuehrten NPC (Kampf-Uebergabe) nicht sperren
        // u29 (P65): nicht, wenn der Host in einer anderen Welt ist (CoopClientAlone - dann fuehrt der Client seine NPCs selbst)
        // u46 (P87): ebenso im Weltprozess, solange er die Welt eines Mitspielers spiegelt (CoopWpMirroring)
        if (!allowed && ((ClientThread && !ServerThread && !CoopClientAlone()) || CoopWpMirroring()) && !IsCoopPaused && !WorldEditMode && !IsLoadingLevel && !isRtnState && index >= 0 &&
            npc && npc != player && !PlayerNpcs.count(npc) && !npc->IsDead() && parser && NpcToUniqueNameList.count(npc) && !CoopLeadIsMine(npc)) {
            // u309 (P493): Meldung eines Archolos-Spielers, 29.12.: "Client can't start dialogue that would start Combat with NPCs". Begann der Kampf,
            // waehrend das Gespraech hier noch lief (Archolos BAU_703_MARTHA, Schritt 321), war diese Sperre aus: Der NPC kaempfte nur hier, der Host
            // wusste 150 s lang nichts davon, und der Zustandswechsel loeschte das Gespraechsende aus der Befehlsliste. Im eigenen Gespraech bleibt der
            // NPC weiter frei (dort steuern ihn die Skripte hier), nur den Angriff auf den eigenen Helden meldet GT jetzt auch dann dem Host.
            const bool gespraech = IsPlayerTalkingWithNpc(npc) || CoopNpcInDialogWithPlayer(npc);
            zCPar_Symbol* sym = parser->GetSymbol(index);
            const char* name = sym ? sym->name.ToChar() : NULL;
            // Begleiter und Beschwoerungen (AIV_PARTYMEMBER / AIV_MM_PARTYMEMBER) kaempfen weiter selbst
            static int aivParty = -2, aivMmParty = -2;
            if (aivParty == -2) {
                aivParty = CoopAivIndex("AIV_PARTYMEMBER", COOP_AIV_PARTY_FALLBACK);
                aivMmParty = CoopAivIndex("AIV_MM_PARTYMEMBER", COOP_AIV_MMPARTY_FALLBACK);
            }
            const bool party = (aivParty >= 0 && npc->aiscriptvars[aivParty]) || (aivMmParty >= 0 && npc->aiscriptvars[aivMmParty]);
            // u293 (P390, Othello-Test u292): Raum-, Weck- und Dieb-Reaktionen auf den eigenen Helden (ZS_ClearRoom, ZS_WakeUp ...) waren
            // hier nicht gesperrt und liefen gegen die Daten des Hosts ins Leere. Jetzt wie die Kampfzustaende gesperrt, und der Host wird
            // um den NPC gebeten (CoopLeadWant, CoopCombatLead.cpp) - der Client fuehrt ihn dann selbst und startet den Zustand.
            // OTHER/VICTIM setzt die Engine vor StartAIState (EV_DoState, Wahrnehmungen) - nur Zeiger vergleichen.
            oCNpc* other = CoopParserNpcSymbol(0);
            oCNpc* victim = CoopParserNpcSymbol(1);
            const bool byHero = player && (other == player || npc->enemy == player);
            const bool kampf = name && CoopClientCombatStateName(name);
            const bool reaktion = name && !kampf && byHero && !CoopWpMirroring() && CoopLeadWantStateName(name);   // u293 (P390): Raum, Wecken, Dieb - bisher hier nicht gesperrt
            if (name && !party && (gespraech ? byHero && CoopClientAttackStateName(name) : kampf || reaktion)) {
                // u179 (P182): feindlich zum eigenen Helden nur, wenn er der Ausloeser ist. Bis u178 jede gesperrte Reaktion - auch
                // ZS_ASSESSMURDER/ZS_WATCHFIGHT, die ein anderer ausloeste (Mord der Figur des Hosts, fremder Kampf); die Wache war
                // dann nur hier feindlich, beim Host ruhig (Liste 6w, G1-Aufnahme b264: GRD_275_BRUECKENWACHE). OTHER/VICTIM setzt
                // die Engine vor StartAIState (EV_DoState, Wahrnehmungen) - nur Zeiger vergleichen, Namen nur bekannter Figuren.
                // u193 (P195): feindlich nur bei einem echten Angriff auf den eigenen Helden (CoopClientAttackStateName). Bis u192
                // auch bei beobachtenden Reaktionen. G1-Gegentest b291 beim Client: STT_336_CAVALORN sah den Helden einen Scavenger
                // toeten, ZS_ASSESSMURDER gesperrt, "feindlich zum Helden". Beim Host blieb er ruhig, beim Client galt er als Feind.
                // Ebenso ORG_859_AIDAN nach zwei Woelfen. Beide standen an den einzigen Wegen zum Alten und Neuen Lager.
                const bool hostile = npc->IsHuman() && byHero && CoopClientAttackStateName(name);
                if (hostile) {
                    npc->SetTmpAttitude(NPC_ATT_HOSTILE);
                    CoopDialogAttackReport(npc, name);   // u291 (P382): nach einem Dialog dem Host melden, damit er den NPC angreifen laesst
                }
                // u309 (P493): im Gespraech nicht um den NPC bitten - der Host laesst ihn nach der Freigabe selbst angreifen (P382) und gibt ihn dann ab
                const bool will = byHero && !gespraech && !CoopWpMirroring() && CoopLeadWantStateName(name);
                if (will)
                    CoopLeadWant(npc, name);   // u293 (P390): Host um den NPC bitten - der Client fuehrt ihn dann selbst
                static CoopDiagBudget budget = { 0, 0 };
                if (CoopDiagAllow(budget, 30))
                    OthelloCompatLog("[%lld s, %s] Kampf-KI hier aus: %s startet %s nicht (der Host fuehrt den NPC; bleibt in %s; Ausloeser %s, Opfer %s%s)%s",
                        DiagSeconds(), DiagRole(), npc->GetObjectName().ToChar(), name, _this->curState.name.ToChar(),
                        CoopKnownNpcName(other).c_str(), CoopKnownNpcName(victim).c_str(),
                        !npc->IsHuman() ? "" : hostile ? " - feindlich zum Helden" : byHero ? " - Haltung bleibt (beobachtet nur, P195)" :
                        " - Haltung bleibt", will ? " - Uebernahme angefragt (P390)" : "");
                CoopPercRestore(npc, name);   // u188 (P189)
                return 1;
            }
        }
        return Ivk_oCNpc_States_StartAIState_Coop(_this, index, endOld, timeBehaviour, timed, isRtnState);
    }
#else
    void CoopFokusSperrePuls() {}   // u291 (P381), u297 (P408)
#endif

    void __fastcall oCNpc_OnDamage_Hit(oCNpc*, void*, oCNpc::oSDamageDescriptor&);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc::oSDamageDescriptor&)> Ivk_oCNpc_OnDamage_Hit(0x00666610, &oCNpc_OnDamage_Hit);
#else
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc::oSDamageDescriptor&)> Ivk_oCNpc_OnDamage_Hit(0x00731410, &oCNpc_OnDamage_Hit);
#endif
    void __fastcall oCNpc_OnDamage_Hit(oCNpc* _this, void* vtable, oCNpc::oSDamageDescriptor& damdesc) {
        if (damdesc.pNpcAttacker == player && IsCoopPlayer(_this->GetObjectName())) {
            return;
        }

        if (IsCoopPaused) {
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            return;
        }

#if COOP_BUILD(HooksExt)   // u3: Einhaengepunkt der Kampf-Erweiterungen (bis u2 nur G1)
        if (ServerThread && damdesc.pNpcAttacker && damdesc.pNpcAttacker == player) {
            CoopPunishHostHit(_this);   // v54 (C13): Bestrafung durch dieses Opfer gilt dem Host zu Recht
            CoopFigureHits.erase(_this);   // v98 (C20): die Reaktion gilt jetzt dem Host-Helden
            if (_this->GetAttitude(damdesc.pNpcAttacker) == NPC_ATT_HOSTILE) {
                auto randValue = GetRandVal(0, 100);
                if (randValue > 33) {
                    _this->SetEnemy(damdesc.pNpcAttacker);
                }
            }
        }
        // v36: Coop-Figur wie der Spieler (vorher derselbe Zufallszweig - die Haltung zur Figur ist aber neutral, er griff nie)
        if (ServerThread && damdesc.pNpcAttacker && PlayerNpcs.count(damdesc.pNpcAttacker)) {
            CoopCombatRetarget(_this, damdesc.pNpcAttacker);
            CoopPunishMark(damdesc.pNpcAttacker, _this);   // v54 (C13): auch ohne Kampfgeraeusch (z. B. Zauber)
            CoopNoteFigureHit(_this, damdesc.pNpcAttacker);   // v98 (C20): gleich folgendes ZS_REACTTODAMAGE -> Angriff
        }
        // v50 (C10): Treffer eines Spielers auf einen NPC ohne Schadens-Wahrnehmung (Othellos ZS_SAW)
        if (ServerThread && damdesc.pNpcAttacker && (damdesc.pNpcAttacker == player || PlayerNpcs.count(damdesc.pNpcAttacker)))
            CoopEnsureDamagePerception(_this);
        // v53: vom Client bestaetigter Schlag eines NPCs auf den eigenen Helden (CoopHitAuthority.cpp) - hier rechnet die eigene
        // Engine den Schaden (Ruestung, Werte, Othellos Abzug). Nur mit Erlaubnis, sonst wie bisher verworfen (unten).
        // NpcsDamageMultipler gilt hierfuer nicht (Standard 100). v67: "Schaden der Gegner" (Host gibt vor) schon - den Schaden
        // rechnet hier der Client selbst und meldet ihn so an den Host.
        if (ClientThread && !ServerThread && _this == player && damdesc.pNpcAttacker && damdesc.pNpcAttacker != player &&
            damdesc.fDamageTotal != COOP_MAGIC_NUMBER && CoopSwingPermitTake(damdesc.pNpcAttacker)) {
            CoopSwingHitBegin(damdesc, _this->GetAttribute(NPC_ATR_HITPOINTS));
            CoopScaleBegin(_this, CoopDiffEnemyFactor());
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            CoopScaleEnd();
            return;
        }
        // v72 (Kampf-Uebergabe): den Schlag eines selbst gefuehrten NPCs rechnet die eigene Engine wie einen bestaetigten Schlag -
        // Ergebnis an den Host wie bisher (CoopSwingPulse)
        if (ClientThread && !ServerThread && _this == player && damdesc.pNpcAttacker && damdesc.pNpcAttacker != player &&
            damdesc.fDamageTotal != COOP_MAGIC_NUMBER && CoopLeadIsMine(damdesc.pNpcAttacker)) {
            CoopSwingHitBegin(damdesc, _this->GetAttribute(NPC_ATR_HITPOINTS));
            CoopScaleBegin(_this, CoopDiffEnemyFactor());
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            CoopScaleEnd();
            return;
        }
        // v72: eine Figur trifft den selbst gefuehrten NPC (nachgespielt) - ggf. Zielwechsel wie beim Host
        if (ClientThread && !ServerThread && damdesc.pNpcAttacker && PlayerNpcs.count(damdesc.pNpcAttacker) && CoopLeadIsMine(_this))
            CoopLeadHitBy(_this, damdesc.pNpcAttacker);
#endif
        // Blocking animations on clients for NPC is not preventing attacking sometimes (so do not call unless attack from the coop engine)
        // u29 (P65): ohne Host in der eigenen Welt (CoopClientAlone) wie beim Host - NPCs treffen den Helden, Schaden wie dort skaliert
        // u46: im spiegelnden Weltprozess ebenso (Held unsichtbar, Figur gehoert dem Mitspieler)
        if (((ClientThread && !CoopClientAlone()) || CoopWpMirroring()) &&
            damdesc.pNpcAttacker != player &&
            (_this == player || IsCoopPlayer(_this->GetObjectName())) &&
            damdesc.fDamageTotal != COOP_MAGIC_NUMBER &&
            damdesc.enuModeDamage != oETypeDamage::oEDamageType_Fall) {
            return;
        }

        if (((ClientThread && !CoopClientAlone()) || CoopWpMirroring()) && damdesc.pNpcAttacker != player) {
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            return;
        }

        if (ServerThread && PlayerNpcs.count(damdesc.pNpcAttacker)) {
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            return;
        }

        if (damdesc.pNpcAttacker == player && damdesc.fDamageTotal == COOP_MAGIC_NUMBER) {
            LastIgnoredDamDesc = &damdesc;
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            return;
        }

        float HpMultipler = 1.0;
        if (damdesc.pNpcAttacker == player) {
            HpMultipler = PlayersDamageMultipler / 100.0;
            HpMultipler *= CoopDiffPlayerFactor();   // v67: Schaden der Spieler / Leben der Gegner (u3: ohne Freigabe 1)
        }
        else if (_this == player) {
            HpMultipler = NpcsDamageMultipler / 100.0;
            if (damdesc.pNpcAttacker && !PlayerNpcs.count(damdesc.pNpcAttacker))
                HpMultipler *= CoopDiffEnemyFactor();   // v67: Schaden der Gegner (u3: ohne Freigabe 1)
        }

        int HpBeforeOnDamage = _this->GetAttribute(NPC_ATR_HITPOINTS);
        int MaxHpBeforeOnDamage = _this->GetAttribute(NPC_ATR_HITPOINTSMAX);
        LastHpBeforeDamage = HpBeforeOnDamage;
        CoopDamageBegin(&damdesc, _this, HpBeforeOnDamage);   // pro Treffer, nicht nur global

        if (HpMultipler == 1.0) {
            Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
            return;
        }

#if COOP_BUILD(Damage)   // u3: ohne Freigabe GTs Original-Weg unten
        // v67: den HP-Abzug selbst skalieren (ChangeAttribute-Haken, CoopDamage.cpp). Bisher: HP und Maximum auf 100000, danach
        // HP = vorher - Schaden x Faktor - dabei sah die Engine nie HP 0 (kein Tod/Bewusstlos im Treffer, zUtilities zeigte den
        // ungeteilten Schaden). So entscheidet die Engine wie sonst, mit dem skalierten Abzug.
        CoopScaleBegin(_this, (float)HpMultipler);
        Ivk_oCNpc_OnDamage_Hit(_this, damdesc);
        CoopScaleEnd();
        return;
#endif

        _this->SetAttribute(NPC_ATR_HITPOINTS, 100000);
        _this->SetAttribute(NPC_ATR_HITPOINTSMAX, 100000);

        Ivk_oCNpc_OnDamage_Hit(_this, damdesc);

        int RealDamage = (100000 - _this->GetAttribute(NPC_ATR_HITPOINTS));
        int HpDamage = RealDamage * HpMultipler;

        _this->SetAttribute(NPC_ATR_HITPOINTS, HpBeforeOnDamage - HpDamage);
        _this->SetAttribute(NPC_ATR_HITPOINTSMAX, MaxHpBeforeOnDamage);
    }

    // u291 (P384, Nutzer 18.11.: "Lefty ist gestorben, obwohl er nur KO gehen sollte"): K.o.-Zeitpunkt je NPC (Client, fuer P351). Ein
    // nachlaufender Schlag 1-2 s nach dem K.o. galt sonst als Todesstoss. Leer bei Weltwechsel (Welt-Zeiger wechselt) und wenn der NPC
    // wieder wach ist
    static std::map<oCNpc*, long long> CoopKoSeit;
    static zCWorld* CoopKoSeitWelt = NULL;
    static const long long CoopTodesstossAbMs = 3000;

    void __fastcall oCNpc_OnDamage_Sound(oCNpc*, void*, oCNpc::oSDamageDescriptor&);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc::oSDamageDescriptor&)> Ivk_oCNpc_OnDamage_Sound(0x0067A8A0, &oCNpc_OnDamage_Sound);
#else
    CInvoke<void(__thiscall*)(oCNpc*, oCNpc::oSDamageDescriptor&)> Ivk_oCNpc_OnDamage_Sound(0x00746660, &oCNpc_OnDamage_Sound);
#endif
    void __fastcall oCNpc_OnDamage_Sound(oCNpc* _this, void* vtable, oCNpc::oSDamageDescriptor& damdesc) {
        if (damdesc.pNpcAttacker == player && IsCoopPlayer(_this->GetObjectName())) {
            return;
        }

        // v53: bestaetigter Schlag auf den eigenen Helden (Client) - HP beim Ton merken, Ergebnis meldet CoopSwingPulse
        // (u3: ohne Freigabe von CoopHitAuthority liefert CoopSwingDescIs false)
        if (ClientThread && !ServerThread && _this == player && CoopSwingDescIs(&damdesc)) {
            CoopSwingHitSound(&damdesc, _this->GetAttribute(NPC_ATR_HITPOINTS));
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        if (LastIgnoredDamDesc == &damdesc) {
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            LastIgnoredDamDesc = NULL;
            return;
        }

        if (IsCoopPaused) {
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        bool IsFinishUnconsciousHitWithOnlySoundFunctionCall = !damdesc.pNpcAttacker && damdesc.bIsDead;
        if (IsFinishUnconsciousHitWithOnlySoundFunctionCall) {
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        if ((ClientThread || CoopWpMirroring()) && damdesc.pNpcAttacker != player) {   // u46: spiegelnder Weltprozess wie ein Client
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        if (ServerThread && PlayerNpcs.count(damdesc.pNpcAttacker)) {
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        if (damdesc.pNpcAttacker == player && damdesc.fDamageTotal == COOP_MAGIC_NUMBER) {
            Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
            return;
        }

        PlayerHit hit;
        hit.hpBefore = CoopDamageHpBefore(&damdesc, _this, LastHpBeforeDamage);
        hit.hpAtSound = _this->GetAttribute(NPC_ATR_HITPOINTS);
        hit.damage = (float)(hit.hpBefore - hit.hpAtSound);
        hit.attacker = damdesc.pNpcAttacker;
        hit.npc = _this;
        hit.isDead = _this->IsDead();
        hit.isUnconscious = _this->IsUnconscious();
        hit.damageMode = damdesc.enuModeDamage;
        hit.dmgTotal = damdesc.fDamageTotal;
        hit.dmgEffective = damdesc.fDamageEffective;
        hit.dmgReal = damdesc.fDamageReal;
        // u278 (P351, Test Othello u273 16.11.: "wenn der Mitspieler einen NPC toetet, ist dieser nicht sofort tot, sondern die
        // Todesanimation kommt, wenn der NPC aufstehen will"): Beim Client stirbt die Kopie eines vom Host gefuehrten NPCs am Todesstoss
        // nicht (seine KI-Zustaende laufen hier nicht). Der Schlag ging als "Schaden 0, bewusstlos" an den Host (Log Client: "HP vorher 1,
        // beim Sound 1, danach 1 -> uebertragen 0 | ... tot 0 bewusstlos 1"), dort schlug RemoteNpc::UpdateAttacks ihn nur erneut k.o.,
        // und er lag, bis er aufstehen wollte. oCNpc_EV_AttackFinish (unten) greift in Othello nicht - der Held schlaegt normal zu. Jetzt:
        // ein Schlag des eigenen Helden mit einer Nahkampfwaffe auf einen NPC, der schon vor dem Schlag bewusstlos war (HP vorher hoechstens
        // 1), ist der Todesstoss - das Paket sagt "tot" wie bei EV_AttackFinish, der Host toetet ihn im Zweig "toedlicher Treffer"
        if (ClientThread && !ServerThread) {   // u291 (P384): K.o.-Zeitpunkt merken
            zCWorld* welt = ogame ? ogame->GetGameWorld() : NULL;
            if (welt != CoopKoSeitWelt) {
                CoopKoSeit.clear();
                CoopKoSeitWelt = welt;
            }
            if (!_this->IsUnconscious() || _this->IsDead())
                CoopKoSeit.erase(_this);
            else if (!CoopKoSeit.count(_this)) {
                if (CoopKoSeit.size() > 200)
                    CoopKoSeit.clear();
                CoopKoSeit[_this] = CurrentMs;
            }
        }
        if (ClientThread && !ServerThread && hit.attacker == player && hit.isUnconscious && !hit.isDead &&
            hit.hpBefore >= 0 && hit.hpBefore <= 1) {
            const int wm = player->GetWeaponMode();
            auto koSeit = CoopKoSeit.find(_this);
            const long long koMs = koSeit != CoopKoSeit.end() ? CurrentMs - koSeit->second : CoopTodesstossAbMs;
            if (wm >= 2 && wm <= 4 && koMs < CoopTodesstossAbMs) {   // u291 (P384): K.o. weniger als 3 s her - normaler K.o.-Treffer, kein Tod
                static CoopDiagBudget verworfenLog = { 0, 0 };
                if (CoopDiagAllow(verworfenLog, 20))
                    OthelloCompatLog("[%lld s, %s] Todesstoss verworfen: %s erst %lld ms bewusstlos (P384)", DiagSeconds(), DiagRole(),
                        _this->GetObjectName().ToChar(), koMs);
            }
            else if (wm >= 2 && wm <= 4) {   // Dolch, Einhand, Zweihand (NPC_WEAPON_DAG/1HS/2HS) - mit Faeusten (1) gibt es keinen Todesstoss
                hit.isDead = true;
                hit.isUnconscious = 0;
                if (hit.damage < 1)
                    hit.damage = 1;
                static CoopDiagBudget todesstossLog = { 0, 0 };
                if (CoopDiagAllow(todesstossLog, 20))
                    OthelloCompatLog("[%lld s, %s] Todesstoss: eigener Held trifft den bewusstlosen %s (Waffenmodus %d) - als Tod an den Host (P351)",
                        DiagSeconds(), DiagRole(), _this->GetObjectName().ToChar(), wm);
            }
        }
        CoopDamageDefer(hit);   // endgueltig gemessen im naechsten Durchlauf (CoopDamage.cpp)

        Ivk_oCNpc_OnDamage_Sound(_this, damdesc);
    }

    void __fastcall oCNpc_EV_AttackFinish(oCNpc*, void*, oCMsgAttack*);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCNpc*, oCMsgAttack*)> Ivk_oCNpc_EV_AttackFinish(0x00751AF0, &oCNpc_EV_AttackFinish);
#else
    CInvoke<void(__thiscall*)(oCNpc*, oCMsgAttack*)> Ivk_oCNpc_EV_AttackFinish(0x006AC180, &oCNpc_EV_AttackFinish);
#endif
    void __fastcall oCNpc_EV_AttackFinish(oCNpc* _this, void* vtable, oCMsgAttack* attack) {
        if (!ClientThread || _this != player) {
            Ivk_oCNpc_EV_AttackFinish(_this, attack);
            return;
        }

        auto model = _this->GetModel();
        auto hitAni = model->GetAniFromAniID(attack->hitAni);

        if (model && hitAni && model->IsAniActive(hitAni)) {
            float progress = model->GetProgressPercent(attack->hitAni);
            if (progress >= 0.5 && attack->target) {
                oCNpc* enemy = zDYNAMIC_CAST<oCNpc>(attack->target);
                if (enemy && enemy->IsUnconscious())
                {
                    PlayerHit hit;
                    hit.damage = 1;
                    hit.attacker = player;
                    hit.npc = enemy;
                    hit.isDead = true;
                    hit.isUnconscious = 0;
                    hit.damageMode = oETypeDamage::oEDamageType_Edge;
                    ReadyToSyncDamages.enqueue(hit);
                }
            }
        }

        Ivk_oCNpc_EV_AttackFinish(_this, attack);
    }

    int __fastcall oCAIHuman_StandActions(oCAIHuman*, void*);
#if ENGINE >= Engine_G2
    CInvoke<int(__thiscall*)(oCAIHuman*)> Ivk_oCAIHuman_StandActions(0x00698EA0, &oCAIHuman_StandActions);
#else
    CInvoke<int(__thiscall*)(oCAIHuman*)> Ivk_oCAIHuman_StandActions(0x00612840, &oCAIHuman_StandActions);
#endif
    int __fastcall oCAIHuman_StandActions(oCAIHuman* _this, void* vtable) {
        // 18.10.2026: nur der Coop-CLIENT braucht das Freiraeumen des anvisierten NPCs (seine NPCs sind Marionetten des Hosts).
        // Bisher lief es auch im Einzelspieler (nur der Host war ausgenommen) und leerte die Warteschlange des Gespraechspartners
        // waehrend des Dialogstarts -> EV_PROCESSINFOS weg, Dialog ohne Zeilen, Held haengt (Dialog-Waechter-Log: Aufrufer
        // GOTHIC1COOP.DLL+0x3C0E4 = dieses ClearEM, Wegelagerer 15x, Cayden 4x in einer Sekunde).
        if (ServerThread || !ClientThread || CoopClientAlone()) {   // u29: ohne Host in der eigenen Welt keine Puppen
            return Ivk_oCAIHuman_StandActions(_this);
        }

        if (_this->npc != player) {
            return Ivk_oCAIHuman_StandActions(_this);
        }

        auto focusedNpc = player->GetFocusNpc();
        if (!focusedNpc) {
            return Ivk_oCAIHuman_StandActions(_this);
        }

        // v72: den selbst gefuehrten NPC (Kampf-Uebergabe) nicht anfassen - seine KI laeuft hier
        if (CoopLeadIsMine(focusedNpc)) {
            return Ivk_oCAIHuman_StandActions(_this);
        }

        if (IsCoopPlayer(focusedNpc->GetObjectName())) {
            return 0;
        }

        if (focusedNpc->IsDead() || focusedNpc->IsUnconscious() || focusedNpc->GetWeaponMode() != NPC_WEAPON_NONE) {
            return Ivk_oCAIHuman_StandActions(_this);
        }

        // v26: spricht ein Mitspieler mit ihm, stehen dessen abgespielte Zeilen in der Warteschlange - nicht leeren
        // (AssessTalk_S im Original lehnt das Ansprechen dann ab).
        if (CoopDialogNpcBusy(focusedNpc)) {
            return Ivk_oCAIHuman_StandActions(_this);
        }

        // Laeuft schon ein Dialog mit genau diesem NPC, nichts loeschen (auch auf dem Client haengt sonst der Dialog).
        {
            oCInformationManager& im = oCInformationManager::GetInformationManager();
            if (im.Npc == focusedNpc && !im.IsDone) {
                return Ivk_oCAIHuman_StandActions(_this);
            }
            // ... ebenso, wenn das Gespraech schon angestossen ist (EV_PROCESSINFOS steht in seiner Warteschlange,
            // der Dialog-Manager hat ihn aber noch nicht uebernommen)
            if (zCEventManager* em = focusedNpc->GetEM(0)) {
                for (int i = 0; i < em->GetNumMessages(); i++) {
                    oCMsgConversation* m = zDYNAMIC_CAST<oCMsgConversation>(em->GetEventMessage(i));
                    if (m && m->subType == oCMsgConversation::EV_PROCESSINFOS) {
                        return Ivk_oCAIHuman_StandActions(_this);
                    }
                }
            }
        }

        auto activeAnims = GetCurrentAni(focusedNpc);
        for (auto ani : activeAnims) {
            focusedNpc->GetModel()->StopAnimation(ani->aniName);
        }

        focusedNpc->GetEM()->KillMessages();
        focusedNpc->ClearEM();

        return Ivk_oCAIHuman_StandActions(_this);
    }

    // u211 (P246, Archolos-Dauerlauf 5, Client: ueber 100-mal "C0000005 bei Gothic2.exe+0x79C10 (Lesen von 0x00000000) | Zustand
    // Updating NPC BLOODFLY_SWAMP_RUNE-... TYPE: 13"): oCMag_Book::GetSpellItem(oCSpell*) vergleicht den ersten Eintrag der
    // Zauberliste, bevor es die Anzahl prueft (G2A 0x00479C00: edx = spells.array, "cmp esi, [edx]", erst danach "inc eax / cmp eax,
    // numInList"). Bei leerer Liste (array NULL) liest es bei 0. Das kam beim Nachspielen der Zauber eines NPCs vor
    // (RemoteNpc::UpdateSpellCasts -> Spell_Invest/Spell_Cast), wenn ein Wirken den Zauber schon aus dem Buch genommen hatte.
    // Leere Liste: NULL, wie die Engine es fuer "nicht gefunden" liefert.
    oCItem* __fastcall oCMag_Book_GetSpellItemBySpell(oCMag_Book*, void*, oCSpell*);
#if ENGINE >= Engine_G2
    CInvoke<oCItem*(__thiscall*)(oCMag_Book*, oCSpell*)> Ivk_oCMag_Book_GetSpellItemBySpell(0x00479C00, &oCMag_Book_GetSpellItemBySpell);
#else
    CInvoke<oCItem*(__thiscall*)(oCMag_Book*, oCSpell*)> Ivk_oCMag_Book_GetSpellItemBySpell(0x00472E40, &oCMag_Book_GetSpellItemBySpell);
#endif
    oCItem* __fastcall oCMag_Book_GetSpellItemBySpell(oCMag_Book* _this, void* vtable, oCSpell* spell) {
        if (!_this || _this->spells.GetNumInList() <= 0) {
            static CoopDiagBudget budget = { 0, 0 };
            if (_this && CoopDiagAllow(budget, 5))
                OthelloCompatLog("[%lld s, %s] Zauberbuch: GetSpellItem bei leerer Zauberliste (Besitzer %s) - NULL statt Lesen bei 0 (P246)",
                    DiagSeconds(), DiagRole(), _this->owner ? ((zCVob*)_this->owner)->GetObjectName().ToChar() : "-");
            return NULL;
        }
        return Ivk_oCMag_Book_GetSpellItemBySpell(_this, spell);
    }

    void __fastcall oCMag_Book_Spell_Cast(oCMag_Book*, void*);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCMag_Book*)> Ivk_oCMag_Book_Spell_Cast(0x004767A0, &oCMag_Book_Spell_Cast);
#else
    CInvoke<void(__thiscall*)(oCMag_Book*)> Ivk_oCMag_Book_Spell_Cast(0x0046FC00, &oCMag_Book_Spell_Cast);
#endif
    // u17 (CoopTeleport.cpp): G2 teleportiert erst beim Wirken - Rahmen um jeden Weg dieses Hakens (in G1 leer)
    void CoopTeleportCastBegin(oCMag_Book* book);
    void CoopTeleportCastEnd();
    struct CoopTeleportCastScope {
        CoopTeleportCastScope(oCMag_Book* b) { CoopTeleportCastBegin(b); }
        ~CoopTeleportCastScope() { CoopTeleportCastEnd(); }
    };

    void __fastcall oCMag_Book_Spell_Cast(oCMag_Book* _this, void* vtable) {
        CoopTeleportCastScope tpScope(_this);
        auto castingNpc = (oCNpc*)_this->owner;

        if (IsCoopPaused) {
            Ivk_oCMag_Book_Spell_Cast(_this);
            return;
        }

        if (!castingNpc) {
            Ivk_oCMag_Book_Spell_Cast(_this);
            return;
        }

        oCMag_Book* book = castingNpc->GetSpellBook();
        if (!book) {
            Ivk_oCMag_Book_Spell_Cast(_this);
            return;
        }

        if (IsCoopPlayer(castingNpc->GetObjectName())) {
            int spellID = book->GetSelectedSpellNr();
            if (spellID >= 0)
            {
                oCItem* item = book->GetSpellItem(spellID);
                if (item)
                {
                    auto itemName = item->GetInstanceName();
                    int insIndex = parser->GetIndex(itemName);
                    if (insIndex > 0) {
                        auto spellItem = CreateCoopItem(insIndex);
                        if (spellItem) {
                            castingNpc->DoPutInInventory(spellItem);
                        }
                    }
                }
            }
        }

        Ivk_oCMag_Book_Spell_Cast(_this);

        SpellCast sc;
        sc.npc = (oCNpc*)_this->owner;
        sc.targetNpc = sc.npc->GetFocusNpc();
        ReadyToSyncSpellCasts.enqueue(sc);
    }

    void __fastcall oCNpc_OpenDeadNpc(oCNpc*, void*);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCNpc*)> Ivk_oCNpc_OpenDeadNpc(0x00762970, &oCNpc_OpenDeadNpc);
#else
    CInvoke<void(__thiscall*)(oCNpc*)> Ivk_oCNpc_OpenDeadNpc(0x006BB890, &oCNpc_OpenDeadNpc);
#endif
    void __fastcall oCNpc_OpenDeadNpc(oCNpc* _this, void* vtable) {
        auto focusNpc = _this->GetFocusNpc();

        if (focusNpc && IsCoopPlayer(focusNpc->GetObjectName())) {
            return;
        }

        Ivk_oCNpc_OpenDeadNpc(_this);
    }

    int __fastcall oCNpc_CanUse(oCNpc*, void*, oCItem*);
#if ENGINE >= Engine_G2
    CInvoke<int(__thiscall*)(oCNpc*, oCItem*)> Ivk_oCNpc_CanUse(0x007319B0, &oCNpc_CanUse);
#else
    CInvoke<int(__thiscall*)(oCNpc*, oCItem*)> Ivk_oCNpc_CanUse(0x0068EF00, &oCNpc_CanUse);
#endif
    int __fastcall oCNpc_CanUse(oCNpc* _this, void* vtable, oCItem* n) {
        if (IsCoopPlayer(_this->GetObjectName())) {
            return true;
        }

        return Ivk_oCNpc_CanUse(_this, n);
    }

    void CoopNbNpcGeht(oCNpc* npc);   // u300 (P418): Mods\ModNewBalance.cpp
    void __fastcall oCWorld_RemoveVob(oCWorld*, void*, zCVob*);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(oCWorld*, zCVob*)> Ivk_oCWorld_RemoveVob(0x007800C0, &oCWorld_RemoveVob);
#else
    CInvoke<void(__thiscall*)(oCWorld*, zCVob*)> Ivk_oCWorld_RemoveVob(0x006D6EF0, &oCWorld_RemoveVob);
#endif
    void __fastcall oCWorld_RemoveVob(oCWorld* _this, void* vtable, zCVob* vob) {
        if (vob && vob->GetCharacterClass() == 2) {
            CoopCamNpcGone((oCNpc*)vob);   // v44: folgt die Kamera dieser Figur - vorher zurueck zum Helden
            CoopNbNpcGeht((oCNpc*)vob);    // u300 (P418)
        }

        if (IsSavingGame) {
            return Ivk_oCWorld_RemoveVob(_this, vob);
        }

        CoopWorldSyncItemLeavesWorld(vob, _ReturnAddress(), "RemoveVob");   // v14: Gegenstand verlaesst die Welt (Aufheben, Quickloot)

        if (vob->GetCharacterClass() == 2) {
            auto npc = (oCNpc*)vob;
            if (npc && !IsCoopPlayer(npc->GetObjectName())) {
                if (NpcToUniqueNameList.count(npc) > 0) {
                    auto uniqueName = NpcToUniqueNameList[npc];
                    // u210 (P244, Archolos-Dauerlauf u208: beim Client verschwanden die toten Hoehlen-Molerats 3 bis 7 s nach dem Tod, der Host
                    // behielt die Leichen und schickte 12 min lang Pakete ins Leere; kein Skript der Mod raeumt Tote weg): wer eine Leiche aus
                    // der Welt nimmt - Name, Abstand, Aufrufer (nicht beim Laden)
                    if (npc->IsDead() && !IsLoadingLevel) {
                        static CoopDiagBudget leicheBudget = { 0, 0 };
                        if (CoopDiagAllow(leicheBudget, 20)) {
                            static char trail[1800];   // nicht auf dem Stapel (CoopStackTrail liest ihn)
                            CoopStackTrail(trail, sizeof(trail), 32);
                            const float d = player ? (npc->GetPositionWorld() - player->GetPositionWorld()).LengthApprox() : -100.f;
                            OthelloCompatLog("[%lld s, %s] Leiche entfernt: %s (%.0f m vom eigenen Helden) - Aufrufer: %s (P244)", DiagSeconds(),
                                DiagRole(), uniqueName.ToChar(), d / 100.f, trail);
                        }
                    }
                    if (BroadcastNpcs.count(uniqueName) > 0) {
                        auto player = BroadcastNpcs[uniqueName];
                        if (player) {
                            player->destroyed = true;
                            BroadcastNpcs.erase(BroadcastNpcs.find(uniqueName));
                        }
                    }
                    if (SyncNpcs.count(uniqueName) > 0) {
                        auto remoteNpc = SyncNpcs[uniqueName];
                        if (remoteNpc) {
                            remoteNpc->destroyed = true;
                            SyncNpcs.erase(SyncNpcs.find(uniqueName));
                        }
                    }

                    UniqueNameToNpcList.erase(uniqueName);
                    NpcToUniqueNameList.erase(npc);
                }
            }
        }

        return Ivk_oCWorld_RemoveVob(_this, vob);
    }

#if ENGINE == Engine_G2A
    // u214 (P252, Engine-Fehler bei skalierten Modellen): Block 4 am 08.11. (u213) - die Messung P251 zeigte beim Client einen
    // KM_LURKER (Archolos) 603,7 m ueber der Lage, die GT im Bild davor gesetzt hatte: Physik aus, Geschwindigkeiten 0, aber "ueber
    // Boden -60369, Fuesse -62313" und "Massstab 1" - die KI hielt seine Fuesse fuer 604 m unter dem Boden und hob ihn per
    // Bodenkorrektur genau darum an (wie zuvor GOBBO_WARRIOR in Archolos, OLDMOLERAT und OLD_BUG in LoA, alle vergroessert).
    // Ursache in zCModel::AdvanceAnis (0x0057CA90): ein Modell weiter als 10 m von der Kamera mit genau einer Ruhe-Animation wird
    // nicht animiert (0x0057CC57: Abstand > 1000, numActiveAnis == 1, flagIdle, nicht das erste Mal -> jmp 0x0057D91D) - am
    // Sprungziel multipliziert die Engine aber bei gesetztem Massstab (modelScaleOn) rootPosLocal (= Lage der Bodenebene in der
    // Animation, aus der KI und Kollisionsobjekt die Fuesse rechnen: Lage - rootPosLocal) noch einmal mit modelScale. Im normalen
    // Durchlauf kommt rootPosLocal frisch aus der Animation, beim Ueberspringen waechst der Wert jedes Bild: bei Massstab 1,2 in gut
    // einer Sekunde aufs Tausendfache. Puppen beim Client spielen oft lange nur die Ruhe-Animation, die der Host schickt, weit weg von
    // der Kamera des Clients. Nur G2A (Gothic 1: EXE gepackt, Ablauf nicht geprueft).
    // u215 (Block 5): u214 stellte rootPosLocal nur in diesem einen Fall wieder her - ein GOBBO_WARRIOR (Massstab 1,15) stand trotzdem
    // dreimal 30 m zu hoch, Bodenebene 36 m statt unter 1 m. Auch im normalen Durchlauf setzt nicht jede Animation die Bodenebene
    // (rootPosLocalSet; das "Sicherheitsnetz" dafuer ist im Engine-Code abgeschaltet, in G2A zwischen 0x0057D902 und 0x0057D91D nichts),
    // multipliziert wird trotzdem. Jetzt allgemein: ist rootPosLocal nach dem Original genau der vorige Wert mal modelScale (je Achse,
    // dieselbe float-Rechnung wie die Engine), hat keine Animation sie gesetzt - dann bleibt der vorige Wert
    static long long CoopRootFixCount = 0;
    void __fastcall zCModel_AdvanceAnis_Coop(zCModel* _this, void* vtable);
    CInvoke<void(__thiscall*)(zCModel*)> Ivk_zCModel_AdvanceAnis_Coop(0x0057CA90, &zCModel_AdvanceAnis_Coop);
    void __fastcall zCModel_AdvanceAnis_Coop(zCModel* _this, void* vtable) {
        if (!_this || !_this->modelScaleOn) {
            Ivk_zCModel_AdvanceAnis_Coop(_this);
            return;
        }
        const zVEC3 pre = _this->rootPosLocal;
        Ivk_zCModel_AdvanceAnis_Coop(_this);
        zVEC3& post = _this->rootPosLocal;
        const zVEC3& s = _this->modelScale;
        bool changed = false;
        for (int i = 0; i < 3; i++) {
            const volatile float want = pre.n[i] * s.n[i];   // volatile: als float runden wie die Engine
            if (fabsf(post.n[i] - want) > 1e-6f * (1.f + fabsf(want)))
                return;   // von einer Animation gesetzt
            if (post.n[i] != pre.n[i])
                changed = true;
        }
        if (!changed)
            return;
        const float grew = post.n[1] - pre.n[1];
        post = pre;
        CoopRootFixCount++;
        if (CoopRootFixCount == 1 || CoopRootFixCount == 1000 || CoopRootFixCount % 1000000 == 0) {
            zCVob* home = _this->homeVob;
            OthelloCompatLog("[%lld s, %s] Modell-Wurzel: skaliertes Modell %s (Massstab %.2f/%.2f/%.2f) ohne neue Bodenebene aus der Animation - "
                "Bodenebene bleibt (y %.0f, die Engine haette %+.1f cm daraufgerechnet), bisher %lld-mal (P252)", DiagSeconds(), DiagRole(),
                home ? home->GetObjectName().ToChar() : "?", s.n[0], s.n[1], s.n[2], pre.n[1], grew, CoopRootFixCount);
        }
    }
#endif

    void __fastcall zCModel_StartAni(zCModel*, void*, zCModelAni*, int);
#if ENGINE >= Engine_G2
    CInvoke<void(__thiscall*)(zCModel*, zCModelAni*, int)> Ivk_zCModel_StartAni(0x0057B0C0, &zCModel_StartAni);
#else
    CInvoke<void(__thiscall*)(zCModel*, zCModelAni*, int)> Ivk_zCModel_StartAni(0x005612F0, &zCModel_StartAni);
#endif
    // u48: Weltprozess - Animationsstarts an der Figur des Mitspielers (Nutzer nach Test u47: "die Animationen des Helden haben in
    // der Zuschaueransicht gefehlt"); Bericht "Figur-Animationen" in CoopWorldProcess.cpp
    struct CoopWpFigAniCount {
        unsigned replay = 0, own = 0, blocked = 0;
        std::string lastBlocked;
    };
    static CoopWpFigAniCount CoopWpFigAni;

    void __fastcall zCModel_StartAni(zCModel* _this, void* vtable, zCModelAni* a, int b) {
        const bool wpFig = CoopWpIsWorld() && _this->homeVob && PlayerNpcs.count((oCNpc*)_this->homeVob);
        if (wpFig) {
            if (b == COOP_MAGIC_NUMBER)
                CoopWpFigAni.replay++;
            else
                CoopWpFigAni.own++;
        }
        if (IsLoadingLevel) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        if (zinput->KeyPressed(KEY_F2) && !WorldEditMode) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        if (IsCoopPaused) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // u48: Weltprozess - laeuft an der Figur gar keine Animation (eben entstanden, schon im Puppen-Modus), ihre eigene
        // Start-Animation zulassen; bis u47 stand sie bis zur naechsten Schleife des Mitspielers (bis 5 s) ohne Animation
        if (wpFig && b != COOP_MAGIC_NUMBER && _this->numActiveAnis == 0) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // u29 (P65): Host in einer anderen Welt - die NPCs hier fuehrt der Client selbst (CoopWorlds.cpp); Animationen von GT
        // (Figuren anderer Clients in dieser Welt) mit der Kennung wie unten ohne sie
        if (ClientThread && !ServerThread && CoopClientAlone()) {
            Ivk_zCModel_StartAni(_this, a, b == COOP_MAGIC_NUMBER ? 0 : b);
            return;
        }

        // u3: ohne Freigabe von CoopCombatLead liefern CoopLeadIsRemote/IsMine false - dann tut der Block nichts
        // v72 (Kampf-Uebergabe, CoopCombatLead.cpp): Host - ein NPC, den ein Client fuehrt, ist Puppe: nur Animationen vom Client,
        // dazu eigene Fall-/Liege-/Todesanimationen (Treffer des Host-Helden). Client - den selbst gefuehrten NPC spielt die eigene
        // Engine wie den Helden.
        if (_this->homeVob && _this->homeVob->GetCharacterClass() == 2) {
            oCNpc* led = (oCNpc*)_this->homeVob;
            if (ServerThread && CoopLeadIsRemote(led)) {
                if (b == COOP_MAGIC_NUMBER)
                    Ivk_zCModel_StartAni(_this, a, 0);
                else if (led->IsDead() || led->IsUnconscious())
                    Ivk_zCModel_StartAni(_this, a, b);
                else
                    CoopDiagAniBlocked(_this->homeVob, a);
                return;
            }
            if (ClientThread && !ServerThread && CoopLeadIsMine(led)) {
                Ivk_zCModel_StartAni(_this, a, b == COOP_MAGIC_NUMBER ? 0 : b);
                return;
            }
        }

        // u46 (P87): der spiegelnde Weltprozess fuehrt die NPCs wie ein Client als Puppen (CoopWorldProcess.cpp)
        const bool puppets = ClientThread || CoopWpMirroring();

        if (puppets && b != COOP_MAGIC_NUMBER && _this->homeVob && IgnoredSyncNpc(_this->homeVob)) {
            Ivk_zCModel_StartAni(_this, a, 0);
            return;
        }

        if (puppets && b == COOP_MAGIC_NUMBER && _this->homeVob && IgnoredSyncNpc(_this->homeVob)) {
            return;
        }

        if (!puppets || _this->homeVob == player) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        if (puppets && b == COOP_MAGIC_NUMBER) {
            Ivk_zCModel_StartAni(_this, a, 0);
            return;
        }

        // v70 (C17): Treffer auf eine Figur, den der Client gerade nachspielt (RemoteNpc::UpdateAttacks) - die Treffer-Reaktion,
        // die Gothics OnDamage_Anim dafuer startet, hier zulassen (vorher blockiert: der Treffer brach nur die laufende Animation ab)
        if (puppets && CoopFigureHitAniNpc && _this->homeVob == CoopFigureHitAniNpc) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // Drehungen des anvisierten NPCs immer zulassen: Bevor ein Dialog die Kamera umschaltet,
        // muss sich der NPC zum Spieler drehen (AI_TurnToNpc); die Engine wartet, bis die Drehung
        // fertig ist. Welche Dreh-Animation gespielt wird, haengt von Waffen-/Laufmodus und Mod ab
        // (T_WALKTURNL, T_RUNTURNR, T_WALKWTURNL, ...), die feste Liste reichte nicht.
        if (!WorldEditMode && player && player->GetFocusNpc() == _this->homeVob && a && a->aniName &&
           (a->aniName == "S_RUN" || a->aniName == "S_WALK" || a->aniName == "T_LOOK" || a->aniName == "T_WALKTURNR" || a->aniName == "T_WALKTURNL" ||
            strstr(a->aniName.ToChar(), "TURN") != NULL))
        {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        if (puppets && _this->homeVob && _this->homeVob->GetCharacterClass() != 2) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // u206 (P240): auch beim Gespraechsbeginn - Aufstehen zum Gespraech (Helpers.cpp CoopTalkStarting)
        if (puppets) {
            const bool talking = IsPlayerTalkingWithNpc(_this->homeVob) || CoopNpcInDialogWithPlayer(_this->homeVob) || CoopSzeneMit(_this->homeVob);   // u308 (P482): auch wer in der eigenen Szene mitspielt
            // u210 (P245): im Gespraechsbeginn nur Aufstehen, Drehen, Stehen (CoopTalkStartAniOk)
            if (talking || (CoopTalkStarting(_this->homeVob) && a && CoopTalkStartAniOk(a->aniName.ToChar()))) {
                if (!talking) {
                    static CoopDiagBudget talkStartBudget = { 0, 0 };
                    if (CoopDiagAllow(talkStartBudget, 30))
                        OthelloCompatLog("[%lld s, %s] Gespraechsbeginn: %s spielt %s selbst (Aufstehen zum Gespraech, P240)",
                            DiagSeconds(), DiagRole(), _this->homeVob->GetObjectName().ToChar(), a ? a->aniName.ToChar() : "?");
                }
                Ivk_zCModel_StartAni(_this, a, b);
                return;
            }
        }

        auto npc = (oCNpc*)_this->homeVob;
        if (puppets && npc && npc->IsDead()) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // v69 (C15): bewusstlos (K.o. hier - eigener Treffer oder vom Host nachgespielt): Fall- und Liegeanimationen laufen hier
        // sofort. Test v68: "wenn man jemanden niederschlaegt, faellt er erst nach 2 Sekunden zu Boden und es sieht seltsam
        // aus" - Log Client: T_STAND_2_WOUNDEDB blockiert (Zustand ZS_UNCONSCIOUS), gefallen ist er erst mit der Animation des
        // Hosts; Gothics oCNpc::CheckUnconscious (0x00692F20, je KI-Durchlauf) erwartet T_STAND_2_WOUNDED[B] am Modell. Die
        // Fall-/Liegeanimationen des Hosts laesst RemoteNpc::UpdateAnimation dann aus (sonst stand er auf und fiel erneut).
        if (puppets && npc && npc->IsUnconscious()) {
            Ivk_zCModel_StartAni(_this, a, b);
            return;
        }

        // TMP: Use the logic to start/stop anim only for NB, it works by just not calling the function in g1/g2
        if (FriendInstanceId.Compare("pc_heromul") && a && a->aniName && (a->aniName == "S_RUN" || a->aniName == "S_FISTRUN")) {
            auto activeBefore = _this->IsAnimationActive(a->aniName);
            Ivk_zCModel_StartAni(_this, a, b);

            if (activeBefore == 0) {
                _this->StopAnimation(a->aniName);
            }
            return;
        }

        if (wpFig) {
            CoopWpFigAni.blocked++;
            CoopWpFigAni.lastBlocked = a ? a->aniName.ToChar() : "?";
        }
        CoopDiagAniBlocked(_this->homeVob, a);   // blockiert: eigene Animation eines NPCs auf dem Client
    }

    // 
    // The body of this hook is copied from SaveErrorDetails because I cannot call SaveErrorDetails here no idea why.
    // TODO: Refactor :)
    // 
    // v101 (A18): Test v100 - "erstmal Game-Freeze am Anfang": Windows-Ereignisprotokoll 20:43:37, GothicMod.exe c0000005 an
    // Adresse 0 (Aufruf ueber einen leeren Zeiger), kein Eintrag in den Coop-Logs. Die Fehlerfenster (GTs Meldung und Gothics
    // "Access Violation") lagen im Vollbild unsichtbar hinter dem Spiel - es sah aus wie ein Haenger. Jetzt schreibt der
    // Absturz-Haken zuerst ins Log (Ausnahme, Stelle als Modul+Versatz, Register, Rueckspruenge vom Stapel) und legt das
    // Spielfenster auf die Taskleiste, damit die Fenster zu sehen sind. Nur Windows-Aufrufe, keine Engine-Stelle.
    static bool CoopCrashIsCode(DWORD a) {
        MEMORY_BASIC_INFORMATION mbi;
        if (a < 0x10000 || !VirtualQuery((LPCVOID)a, &mbi, sizeof(mbi)))
            return false;
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE)
            return false;
        return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
    }

    // Rueckspruenge vom Stapel: Werte, die in Code zeigen und hinter einem call stehen (E8 rel32, FF /2)
    static int CoopCrashScanStack(DWORD esp, DWORD* out, int max) {
        int n = 0;
        __try {
            const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
            DWORD top = (DWORD)tib->StackBase;
            if (esp < (DWORD)tib->StackLimit || esp >= top)
                return 0;
            if (top > esp + 0x4000)
                top = esp + 0x4000;
            for (DWORD p = esp; p + 4 <= top && n < max; p += 4) {
                const DWORD a = *(const DWORD*)p;
                if (!CoopCrashIsCode(a) || !CoopCrashIsCode(a - 7))
                    continue;
                const unsigned char* c = (const unsigned char*)a;
                if (c[-5] == 0xE8 || (c[-6] == 0xFF && (c[-5] & 0x38) == 0x10) || (c[-3] == 0xFF && (c[-2] & 0x38) == 0x10) ||
                    (c[-2] == 0xFF && (c[-1] & 0x38) == 0x10))
                    out[n++] = a;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        return n;
    }

    // u196 (P205): Rueckspruenge in GTs eigene DLL weiter oben auf dem Stapel (bis 128 KB) - zeigt, ob GT den Ablauf gestartet hat
    // (LoA-Absturz beim Laden: die ersten 24 Rueckspruenge lagen alle in zCParser::DoStack). Wie CoopCrashScanStack, nur eigene DLL.
    static int CoopCrashScanOwn(DWORD esp, DWORD* out, int max) {
        HMODULE self = NULL;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&CoopCrashIsCode, &self) || !self)
            return 0;
        int n = 0;
        __try {
            const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
            DWORD top = (DWORD)tib->StackBase;
            if (esp < (DWORD)tib->StackLimit || esp >= top)
                return 0;
            if (top > esp + 0x20000)
                top = esp + 0x20000;
            for (DWORD p = esp; p + 4 <= top && n < max; p += 4) {
                const DWORD a = *(const DWORD*)p;
                HMODULE m = NULL;
                if (!CoopCrashIsCode(a) || !CoopCrashIsCode(a - 7) ||
                    !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) || m != self)
                    continue;
                const unsigned char* c = (const unsigned char*)a;
                if (c[-5] == 0xE8 || (c[-6] == 0xFF && (c[-5] & 0x38) == 0x10) || (c[-3] == 0xFF && (c[-2] & 0x38) == 0x10) ||
                    (c[-2] == 0xFF && (c[-1] & 0x38) == 0x10))
                    out[n++] = a;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        return n;
    }

    static void CoopCrashWhere(DWORD addr, char* out, size_t len) {
        HMODULE m = NULL;
        char path[MAX_PATH] = "";
        if (addr && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &m) &&
            m && GetModuleFileNameA(m, path, MAX_PATH)) {
            const char* file = strrchr(path, '\\');
            _snprintf(out, len, "%s+0x%X", file ? file + 1 : path, addr - (DWORD)m);
        }
        else
            _snprintf(out, len, "0x%08X", addr);
        out[len - 1] = 0;
    }

    // u195 (P199): Skript-Spur im Absturzprotokoll. Ruft ein Skript (Ikarus, LeGo) eine Engine-Funktion auf und die stuerzt ab, stand
    // bisher nur zCParser::DoStack auf dem Stapel (LoA u194: Zugriffsfehler in zCView::InsertBack beim Laden; in LoA rufen es LeGos
    // VIEWPTR_SETTEXTURE und damit Leisten, Fadenkreuz von Gothic Free Aim und LoAs Fokusleiste). Jetzt: die gerade laufende
    // Skriptfunktion (Lesestelle des Parsers) und - geschaetzt - weitere: Werte auf dem Stapel, die in den Skript-Code zeigen. Die
    // Liste Code-Anfang -> Funktion entsteht ausserhalb eines Absturzes (CoopScriptMapPulse aus Game_Init und Game_Loop). Allgemein.
    static std::vector<std::pair<int, int>> CoopScriptMap;   // Code-Anfang, Symbolnummer - sortiert
    static zCParser* CoopScriptMapParser = NULL;
    static int CoopScriptMapCount = -1;

    void CoopScriptMapPulse() {
        if (!parser)
            return;
        const int cnt = parser->symtab.table.GetNum();
        if (parser == CoopScriptMapParser && cnt == CoopScriptMapCount)
            return;
        std::vector<std::pair<int, int>> m;
        m.reserve(cnt / 4 + 16);
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || (s->flags & zPAR_FLAG_EXTERNAL) || !(s->flags & zPAR_FLAG_CONST))
                continue;   // Externals haben keinen Skript-Code, Variablen vom Typ func/instance keinen eigenen
            if (s->type != zPAR_TYPE_FUNC && s->type != zPAR_TYPE_PROTOTYPE && s->type != zPAR_TYPE_INSTANCE)
                continue;
            const int off = s->single_intdata;
            if (off > 0 && off < parser->stack.stacksize)
                m.push_back(std::make_pair(off, i));
        }
        std::sort(m.begin(), m.end());
        CoopScriptMap.swap(m);
        CoopScriptMapParser = parser;
        CoopScriptMapCount = cnt;
    }

    static const char* CoopScriptFuncAt(int off) {   // nur lesen - auch im Absturz
        if (CoopScriptMap.empty() || !CoopScriptMapParser || off < 0)
            return NULL;
        auto it = std::upper_bound(CoopScriptMap.begin(), CoopScriptMap.end(), std::make_pair(off, INT_MAX));
        if (it == CoopScriptMap.begin())
            return NULL;
        --it;
        if (it->second < 0 || it->second >= CoopScriptMapParser->symtab.table.GetNum())
            return NULL;
        zCPar_Symbol* s = CoopScriptMapParser->symtab.table[it->second];
        return s ? s->name.ToChar() : NULL;
    }

    // u196 (P205): ist off der Anfang einer Skriptfunktion? (Ziel eines CALL)
    static bool CoopScriptIsFuncStart(int off) {
        auto it = std::lower_bound(CoopScriptMap.begin(), CoopScriptMap.end(), std::make_pair(off, INT_MIN));
        return it != CoopScriptMap.end() && it->first == off;
    }

    static void CoopScriptTrace(DWORD esp, char* out, size_t len) {
        out[0] = 0;
        __try {
            zCParser* p = CoopScriptMapParser;
            if (!p || p != parser || CoopScriptMap.empty())
                return;
            const DWORD base = (DWORD)p->stack.stack, size = (DWORD)p->stack.stacksize;
            if (!base || !size)
                return;
            const unsigned char* code = (const unsigned char*)base;
            size_t n = 0;
            const DWORD cur = (DWORD)p->stack.stackptr;
            const char* now = cur >= base && cur < base + size ? CoopScriptFuncAt((int)(cur - base)) : NULL;
            n = (size_t)_snprintf(out, len, "Lesestelle %s", now ? now : "-");
            const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
            DWORD top = (DWORD)tib->StackBase;
            if (n >= len || esp < (DWORD)tib->StackLimit || esp >= top)
                return;
            if (top > esp + 0x8000)
                top = esp + 0x8000;
            const char* last = now;
            int count = 0;
            for (DWORD a = esp; a + 4 <= top && count < 14 && n + 2 < len; a += 4) {
                const DWORD v = *(const DWORD*)a;
                // u196 (P205): zCParser::DoStack haelt die Ruecksprungstelle als Abstand im Code (G2A: GetPopPos 0x007A4B10 -> ebx,
                // das verschachtelte DoStack legt ebx auf den Stapel) - also auch Abstaende direkt hinter einem CALL auf einen
                // Funktionsanfang (zPAR_TOK_CALL + 4 Byte Ziel). Bis u195 nur Zeiger in den Code - fanden im LoA-Absturz nichts.
                int off = -1;
                if (v >= base && v < base + size)
                    off = (int)(v - base);
                else if (v >= 5 && v < size && code[v - 5] == zPAR_TOK_CALL && CoopScriptIsFuncStart(*(const int*)(code + v - 4)))
                    off = (int)v;
                if (off < 0)
                    continue;
                const char* nm = CoopScriptFuncAt(off);
                if (!nm || nm == last)
                    continue;
                const int k = _snprintf(out + n, len - n, "%s%s", count ? " <- " : "; Stapel (geschaetzt, neueste zuerst): ", nm);
                if (k < 0)
                    break;
                n += (size_t)k;
                last = nm;
                count++;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        out[len - 1] = 0;
    }

    static void CoopCrashLog(struct _EXCEPTION_POINTERS* ep, const char* title = "ABSTURZ: Ausnahme") {
        if (!ep || !ep->ExceptionRecord || !ep->ContextRecord)
            return;
        const EXCEPTION_RECORD* er = ep->ExceptionRecord;
        const CONTEXT* c = ep->ContextRecord;
        char where[160], access[64] = "";
        CoopCrashWhere(c->Eip, where, sizeof(where));
        if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
            _snprintf(access, sizeof(access), " (%s 0x%08X)", er->ExceptionInformation[0] == 0 ? "Lesen von" :
                (er->ExceptionInformation[0] == 8 ? "Ausfuehren bei" : "Schreiben nach"), (DWORD)er->ExceptionInformation[1]);
        access[sizeof(access) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] %s %08X bei %s%s | Faden %lu | Zustand %s", DiagSeconds(), DiagRole(), title,
            er->ExceptionCode, where, access, GetCurrentThreadId(), PluginState.c_str());
        OthelloCompatLog("  Register: EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESI=%08X EDI=%08X EBP=%08X ESP=%08X", c->Eax, c->Ebx, c->Ecx,
            c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
        DWORD ret[24];
        const int n = CoopCrashScanStack(c->Esp, ret, 24);
        std::string chain;
        for (int i = 0; i < n; i++) {
            char w[160];
            CoopCrashWhere(ret[i], w, sizeof(w));
            chain += i ? " <- " : "";
            chain += w;
        }
        OthelloCompatLog("  Rueckspruenge vom Stapel (neueste zuerst): %s", n ? chain.c_str() : "-");
        DWORD own[12];
        const int no = CoopCrashScanOwn(c->Esp, own, 12);   // u196 (P205)
        if (no) {
            std::string s;
            for (int i = 0; i < no; i++) {
                char w[160];
                CoopCrashWhere(own[i], w, sizeof(w));
                s += i ? " <- " : "";
                s += w;
            }
            OthelloCompatLog("  GT-Rueckspruenge weiter oben (P205): %s", s.c_str());
        }
        if (GetCurrentThreadId() == MainThreadId) {   // u195 (P199): nur der Hauptfaden fuehrt Skripte aus
            char trace[700];
            CoopScriptTrace(c->Esp, trace, sizeof(trace));
            if (trace[0])
                OthelloCompatLog("  Skript (P199): %s", trace);
        }
    }

    // Einmal je Absturz: ins Log, dann das Spielfenster auf die Taskleiste (Fehlerfenster sichtbar)
    static volatile LONG CoopCrashLogged = 0;

    static void CoopCrashReport(struct _EXCEPTION_POINTERS* ep) {
        if (InterlockedExchange(&CoopCrashLogged, 1))
            return;
        CoopCrashLog(ep);
        // wie CoopMenuMouse.cpp; u3: Fenster der Eingabe in G1 und G2A belegt (CoopAddr.h), sonst 0
        HWND gameWnd = hWndApp ? hWndApp
            : (CoopAddr::zCInput_Win32_focusWindow ? *(HWND*)CoopAddr::zCInput_Win32_focusWindow : (HWND)NULL);
        if (gameWnd)
            ShowWindowAsync(gameWnd, SW_MINIMIZE);
    }

    // v101 (A18b): Othello stellt einen eigenen Absturz-Filter (OTHELLO_ABI+0x70810 ueber SetUnhandledExceptionFilter, gesetzt von
    // seinem Ersatz fuer zCExceptionHandler::SetIsActive OTHELLO_ABI+0x70960 und beim Start +0x70B40; er schreibt
    // system\Othello_Crash_Reports.txt und zeigt "== application crashed") und reicht NICHT an Gothics Filter weiter - GTs Haken
    // auf zCExceptionHandler::UnhandledExceptionFilter (0x004BF560) lief unter Othello nie. Jetzt legt sich GT selbst davor (beim
    // Start und in jedem Spiel- und Menuebild, weil Othello seinen Filter bei SetIsActive neu setzt) und reicht danach an den
    // vorigen Filter weiter - Othellos Bericht und Fenster bleiben. Allgemein: ohne Othello ist der vorige Gothics Filter.
    static LPTOP_LEVEL_EXCEPTION_FILTER CoopNextCrashFilter = NULL;
    static volatile LONG CoopCrashFilterDepth = 0;

    static LONG WINAPI CoopTopCrashFilter(struct _EXCEPTION_POINTERS* ep) {
        if (InterlockedIncrement(&CoopCrashFilterDepth) > 1) {   // Absturz im Absturz-Filter oder Kreis - nicht noch einmal
            InterlockedDecrement(&CoopCrashFilterDepth);
            return EXCEPTION_CONTINUE_SEARCH;
        }
        CoopCrashReport(ep);
        LPTOP_LEVEL_EXCEPTION_FILTER next = CoopNextCrashFilter;
        const LONG r = next ? next(ep) : EXCEPTION_CONTINUE_SEARCH;
        InterlockedDecrement(&CoopCrashFilterDepth);
        return r;
    }

    // v105 (A20): Test v104 - der Absturz beim Client (A19) lief an GTs und Othellos Filter vorbei (kein "ABSTURZ:" im Log,
    // Othello_Crash_Reports.txt unveraendert, Windows meldete ihn selbst). Warum, ist offen (im Prozess sind u. a. Steams
    // CSERHelper.dll und gameoverlayrenderer.dll; bei jedem Start meldet Windows ausserdem c0000409 Code 21 aus KERNELBASE -
    // "ungueltige Ausnahme-Kette" - ohne Folgen). Darum jetzt zusaetzlich eine Erfassung vor allen Filtern: ein Vectored Exception
    // Handler (AddVectoredExceptionHandler, als erster; alle 10 s neu vorn, falls sich ein anderer davorlegt) schreibt die ersten
    // drei Zugriffsfehler/ungueltigen Befehle/Divisionen durch 0 je Sitzung (je Stelle einmal) mit Registern und Ruecksprungen ins
    // Log - noch bevor entschieden ist, ob jemand sie abfaengt ("erste Stufe"). Er aendert nichts am Ablauf
    // (EXCEPTION_CONTINUE_SEARCH). Allgemein (Windows).
    static PVOID CoopVehHandle = NULL;
    static volatile LONG CoopVehInside = 0;
    static volatile LONG CoopVehCount = 0;
    static DWORD CoopVehSeen[3] = { 0, 0, 0 };
    static long long CoopVehRenewMs = 0;

    // u205 (P238): Stapelueberlauf im Absturzprotokoll. Archolos stuerzte beim ersten Speichern ab (07.11., 3 von 3; Windows: zweimal
    // ntdll.dll+0x4DF48, einmal GOTHIC2COOP.DLL+0x1F7E5 = "push esi" nach "sub esp, 0x868" im Prolog von CoopLogArchiveOnce - der Stapel war
    // erschoepft, eine Endlos-Rekursion). GTs Erfassung schrieb nichts: den Code 0xC00000FD beachtete der Handler nicht, und auf dem
    // erschoepften Stapel kann er nicht ins Log schreiben (OthelloCompatLog braucht viel Stapel und einen kritischen Abschnitt). Jetzt kopiert
    // der Handler beim ersten Stapelueberlauf nur Register und bis zu 64 KB des Stapels in einen festen Puffer und weckt einen eigenen
    // Schreib-Faden (eigener Stapel), der system\GothicCoopStapel.log schreibt: Code-Zeiger auf dem Stapel, die haeufigsten (die Schleife der
    // Rekursion) und die Skript-Spur (wie P199). Ohne Heap und ohne CRT-Dateien (Heap kann beschaedigt sein). Entwurf des Schreib-Fadens von
    // der Mod-Analyse, gegengelesen und korrigiert. Allgemein (Windows).
    static volatile LONG CoopStackOverflowSeen = 0;
    static HANDLE CoopStackWriterThread = NULL, CoopStackWriterSignal = NULL, CoopStackWriterDone = NULL;
    static DWORD CoopSO_Eip = 0, CoopSO_Esp = 0, CoopSO_Ebp = 0, CoopSO_From = 0, CoopSO_ThreadID = 0, CoopSO_StackLen = 0;
    static BYTE CoopSO_StackBuf[65536];
    static char CoopSO_Path[MAX_PATH] = "";

    static void CoopSoWrite(HANDLE f, const char* fmt, ...) {
        char line[600];
        va_list ap;
        va_start(ap, fmt);
        int n = _vsnprintf(line, sizeof(line) - 1, fmt, ap);
        va_end(ap);
        if (n < 0 || n > (int)sizeof(line) - 1)
            n = (int)sizeof(line) - 1;
        line[n] = 0;
        DWORD w = 0;
        WriteFile(f, line, (DWORD)n, &w, NULL);
    }

    static bool CoopSoIsCode(DWORD v) {
        MEMORY_BASIC_INFORMATION mbi;
        if (v < 0x10000 || VirtualQuery((LPCVOID)v, &mbi, sizeof(mbi)) != sizeof(mbi))
            return false;
        return mbi.State == MEM_COMMIT && mbi.Type == MEM_IMAGE &&
            (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
    }

    // Skript-Spur aus einer Kopie des Stapels (P238 Stapelueberlauf, u213 P250 Haenger): "Skript (neueste zuerst): A <- B", Rueckgabe
    // die Zahl der Funktionen. Ohne Heap
    static int CoopScriptTraceBuf(const BYTE* buf, DWORD len, char* trace, size_t cap) {
        trace[0] = 0;
        zCParser* p = CoopScriptMapParser;
        if (!p || CoopScriptMap.empty() || cap < 32)
            return 0;
        const DWORD base = (DWORD)p->stack.stack, size = (DWORD)p->stack.stacksize;
        const unsigned char* code = (const unsigned char*)base;
        const char* last = NULL;
        int count = 0;
        int n = _snprintf(trace, cap, "Skript (neueste zuerst):");
        for (DWORD i = 0; base && size && i + 4 <= len && count < 40 && n > 0 && n + 2 < (int)cap; i += 4) {
            const DWORD v = *(const DWORD*)(buf + i);
            int off = -1;
            if (v >= base && v < base + size)
                off = (int)(v - base);
            else if (v >= 5 && v < size && code[v - 5] == zPAR_TOK_CALL && CoopScriptIsFuncStart(*(const int*)(code + v - 4)))
                off = (int)v;
            if (off < 0)
                continue;
            const char* nm = CoopScriptFuncAt(off);
            if (!nm || nm == last)
                continue;
            const int k = _snprintf(trace + n, cap - n, "%s%s", count ? " <- " : " ", nm);
            if (k < 0)
                break;
            n += k;
            last = nm;
            count++;
        }
        trace[cap - 1] = 0;
        return count;
    }

    static void CoopSoWriteReport(HANDLE f) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char w[160];
        CoopCrashWhere(CoopSO_Eip, w, sizeof(w));
        CoopSoWrite(f, "[%04d-%02d-%02d %02d:%02d:%02d] Stapelueberlauf (0xC00000FD) - GothicCoop %s | Faden %lu | Eip %s | Esp %08X | Ebp %08X | "
            "kopiert ab %08X: %lu Bytes\r\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, COOP_FASSUNG, CoopSO_ThreadID, w,
            CoopSO_Esp, CoopSO_Ebp, CoopSO_From, CoopSO_StackLen);
        struct SoCount { DWORD addr, count; };
        static SoCount sum[512];
        int nsum = 0, shown = 0;
        CoopSoWrite(f, "Code-Zeiger auf dem Stapel (neueste zuerst, Abstand ab Esp):\r\n");
        for (DWORD i = 0; i + 4 <= CoopSO_StackLen; i += 4) {
            const DWORD v = *(const DWORD*)(CoopSO_StackBuf + i);
            if (!CoopSoIsCode(v))
                continue;
            if (shown++ < 160) {
                CoopCrashWhere(v, w, sizeof(w));
                CoopSoWrite(f, "  +0x%05X  %s\r\n", CoopSO_From - CoopSO_Esp + i, w);
            }
            int j = 0;
            while (j < nsum && sum[j].addr != v)
                j++;
            if (j < nsum)
                sum[j].count++;
            else if (nsum < 512) {
                sum[nsum].addr = v;
                sum[nsum].count = 1;
                nsum++;
            }
        }
        CoopSoWrite(f, "Haeufigste (Schleife der Rekursion):\r\n");
        for (int i = 0; i < nsum && i < 25; i++) {
            int m = i;
            for (int j = i + 1; j < nsum; j++)
                if (sum[j].count > sum[m].count)
                    m = j;
            const SoCount t = sum[i];
            sum[i] = sum[m];
            sum[m] = t;
            CoopCrashWhere(sum[i].addr, w, sizeof(w));
            CoopSoWrite(f, "  %4lu x %s\r\n", sum[i].count, w);
        }
        // Skript-Spur wie P199 (CoopScriptTrace), aber aus der Kopie des Stapels
        if (CoopScriptMapParser && !CoopScriptMap.empty()) {
            char trace[1200];
            const int count = CoopScriptTraceBuf(CoopSO_StackBuf, CoopSO_StackLen, trace, sizeof(trace));
            CoopSoWrite(f, "%s\r\n", count ? trace : "Skript: keine Skriptfunktion auf dem kopierten Stapel");
        }
        CoopSoWrite(f, "\r\n");
    }

    static DWORD WINAPI CoopStackWriterProc(LPVOID) {
        for (;;) {
            if (WaitForSingleObject(CoopStackWriterSignal, INFINITE) != WAIT_OBJECT_0)
                continue;
            HANDLE f = CreateFileA(CoopSO_Path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                __try {
                    CoopSoWriteReport(f);
                }
                __except (EXCEPTION_EXECUTE_HANDLER) {
                    CoopSoWrite(f, "(Lesefehler beim Schreiben des Berichts)\r\n");
                }
                CloseHandle(f);
            }
            SetEvent(CoopStackWriterDone);
        }
#pragma warning(suppress: 4702)   // nie erreicht - der Faden laeuft bis zum Ende des Prozesses
        return 0;
    }

    static void CoopStackWriterStart() {
        if (CoopStackWriterThread)
            return;
        strncpy(CoopSO_Path, CoopSystemFile("GothicCoopStapel.log").c_str(), sizeof(CoopSO_Path) - 1);   // jetzt - nach dem Absturz ohne Heap
        CoopSO_Path[sizeof(CoopSO_Path) - 1] = 0;
        CoopStackWriterSignal = CreateEventA(NULL, FALSE, FALSE, NULL);
        CoopStackWriterDone = CreateEventA(NULL, FALSE, FALSE, NULL);
        if (CoopStackWriterSignal && CoopStackWriterDone)
            CoopStackWriterThread = CreateThread(NULL, 256 * 1024, &CoopStackWriterProc, NULL, 0, NULL);
        if (!CoopStackWriterThread) {
            if (CoopStackWriterSignal)
                CloseHandle(CoopStackWriterSignal);
            if (CoopStackWriterDone)
                CloseHandle(CoopStackWriterDone);
            CoopStackWriterSignal = CoopStackWriterDone = NULL;
        }
    }

    static LONG CALLBACK CoopFirstChanceHandler(struct _EXCEPTION_POINTERS* ep) {
        if (!ep || !ep->ExceptionRecord || !ep->ContextRecord)
            return EXCEPTION_CONTINUE_SEARCH;
        const DWORD code = ep->ExceptionRecord->ExceptionCode;
        // u205 (P238): Stapelueberlauf - im Handler nur Register und Stapel kopieren, schreiben tut der eigene Faden (oben)
        if (code == EXCEPTION_STACK_OVERFLOW) {
            if (InterlockedExchange(&CoopStackOverflowSeen, 1) == 0) {
                const CONTEXT* c = ep->ContextRecord;
                CoopSO_Eip = c->Eip;
                CoopSO_Esp = c->Esp;
                CoopSO_Ebp = c->Ebp;
                CoopSO_ThreadID = GetCurrentThreadId();
                const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
                const DWORD lim = (DWORD)tib->StackLimit, top = (DWORD)tib->StackBase;
                const DWORD from = c->Esp < lim ? lim : c->Esp;   // unter StackLimit ist nichts belegt
                DWORD n = from < top ? top - from : 0;
                if (n > sizeof(CoopSO_StackBuf))
                    n = sizeof(CoopSO_StackBuf);
                if (n)
                    memcpy(CoopSO_StackBuf, (const void*)from, n);
                CoopSO_From = from;
                CoopSO_StackLen = n;
                if (CoopStackWriterSignal && CoopStackWriterDone) {
                    SetEvent(CoopStackWriterSignal);
                    WaitForSingleObject(CoopStackWriterDone, 8000);
                }
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }
        if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_INT_DIVIDE_BY_ZERO &&
            code != EXCEPTION_PRIV_INSTRUCTION)
            return EXCEPTION_CONTINUE_SEARCH;
        if (CoopStackOverflowSeen && GetCurrentThreadId() == CoopSO_ThreadID)
            return EXCEPTION_CONTINUE_SEARCH;   // u205 (P238): in diesem Faden ist kein Stapel mehr fuer das Log
        if (CoopVehCount >= 3)
            return EXCEPTION_CONTINUE_SEARCH;
        if (InterlockedIncrement(&CoopVehInside) > 1) {   // Ausnahme beim Schreiben (Stapel lesen) - nicht noch einmal
            InterlockedDecrement(&CoopVehInside);
            return EXCEPTION_CONTINUE_SEARCH;
        }
        const DWORD eip = ep->ContextRecord->Eip;
        bool seen = false;
        for (int i = 0; i < 3; i++)
            if (CoopVehSeen[i] == eip)
                seen = true;
        if (!seen) {
            const LONG n = InterlockedIncrement(&CoopVehCount) - 1;
            if (n >= 0 && n < 3) {
                CoopVehSeen[n] = eip;
                CoopCrashLog(ep, "Ausnahme (erste Stufe - faengt sie niemand ab, ist es der Absturz):");
            }
        }
        InterlockedDecrement(&CoopVehInside);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    static void CoopVehPulse() {
        const long long now = GetCurrentMs();
        if (CoopVehHandle && now - CoopVehRenewMs < 10000)
            return;
        CoopVehRenewMs = now;
        CoopStackWriterStart();   // u205 (P238): Schreib-Faden fuer einen Stapelueberlauf (einmal)
        PVOID h = AddVectoredExceptionHandler(1, &CoopFirstChanceHandler);
        if (CoopVehHandle)
            RemoveVectoredExceptionHandler(CoopVehHandle);
        else if (h)
            OthelloCompatLog("Absturz-Erfassung: Vectored Exception Handler gesetzt (erste Stufe, max. 3 Stellen je Sitzung)");
        CoopVehHandle = h;
    }

    // u213 (P250): Haenger-Diagnose. LoA-Block 3 am 08.11. (u212): der Host stand beim Weltwechsel Goldmine -> Hauptwelt mitten im
    // Laden still (nach "Zuschau-Fenster aus (Laden)", vor dem Ladeende) - 240 s ohne Logzeile, sein Netzfaden lief weiter (beim Client
    // Ping 1 ms, die Sicherung des Hosts kam nie an), der Laeufer beendete ihn ohne eine Spur, wo der Hauptfaden stand. Jetzt zaehlt
    // jedes Spiel- und Menuebild (CoopCrashFilterPulse) einen Herzschlag; ein eigener Faden schaut alle 5 s nach: steht der Hauptfaden
    // 90 s, haelt er ihn kurz an, kopiert Register und Stapel in feste Puffer (kein Heap, solange er steht - wie P238), laesst ihn
    // weiterlaufen und schreibt system\GothicCoopStapel.log (Stelle, Rueckspruenge, Skript-Spur, Lesestelle des Parsers, Zustand) -
    // nach 150 und 210 s noch einmal (Schleife oder Warten an derselben Stelle?), beim ersten Mal auch eine Zeile ins Coop-Log. Laeuft
    // der Hauptfaden wieder, meldet er die Dauer selbst (auch lange Videos oder Ladebildschirme landen so im Log). Nur Diagnose.
    // Allgemein (Windows).
    static HANDLE CoopHangThread = NULL, CoopHangMain = NULL;
    static bool CoopHangTried = false;
    static DWORD CoopHangStackTop = 0, CoopHangMainTid = 0;
    static volatile LONG CoopHangBeat = 0;
    static volatile LONG CoopHangReportedS = 0;   // > 0: dieser Stillstand wurde gemeldet (Sekunden beim letzten Bericht)
    static CONTEXT CoopHangCtx;
    static BYTE CoopHangStackBuf[65536];
    static DWORD CoopHangLen = 0;
    static char CoopHangState[96] = "";
    static char CoopHangPath[MAX_PATH] = "";
    static int CoopHangParserPos = -1;   // Lesestelle des Parsers (Abstand im Code) beim Anhalten

    // Hauptfaden anhalten, Register und Stapel kopieren, weiterlaufen lassen - dazwischen nur Kopien (kein Heap, kein Log)
    static bool CoopHangCapture() {
        if (!CoopHangMain || SuspendThread(CoopHangMain) == (DWORD)-1)
            return false;
        bool ok = false;
        ZeroMemory(&CoopHangCtx, sizeof(CoopHangCtx));
        CoopHangCtx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        CoopHangLen = 0;
        CoopHangState[0] = 0;
        CoopHangParserPos = -1;
        if (GetThreadContext(CoopHangMain, &CoopHangCtx)) {
            ok = true;
            const DWORD from = CoopHangCtx.Esp, top = CoopHangStackTop;
            DWORD n = from < top ? top - from : 0;
            if (n > sizeof(CoopHangStackBuf))
                n = sizeof(CoopHangStackBuf);
            __try {
                memcpy(CoopHangStackBuf, (const void*)from, n);
                CoopHangLen = n;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                CoopHangLen = 0;
            }
            __try {
                strncpy(CoopHangState, PluginState.c_str(), sizeof(CoopHangState) - 1);
                CoopHangState[sizeof(CoopHangState) - 1] = 0;
                zCParser* p = parser;
                if (p && p->stack.stack) {
                    const DWORD base = (DWORD)p->stack.stack, cur = (DWORD)p->stack.stackptr;
                    if (cur >= base && cur < base + (DWORD)p->stack.stacksize)
                        CoopHangParserPos = (int)(cur - base);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                CoopHangState[0] = 0;
            }
        }
        ResumeThread(CoopHangMain);
        return ok;
    }

    static bool CoopHangIsRet(DWORD a) {   // Code direkt hinter einem call (wie CoopCrashScanStack)
        if (!CoopCrashIsCode(a) || !CoopCrashIsCode(a - 7))
            return false;
        __try {
            const unsigned char* c = (const unsigned char*)a;
            return c[-5] == 0xE8 || (c[-6] == 0xFF && (c[-5] & 0x38) == 0x10) || (c[-3] == 0xFF && (c[-2] & 0x38) == 0x10) ||
                (c[-2] == 0xFF && (c[-1] & 0x38) == 0x10);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static void CoopHangWriteReport(HANDLE f, DWORD stalledS, int nr) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char w[160];
        CoopCrashWhere(CoopHangCtx.Eip, w, sizeof(w));
        CoopSoWrite(f, "[%04d-%02d-%02d %02d:%02d:%02d] Haenger (P250) - GothicCoop %s | Hauptfaden %lu steht seit %lu s (Bericht %d von 3) | %s |"
            " Zustand %s | Eip %s\r\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, COOP_FASSUNG, CoopHangMainTid, stalledS, nr,
            IsLoadingLevel ? "beim Laden" : (IsSavingGame ? "beim Speichern" : "im Spiel oder Menue"), CoopHangState[0] ? CoopHangState : "-", w);
        const CONTEXT& c = CoopHangCtx;
        CoopSoWrite(f, "  Register: EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESI=%08X EDI=%08X EBP=%08X ESP=%08X\r\n", c.Eax, c.Ebx, c.Ecx, c.Edx,
            c.Esi, c.Edi, c.Ebp, c.Esp);
        CoopSoWrite(f, "  Rueckspruenge auf dem Stapel (neueste zuerst, Abstand ab Esp; %lu Bytes kopiert):\r\n", CoopHangLen);
        int shown = 0;
        for (DWORD i = 0; i + 4 <= CoopHangLen && shown < 60; i += 4) {
            const DWORD v = *(const DWORD*)(CoopHangStackBuf + i);
            if (!CoopHangIsRet(v))
                continue;
            CoopCrashWhere(v, w, sizeof(w));
            CoopSoWrite(f, "    +0x%05X  %s\r\n", i, w);
            shown++;
        }
        if (!shown)
            CoopSoWrite(f, "    (keine)\r\n");
        const char* now = CoopHangParserPos >= 0 ? CoopScriptFuncAt(CoopHangParserPos) : NULL;
        CoopSoWrite(f, "  Lesestelle des Parsers: %s\r\n", now ? now : "-");
        char trace[1200];
        const int count = CoopScriptTraceBuf(CoopHangStackBuf, CoopHangLen, trace, sizeof(trace));
        CoopSoWrite(f, "  %s\r\n\r\n", count ? trace : "Skript: keine Skriptfunktion auf dem kopierten Stapel");
    }

    static void CoopHangWriteSafe(HANDLE f, DWORD stalledS, int nr) {
        __try {
            CoopHangWriteReport(f, stalledS, nr);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            CoopSoWrite(f, "(Lesefehler beim Schreiben des Haenger-Berichts)\r\n\r\n");
        }
    }

    static DWORD WINAPI CoopHangWatchProc(LPVOID) {
        LONG lastBeat = CoopHangBeat;
        DWORD lastChange = GetTickCount();
        int reports = 0;
        for (;;) {
            Sleep(5000);
            const LONG beat = CoopHangBeat;
            const DWORD now = GetTickCount();
            if (beat != lastBeat) {
                lastBeat = beat;
                lastChange = now;
                reports = 0;
                continue;
            }
            const DWORD stalled = now - lastChange;
            if (reports >= 3 || stalled < 90000u + 60000u * (DWORD)reports)
                continue;
            reports++;
            if (!CoopHangCapture())
                continue;
            InterlockedExchange(&CoopHangReportedS, (LONG)(stalled / 1000));
            HANDLE f = CreateFileA(CoopHangPath, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                CoopHangWriteSafe(f, stalled / 1000, reports);
                CloseHandle(f);
            }
            if (reports == 1) {   // eine Zeile ins Coop-Log (nach dem eigenen Bericht - haelt der Hauptfaden die Log-Sperre, wartet nur dieser Faden)
                char w[160];
                CoopCrashWhere(CoopHangCtx.Eip, w, sizeof(w));
                OthelloCompatLog("[%lld s, %s] Haenger-Diagnose: Hauptfaden steht seit %lu s (%s, Zustand %s) bei %s - Stapel in system\\GothicCoopStapel.log"
                    " (P250)", DiagSeconds(), DiagRole(), stalled / 1000, IsLoadingLevel ? "beim Laden" : "Video, Ladebild oder Haenger",
                    CoopHangState[0] ? CoopHangState : "-", w);
            }
        }
#pragma warning(suppress: 4702)   // nie erreicht - der Faden laeuft bis zum Ende des Prozesses
        return 0;
    }

    static void CoopHangPulse() {   // Hauptfaden, jedes Spiel- und Menuebild
        InterlockedIncrement(&CoopHangBeat);
        if (!CoopHangTried) {
            CoopHangTried = true;
            CoopHangMainTid = GetCurrentThreadId();
            const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
            CoopHangStackTop = (DWORD)tib->StackBase;
            strncpy(CoopHangPath, CoopSystemFile("GothicCoopStapel.log").c_str(), sizeof(CoopHangPath) - 1);
            CoopHangPath[sizeof(CoopHangPath) - 1] = 0;
            CoopHangMain = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, CoopHangMainTid);
            if (CoopHangMain)
                CoopHangThread = CreateThread(NULL, 128 * 1024, &CoopHangWatchProc, NULL, 0, NULL);
            OthelloCompatLog("Haenger-Diagnose: Waechter %s (Hauptfaden %lu, Bericht nach 90 s Stillstand in system\\GothicCoopStapel.log, P250)",
                CoopHangThread ? "laeuft" : "nicht gestartet", CoopHangMainTid);
        }
        const LONG rep = InterlockedExchange(&CoopHangReportedS, 0);
        if (rep > 0)
            OthelloCompatLog("[%lld s, %s] Haenger-Diagnose: Hauptfaden laeuft wieder (stand mindestens %ld s, Stapel in system\\GothicCoopStapel.log) (P250)",
                DiagSeconds(), DiagRole(), rep);
    }

    void CoopCrashFilterPulse() {
        CoopHangPulse();   // u213 (P250)
        CoopVehPulse();
        LPTOP_LEVEL_EXCEPTION_FILTER cur = SetUnhandledExceptionFilter(&CoopTopCrashFilter);
        if (cur == &CoopTopCrashFilter || cur == CoopNextCrashFilter)
            return;
        CoopNextCrashFilter = cur;
        static int logged = 0;
        if (logged++ < 10) {
            char w[160];
            CoopCrashWhere((DWORD)cur, w, sizeof(w));
            OthelloCompatLog("Absturz-Filter: GT liegt vorn, danach %s", cur ? w : "kein weiterer (Windows)");
        }
    }

    // u28 (allgemein, Upstream-Fehler): Gothics Filter ist "static long __stdcall UnhandledExceptionFilter(_EXCEPTION_POINTERS*)"
    // (G1 0x004BF560, G2A 0x004C88C0). Der Haken war cdecl/void - er raeumte das Argument nicht ab und gab keinen Wert zurueck;
    // der Aufruf aus CoopTopCrashFilter (next(ep), stdcall) lief danach mit verschobenem Stapel weiter. Jetzt stdcall mit Rueckgabe
    // des Originals.
    static LONG __stdcall zCExceptionHandlerUnhandledExceptionFilter(struct _EXCEPTION_POINTERS*);
#if ENGINE >= Engine_G2
    CInvoke<LONG(__stdcall*)(struct _EXCEPTION_POINTERS*)> Ivk_zCExceptionHandlerUnhandledExceptionFilter(0x004C88C0, &zCExceptionHandlerUnhandledExceptionFilter);
#else
    CInvoke<LONG(__stdcall*)(struct _EXCEPTION_POINTERS*)> Ivk_zCExceptionHandlerUnhandledExceptionFilter(0x004BF560, &zCExceptionHandlerUnhandledExceptionFilter);
#endif
    LONG __stdcall zCExceptionHandlerUnhandledExceptionFilter(struct _EXCEPTION_POINTERS* pointers) {
        TrackLastExecutedFunctions = false;
        CoopCrashReport(pointers);   // v101 (A18): zuerst ins Log, Fenster minimieren (einmal - auch aus CoopTopCrashFilter)

        HANDLE process;
        process = GetCurrentProcess();
        DWORD64 dllBase = (DWORD64)GetModuleHandleA("GothicCoop.dll");
        std::vector<std::string> lastMethodCalls;
        std::vector<std::string> lastCoreMethodCalls;

        for (int i = 1; i <= LastExecutedFunctionAddressesMaxLimit; i++) {
            int currentFuncIndex = LastExecutedFunctionAddressesIndex + i;
            if (currentFuncIndex > LastExecutedFunctionAddressesMaxLimit - 1) {
                currentFuncIndex = LastExecutedFunctionAddressesMaxLimit - (i + LastExecutedFunctionAddressesIndex);
                if (currentFuncIndex < 0) {
                    currentFuncIndex = -currentFuncIndex;
                }
            }

            DWORD64 dwDisplacement = 0;
            DWORD64 dwAddress = (DWORD64)(LastExecutedFunctionAddresses[currentFuncIndex]);

            char buffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR)];
            PSYMBOL_INFO pSymbol = (PSYMBOL_INFO)buffer;
            pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            pSymbol->MaxNameLen = MAX_SYM_NAME;

            if (SymFromAddr(process, dwAddress, &dwDisplacement, pSymbol))
            {
                if (i >= LastExecutedFunctionAddressesMaxLimit - 11 && i != LastExecutedFunctionAddressesMaxLimit) {
                    lastMethodCalls.push_back(pSymbol->Name);
                }

                auto symbolName = std::string(pSymbol->Name);
                if (symbolName.rfind("Gothic_", 0) == 0 && i != LastExecutedFunctionAddressesMaxLimit) {
                    lastCoreMethodCalls.push_back(symbolName);
                }
            }
            else
            {
                auto log = string::Combine("GothicCoop.dll+%i\n", dwAddress - dllBase).ToChar();
                if (i >= LastExecutedFunctionAddressesMaxLimit - 11 && i != LastExecutedFunctionAddressesMaxLimit) {
                    lastMethodCalls.push_back(log);
                }
            }
        }

        // v97 (A12): wie A1 in Debugger.cpp - unter Othello bleibt die Liste leer, end() - 10 war dann ein ungueltiger Zeiger und
        // der Absturz-Haken stuerzte selbst ab, bevor er die Meldung zeigen konnte. Upstream: Gothic-Workshop a05c6b6.
        const size_t coreCallCount = lastCoreMethodCalls.size() < 10 ? lastCoreMethodCalls.size() : 10;
        std::vector<std::string> last10CoreMethodCalls(lastCoreMethodCalls.end() - coreCallCount, lastCoreMethodCalls.end());
        std::string errorMessage = "[" + CoopVersionName() + ", " + CoopBuildStamp() + "] Fehler:\n";   // v58: Fassung statt COOP_VERSION
        std::string errorLog = "";

        if (PluginState.compare("") != 0) {
            errorMessage += "State:\n";
            errorMessage += PluginState;
            errorMessage += "\n";
        }

        errorMessage += "Packages:\n";
        for (auto data : lastProcessedPackages) {
            errorMessage += data;
            errorMessage += "\n";
        }

        errorMessage += "Calls:\n";
        for (const auto& piece : lastMethodCalls) {
            errorMessage += piece;
            errorMessage += "\n";
        }

        errorMessage += "Core calls:\n";
        for (const auto& piece : last10CoreMethodCalls) {
            errorMessage += piece;
            errorMessage += "\n";
        }

        Message::Error(errorMessage.c_str());
        return Ivk_zCExceptionHandlerUnhandledExceptionFilter(pointers);
    }

    int __fastcall oCNpc_DoTakeVob(oCNpc*, void*, zCVob*);
#if ENGINE >= Engine_G2
    CInvoke<int(__thiscall*)(oCNpc*, zCVob*)> Ivk_oCNpc_DoTakeVob(0x007449C0, &oCNpc_DoTakeVob);
#else
    CInvoke<int(__thiscall*)(oCNpc*, zCVob*)> Ivk_oCNpc_DoTakeVob(0x006A0D10, &oCNpc_DoTakeVob);
#endif
    int __fastcall oCNpc_DoTakeVob(oCNpc* _this, void* vtable, zCVob* vob) {
        if (Myself && _this && _this->IsAPlayer() && vob)
        {
            if (oCItem* item = zDYNAMIC_CAST<oCItem>(vob))
            {
                if (item->GetObjectName().HasWord("RX_DROPPED_ITEM_"))
                {
                    Myself->pItemTaken = zfactory->CreateItem(item->GetInstance());
                    Myself->pItemTaken->flags = item->flags;
                    Myself->pItemTaken->amount = item->amount;
                    Myself->pItemTaken->SetObjectName(item->GetObjectName());
                    Myself->pItemTakenPos = item->GetPositionWorld();
                    Myself->SyncOnTakeItem();
                }
            }
        }

        // Gegenstaende aus der Welt meldet seit v14 CoopWorldSync (RemoveVob -> Inventar), wegunabhaengig.
        return Ivk_oCNpc_DoTakeVob(_this, vob);
    }

    // u186 (P188): Aufheben ueber die Befehlsliste - oCMsgManipulate::targetVob haelt keinen Verweis, wie bei EV_UseItemToState (P142).
    // Testlauf Gothic 1 (Client, 03.11. 21:43): Zugriffsfehler in oCNpc::EV_TakeVob +0x118, Aufruf ueber eine leere vtable-Stelle - der
    // Gegenstand der Nachricht war schon frei. Gothic 2 NotR faengt das selbst ab (EV_TakeVob "TakeVob Crash-Hack", try/catch), Gothic 1
    // nicht. Jetzt prueft GT den Zeiger vorher (CoopMsgVobCheck, Helpers.cpp) und loescht ihn; ohne Gegenstand spielt die Engine nur das
    // Buecken und beendet die Nachricht. Pruefsignal: "Absturzschutz: EV_TakeVob an ... - Gegenstand ... der Nachricht ist schon frei".
    // Allgemein G1/G2.
    int __fastcall oCNpc_EV_TakeVob_Coop(oCNpc* _this, void* vtable, oCMsgManipulate* msg);
    CInvoke<int(__thiscall*)(oCNpc*, oCMsgManipulate*)> Ivk_oCNpc_EV_TakeVob_Coop(CoopAddr::oCNpc_EV_TakeVob, &oCNpc_EV_TakeVob_Coop,
        COOP_IVK(HooksExt));
    int __fastcall oCNpc_EV_TakeVob_Coop(oCNpc* _this, void* vtable, oCMsgManipulate* msg) {
        CoopMsgVobCheck(_this, msg, "EV_TakeVob");
        return Ivk_oCNpc_EV_TakeVob_Coop(_this, msg);
    }

    bool CoopIstTeleportRune(oCItem* it);        // u272 (P338): CoopTeleport.cpp
    void CoopTeleportRuneZurueck(oCItem* rune);

    int __fastcall oCNpc_DoDropVob(oCNpc*, void*, zCVob*);
#if ENGINE >= Engine_G2
    CInvoke<int(__thiscall*)(oCNpc*, zCVob*)> Ivk_oCNpc_DoDropVob(0x00744DD0, &oCNpc_DoDropVob);
#else
    CInvoke<int(__thiscall*)(oCNpc*, zCVob*)> Ivk_oCNpc_DoDropVob(0x006A10F0, &oCNpc_DoDropVob);
#endif
    int __fastcall oCNpc_DoDropVob(oCNpc* _this, void* vtable, zCVob* vob) {
        // u88 (P112): geloeschter Gegenstand (Dauerlauf u87: Host hing im Fenster "An Assertion Failed") - ausgelassen, Slot frei
        if (vob && !CoopSlotVobAlive(_this, vob, "DoDropVob"))
            return FALSE;
        // u90 (P114): eigener Verweis waehrend DoDropVob - ein Gegenstand mit zu niedrigem Zaehler starb sonst mitten darin
        // (Dauerlauf u87/u88: AddVob an einem geloeschten Objekt -> Fenster "An Assertion Failed"); Freigabe nur, wenn danach noch
        // jemand haelt (Helpers.cpp)
        CoopDropHold(_this, vob, "DoDropVob");
        // u272 (P338): die Coop-Rune des eigenen Helden faellt nicht - zurueck ins Inventar, der Partner sieht nichts fallen
        if (vob && _this == player && CoopIstTeleportRune(vob->CastTo<oCItem>())) {
            oCItem* rune = vob->CastTo<oCItem>();
            WorldSyncApplying++;
            const int r = Ivk_oCNpc_DoDropVob(_this, vob);
            WorldSyncApplying--;
            CoopDropRelease(_this, vob, "DoDropVob");
            CoopTeleportRuneZurueck(rune);
            return r;
        }
        if (Myself && _this && _this->IsAPlayer() && vob && (!_this->IsDead() && !_this->IsUnconscious()))
        {
            if (auto pItem = vob->CastTo<oCItem>())
            {
                int randVal = GetRandVal(0, 2e9);
                pItem->SetObjectName("RX_DROPPED_ITEM_" + Z randVal);
                Myself->pItemDropped = pItem;
                Myself->itemDropReady = true;
                Myself->SyncOnDropItem();

                const int r = Ivk_oCNpc_DoDropVob(_this, vob);
                CoopVobPartsLearn(vob);   // u89
                CoopDropRelease(_this, vob, "DoDropVob");
                return r;
            }
        }

        auto dropResult = Ivk_oCNpc_DoDropVob(_this, vob);
        CoopVobPartsLearn(vob);   // u89 (P113): die neue Fall-AI (oCAIVobMove) gilt als bekannt

        if (_this && vob && IsCoopPlayer(_this->GetObjectName())) {
            if (auto pItem = vob->CastTo<oCItem>())
            {
                if (!pItem->GetObjectName().StartWith("RX_DROPPED_ITEM_")) {
                    pItem->RemoveVobFromWorld();
                }
            }
        }
        else if (dropResult)
            CoopNpcDropNote(_this, vob, "fallen gelassen");   // u156 (P161): NPC - Host meldet, Abbild beim Client weg (CoopWorldSync.cpp)

        CoopDropRelease(_this, vob, "DoDropVob");
        return dropResult;
    }

    // u307 (P478, Testlauf b392 in New Balance: der Host stuerzte zweimal beim Laden ab, Stapel voll mit 49.831 Ebenen aus ~zCVob und
    // ~oCAIVobMove): ein fallender Gegenstand und seine Fall-AI halten sich gegenseitig. Nimmt die Welt ihn heraus, gibt zCVob::SetAI(NULL)
    // die AI frei, und ihr Destruktor gibt den Gegenstand frei. Fehlt diesem ein Verweis (wer ihn zu oft freigibt, ist offen, siehe P114),
    // loescht ihn die AI mitten darin; sein Destruktor gibt die AI noch einmal frei (callback_ai steht noch) und so fort. Haelt ihn nur noch
    // die AI, laesst sie ihn jetzt los, ohne ihn freizugeben: die Welt gibt ihn danach selbst frei. Die Zeile nennt den Gegenstand und wer
    // ihn fallen liess. Allgemein (G1/G2)
    int CoopFallAiRettungen = 0;   // Testlauf
    void __fastcall oCAIVobMove_Dtor_Coop(oCAIVobMove* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCAIVobMove*)> Ivk_oCAIVobMove_Dtor_Coop(CoopAddr::oCAIVobMove_Dtor, &oCAIVobMove_Dtor_Coop, COOP_IVK(HooksExt));
    void __fastcall oCAIVobMove_Dtor_Coop(oCAIVobMove* _this, void* vtable) {
        zCVob* v = _this->vob;
        if (v && v->callback_ai == _this && v->refCtr <= 1) {
            CoopFallAiRettungen++;
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 20)) {
                const zVEC3 p = v->GetPositionWorld();
                OthelloCompatLog("[%lld s, %s] Absturzschutz: %s (%p) faellt noch und hat nur Zaehler %d, sonst haelt ihn niemand - von %s, Welt %s, "
                    "bei %.0f/%.0f/%.0f - die Fall-AI laesst ihn los, ohne ihn zu loeschen (P478)", DiagSeconds(), DiagRole(), CoopVobLabel(v).c_str(),
                    (void*)v, v->refCtr, _this->owner ? CoopVobLabel(_this->owner).c_str() : "-", v->GetHomeWorld() ? "ja" : "nein", p[0], p[1], p[2]);
            }
            _this->vob = NULL;
        }
        Ivk_oCAIVobMove_Dtor_Coop(_this);
    }
}