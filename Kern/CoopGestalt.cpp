// u301 (NB26): verwandelter Held - der Mitspieler sieht das Tier, und dessen Treffer zaehlen (docs\COOP-FIXES.md, P424)

namespace GOTHIC_ENGINE {

    // Eine Verwandlung (Spruchrolle, Rune, in New Balance der Druide) legt einen neuen oCNpc an und macht ihn zum player; der Held liegt so lange
    // ausserhalb der Welt. Myself zeigte weiter auf ihn: Beim Mitspieler blieb der Mensch stehen, und Treffer des Tiers waren nicht die des Helden.
    // Jetzt folgt Myself dem player, INIT_NPC nennt die Instanz des Tiers, und der Mitspieler legt seine Figur daraus neu an
    // (RemoteNpc::GestaltWechseln). Allgemein (G1/G2)
    static oCNpc* GestaltHeld = NULL;   // der Held nach dem letzten Laden - nur zum Vergleichen

    void CoopGestaltGeladen() {   // LoadEnd (Plugin.cpp)
        GestaltHeld = player;
    }

    // Der Held selbst, solange er verwandelt ist: kein NPC der Welt (BuildGlobalNpcList, Helpers.cpp)
    bool CoopGestaltVerborgen(oCNpc* npc) {
        return npc && npc == GestaltHeld && npc != player;
    }

    // Instanz des Tiers fuer INIT_NPC, leer = der Held selbst. Bei der Gedankenkontrolle steht der Held weiter in der Welt
    std::string CoopGestaltName() {
        if (!player || !GestaltHeld || player == GestaltHeld || player->HasBodyStateModifier(BS_MOD_CONTROLLED))
            return std::string();
        return std::string(player->GetInstanceName().ToChar());
    }

    // Nummer der Instanz auf diesem PC; 0 = gibt es hier nicht oder ist keine Figur
    int CoopGestaltInstanz(const std::string& name) {
        if (name.empty() || name.size() > 60 || !parser)
            return 0;
        const int i = parser->GetIndex(zSTRING(name.c_str()));
        zCPar_Symbol* s = i > 0 ? parser->GetSymbol(i) : NULL;
        if (!s || s->type != zPAR_TYPE_INSTANCE)
            return 0;
        const int klasse = parser->GetIndex(zSTRING("C_NPC"));
        zCPar_Symbol* p = s->parent;
        for (int n = 0; p && n < 8; n++, p = p->parent)
            if (parser->GetIndex(p->name) == klasse)
                return i;
        return 0;
    }

    // Zauber, die den Helden verwandeln (SPL_TRF* der Skripte). Die Engine macht das Tier ohne Rueckfrage zum player (oCSpell::CastSpecificSpell,
    // G2A 0x00486B6A) - auch wenn hier nur die Figur des Mitspielers seinen Zauber nachspielt (RemoteNpc::UpdateSpellCasts)
    bool CoopGestaltZauber(int id) {
        static std::set<int> zauber;
        static bool gelesen = false;
        if (!gelesen && parser && parser->symtab.table.GetNum() > 0) {
            gelesen = true;
            for (int i = 0; i < parser->symtab.table.GetNum(); i++) {
                zCPar_Symbol* s = parser->symtab.table[i];
                if (!s || s->type != zPAR_TYPE_INT || s->ele != 1 || strncmp(s->name.ToChar(), "SPL_TRF", 7) != 0)
                    continue;
                int nr = 0;
                s->GetValue(nr, 0);
                if (nr > 0)
                    zauber.insert(nr);
            }
            OthelloCompatLog("Verwandlung: %d Zauber der Skripte verwandeln den Helden (P424)", (int)zauber.size());
        }
        return zauber.count(id) != 0;
    }

    // u304 (P458): den eigenen Helden zurueckverwandeln, ehe der Coop ihn in eine andere Welt mitnimmt. Das Original beendet den Zauber am Uebergang
    // (oCTriggerChangeLevel::TriggerTarget, G2A 0x0043BEB0, G1 0x00438417) und wechselt erst bei der naechsten Beruehrung; der Coop ruft den Weltwechsel
    // ohne Uebergang auf. Das Tier kam so in die neue Welt, der Held blieb in der alten und wurde mit ihr geloescht - beim Zurueckverwandeln griff
    // die Engine ins Leere. saveNpc traegt nur ein Zauber, der den Helden ersetzt (Verwandlung, Gedankenkontrolle). true = der Held ist er selbst
    bool CoopGestaltEnden(const char* wofuer) {
        if (!player)
            return false;
        const std::string tier = player->GetInstanceName().ToChar();
        bool beendet = false;
        for (int nr = 1; nr < 300 && !beendet; nr++) {
            oCSpell* z = player->IsSpellActive(nr);
            if (z && z->saveNpc) {
                z->EndTimedEffect();
                beendet = true;
            }
        }
        const bool selbst = !CoopHeroSwapped() && CoopGestaltName().empty();
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 10))
            OthelloCompatLog("[%lld s, %s] Verwandlung: %s vor dem %s %s (P458)", DiagSeconds(), DiagRole(), tier.c_str(), wofuer,
                selbst ? "zurueckverwandelt" : beendet ? "beendet, der Held ist noch nicht er selbst" : "laesst sich nicht beenden");
        return selbst;
    }

    void CoopGestaltPulse() {   // Plugin.cpp, vor Myself->Pulse. Myself->npc kann ein geloeschtes Tier sein: hier nur vergleichen
        if (!Myself || !player || IsLoadingLevel || Myself->npc == player || player->HasBodyStateModifier(BS_MOD_CONTROLLED))
            return;
        Myself->npc = player;
        Myself->KoerperNeu();   // u306 (P469)
        Myself->Reinit();
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20)) {
            const std::string tier = CoopGestaltName();
            OthelloCompatLog("[%lld s, %s] Verwandlung: eigener Held ist jetzt %s (P424)", DiagSeconds(), DiagRole(),
                tier.empty() ? "wieder er selbst" : tier.c_str());
        }
    }

} // namespace GOTHIC_ENGINE
