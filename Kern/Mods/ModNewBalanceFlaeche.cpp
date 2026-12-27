// u301 (NB24): New Balance - Flaechenangriffe der Bosse treffen beide Helden (docs\COOP-FIXES.md, P422)

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A
    // Feuer- und Blutregen, Erdbeben, Brennen: Die Skripte kennen nur HERO, und der Kampfzustand eines Bosses (ZS_MM_ATTACK_LOOP, AI_BRAIN_DRAGON_*)
    // laeuft nur auf dem PC, der ihn rechnet. Dort faellt der Angriff an seinem Effekt auf (Wld_PlayEffect vom Boss auf den Helden, ohne Schaden). Die
    // anderen PCs loesen ihn dann am eigenen Helden aus, mit dessen Schutz. Eis- und Sumpfdrache fehlen in der Tabelle: Ihr Angriff kommt aus AI_ONTICK_*
    // und laeuft schon auf beiden PCs. Helfer, Heilung und Bewegungen des Bosses bleiben beim rechnenden PC
    struct CoopNbFlaeche {
        const char* kennung;      // Symbol mit dem Wert von AIVAR[43], NULL = nur die Instanz zaehlt
        const char* instanz;      // NULL = jede
        const char* effekte[2];   // vom Boss auf den Helden, am ersten wird der Angriff erkannt
        bool brennt;              // VOB_MAGICBURN am Helden
        bool drohung;             // SPELLFX_FEAR_* am Boss
        int grund, schutz;        // Schaden = grund - eigener Schutz; grund 0: Abstand + 1000 - Schutz, bei vollem Schutz 1000
        bool fluch;               // RX_ApplyCurse und RX_ApplyWeakness
        int mana, ausdauer;       // Prozent, Teiler von ATR_STAMINA; 0 = nein
        int dot[4];               // RX_ApplyDotDamage wie im Skript: 3., 4. und 6. Wert, der letzte: 1 = DAM_MAGIC statt DAM_FIRE
    };

    static const CoopNbFlaeche CoopNbFlaechen[] = {
        { "ID_DRAGON_FIRE", NULL, { "SPELLFX_FIRERAIN_RAIN", NULL }, true, true, 1200, 3, false, -20, 6, { 3, 400, 800, 0 } },
        { "ID_DRAGON_ROCK", NULL, { "SPELLFX_FIRERAIN_RAIN", NULL }, true, true, 1000, 3, false, 0, 0, { 2, 400, 1000, 1 } },
        { "ID_DRAGON_RED", NULL, { "SPELLFX_FIRERAIN_RAIN", NULL }, false, true, 1400, 3, false, 0, 0, { 4, 500, 1000, 0 } },
        { "ID_DRAGON_BLACK", "SMAUG_INT", { "SPELLFX_BLOODRAIN_RAIN", "SPELLFX_DARKRED_SCREENBLEND" }, false, true, 1500, 5, true, 0, 0, { 3, 500, 1000, 0 } },
        { "ID_DRAGON_BLACK", NULL, { "SPELLFX_BLOODRAIN_RAIN", "SPELLFX_DARKRED_SCREENBLEND" }, false, true, 1800, 5, true, 0, 0, { 3, 500, 1000, 0 } },
        { NULL, "DEMON_CHAOS", { "SPELLFX_SKULL_COLLIDEFX", "SPELLFX_UNDEAD_SCREENBLEND" }, false, true, 0, 5, true, 0, 0, { 0, 0, 0, 0 } },
        { "ID_ICEAVATAR", NULL, { "SPELLFX_THUNDERSTORM_RAIN", NULL }, false, false, 450, 5, false, 0, 0, { 0, 0, 0, 0 } },
        { "ID_FIREAVATAR", NULL, { "SPELLFX_FIRERAIN_RAIN", NULL }, false, false, 450, 3, false, 0, 0, { 0, 0, 0, 0 } },
    };
    static const int CoopNbFlaechenZahl = sizeof(CoopNbFlaechen) / sizeof(CoopNbFlaechen[0]);

    static CoopParserExternal2 OrigWldPlayEffect = NULL;
    static bool CoopNbFlaecheSpielt = false;   // dieser PC loest gerade einen gemeldeten Angriff aus
    static int CoopNbFlaecheGemeldet = 0;      // Zahl der eigenen Meldungen (Bossprobe)

    static int CoopNbFlaecheFall(oCNpc* boss, const char* effekt) {   // effekt NULL = jeder
        for (int i = 0; i < CoopNbFlaechenZahl; i++) {
            const CoopNbFlaeche& f = CoopNbFlaechen[i];
            if (effekt && _stricmp(f.effekte[0], effekt))
                continue;
            if (f.kennung && (boss->aiscriptvars[43] <= 0 || boss->aiscriptvars[43] != CoopNbWert(f.kennung)))
                continue;
            if (f.instanz && boss->GetInstance() != parser->GetIndex(zSTRING(f.instanz)))
                continue;
            return i;
        }
        return -1;
    }

    // Startet ein Skript gerade den Flaechenangriff eines Bosses? Liest die Parameter von Wld_PlayEffect(effekt, von, ziel, stufe, schaden, art, geschoss),
    // ohne sie zu verbrauchen: Texte und Zahlen belegen zwei Plaetze (Wert, Art), Instanzen einen (Symbolnummer), der letzte liegt oben (wie ForwardLies)
    static int CoopNbFlaecheErkennen(oCNpc*& boss) {
        if (CoopNbFlaecheSpielt || CoopSpellReplayDepth > 0 || IsLoadingLevel || (!ServerThread && !ClientThread) || !CoopNbActive() ||
            !parser || zCParser::GetParser() != parser)
            return -1;
        const int sp = parser->datastack.sptr;
        if (sp < 12 || sp > (int)(sizeof(parser->datastack.stack) / sizeof(parser->datastack.stack[0])))
            return -1;
        const int* p = (const int*)parser->datastack.stack + sp - 12;
        const char* effekt = p[1] == 0x41 && p[0] ? ((zSTRING*)p[0])->ToChar() : NULL;
        bool bekannt = false;
        for (const CoopNbFlaeche& f : CoopNbFlaechen)
            bekannt = bekannt || (effekt && !_stricmp(f.effekte[0], effekt));
        if (!bekannt || CoopNbCallbackForeign())
            return -1;
        const int schaden = p[7] == 0x41 && p[6] ? *(const int*)p[6] : p[6];
        zCPar_Symbol* v = p[2] > 0 ? parser->GetSymbol(p[2]) : NULL;
        zCPar_Symbol* z = p[3] > 0 ? parser->GetSymbol(p[3]) : NULL;
        if (schaden || !v || !z || v->type != zPAR_TYPE_INSTANCE || z->type != zPAR_TYPE_INSTANCE || !v->offset || !z->offset)
            return -1;
        boss = zDYNAMIC_CAST<oCNpc>((zCVob*)v->offset);
        oCNpc* ziel = zDYNAMIC_CAST<oCNpc>((zCVob*)z->offset);
        if (!boss || !ziel || boss == player || PlayerNpcs.count(boss) || (ziel != player && !PlayerNpcs.count(ziel)))
            return -1;
        return CoopNbFlaecheFall(boss, effekt);
    }

    static void CoopNbFlaecheMelden(oCNpc* boss, int fall) {
        static long long zuletzt[CoopNbFlaechenZahl] = { 0 };
        auto nm = NpcToUniqueNameList.find(boss);
        const long long jetzt = GetCurrentMs();
        if (nm == NpcToUniqueNameList.end() || nm->second.IsEmpty() || jetzt < zuletzt[fall] + 3000)
            return;
        zuletzt[fall] = jetzt;
        CoopNbFlaecheGemeldet++;
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "flaeche";
        j["ziel"] = nm->second.ToChar();
        j["fall"] = fall;
        ReadyToSendJsons.enqueue(j);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: Flaechenangriff von %s (Fall %d) an die anderen PCs gemeldet (P422)", DiagSeconds(), DiagRole(),
                nm->second.ToChar(), fall);
    }

    static int __cdecl CoopExtWldPlayEffect() {
        oCNpc* boss = NULL;
        const int fall = CoopNbFlaecheErkennen(boss);   // zuerst: das Original verbraucht die Parameter
        const int r = OrigWldPlayEffect ? OrigWldPlayEffect() : 0;
        if (fall >= 0)
            CoopNbFlaecheMelden(boss, fall);
        return r;
    }

    // u301 (NB27): Geschosse der Bosse (WLD_PLAYEFFECT_VEC, ein Befehl der Mod mit denselben Werten wie Wld_PlayEffect) entstehen nur auf dem PC, der den
    // Boss rechnet. Dort treffen sie auch die Figur des Mitspielers, den Schaden bekommt er ueber den Trefferweg - gesehen hat er sie nicht. Jetzt zeigt
    // sein PC dasselbe Geschoss ohne Schaden (docs\COOP-FIXES.md, P425)
    static CoopParserExternal2 OrigWldPlayEffectVec = NULL;
    static bool CoopNbGeschossSpielt = false;   // dieser PC zeigt gerade ein gemeldetes Geschoss
    static std::map<oCNpc*, long long> CoopNbGeschossVon;   // Quelle -> wann hier zuletzt ein Geschoss von ihr gezeigt wurde (nur zum Vergleich)

    static std::string CoopNbFigurName(oCNpc* npc) {
        if (!npc)
            return std::string();
        if (npc == player)
            return std::string(MyselfId.ToChar());
        auto f = PlayerNpcs.find(npc);
        if (f != PlayerNpcs.end())
            return std::string(f->second.ToChar());
        auto n = NpcToUniqueNameList.find(npc);
        return n != NpcToUniqueNameList.end() ? std::string(n->second.ToChar()) : std::string();
    }

    static oCNpc* CoopNbFigur(const std::string& name) {
        if (name == MyselfId.ToChar())
            return player;
        const string s(name.c_str());
        auto f = PlayerNameToNpc.find(s);
        if (f != PlayerNameToNpc.end())
            return f->second;
        auto n = UniqueNameToNpcList.find(s);
        return n != UniqueNameToNpcList.end() ? n->second : NULL;
    }

    static oCNpc* CoopNbStapelNpc(int symbol) {
        zCPar_Symbol* s = symbol > 0 ? parser->GetSymbol(symbol) : NULL;
        return s && s->type == zPAR_TYPE_INSTANCE && s->offset ? zDYNAMIC_CAST<oCNpc>((zCVob*)s->offset) : NULL;
    }

    static int __cdecl CoopExtWldPlayEffectVec() {
        std::string effekt, quelle, ziel;
        int stufe = 0;
        if (!CoopNbGeschossSpielt && !CoopNbFlaecheSpielt && CoopSpellReplayDepth == 0 && !IsLoadingLevel && (ServerThread || ClientThread) &&
            CoopNbActive() && parser && zCParser::GetParser() == parser && !CoopNbCallbackForeign()) {
            const int sp = parser->datastack.sptr;
            if (sp >= 12 && sp <= (int)(sizeof(parser->datastack.stack) / sizeof(parser->datastack.stack[0]))) {
                const int* p = (const int*)parser->datastack.stack + sp - 12;   // Aufbau wie in CoopNbFlaecheErkennen
                effekt = p[1] == 0x41 && p[0] ? ((zSTRING*)p[0])->ToChar() : "";
                quelle = CoopNbFigurName(CoopNbStapelNpc(p[2]));
                ziel = CoopNbFigurName(CoopNbStapelNpc(p[3]));
                stufe = p[5] == 0x41 && p[4] ? *(const int*)p[4] : p[4];
            }
        }
        const int r = OrigWldPlayEffectVec ? OrigWldPlayEffectVec() : 0;
        if (effekt.empty() || quelle.empty() || ziel.empty())
            return r;
        static long long fensterMs = 0;
        static int imFenster = 0;
        const long long jetzt = GetCurrentMs();
        if (jetzt > fensterMs + 1000) {
            fensterMs = jetzt;
            imFenster = 0;
        }
        if (++imFenster > 15)   // je Sekunde
            return r;
        json j;
        j["type"] = SYNC_NB;
        j["id"] = MyselfId.ToChar();
        j["op"] = "geschoss";
        j["e"] = effekt;
        j["q"] = quelle;
        j["z"] = ziel;
        j["s"] = stufe;
        ReadyToSendJsons.enqueue(j);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: Geschoss %s von %s auf %s gemeldet (P425)", DiagSeconds(), DiagRole(), effekt.c_str(),
                quelle.c_str(), ziel.c_str());
        return r;
    }

    void CoopNbFlaecheInstall() {   // aus CoopNbWeltGeladen
        if (!parser)
            return;
        HostEvInstallOne("WLD_PLAYEFFECT", OrigWldPlayEffect, &CoopExtWldPlayEffect);
        HostEvInstallOne("WLD_PLAYEFFECT_VEC", OrigWldPlayEffectVec, &CoopExtWldPlayEffectVec);   // u301 (NB27)
    }

    // External rufen wie ein Skript: ein Text (NULL = keiner), zwei NPCs (ueber OTHER und VICTIM, danach zurueck), Zahlen
    static void CoopNbExtern(const char* name, const char* text, oCNpc* a, oCNpc* b, const int* zahlen, int n) {
        zCPar_Symbol* e = parser->GetSymbol(zSTRING(name));
        const int oi = parser->GetIndex(zSTRING("OTHER")), vi = parser->GetIndex(zSTRING("VICTIM"));
        zCPar_Symbol* o = oi > 0 ? parser->GetSymbol(oi) : NULL;
        zCPar_Symbol* v = vi > 0 ? parser->GetSymbol(vi) : NULL;
        if (!e || !o || !v || e->type != zPAR_TYPE_FUNC || !(e->flags & zPAR_FLAG_EXTERNAL) || !e->single_intdata || zCParser::GetParser() != parser)
            return;
        void* altO = (void*)o->offset;
        void* altV = (void*)v->offset;
        const int sp = parser->datastack.sptr;
        zSTRING t(text ? text : "");
        parser->SetInstance(oi, a);
        parser->SetInstance(vi, b);
        if (text)
            DialogPushString(&t);
        parser->datastack.Push(oi);
        parser->datastack.Push(vi);
        for (int i = 0; i < n; i++)
            DialogPushInt(zahlen[i]);
        ((CoopParserExternal2)e->single_intdata)();
        parser->datastack.sptr = sp;
        parser->SetInstance(oi, altO);
        parser->SetInstance(vi, altV);
    }

    static void CoopNbEffekt(const char* name, oCNpc* von, oCNpc* ziel) {   // wie Wld_PlayEffect(name, von, ziel, 0, 0, 0, FALSE)
        const int z[4] = { 0, 0, 0, 0 };
        CoopNbExtern("WLD_PLAYEFFECT", name, von, ziel, z, 4);
    }

    static void CoopNbSkript(const char* name, int wert) {   // Skriptfunktion mit hoechstens einer Zahl
        const int i = parser->GetIndex(zSTRING(name));
        if (i > 0)
            parser->CallFunc(i, wert);
    }

    // Haken auf oCNpc::OnDamage (Hooks.cpp): Trifft hier ein Geschoss, das dieser PC nur zeigt? Es hat weder Schaden noch Schadensart und ist kein
    // Zauber, und den Angreifer rechnet ein anderer PC. Es bleibt ohne Folgen: kein Zucken, keine Meldung an den Getroffenen, keine Rueckrufe der Mod
    bool CoopNbGeschossNurGezeigt(const oCNpc::oSDamageDescriptor& d) {
        oCNpc* a = d.pNpcAttacker;
        if (!a || !d.pFXHit || d.fDamageTotal > 0.f || d.enuModeDamage || (int)d.nSpellID > 0 || CoopNbGeschossVon.empty())
            return false;
        auto g = CoopNbGeschossVon.find(a);
        if (g == CoopNbGeschossVon.end() || GetCurrentMs() > g->second + 15000 || (ServerThread ? !CoopLeadIsRemote(a) : CoopLeadIsMine(a)))
            return false;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10))
            OthelloCompatLog("[%lld s, %s] New Balance: ein nur gezeigtes Geschoss von %s trifft hier ohne Folgen (P425)", DiagSeconds(), DiagRole(),
                a->GetObjectName().ToChar());
        return true;
    }

    static void CoopNbGeschossEmpfangen(const json& e, const std::string& id) {   // u301 (NB27)
        if (!e.contains("e") || !e["e"].is_string() || !e.contains("q") || !e["q"].is_string() || !e.contains("z") || !e["z"].is_string() ||
            !e.contains("s") || !e["s"].is_number_integer() || !player || !parser || IsLoadingLevel || !CoopPlayerInMyWorld(id))
            return;
        const std::string effekt = e["e"].get<std::string>(), q = e["q"].get<std::string>(), z = e["z"].get<std::string>();
        if (effekt.size() > 60 || _strnicmp(effekt.c_str(), "SPELLFX_", 8))
            return;
        oCNpc* quelle = CoopNbFigur(q);
        oCNpc* ziel = CoopNbFigur(z);
        const bool da = quelle && ziel && quelle->GetHomeWorld() && ziel->GetHomeWorld();
        const float abstand = da ? quelle->GetDistanceToVob(*player) : 0.f;
        if (da && abstand <= 8000.f) {
            const int zahlen[4] = { e["s"].get<int>(), 0, 0, 1 };   // Stufe, Schaden, Schadensart, Geschoss
            if (CoopNbGeschossVon.size() > 64)
                CoopNbGeschossVon.clear();
            CoopNbGeschossVon[quelle] = GetCurrentMs();
            CoopNbGeschossSpielt = true;
            CoopNbExtern("WLD_PLAYEFFECT_VEC", effekt.c_str(), quelle, ziel, zahlen, 4);
            CoopNbGeschossSpielt = false;
        }
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: Geschoss %s von %s auf %s: %s (P425)", DiagSeconds(), DiagRole(), effekt.c_str(), q.c_str(),
                z.c_str(), !da ? "hier nicht da" : abstand > 8000.f ? "zu weit weg" : "gezeigt");
    }

    void CoopNbFlaecheEmpfangen(const json& e, const std::string& id) {   // SYNC_NB (PacketProcessor.cpp)
        if (!CoopNbActive() || CoopWpIsWorld() || !e.contains("op") || !e["op"].is_string())
            return;
        if (e["op"].get<std::string>() == "geschoss")
            CoopNbGeschossEmpfangen(e, id);   // u301 (NB27)
        if (e["op"].get<std::string>() != "flaeche")
            return;
        if (!e.contains("ziel") || !e["ziel"].is_string() || !e.contains("fall") || !e["fall"].is_number_integer() || !CoopPlayerInMyWorld(id))
            return;
        const int fall = e["fall"].get<int>();
        if (fall < 0 || fall >= CoopNbFlaechenZahl || !player || !parser || IsLoadingLevel)
            return;
        const CoopNbFlaeche& f = CoopNbFlaechen[fall];
        const std::string ziel = e["ziel"].get<std::string>();
        auto it = UniqueNameToNpcList.find(string(ziel.c_str()));
        oCNpc* boss = it != UniqueNameToNpcList.end() ? it->second : NULL;
        const float abstand = boss ? boss->GetDistanceToVob(*player) : 0.f;
        const char* nein = !boss || boss->IsDead() ? "der Boss ist hier nicht da oder tot"
            : player->IsDead() || CoopLiegtEigen() ? "der eigene Held liegt am Boden"
            : !oCInformationManager::GetInformationManager().HasFinished() ? "der eigene Held ist im Gespraech"
            : abstand > 3000.f ? "der eigene Held ist zu weit weg" : NULL;
        int schaden = 0;
        if (!nein) {
            CoopNbFlaecheSpielt = true;
            if (f.drohung)
                for (const char* n : { "SPELLFX_FEAR_WINGS", "SPELLFX_FEAR_WINGS2", "SPELLFX_FEAR_GROUND" })
                    CoopNbEffekt(n, boss, boss);
            for (const char* n : f.effekte)
                if (n)
                    CoopNbEffekt(n, boss, player);
            CoopNbEffekt("FX_EarthQuake", player, player);
            if (f.brennt)
                CoopNbEffekt("VOB_MAGICBURN", player, player);
            if (f.fluch) {
                CoopNbSkript("RX_APPLYWEAKNESS", 0);
                CoopNbSkript("RX_APPLYCURSE", 0);
            }
            if (f.dot[0]) {
                const int z[5] = { f.dot[0], f.dot[1], CoopNbWert(f.dot[3] ? "DAM_MAGIC" : "DAM_FIRE"), f.dot[2], 0 };
                CoopNbExtern("RX_APPLYDOTDAMAGE", NULL, player, boss, z, 5);
            }
            if (f.mana)
                CoopNbSkript("RX_RESTOREMANAPERCENT", f.mana);
            if (f.ausdauer)
                CoopNbSkript("RX_RESTORESTAMINA", -CoopNbWert("ATR_STAMINA") / f.ausdauer);
            const int schutz = player->protection[f.schutz], grund = f.grund ? f.grund : (int)abstand + 1000;
            schaden = schutz < grund ? grund - schutz : f.grund ? 0 : 1000;
            const int z[2] = { NPC_ATR_HITPOINTS, -schaden };
            if (schaden > 0)
                CoopCallNpcExternal("NPC_CHANGEATTRIBUTE", player, NULL, z, 2);
            CoopNbFlaecheSpielt = false;
        }
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] New Balance: Flaechenangriff von %s (Fall %d): %s, Abstand %.0f m, direkter Schaden %d (P422)", DiagSeconds(),
                DiagRole(), ziel.c_str(), fall, nein ? nein : "trifft auch den eigenen Helden", abstand / 100.f, schaden);
    }

    // Bossprobe (Coop-Test): die Zaehler so stellen, dass das Skript des Bosses den Angriff bei der naechsten Gelegenheit selbst macht - je Boss einmal
    void CoopNbFlaecheProbe(oCNpc* boss) {
        static oCNpc* welcher = NULL;   // nur zum Vergleich
        static int vorher = 0;
        if (boss != welcher) {
            welcher = boss;
            vorher = CoopNbFlaecheGemeldet;
        }
        if (!boss || CoopNbFlaecheGemeldet != vorher || CoopNbFlaecheFall(boss, NULL) < 0)
            return;
        boss->aiscriptvars[95] = 100;
        for (const char* n : { "CHAOSAOETICK", "ICEAVATARTICKAOE", "FIREAVATARTICKAOE" })
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING(n)))
                s->SetValue(50, 0);
    }

#else
    // u301 (NB24): New Balance ist eine Mod von Gothic 2
    void CoopNbFlaecheEmpfangen(const json&, const std::string&) {}
    bool CoopNbGeschossNurGezeigt(const oCNpc::oSDamageDescriptor&) { return false; }   // u301 (NB27)
#endif

} // namespace GOTHIC_ENGINE
