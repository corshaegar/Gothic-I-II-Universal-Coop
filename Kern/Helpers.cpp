namespace GOTHIC_ENGINE {
    void CoopLog(std::string l)
    {
        CoopLogArchiveOnce();   // v35
        std::ofstream CoopLog(GothicCoopLogPath, std::ios_base::app | std::ios_base::out);
        CoopLog << l;
    }

    void ChatLog(string text, zCOLOR color = zCOLOR(255, 255, 255, 255)) {
        GameChat->AddLine(text, color);
    };

    int GetFreePlayerId() {
        LastFreePlayerId += 1;
        return LastFreePlayerId;
    }

    bool IsCoopPlayer(std::string name) {
        string cStringName = name.c_str();
        return cStringName == "HOST" || cStringName.StartWith("FRIEND_");
    }

    bool IsCoopPlayer(string name) {
        return name == "HOST" || name.StartWith("FRIEND_");
    }

    // u149 (P152, Testlauf b118, Gothic 1, ITARSCROLLTRFMEATBUG): Verwandelt oder fremdgesteuert ist player das neue Wesen, der Held liegt ausserhalb der Welt (oCSpell::saveNpc). Das Spiel speichert dann nicht
    // (CGameManager::MenuEnabled, G2A 0x0042AAF0, dieselben drei Bits), GTs eigene Wege kannten das nicht
    bool CoopHeroSwapped() {
        return player && (player->HasBodyStateModifier(BS_MOD_TRANSFORMED) || player->HasBodyStateModifier(BS_MOD_CONTROLLED) || player->HasBodyStateModifier(BS_MOD_CONTROLLING));
    }

    void CoopItemVtableLearn(oCItem* it);   // u299 (NB17): weiter unten

    oCItem* CreateCoopItem(int insIndex) {
        oCItem* it = zfactory->CreateItem(insIndex);
        CoopItemVtableLearn(it);   // u299 (NB17): die Klasse, die diese Fabrik anlegt
        return it;
    }

    // --- u88 (P112): ungueltige Vobs in NPC-Slots (Haende, Waffen, Ruestung) ---------------------------------------------
    // Dauerlauf u87: der Host hing 14:10 in Gothics Fenster "An Assertion Failed" (refCtr<=0 - "tried to delete zCObject with
    // refCtr greater than 0", zObject.cpp 131): oCNpc::DoDropVob (ueber GTs Haken, Hooks.cpp) -> oCAIVobMove::Init ->
    // zCWorld::AddVob -> AddVobAsChild; dort landete der virtuelle Aufruf am Gegenstand (SetCollDetDyn) im Destruktor eines
    // oCCSPlayer - der Gegenstand war schon geloescht, sein Speicher neu belegt. Dasselbe Muster bei den Client-Abstuerzen u83
    // (oCNpc::UpdateSlots) und u84 (oCNpc::HasTorch aus oCAIHuman::ChangeCamModeBySituation, prueft jedes Bild die Haende des
    // eigenen Helden). Wer die Gegenstaende loescht, ist offen - die Zeilen "Absturzschutz: ... im Slot" zeigen kuenftig, wann und
    // bei wem. Lebendig ist ein Slot-Vob, wenn sein Referenzzaehler > 0 ist (der Slot haelt einen) und seine vtable die einer
    // Vob-Klasse, die in der Welt vorkommt (ein zerstoertes Objekt traegt die von zCObject, ein neu belegtes eine fremde). Sonst
    // traegt GT nur den Zeiger aus, ohne das Objekt anzufassen, und laesst DoDropVob aus. Allgemein (G1/G2).
    long long GetCurrentMs();   // weiter unten
    static std::vector<void*> CoopVobVtables;   // vtables lebender Vob-Klassen (sortiert, waechst nur - vtables sind fest)
    static bool CoopVobVtablesItem = false;     // eine oCItem-vtable ist dabei - erst dann zaehlt "fremde vtable"
    static long long CoopVobVtablesMs = -100000;

    // vtable und Referenzzaehler (zCObject +04h) lesen, ohne bei einem ungueltigen Zeiger abzustuerzen
    static bool CoopVobPeek(const void* p, void** vt, int* ref) {
        __try {
            *vt = *(void* const*)p;
            *ref = ((const zCObject*)p)->refCtr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    // u89 (P113): dasselbe fuer Visuals und AIs - AddVobAsChild ruft visual->HostVobAddedToWorld und ai->HostVobAddedToWorld
    // (dort landete der Aufruf in u87/u88 im Destruktor eines oCCSPlayer, obwohl der Gegenstand selbst lebte)
    static std::vector<void*> CoopVisualVtables, CoopAiVtables;

    static bool CoopVtableAdd(std::vector<void*>& set, void* vt) {
        auto it = std::lower_bound(set.begin(), set.end(), vt);
        if (it != set.end() && *it == vt)
            return false;
        set.insert(it, vt);
        return true;
    }

    // vtable eines Teils lernen, wenn es lesbar ist und lebt (Referenzzaehler > 0)
    static void CoopPartLearn(std::vector<void*>& set, const void* p) {
        void* vt = NULL;
        int ref = 0;
        if (p && CoopVobPeek(p, &vt, &ref) && ref > 0)
            CoopVtableAdd(set, vt);
    }

    // --- u166 (P173, Liste 1c): Slot-Schutz kennt alle Vob-Klassen und erkennt neu belegten Speicher ----------------------------
    // Bis u165 lernte CoopVobVtablesBuild mit SearchVobListByClass(zCVob::classDef) - das nimmt nur genau diese Klasse, Gegenstaende,
    // NPCs, Mobs kamen nie dazu. CoopVobVtablesItem blieb falsch, "fremde vtable" griff nie; der Schutz pruefte nur Lesbarkeit und
    // Zaehler. Ein freigegebener Block, in dem schon ein Netz-Paket liegt (P142: "{\"by" statt vtable), hat einen lesbaren, oft
    // positiven "Zaehler" und kam durch. Jetzt: (1) jede vtable muss im Speicher eines geladenen Moduls liegen (VirtualQuery, MEM_IMAGE,
    // gemerkt) - Daten auf dem Heap tun das nie, echte Objekte immer, also ohne Fehlalarm, auch im Takt; (2) gelernt wird der ganze
    // Vob-Baum der Welt und das eigene Inventar, "fremde vtable" (ein lebendes Objekt einer Klasse, die in der Welt nicht vorkommt) gilt
    // nur vor DoDropVob/RemoveVobFromWorld (strict), wo die Engine den Vob gleich aufruft - im Takt verschwindet so kein echter
    // Gegenstand aus einem Slot. Allgemein (G1/G2)
    static std::vector<void*> CoopImageVtables;     // vtables im Speicher eines geladenen Moduls (sortiert)
    static std::vector<void*> CoopUnknownVtables;   // nach einem Neulernen noch fremd - dafuer nicht wieder neu lernen

    static bool CoopVtableInImage(void* vt) {
        // u306 (P468, voller Lauf 27.12.2026): eine vtable liegt immer auf 4 Byte, der Anfang eines Netz-Pakets ("{\"by" = 0x7962227B) nie. Nach
        // dem letzten Windows-Start lag dort ein Modul, und das Paket im freigegebenen Speicher galt als lebendes Objekt
        if ((size_t)vt & 3)
            return false;
        if (std::binary_search(CoopImageVtables.begin(), CoopImageVtables.end(), vt))
            return true;
        MEMORY_BASIC_INFORMATION mbi;
        if (!vt || !VirtualQuery(vt, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE)
            return false;
        CoopVtableAdd(CoopImageVtables, vt);
        return true;
    }

    // u299 (NB17): vtables aller Klassen von Gegenstaenden. Eine Mod darf eigene Klassen von oCItem ableiten: New Balance legt ueber seine
    // Fabrik jeden Gegenstand als oCItemEx an, nur die aus der Weltdatei sind oCItem. Bis u298 galt allein die vtable des ersten Gegenstands
    // der Welt - alles andere hiess "fremde vtable", und Benutzen ging nicht (erster Lauf: Coop-Truhe, Trank, Fackel, 171 Meldungen)
    static std::vector<void*> CoopItemVtables;
    static std::vector<void*> CoopNpcVtables;   // ebenso fuer NPCs (oCNpcEx, zCVobTotem)

    static void CoopVobLearn(zCVob* v) {
        if (!v)
            return;
        CoopPartLearn(CoopVisualVtables, v->visual);   // u89
        CoopPartLearn(CoopAiVtables, v->callback_ai);
        if (CoopVtableAdd(CoopVobVtables, *(void**)v)) {
            if (zDYNAMIC_CAST<oCItem>(v)) {
                CoopVobVtablesItem = true;
                CoopVtableAdd(CoopItemVtables, *(void**)v);   // u299 (NB17)
            }
            else if (zDYNAMIC_CAST<oCNpc>(v))
                CoopVtableAdd(CoopNpcVtables, *(void**)v);   // u299 (NB17)
        }
    }

    // u299 (NB17): auch die ausgepackten Gegenstaende eines NPCs lernen - die Klasse der Mod-Fabrik liegt oft nur in Inventaren
    static void CoopInvLearn(oCNpc* npc) {
        if (!npc)
            return;
        auto lerne = [](oCItem* it) {
            void* vt = NULL;
            int ref = 0;
            if (it && CoopVobPeek(it, &vt, &ref) && ref > 0 && CoopVtableInImage(vt))
                CoopVobLearn(it);
        };
#if ENGINE >= Engine_G2
        for (zCListSort<oCItem>* n = npc->inventory2.inventory.next; n; n = n->next)
            lerne(n->data);
#else
        for (int c = 0; c < INV_MAX; c++)
            for (zCListSort<oCItem>* n = npc->inventory2.inventory[c].next; n; n = n->next)
                lerne(n->data);
#endif
    }

    static void CoopVobTreeLearn(zCTree<zCVob>* node) {
        for (; node; node = node->GetNextChild()) {
            CoopVobLearn(node->GetData());
            CoopInvLearn(zDYNAMIC_CAST<oCNpc>(node->GetData()));   // u299 (NB17)
            CoopVobTreeLearn(node->GetFirstChild());
        }
    }

    static void CoopVobVtablesBuild() {
        CoopVobVtablesMs = GetCurrentMs();
        oCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
        if (!w)
            return;
        CoopVobTreeLearn(w->globalVobTree.GetFirstChild());
        CoopInvLearn(player);   // Gegenstaende auch dann, wenn keiner in der Welt liegt
    }

    // NULL = v lebt, sonst der Grund. strict: auch ein lebendes Objekt einer Klasse, die in der Welt nicht vorkommt, gilt als tot
    // (vor DoDropVob, wo die Engine den Vob gleich aufruft); sonst nur sichere Zeichen (u166, P173)
    static const char* CoopVobDeadWhy(const void* v, void** vt, int* ref, bool strict) {
        *vt = NULL;
        *ref = 0;
        if (!CoopVobPeek(v, vt, ref))
            return "nicht lesbar";
        if (*ref <= 0)
            return "Referenzzaehler <= 0";
        if (!CoopVtableInImage(*vt))
            return "vtable ausserhalb des Programms";
        if (!strict || std::binary_search(CoopVobVtables.begin(), CoopVobVtables.end(), *vt))
            return NULL;
        // neue Klasse oder andere Welt: hoechstens einmal je Sekunde neu lernen, fuer eine schon erfolglos gesuchte vtable nicht wieder
        if (GetCurrentMs() - CoopVobVtablesMs > 1000 && !std::binary_search(CoopUnknownVtables.begin(), CoopUnknownVtables.end(), *vt)) {
            CoopVobVtablesBuild();
            if (!std::binary_search(CoopVobVtables.begin(), CoopVobVtables.end(), *vt))
                CoopVtableAdd(CoopUnknownVtables, *vt);
        }
        if (!CoopVobVtablesItem || std::binary_search(CoopVobVtables.begin(), CoopVobVtables.end(), *vt))
            return NULL;
        return "fremde vtable";
    }

    static std::string CoopSlotOwnerName(oCNpc* npc) {
        return npc == player ? std::string("eigenem Helden") : std::string(npc->GetObjectName().ToChar());
    }

    // u89: NULL = Teil (Visual/AI) lebt, sonst der Grund; ohne gelernte vtables gilt es als lebendig
    static const char* CoopPartDeadWhy(const void* p, std::vector<void*>& set, void** vt, int* ref) {
        *vt = NULL;
        *ref = 0;
        if (!CoopVobPeek(p, vt, ref))
            return "nicht lesbar";
        if (*ref <= 0)
            return "Referenzzaehler <= 0";
        if (!CoopVtableInImage(*vt))   // u166 (P173): neu belegter Speicher - ein sicheres Zeichen
            return "vtable ausserhalb des Programms";
        if (set.empty() || std::binary_search(set.begin(), set.end(), *vt))
            return NULL;
        if (GetCurrentMs() - CoopVobVtablesMs > 1000 && !std::binary_search(CoopUnknownVtables.begin(), CoopUnknownVtables.end(), *vt)) {
            CoopVobVtablesBuild();   // u166: ganzer Vob-Baum - fuer eine schon erfolglos gesuchte vtable nicht wieder
            if (!std::binary_search(set.begin(), set.end(), *vt))
                CoopVtableAdd(CoopUnknownVtables, *vt);
        }
        return std::binary_search(set.begin(), set.end(), *vt) ? NULL : "fremde vtable";
    }

    // u89 (P113): Visual und AI eines lebenden Vobs pruefen - tote nur austragen (ohne Release); ein Gegenstand laedt sein Modell
    // ueber seinen Dateinamen neu (oCItem::CreateVisual), dessen vtable gilt dann als bekannt. strict: auch eine fremde vtable gilt
    // als tot (vor DoDropVob, wo der Aufruf landet); sonst nur sichere Zeichen (nicht lesbar, Zaehler <= 0) - eine seltene, aber
    // gueltige Visual-Klasse (in der Welt nicht vorhanden) soll im Takt jedes Bildes nicht verschwinden. Rueckgabe: etwas ausgetragen
    static bool CoopVobPartsCheck(zCVob* v, const char* where, oCNpc* owner, bool strict) {
        if (!v)
            return false;
        if (CoopVobVtables.empty())
            CoopVobVtablesBuild();
        bool fixed = false;
        void* vt = NULL;
        int ref = 0;
        static CoopDiagBudget budget = { 0, 0 };
        auto dead = [&](const void* p, std::vector<void*>& set) -> const char* {
            const char* why = CoopPartDeadWhy(p, set, &vt, &ref);
            return why && (strict || strcmp(why, "fremde vtable") != 0) ? why : NULL;
        };
        if (v->visual) {
            if (const char* why = dead(v->visual, CoopVisualVtables)) {
                void* old = v->visual;
                v->visual = NULL;
                oCItem* it = zDYNAMIC_CAST<oCItem>(v);
                if (it)
                    it->CreateVisual();
                CoopPartLearn(CoopVisualVtables, v->visual);
                fixed = true;
                if (CoopDiagAllow(budget, 20))
                    OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s - %s %s mit ungueltigem Visual %p (%s; vtable %p, Zaehler %d) - "
                        "ausgetragen%s", DiagSeconds(), DiagRole(), where, owner ? CoopSlotOwnerName(owner).c_str() : "-",
                        it ? "Gegenstand" : "Vob", it ? it->GetInstanceName().ToChar() : v->GetObjectName().ToChar(), old, why, vt, ref,
                        v->visual ? ", Modell neu geladen" : "");
            }
        }
        if (v->callback_ai) {
            if (const char* why = dead(v->callback_ai, CoopAiVtables)) {
                void* old = v->callback_ai;
                v->callback_ai = NULL;
                fixed = true;
                if (CoopDiagAllow(budget, 20))
                    OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s - %s mit ungueltiger AI %p (%s; vtable %p, Zaehler %d) - ausgetragen",
                        DiagSeconds(), DiagRole(), where, owner ? CoopSlotOwnerName(owner).c_str() : "-", v->GetObjectName().ToChar(), old,
                        why, vt, ref);
            }
        }
        return fixed;
    }

    // u89: nach DoDropVob - die neue Fall-AI (oCAIVobMove) und das Visual gelten als bekannt
    void CoopVobPartsLearn(zCVob* v) {
        if (!v)
            return;
        CoopPartLearn(CoopVisualVtables, v->visual);
        CoopPartLearn(CoopAiVtables, v->callback_ai);
    }

    // tote Vobs aus den Slots von npc austragen (nur der Zeiger - das Objekt gibt es nicht mehr); only: nur dieser Vob
    static int CoopScrubDeadSlots(oCNpc* npc, const void* only, bool quiet) {
        if (!npc)
            return 0;
        int n = 0;
        for (int i = 0; i < npc->invSlot.GetNumInList(); i++) {
            TNpcSlot* s = npc->invSlot.GetSafe(i);
            if (!s || !s->vob || (only && (const void*)s->vob != only))
                continue;
            void* vt = NULL;
            int ref = 0;
            const char* why = CoopVobDeadWhy(s->vob, &vt, &ref, false);
            if (!why) {
                if (!only)   // u89: Visual/AI des lebenden Slot-Vobs (nur sichere Zeichen)
                    CoopVobPartsCheck(s->vob, (std::string("Slot ") + s->name.ToChar()).c_str(), npc, false);
                continue;
            }
            static CoopDiagBudget budget = { 0, 0 };
            if (!quiet && CoopDiagAllow(budget, 20))
                OthelloCompatLog("[%lld s, %s] Absturzschutz: ungueltiger Vob %p im Slot %s von %s (%s; vtable %p, Zaehler %d, "
                    "Gegenstand %s) - nur ausgetragen", DiagSeconds(), DiagRole(), (void*)s->vob, s->name.ToChar(),
                    CoopSlotOwnerName(npc).c_str(), why, vt, ref, s->itemName.IsEmpty() ? "-" : s->itemName.ToChar());
            s->vob = NULL;
            n++;
        }
        return n;
    }

    // vor DoDropVob/RemoveVobFromWorld an einem Vob von npc: lebt er? Sonst aus dessen Slots austragen und false
    bool CoopSlotVobAlive(oCNpc* npc, const void* vob, const char* where) {
        if (!vob)
            return false;
        void* vt = NULL;
        int ref = 0;
        const char* why = CoopVobDeadWhy(vob, &vt, &ref, true);
        if (!why) {
            CoopVobPartsCheck((zCVob*)vob, where, npc, true);   // u89 (P113): Visual/AI, die AddVobAsChild gleich aufruft
            return true;
        }
        const int n = CoopScrubDeadSlots(npc, vob, true);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s mit ungueltigem Vob %p (%s; vtable %p, Zaehler %d) - ausgelassen%s",
                DiagSeconds(), DiagRole(), where, npc ? CoopSlotOwnerName(npc).c_str() : "-", vob, why, vt, ref,
                n ? ", aus dem Slot ausgetragen" : "");
        return false;
    }

    // u275 (P345): oCNpc_States::parOther/parVictim/parItem (OTHER/VICTIM/ITEM des laufenden KI-Zustands) halten keinen Verweis.
    // Othello-Volltest u273 15.11. (Client): ZS_ASSESSMONSTER -> B_SAYOVERLAY -> B_SMARTTURNTONPC las ein freigegebenes OTHER (erstes
    // Wort 0xC2C60000) - Zugriffsfehler bei GothicMod.exe+0x37720D. true = Zeiger lebt (oder NULL); false = freigegeben (gemeldet)
    bool CoopStateParAlive(oCNpc* npc, const void* p, const char* par, const char* zs) {
        if (!p)
            return true;
        void* vt = NULL;
        int ref = 0;
        const char* why = CoopVobDeadWhy(p, &vt, &ref, false);
        if (!why)
            return true;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Absturzschutz (P345): %s im Zustand %s - %s zeigte auf ein freigegebenes Objekt %p (%s; vtable %p, Zaehler %d) - Zustand beendet",
                DiagSeconds(), DiagRole(), npc ? CoopSlotOwnerName(npc).c_str() : "-", zs && *zs ? zs : "-", par, p, why, vt, ref);
        return false;
    }

    // u142 (P142): oCMsgManipulate::targetVob haelt keinen Verweis. Testlaeufe G1 und Othello, immer beim Client (u134, u136; sechs
    // Abstuerze bei GothicMod.exe+0x2AFF9E, z. B. Lesen von 0x7962227B = "{\"by" - dort lag schon ein Netz-Paket): Der Gegenstand eines
    // laufenden EV_USEITEMTOSTATE war frei und oCNpc::interactItem leer. Die Engine holt ihn dann neu aus der Nachricht und ruft seine
    // vtable. Es traf nie den eigenen Helden (dann stuerzte schon TruheIstGegenstand). Wer freigibt, ist offen - die Zeile nennt NPC,
    // Gegenstand und Zustand. Ohne Zeiger beendet die Engine die Nachricht selbst. Allgemein: G2A ist gleich gebaut, nur traf es dort
    // bisher keinen neu belegten Speicher
    int CoopMsgVobDeadCount = 0;

    // u299 (NB17): gehoert vt zu einem Gegenstand? Unbekannte sucht der Coop hoechstens alle 5 s neu (Weltbaum und Inventare). Ist noch gar
    // kein Gegenstand bekannt, gilt alles als bekannt
    static bool CoopItemVtableOk(void* vt) {
        if (std::binary_search(CoopItemVtables.begin(), CoopItemVtables.end(), vt))
            return true;
        if (GetCurrentMs() - CoopVobVtablesMs > 5000)
            CoopVobVtablesBuild();
        return CoopItemVtables.empty() || std::binary_search(CoopItemVtables.begin(), CoopItemVtables.end(), vt);
    }

    // u299 (NB17): ebenso fuer NPCs - der eigene Held gehoert immer dazu
    bool CoopNpcVtableOk(void* vt) {
        if ((player && vt == *(void**)player) || std::binary_search(CoopNpcVtables.begin(), CoopNpcVtables.end(), vt))
            return true;
        if (GetCurrentMs() - CoopVobVtablesMs > 5000)
            CoopVobVtablesBuild();
        return std::binary_search(CoopNpcVtables.begin(), CoopNpcVtables.end(), vt);
    }

    // u299 (NB17): ein frisch angelegter Gegenstand zeigt die Klasse der Fabrik (CreateCoopItem)
    void CoopItemVtableLearn(oCItem* it) {
        if (it && CoopVtableAdd(CoopItemVtables, *(void**)it)) {
            CoopVtableAdd(CoopVobVtables, *(void**)it);
            CoopVobVtablesItem = true;
        }
    }

    void CoopMsgVobCheck(oCNpc* npc, oCMsgManipulate* msg, const char* where) {
        if (!msg || !msg->targetVob)
            return;
        void* vt = NULL;
        int ref = 0;
        const char* why = !CoopVobPeek(msg->targetVob, &vt, &ref) ? "nicht lesbar" : ref <= 0 ? "Referenzzaehler <= 0" :
            !CoopVtableInImage(vt) ? "vtable ausserhalb des Programms" : NULL;   // u166 (P173)
        if (!why && !CoopItemVtableOk(vt))   // u299 (NB17)
            why = "fremde vtable";
        if (!why)
            return;
        CoopMsgVobDeadCount++;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s - Gegenstand \"%s\" der Nachricht ist schon frei (%p, %s; vtable %p, Zaehler %d), "
                "Zustand %s - Zeiger geloescht", DiagSeconds(), DiagRole(), where, npc ? CoopSlotOwnerName(npc).c_str() : "-", msg->name.ToChar(),
                (void*)msg->targetVob, why, vt, ref, npc ? npc->state.curState.name.ToChar() : "-");
        msg->targetVob = NULL;
    }

    // u169 (P176, Liste 1): Wer gibt den Gegenstand einer laufenden Nachricht frei? Testlaeufe b258/b259: Gothic 1 etwa 15 Faelle je Minute
    // ("Referenzzaehler <= 0", vor allem Buddler beim Essen im Alten Lager), Othello weniger, Gothic II selten. Der Haken auf
    // oCNpc::EV_UseItemToState merkt sich jeden Gegenstand mit NPC und Nachricht (CoopMsgItemNote). Gibt die Engine ihn frei (oCItem::~oCItem,
    // CoopTruhe.cpp), waehrend die Nachricht noch in der Befehlsliste des NPCs steht und nicht gerade selbst laeuft (das waere der normale
    // Verbrauch beim Benutzen), schreibt GT NPC, Gegenstand, Zustand und die Aufrufer ins Log. Nur Diagnose, aendert nichts
    struct CoopMsgItemSeen { oCNpc* npc; const void* msg; std::string npcName, item, state; long long ms; };
    static std::map<const void*, CoopMsgItemSeen> CoopMsgItems;
    const void* CoopMsgItemInUse = NULL;   // Gegenstand der Nachricht, die gerade laeuft
    int CoopMsgItemFreed = 0;
    std::string CoopMsgItemLast;           // letzte Zeile (Testschritt)

    void CoopMsgItemNote(oCNpc* npc, oCMsgManipulate* msg) {
        if (!npc || !msg || !msg->targetVob)
            return;
        const long long now = GetCurrentMs();
        if (CoopMsgItems.size() > 256)
            for (auto it = CoopMsgItems.begin(); it != CoopMsgItems.end();)
                it = now - it->second.ms > 30000 ? CoopMsgItems.erase(it) : std::next(it);
        CoopMsgItemSeen& e = CoopMsgItems[msg->targetVob];
        if (e.npc != npc || e.msg != msg) {
            e.npc = npc;
            e.msg = msg;
            e.npcName = CoopSlotOwnerName(npc);
            e.item = msg->name.ToChar();
            e.state = npc->state.curState.name.ToChar();
        }
        e.ms = now;
    }

    // Ruecksprungadressen auf dem Stapel (Wert in einem Modul, davor ein call), innen zuerst - wie im Weltprozess (CoopWorldProcess.cpp)
    static void CoopStackTrail(char* out, size_t size, int max) {
        size_t len = 0;
        out[0] = 0;
        const DWORD* p = (const DWORD*)_AddressOfReturnAddress();
        const NT_TIB* tib = (const NT_TIB*)NtCurrentTeb();
        const DWORD* top = (const DWORD*)tib->StackBase;
        int found = 0;
        for (int words = 0; p < top && found < max && words < 2048; p++, words++) {
            const DWORD v = *p;
            HMODULE m = NULL;
            if (v < 0x10000 || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                (LPCSTR)(ULONG_PTR)v, &m) || !m || v < (DWORD)(ULONG_PTR)m + 0x1000)
                continue;
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery((LPCVOID)(ULONG_PTR)(v - 6), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
                !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
                continue;
            const unsigned char* c = (const unsigned char*)(ULONG_PTR)v;
            const bool call = c[-5] == 0xE8 || (c[-6] == 0xFF && (c[-5] & 0x38) == 0x10) || (c[-2] == 0xFF && (c[-1] & 0x38) == 0x10) ||
                (c[-3] == 0xFF && (c[-2] & 0x38) == 0x10);
            if (!call)
                continue;
            char mod[128];
            CoopModuleOf((const void*)(ULONG_PTR)v, mod, sizeof(mod));
            const int n = _snprintf(out + len, size - len - 1, "%s%s", found ? " < " : "", mod);
            if (n < 0)
                break;
            len += (size_t)n;
            found++;
        }
        out[size - 1] = 0;
        if (!found)
            _snprintf(out, size - 1, "keine gefunden");
    }

    // u292 (P389, Othello-Test u291 19.11., Client 723 s, 11 s nach dem gemeinsamen Speichern; ebenso Test u273): 20-mal "Zauberbuch
    // an eigenem Helden mit ungueltigem Vob (Referenzzaehler <= 0; vtable 007D0894 = zCObject::vftable)" - im Zauberbuch stand ein
    // schon zerstoerter Gegenstand (Destruktor durchgelaufen). P356 (oCNpc::RemoveFromInv) griff nicht, der Weg war ein anderer.
    // Jetzt traegt GT jedes Bild zerstoerte Eintraege mit oCMag_Book::DeRegister(int) aus (G1 0x0046F1C0, G2A 0x00475DA0; vergleicht
    // nur den Zeigerwert, fasst den Gegenstand nicht an), sobald kein Zauber bereit und der Zauberkreis zu ist. Diagnose: wird ein
    // Gegenstand zerstoert, der im letzten Bild im Zauberbuch stand (Haken oCItem::~oCItem), kommen er und seine Aufrufer ins Log.
    // Allgemein (G1/G2).
    static const int CoopZbMax = 32;
    static const void* CoopZbItems[CoopZbMax];   // Zeiger der Zauberbuch-Eintraege des eigenen Helden aus dem letzten Bild - nur zum Vergleichen
    static int CoopZbCount = 0;

    void CoopZauberbuchItemFreeing(const void* item) {
        if (!item || IsLoadingLevel)
            return;
        int platz = -1;
        for (int i = 0; i < CoopZbCount; i++)
            if (CoopZbItems[i] == item) {
                platz = i;
                break;
            }
        if (platz < 0)
            return;
        CoopZbItems[platz] = NULL;   // je Zeiger nur einmal melden
        static char trail[1800];   // nicht auf dem Stapel - sonst liest CoopStackTrail alte Werte darin mit
        CoopStackTrail(trail, sizeof(trail), 32);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Zauberbuch: %s (%p) wird zerstoert, stand im letzten Bild im Zauberbuch des eigenen Helden (Platz %d) - Aufrufer: %s (P389)",
                DiagSeconds(), DiagRole(), ((oCItem*)item)->GetInstanceName().ToChar(), item, platz, trail);
    }

    static void CoopZauberbuchPruefen() {
        CoopZbCount = 0;
        oCMag_Book* book = player->GetSpellBook();
        if (!book)
            return;
        const int n = book->spellitems.GetNumInList();
        if (n < 0 || n > 64 || n != book->spells.GetNumInList())
            return;
        const bool ruhig = player->GetWeaponMode() != NPC_WEAPON_MAG && !book->open && !book->in_movement;
        for (int i = n - 1; i >= 0; i--) {   // rueckwaerts: DeRegister(int) setzt den letzten Eintrag an die frei gewordene Stelle
            oCItem* it = book->spellitems[i];
            void* vt = NULL;
            int ref = 0;
            const char* why = it ? CoopVobDeadWhy(it, &vt, &ref, false) : NULL;
            if (!why)
                continue;
            if (ruhig) {
                book->DeRegister(i);
                static CoopDiagBudget budget = { 0, 0 };
                if (CoopDiagAllow(budget, 20))
                    OthelloCompatLog("[%lld s, %s] Zauberbuch: zerstoerter Gegenstand %p an Platz %d ausgetragen (%s; vtable %p, Zaehler %d) (P389)",
                        DiagSeconds(), DiagRole(), (void*)it, i, why, vt, ref);
            }
            else {
                static CoopDiagBudget budget = { 0, 0 };
                if (CoopDiagAllow(budget, 5))
                    OthelloCompatLog("[%lld s, %s] Zauberbuch: zerstoerter Gegenstand %p an Platz %d (%s) - wartet, bis kein Zauber bereit und der Zauberkreis zu ist (P389)",
                        DiagSeconds(), DiagRole(), (void*)it, i, why);
            }
        }
        const int m = book->spellitems.GetNumInList();
        for (int i = 0; i < m && CoopZbCount < CoopZbMax; i++)
            CoopZbItems[CoopZbCount++] = (const void*)book->spellitems[i];
    }

    // u300 (NB22, P419, Bossprobe 25.12.2026, Client, "C0000005 bei Gothic2.exe+0x20256D" = zCVob::SetVisual aus oCMag_Book::Spell_Stop): Ein Magier
    // kam ausser Reichweite (CheckRemoveNpc -> Disable -> Interrupt -> oCMag_Book::Close), sein Zauberbuch hielt eine schon geloeschte Rune - das Buch
    // zaehlt keinen Verweis auf seine Gegenstaende. P356 und P389 schuetzen nur den eigenen Helden. Jetzt fuer alle anderen Figuren: GT merkt sich alle
    // 250 ms, welcher Gegenstand in wessen Buch steht. Wird einer zerstoert (Haken oCItem::~oCItem), traegt GT ihn vorher aus, wie die Engine beim
    // Ablegen (DeRegister). Was dazwischen verschwand, nimmt die Runde selbst heraus. Allgemein (G1/G2)
    static std::map<const void*, oCNpc*> CoopNpcBuchItems;

    static void CoopNpcBuchAustragen(oCNpc* npc, int i, const void* it, const char* why, const char* trail) {
        oCMag_Book* book = npc->mag_book;
        const int hand = book->show_handsymbol;
        book->DeRegister(i);
        if (book->spellnr >= book->spells.GetNumInList())
            book->spellnr = 0;   // sonst liest Open hinter dem Ende (P414)
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] Zauberbuch von %s: Gegenstand %p an Platz %d ausgetragen (%s; LP %d, Zauber in der Hand %d, noch %d im Buch)%s%s (P419)",
                DiagSeconds(), DiagRole(), CoopSlotOwnerName(npc).c_str(), it, i, why, npc->GetAttribute(NPC_ATR_HITPOINTS), hand,
                book->spells.GetNumInList(), trail ? " - Aufrufer: " : "", trail ? trail : "");
    }

    // ein Buch: lebende Gegenstaende merken, zerstoerte austragen
    void CoopNpcBuchMerken(oCNpc* npc) {
        oCMag_Book* book = npc && npc != player ? npc->mag_book : NULL;
        if (!book)
            return;
        const int n = book->spellitems.GetNumInList();
        if (n <= 0 || n > 64 || n != book->spells.GetNumInList())
            return;
        for (int i = n - 1; i >= 0; i--) {   // rueckwaerts: DeRegister(int) setzt den letzten Eintrag an die frei gewordene Stelle
            oCItem* it = book->spellitems[i];
            if (!it || !book->spells[i])
                continue;
            void* vt = NULL;
            int ref = 0;
            const char* why = CoopVobDeadWhy(it, &vt, &ref, false);
            if (why)
                CoopNpcBuchAustragen(npc, i, it, why, NULL);
            else
                CoopNpcBuchItems[it] = npc;
        }
    }

    void CoopNpcBuchItemFreeing(const void* item) {
        if (!item || IsLoadingLevel || CoopNpcBuchItems.empty())
            return;
        auto e = CoopNpcBuchItems.find(item);
        if (e == CoopNpcBuchItems.end())
            return;
        oCNpc* npc = e->second;
        CoopNpcBuchItems.erase(e);
        void* vt = NULL;
        int ref = 0;
        if (!CoopVobPeek(npc, &vt, &ref) || ref <= 0 || !CoopNpcVtableOk(vt))
            return;   // die Figur geht selbst, ihr Buch mit
        oCMag_Book* book = npc->mag_book;
        const int n = book ? book->spellitems.GetNumInList() : 0;
        if (n <= 0 || n > 64 || n != book->spells.GetNumInList())
            return;
        for (int i = n - 1; i >= 0; i--)
            if ((const void*)book->spellitems[i] == item && book->spells[i]) {
                static char trail[1800];   // nicht auf dem Stapel - sonst liest CoopStackTrail alte Werte darin mit
                CoopStackTrail(trail, sizeof(trail), 32);
                CoopNpcBuchAustragen(npc, i, item, "wird zerstoert", trail);
            }
    }

    void CoopMsgItemsWorldGone() {   // LoadBegin (Plugin.cpp): die Zeiger gehoeren zur alten Welt
        CoopNpcBuchItems.clear();   // u300 (P419)
        CoopZbCount = 0;   // u292 (P389): Zeiger gehoeren zur alten Welt
        CoopMsgItems.clear();
        CoopMsgItemInUse = NULL;
    }

    void CoopMsgItemFreeing(const void* item) {
        auto it = CoopMsgItems.find(item);
        if (it == CoopMsgItems.end())
            return;
        const CoopMsgItemSeen e = it->second;
        CoopMsgItems.erase(it);
        if (item == CoopMsgItemInUse || !player)
            return;   // in der eigenen Nachricht verbraucht
        void* vt = NULL;
        int ref = 0;
        if (!CoopVobPeek(e.npc, &vt, &ref) || ref <= 0 || !CoopNpcVtableOk(vt))   // u299 (NB17)
            return;   // der NPC ist schon weg (oder an seiner Stelle liegt etwas anderes)
        zCEventManager* em = e.npc->eventManager;   // nicht GetEM: das legte eine Liste an
        bool held = false;
        for (int i = 0; em && i < em->messageList.GetNumInList() && !held; i++)
            held = (const void*)em->messageList[i] == e.msg;
        if (!held)
            return;   // Nachricht schon fertig
        CoopMsgItemFreed++;
        // u211 (P248, Dauerlaeufe 07./08.11.: Archolos 98-mal, LoA 243-mal - der NPC wird aus der Welt genommen (oCWorld::RemoveVob ->
        // RemoveFromLists -> Release), sein Gegenstand mit, die Benutzen-Nachricht bleibt): den Zeiger der Nachricht gleich jetzt loeschen.
        // Bisher geschah das erst beim naechsten Bearbeiten ("... der Nachricht ist schon frei ... Zeiger geloescht"); dazwischen konnte
        // der Speicher schon einem neuen Objekt gehoeren, das die Pruefung (Referenzzaehler <= 0) nicht mehr erkennt. Ohne Gegenstand
        // sucht die Nachricht ihn wie sonst im Inventar
        oCMsgManipulate* m = (oCMsgManipulate*)e.msg;
        const bool geloescht = m->targetVob == item;
        if (geloescht)
            m->targetVob = NULL;
        // u210 (P244, Dauerlaeufe 07.11.: der Anstoss lag hinter 16 Eintraegen - oCNpcInventory::RemoveByPtr, wer das rief, fehlte; in LoA
        // gibt der Host Karten, Joints und Traenke 50 ms nach dem Start der Nachricht frei): 32 Eintraege
        static char trail[1800], line[2400];   // nicht auf dem Stapel - sonst liest CoopStackTrail alte Werte darin mit
        CoopStackTrail(trail, sizeof(trail), 32);
        _snprintf(line, sizeof(line), "Gegenstand \"%s\" (%p) der laufenden Nachricht von %s wird freigegeben, Zustand %s (beim Merken %s, vor %lld ms)%s - "
            "Aufrufer: %s", e.item.c_str(), item, e.npcName.c_str(), e.npc->state.curState.name.ToChar(), e.state.c_str(), GetCurrentMs() - e.ms,
            geloescht ? ", Zeiger der Nachricht gleich geloescht (P248)" : "", trail);
        line[sizeof(line) - 1] = 0;
        CoopMsgItemLast = line;
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 40))
            OthelloCompatLog("[%lld s, %s] Absturzschutz-Diagnose: %s", DiagSeconds(), DiagRole(), line);
    }

    // --- u90 (P114): Gegenstand stirbt mitten in DoDropVob -------------------------------------------------------------------
    // Dauerlauf u88, dritter Haenger: Disassembly von zCWorld::AddVobAsChild (G2A 0x006245A0) - die Ruecksprungadresse +0x147
    // steht hinter "mov eax,[esi]; push 1; call [eax+40h]", ein virtueller Aufruf am eingefuegten Vob selbst, nicht an Visual oder
    // AI (u89 lag damit falsch). Der Waechter (P112) sah den Gegenstand vor DoDropVob lebendig - er starb also darin: DoDropVob gibt
    // ihn aus Inventar und Slot frei, oCAIVobMove::Init laesst alte Verweise los, erst dann folgt AddVob. War sein Zaehler vorher um
    // eins zu niedrig (wer zu oft freigibt, ist offen), loescht ihn eine dieser regulaeren Freigaben; AddVob lief dann ueber die kurze
    // vtable des zerstoerten zCObject hinaus in die des Cutscene-Players (Destruktor -> Assertion "refCtr<=0"). Jetzt haelt GT waehrend
    // DoDropVob einen eigenen Verweis und gibt ihn danach nur frei, wenn noch jemand haelt - sonst bleibt er (ein kleines Leck statt
    // eines geloeschten Objekts, auf das die Welt noch zeigt). Vorher zaehlt GT die Halter (Slots, Inventar, Welt) und meldet einen
    // zu niedrigen Zaehler - die Zeilen zeigen, welche Gegenstaende es trifft. Allgemein (G1/G2).
    static bool CoopInInventory(oCNpc* npc, const void* item) {
#if ENGINE >= Engine_G2
        for (zCListSort<oCItem>* n = npc->inventory2.inventory.next; n; n = n->next)
            if ((const void*)n->data == item)
                return true;
#else
        for (int c = 0; c < INV_MAX; c++)
            for (zCListSort<oCItem>* n = npc->inventory2.inventory[c].next; n; n = n->next)
                if ((const void*)n->data == item)
                    return true;
#endif
        return false;
    }

    static std::string CoopVobLabel(zCVob* v) {
        oCItem* it = zDYNAMIC_CAST<oCItem>(v);
        return it ? std::string(it->GetInstanceName().ToChar()) : std::string(v->GetObjectName().ToChar());
    }

    // vor DoDropVob: eigener Verweis; meldet, wenn der Zaehler unter der Zahl der Halter liegt
    void CoopDropHold(oCNpc* npc, zCVob* v, const char* where) {
        if (!v)
            return;
        int slots = 0, inv = 0;
        if (npc) {
            for (int i = 0; i < npc->invSlot.GetNumInList(); i++) {
                TNpcSlot* s = npc->invSlot.GetSafe(i);
                if (s && (const void*)s->vob == (const void*)v)
                    slots++;
            }
            inv = CoopInInventory(npc, v) ? 1 : 0;
        }
        const int world = v->GetHomeWorld() ? 1 : 0;
        if (v->refCtr < slots + inv + world) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 20))
                OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s - Gegenstand %s (%p) mit Zaehler %d bei %d Haltern (Slot %d, "
                    "Inventar %d, Welt %d) - zu niedrig, GT haelt einen Verweis", DiagSeconds(), DiagRole(), where,
                    npc ? CoopSlotOwnerName(npc).c_str() : "-", CoopVobLabel(v).c_str(), (void*)v, v->refCtr, slots + inv + world, slots,
                    inv, world);
        }
        v->AddRef();
    }

    // nach DoDropVob: den eigenen Verweis nur freigeben, wenn danach noch jemand haelt
    void CoopDropRelease(oCNpc* npc, zCVob* v, const char* where) {
        if (!v)
            return;
        if (v->refCtr > 1) {
            v->Release();
            return;
        }
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            OthelloCompatLog("[%lld s, %s] Absturzschutz: %s an %s - Gegenstand %s (%p) haette danach keinen Verweis mehr (Zaehler %d, Welt %s) "
                "- GT behaelt ihn, statt ihn zu loeschen", DiagSeconds(), DiagRole(), where, npc ? CoopSlotOwnerName(npc).c_str() : "-",
                CoopVobLabel(v).c_str(), (void*)v, v->refCtr, v->GetHomeWorld() ? "ja" : "nein");
    }

    // jedes Bild nach den Paketen (Plugin.cpp): eigener Held und Coop-Figuren, alle NPCs der Welt alle 250 ms
    void CoopSlotGuardPulse() {
        if (!ogame || !player || !ogame->GetGameWorld())
            return;
        CoopScrubDeadSlots(player, NULL, false);
        CoopZauberbuchPruefen();   // u292 (P389): zerstoerte Eintraege im Zauberbuch des eigenen Helden austragen
        for (auto& kv : PlayerNpcs)
            CoopScrubDeadSlots(kv.first, NULL, false);
        static long long next = 0;
        const long long now = GetCurrentMs();
        if (now < next)
            return;
        next = now + 250;
        CoopNpcBuchItems.clear();   // u300 (P419)
        for (auto& kv : PlayerNpcs)
            CoopNpcBuchMerken(kv.first);
        for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next)
            if (l->data && l->data != player && !PlayerNpcs.count(l->data)) {
                CoopScrubDeadSlots(l->data, NULL, false);
                CoopNpcBuchMerken(l->data);
            }
    }

    // --- u164 (P171): NPC mit ungueltiger Lage (NaN) -------------------------------------------------------------------------
    // Dauerlauf u163 (Gothic II): Seit dem 02.11. schlugen in fast jeder Pruefrunde vier Vergleiche "NPCs um mich" fehl, immer an
    // BDT_10314_ADDON_RANGERBANDIT_M - Lage und Blickrichtung NaN auf beiden PCs, so auch im Spielstand. Entstanden nach einer
    // Kampf-Uebergabe (Testlauf u152): Der Client gab ihn "zu weit" zurueck, die Rueckgabe trug die Blickrichtung aus GetHeading (asin
    // eines Matrixwerts knapp ueber 1 = NaN), der Host drehte ihn damit (RotateWorldY), beim naechsten Schritt wurde auch die Lage NaN.
    // Ein NPC mit NaN-Lage ist fuer jede Abstandsfrage unsichtbar (jeder Vergleich mit NaN ist falsch) und bleibt es ueber jedes Speichern.
    // Jetzt, allgemein (GT): GetHeading begrenzt (unten), der Empfang verwirft Pakete mit NaN/unendlich (CoopPacketFinite, auch der
    // Weltprozess), und einmal je Sekunde sucht dieser Schutz NPCs, deren Matrix nicht endlich ist: Drehung zurueck und an ihren Ort
    // (Wegpunkt aus wpname, sonst der erste des Tagesablaufs, sonst ein Vob dieses Namens), Kollision dabei aus, Geschwindigkeit und
    // Fallhoehe des Bewegungsreglers neu. oCNpc::ResetPos taugt dafuer nicht: Es dreht nur mit gedrueckter Alt-Taste zurueck und stoesst
    // den NPC mit seinem (NaN-)Blickvektor an. Je NPC hoechstens drei Versuche bis zum naechsten Laden. Pruefsignal: "Lage-Schutz: ..."
    static int CoopNpcLageFixed = 0;                 // Reparaturen seit dem Start (Testschritt)
    static std::map<oCNpc*, int> CoopNpcLageTries;   // Versuche je NPC bis zum naechsten Laden
    static long long CoopNpcLageNextMs = -1;         // -1: nach dem Laden erst 2 s warten
    static oCNpc* CoopNpcLageLastNpc = NULL;         // u166: letzte Reparatur, NPC und Ziel (Testschritt - wpname kann bis dahin wechseln)
    static zVEC3 CoopNpcLageLastPos;
    static volatile LONG CoopNetNanDropped = 0;      // verworfene Pakete mit NaN/unendlich (Empfang, Weltprozess)

    static bool CoopFiniteVec(const zVEC3& v) {
        return _finite(v.n[0]) && _finite(v.n[1]) && _finite(v.n[2]);
    }

    bool CoopTrafoFinite(zCVob* v) {
        const float* m = (const float*)&v->trafoObjToWorld;
        for (int i = 0; i < 12; i++)   // Drehung und Lage (die vierte Zeile ist fest)
            if (!_finite(m[i]))
                return false;
        return true;
    }

    // true, wenn alle Zahlen endlich sind; sonst steht in field der Schluessel des ersten Werts mit NaN/unendlich
    bool CoopJsonFinite(const json& j, std::string& field) {
        if (j.is_number_float())
            return _finite(j.get<double>()) != 0;
        if (j.is_object()) {
            for (auto it = j.begin(); it != j.end(); ++it)
                if (!CoopJsonFinite(it.value(), field)) {
                    if (field.empty())
                        field = it.key();
                    return false;
                }
        }
        else if (j.is_array()) {
            for (auto& x : j)
                if (!CoopJsonFinite(x, field))
                    return false;
        }
        return true;
    }

    // Empfang (PacketProcessor.cpp): false = verwerfen, gezaehlt und gemeldet
    bool CoopPacketFinite(const json& j, const char* from) {
        std::string field;
        if (CoopJsonFinite(j, field))
            return true;
        const LONG n = InterlockedIncrement(&CoopNetNanDropped);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20)) {
            const int type = j.contains("type") && j["type"].is_number_integer() ? j["type"].get<int>() : -1;
            const std::string id = j.contains("id") && j["id"].is_string() ? j["id"].get<std::string>() : std::string("-");
            OthelloCompatLog("[%lld s, %s] Netz: Paket von %s verworfen - Feld %s ist NaN/unendlich (Typ %d, id %s), zusammen %ld",
                DiagSeconds(), DiagRole(), from, field.c_str(), type, id.c_str(), (long)n);
        }
        return false;
    }

    // Ort fuer einen NPC ohne gueltige Lage: Wegpunkt aus wpname, sonst der erste seines Tagesablaufs, sonst ein Vob dieses Namens (Freipunkt)
    bool CoopNpcHomePos(oCNpc* npc, zVEC3& pos, std::string& where) {
        oCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
        if (!npc || !w)
            return false;
        std::vector<std::string> names;
        if (!npc->wpname.IsEmpty())
            names.push_back(npc->wpname.ToChar());
        auto r = NpcToFirstRoutineWp.find(npc);
        if (r != NpcToFirstRoutineWp.end() && !r->second.IsEmpty())
            names.push_back(r->second.ToChar());
        for (auto& n : names) {
            if (zCWaypoint* wp = w->wayNet ? w->wayNet->GetWaypoint(zSTRING(n.c_str())) : NULL) {
                pos = wp->GetPositionWorld();
                where = "Wegpunkt " + n;
            }
            else if (zCVob* v = w->SearchVobByName(zSTRING(n.c_str()))) {
                pos = v->GetPositionWorld();
                where = "Ort " + n;
            }
            else
                continue;
            if (CoopFiniteVec(pos))
                return true;
        }
        return false;
    }

    // NPC hart an eine Stelle setzen, Kollision aus (wie RemoteNpc::UpdateNpcPosition bei grossem Abstand); resetRot: Drehung zurueck
    void CoopNpcPlace(oCNpc* npc, const zVEC3& pos, bool resetRot) {
        const bool inMove = npc->isInMovementMode != 0;
        if (inMove) {
#if ENGINE >= Engine_G2
            npc->EndMovement(false);
#else
            npc->EndMovement();
#endif
        }
        npc->SetCollDet(FALSE);
        if (resetRot)
            npc->ResetRotationsWorld();
        npc->SetPositionWorld(pos);
        npc->SetCollDet(TRUE);
        if (inMove)
            npc->BeginMovement();
    }

    static void CoopNpcLageRepair(oCNpc* npc) {
        int& tries = CoopNpcLageTries[npc];
        if (tries >= 3)
            return;
        tries++;
        auto nm = NpcToUniqueNameList.find(npc);
        const std::string name = nm != NpcToUniqueNameList.end() ? std::string(nm->second.ToChar()) : std::string(npc->GetObjectName().ToChar());
        const zVEC3 bad = npc->GetPositionWorld();
        zVEC3 pos;
        std::string where;
        static CoopDiagBudget budget = { 0, 0 };
        if (!CoopNpcHomePos(npc, pos, where)) {
            tries = 3;
            if (CoopDiagAllow(budget, 30))
                OthelloCompatLog("[%lld s, %s] Lage-Schutz: %s hat eine ungueltige Lage (%.0f/%.0f/%.0f, Zustand %s) - kein Ort gefunden (Wegpunkt %s), "
                    "bleibt so", DiagSeconds(), DiagRole(), name.c_str(), bad.n[0], bad.n[1], bad.n[2], npc->state.curState.name.ToChar(),
                    npc->wpname.IsEmpty() ? "-" : npc->wpname.ToChar());
            return;
        }
        CoopNpcPlace(npc, pos, true);
        if (oCAniCtrl_Human* ac = npc->GetAnictrl()) {   // was der Bewegungsregler aus der alten Lage weitertraegt
            if (!CoopFiniteVec(ac->velocity) || !_finite(ac->velocityLen2)) {
                ac->velocity = zVEC3(0.f, 0.f, 0.f);
                ac->velocityLen2 = 0.f;
            }
            if (!_finite(ac->fallDownStartY) || !_finite(ac->fallDownDistanceY)) {
                ac->fallDownStartY = pos.n[1];
                ac->fallDownDistanceY = 0.f;
            }
        }
        if (npc->physicsEnabled)
            if (zCRigidBody* rb = npc->GetRigidBody())
                rb->SetVelocity(zVEC3(0.f, 0.f, 0.f));
        const bool ok = CoopTrafoFinite(npc);
        if (ok) {
            CoopNpcLageFixed++;
            CoopNpcLageLastNpc = npc;
            CoopNpcLageLastPos = pos;
        }
        if (CoopDiagAllow(budget, 30))
            OthelloCompatLog("[%lld s, %s] Lage-Schutz: %s hatte eine ungueltige Lage (%.0f/%.0f/%.0f, Zustand %s) - %s %s (%.0f/%.0f/%.0f), Versuch %d",
                DiagSeconds(), DiagRole(), name.c_str(), bad.n[0], bad.n[1], bad.n[2], npc->state.curState.name.ToChar(),
                ok ? "gesetzt an" : "NICHT zu reparieren an", where.c_str(), pos.n[0], pos.n[1], pos.n[2], tries);
    }

    // jedes Bild nach dem Slot-Waechter (Plugin.cpp): alle NPCs der Welt einmal je Sekunde, nach dem Laden erst nach 2 s
    void CoopNpcLagePulse() {
        if (!ogame || !player || !ogame->GetGameWorld())
            return;
        const long long now = GetCurrentMs();
        if (CoopNpcLageNextMs < 0)
            CoopNpcLageNextMs = now + 2000;
        if (now < CoopNpcLageNextMs)
            return;
        CoopNpcLageNextMs = now + 1000;
        for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next) {
            oCNpc* npc = l->data;
            if (npc && npc != player && !PlayerNpcs.count(npc) && !CoopTrafoFinite(npc))
                CoopNpcLageRepair(npc);
        }
    }

    // beim Laden (Plugin.cpp LoadBegin): Zeiger der alten Welt verwerfen
    void CoopNpcLageWorldGone() {
        CoopNpcLageTries.clear();
        CoopNpcLageNextMs = -1;
    }

    // Testschritt (CoopSelfTest.cpp): Versuche fuer diesen NPC vergessen
    void CoopNpcLageForget(oCNpc* npc) {
        CoopNpcLageTries.erase(npc);
    }

    // u238 (Nutzer 09.11.: "im aktuellen g1 run sehe ich noch die Coop einstellungen und hotkeys"): laeuft dieses Gothic in einem
    // automatischen Lauf (-cooptest:, auch Testlaeufe und Aufnahmen)? Dort keine Hinweise an Spieler in der Meldungszeile
    bool CoopAutoLauf() {
        static const bool a = strstr(GetCommandLineA(), "-cooptest:") != NULL;
        return a;
    }

    // v39 (Nutzer: "nur noch mit Shift+F1, Shift+F2, Shift+F3, Shift+F4, damit man nicht aus Versehen disconnected"):
    // Shift gedrueckt? Wie CoopSimShiftDown (CoopDialogSync.cpp): zinput, sonst Windows-Taste, wenn das Spielfenster vorn ist.
    bool CoopShiftDown() {
        if (zinput->KeyPressed(KEY_LSHIFT) || zinput->KeyPressed(KEY_RSHIFT))
            return true;
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg)
            GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    }

    // v51 (O1): Test v50 - beim Client wurde die Host-Figur in 5 min viermal geloescht und neu erzeugt (neue Adresse, gleiche
    // Lage), das Zuschau-Fenster ging jedes Mal aus. Ursache: Othellos Test-Modus legt Noclip auf Shift+F3 (OTHELLO_ABI:
    // "noclip (SHIFT + F3)", "deactivate (F3)", angezeigt nur bei ogame->game_testmode = oCGame+0xB0, wie im SDK) - dieselbe
    // Taste wie GTs "Figuren neu" (reinitPlayersKey, Standard F3). Jedes Ein-/Ausschalten von Noclip erzeugte alle Coop-Figuren
    // neu (Schnappschuss des Clients: S_NOCLIP genau zu diesen Zeiten). Allgemein: im Test-Modus belegt schon die Engine F2-F12
    // (oCGame::TestKeys 0x00660000, Schalter ueber 0x006625D0/0x00662538; Othello ersetzt den F3-Zweig 0x00660DF1 durch
    // OTHELLO_ABI+0x89180). Jetzt: liegt "Figuren neu" auf F2-F12 und ist der Test-Modus an, tut GT nichts. Beides wird
    // protokolliert, damit ein Neuaufbau der Figuren im Log zu sehen ist.
    bool CoopReinitKeyAllowed(int key) {
        const bool fkey = (key >= KEY_F2 && key <= KEY_F10) || key == KEY_F11 || key == KEY_F12;
        const bool testmode = ogame && ogame->game_testmode != 0;
        const bool allowed = !(fkey && testmode);
        static CoopDiagBudget logged = { 0, 0 };
        if (CoopDiagAllow(logged, 10)) {
            if (allowed)
                OthelloCompatLog("[%lld s, %s] Figuren neu (Taste reinitPlayersKey mit Shift): %u Figur(en) werden neu erzeugt",
                    DiagSeconds(), DiagRole(), (unsigned)PlayerNpcs.size());
            else
                OthelloCompatLog("[%lld s, %s] Shift+F-Taste im Test-Modus gehoert dem Spiel (Othello: Shift+F3 = Noclip) -"
                    " Figuren neu nicht ausgeloest", DiagSeconds(), DiagRole());
        }
        return allowed;
    }

    int CoopFollowPoints(zVEC3* out, int max);   // v41: CoopFarSync.cpp

    std::vector<oCNpc*> GetVisibleNpcs() {
        std::vector<oCNpc*> npcs;
        auto* list = CoopWorldNpcListFirst(ogame->GetGameWorld());
        // v41: auch NPCs im Umkreis der Figuren (Verfolgungspunkt beim Mitspieler, nur Host)
        zVEC3 follow[8];
        const int followCount = CoopFollowPoints(follow, 8);

        while (list) {
            auto npc = list->data;
            auto npcPosition = npc->GetPositionWorld();
            auto playerPosition = player->GetPositionWorld();

            if (npc->vobLeafList.GetNum() == 0) {
                list = list->next;
                continue;
            }

            bool nearFigure = false;
            for (int f = 0; f < followCount && !nearFigure; f++)
                nearFigure = follow[f].Distance(npcPosition) < BROADCAST_DISTANCE;

            if (playerPosition.Distance(npcPosition) < BROADCAST_DISTANCE || nearFigure) {
                if (!npc->IsAPlayer() && !IsCoopPlayer(npc->GetObjectName())) {
                    npcs.push_back(npc);
                }
            }
            list = list->next;
        }

        return npcs;
    }

    float GetHeading(oCNpc* npc)
    {
        float x = *(float*)((DWORD)npc + 0x44);
        // u164 (P171): asin nur von -1 bis 1. Ist die Matrix minimal ueber 1 skaliert und schaut der NPC fast genau entlang x, liegt
        // der Wert knapp ueber 1 - asin lieferte NaN, und die Rueckgabe der Kampf-Uebergabe drehte den NPC beim Host damit (Testlauf
        // u152, CoopNpcLagePulse oben). Eine NaN-Matrix ergibt hier einen endlichen Wert statt NaN
        if (!(x >= -1.f && x <= 1.f))
            x = x > 1.f ? 1.f : x < -1.f ? -1.f : 0.f;   // NaN -> 0
        float rotx = asin(x) * 180.0f / 3.14f;
        float y = *(float*)((DWORD)npc + 0x64);
        if (y > 0)
        {
            if (x < 0)
                rotx = 360 + rotx;
        }
        else
        {
            if (rotx > 0)
                rotx = 180 - rotx;
            else
            {
                rotx = 180 + rotx;
                rotx = 360 - rotx;
            }
        }
        return rotx;
    };

    int ReadConfigKey(std::string key, string _default) {
        auto stringKey = CoopConfig.contains(key) ?
            string(CoopConfig[key].get<std::string>().c_str()).ToChar() :
            _default;

        return GetEmulationKeyCode(stringKey);
    }

    bool IsPlayerTalkingWithAnybody() {
        return ogame->GetCameraAI()->GetMode().Compare("CAMMODDIALOG");
    }

    bool IsPlayerTalkingWithNpc(zCVob* npc) {
        if (!ogame->GetCameraAI()->GetMode().Compare("CAMMODDIALOG")) {
            return false;
        }

        if (player->talkOther == npc) {
            return true;
        }

        if (ogame->GetCameraAI()->targetVobList.GetNum() > 0) {
            for (int i = 0; i < ogame->GetCameraAI()->targetVobList.GetNum(); i++) {
                auto vob = ogame->GetCameraAI()->targetVobList[i];
                if (npc == vob) {
                    return true;
                }
            }
        }

        return false;
    }

    // Fuehrt Gothics Dialogverwaltung diesen NPC gerade als Gespraechspartner des Spielers?
    // IsPlayerTalkingWithNpc erkennt den Dialog erst am Kameramodus CAMMODDIALOG; der springt
    // aber erst an, wenn sich der NPC schon zum Spieler gedreht hat. Vorher blockierte GT auf dem
    // Client die Dreh-Animationen - die Drehung wurde nie fertig, der Dialog hing.
    //
    // Bewusst NICHT ueber talkOther: Gothic setzt es auch bei Drohung/Kampfansage und loescht es
    // danach nicht (gemessen: talkOther=CS_ESKORTE2 bei IsDone=1). In v6 fuehrte das dazu, dass
    // der Client alle Host-Daten dieses NPCs verwarf - Position, Animation und Treffer.
    bool CoopNpcInDialogWithPlayer(zCVob* vob) {
        if (!vob || !player || vob->GetCharacterClass() != 2)
            return false;
        oCInformationManager& im = oCInformationManager::GetInformationManager();
        return im.Npc == (oCNpc*)vob && !im.IsDone;
    }

    // u206 (P240, Archolos-Testlauf u205): Beim Client kam mit NPCs, die lehnen, sitzen oder mit verschraenkten Armen Wache stehen,
    // nie ein Gespraech zustande ("redet nicht (kein Dialog nach 9 s)": Fabio ZS_LEAN, Urs ZS_CHECKLIST, Kazeem ZS_SIT_TURKISH, Jorn
    // ZS_STAND_GUARDING; Ezekiel steht und redete). B_AssessTalk stellt AI_StandUp(self) vor AI_StartState(self, ZS_Talk) - der
    // zCModel::StartAni-Haken liess die Aufsteh-Animation (T_LEAN_2_STAND, T_HGUARD_2_STAND ...) aber nur fuer Dialogpartner zu, und
    // das wird der NPC erst in ZS_Talk. AI_StandUp wurde nie fertig. Jetzt gilt ab dem Ansprechen 8 s lang "Gespraechsbeginn": eigene
    // Animationen erlaubt, Host-Daten zurueckgestellt wie im Dialog. Nur Zeigervergleich, der Merker wird nie dereferenziert.
    // Allgemein (G1/G2A).
    // u210 (P245, Archolos-Dauerlauf b318: der Client sprach Ezekiel immer wieder an, ohne dass ein Gespraech kam - jedes Ansprechen
    // gab 8 s frei, Ezekiel spielte beim Client seinen eigenen Tagesablauf (hinsetzen, laufen, umsehen; ueber 600 Zeilen in 48 min)
    // statt der Daten des Hosts): im Gespraechsbeginn nur noch Uebergaenge zum Stehen und Drehungen (CoopTalkStartAniOk), und je NPC
    // hoechstens zweimal in 60 s
    static zCVob* CoopTalkStartVob = NULL;
    static long long CoopTalkStartUntilMs = 0;
    static zCVob* CoopTalkStartLastVob = NULL;
    static long long CoopTalkStartFirstMs = 0;
    static int CoopTalkStartCount = 0;

    void CoopTalkStartMark(zCVob* vob) {
        if (!vob)
            return;
        if (vob == CoopTalkStartLastVob && CurrentMs < CoopTalkStartFirstMs + 60000) {
            if (++CoopTalkStartCount > 2)
                return;   // P245: wer nach zwei Versuchen nicht redet, bleibt Marionette des Hosts
        }
        else {
            CoopTalkStartLastVob = vob;
            CoopTalkStartFirstMs = CurrentMs;
            CoopTalkStartCount = 1;
        }
        CoopTalkStartVob = vob;
        CoopTalkStartUntilMs = CurrentMs + 8000;
    }

    // P245: was ein NPC zum Aufstehen fuer ein Gespraech braucht - T_LEAN_2_STAND, T_HGUARD_2_STAND, Mobs T_BENCH_S1_2_S0, Drehungen,
    // Stehen und Laufen danach; nicht Hinsetzen, Anlehnen oder Umsehen
    bool CoopTalkStartAniOk(const char* ani) {
        if (!ani)
            return false;
        return strstr(ani, "_2_STAND") || strstr(ani, "_2_S0") || strstr(ani, "TURN") || !strcmp(ani, "S_RUN") || !strcmp(ani, "S_STAND") ||
            !strcmp(ani, "S_WALK");
    }

    bool CoopTalkStarting(zCVob* vob) {
        if (!vob || vob != CoopTalkStartVob)
            return false;
        if (CurrentMs >= CoopTalkStartUntilMs) {
            CoopTalkStartVob = NULL;
            CoopTalkStartUntilMs = 0;
            return false;
        }
        return true;
    }

    // u308 (P482, Spieler von Archolos 29.12.: "Client can't start dialogue that would trigger a cutscene ... its locked without option to use Esc"):
    // In einer Szene wartet der Held mit AI_WaitTillEnd auf den letzten Befehl einer weiteren Person (LeGos TRIA_Start: aufstehen, umdrehen;
    // Archolos: hingehen). Beim Client ist sie Puppe des Hosts: Der StartAni-Haken liess sie nicht aufstehen oder gehen, die Daten des Hosts
    // stellten sie zurueck. Ihr Befehl wurde nie fertig, der Held wartete fuer immer. Jetzt gilt wie der Gespraechspartner, auf wen der eigene
    // Held, sein Gespraechspartner oder ein anderer Beteiligter gerade wartet (EV_WAITTILLEND, die Person steht in target). Allgemein (G1/G2A).
    // Wer einmal dazugehoert, bleibt es bis zum Ende des Gespraechs - sonst springt er zwischen zwei Saetzen an den Platz des Hosts zurueck.
    bool CoopClientAlone();                      // u29: CoopWorlds.cpp
    static std::vector<oCNpc*> CoopSzeneLeute;   // je Bild neu, nur Zeigervergleich
    static long long CoopSzeneMs = -1, CoopSzeneSeitMs = 0;
    bool CoopSzeneAus = false;                   // nur Coop-Test: Gegenprobe ohne P482
    bool CoopKampfMeldungAus = false;   // nur Coop-Test: Gegenprobe ohne P382 und P390 (u309)

    // u309 (P490): StartAIState merkt sich OTHER und VICTIM so, wie sie gerade im Parser stehen (parOther, parVictim). Startet der Coop einen
    // Kampfzustand selbst (Uebergabe an den Client, zurueck an den Host, Angriff nach einem Gespraech), steht dort der Rest vom letzten
    // Skriptaufruf, meist nichts (Tagesablauf irgendeines NPC). C_WantToFlee fragt dann nach niemandem: In New Balance vergleicht C_NpcIsUndead
    // ihn mit Untoten, die es in der Welt nicht gibt - Hlp_GetInstanceID ist bei beiden -1, also "untot", und Buerger, Bauern und Sektenleute
    // liefen weg statt anzugreifen. Darum den Gegner setzen, wie es B_Attack tut, und danach den alten Stand zuruecklegen
    static bool CoopStartOhneOther = false;   // vor dem letzten Aufruf stand kein OTHER im Parser (Protokoll)
    bool CoopGegnerAus = false;               // nur Coop-Test: Gegenprobe ohne P490, Start mit leerem OTHER
    static int CoopStartGegen(oCNpc* npc, const char* zustand, oCNpc* gegner) {
        if (!npc || !zustand || !parser)
            return 0;
        zCPar_Symbol* so = parser->GetSymbol(zSTRING("OTHER"));
        zCPar_Symbol* sv = parser->GetSymbol(zSTRING("VICTIM"));
        void* altOther = so ? (void*)so->offset : NULL;
        void* altVictim = sv ? (void*)sv->offset : NULL;
        CoopStartOhneOther = !altOther;
        if (so)
            parser->SetInstance(zSTRING("OTHER"), CoopGegnerAus ? NULL : gegner);
        if (sv)
            parser->SetInstance(zSTRING("VICTIM"), NULL);
        const int ok = npc->state.StartAIState(zSTRING(zustand), FALSE, 0, 0.f, FALSE);
        if (so)
            parser->SetInstance(zSTRING("OTHER"), altOther);
        if (sv)
            parser->SetInstance(zSTRING("VICTIM"), altVictim);
        return ok;
    }

    static void CoopSzeneSammeln() {
        const std::vector<oCNpc*> vorher = CoopSzeneLeute;
        CoopSzeneLeute.clear();
        if (!player || !ogame || IsLoadingLevel || CoopClientAlone())
            return;
        std::vector<oCNpc*> offen(1, player);
        oCInformationManager& im = oCInformationManager::GetInformationManager();
        static bool vorherGespraech = false;
        const bool gespraech = im.Npc && !im.IsDone && im.Player == player && im.Npc != player;
        if (gespraech)
            offen.push_back(im.Npc);
        const size_t fest = offen.size();
        if (gespraech && vorherGespraech && !vorher.empty())   // nur, wer noch in der Welt ist - die alten Zeiger werden bloss verglichen
            for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next)
                if (l->data && l->data != im.Npc && std::find(vorher.begin(), vorher.end(), l->data) != vorher.end() && !l->data->IsDead())
                    offen.push_back(l->data);
        vorherGespraech = gespraech;
        oCMsgConversation* wartet = NULL;   // der erste Wartebefehl des Helden, fuer das Log unten
        for (size_t i = 0; i < offen.size() && offen.size() < 12; i++) {
            zCEventManager* em = offen[i]->GetEM(TRUE);
            for (int k = 0; em && k < em->GetNumMessages(); k++) {
                zCEventMessage* m = em->GetEventMessage(k);
                oCMsgConversation* c = m && !m->IsDeleted() ? zDYNAMIC_CAST<oCMsgConversation>(m) : NULL;
                if (!c || c->subType != oCMsgConversation::EV_WAITTILLEND || !c->target || c->target->GetCharacterClass() != 2)
                    continue;
                oCNpc* n = (oCNpc*)c->target;
                if (!i && !wartet)
                    wartet = c;
                if (n != player && !PlayerNpcs.count(n) && !n->IsDead() && std::find(offen.begin(), offen.end(), n) == offen.end())
                    offen.push_back(n);
            }
        }
        CoopSzeneLeute.assign(offen.begin() + fest, offen.end());

        // Log: je Sitzung hoechstens 60 Zeilen
        static int CoopSzeneLogZeilen = 0;
        for (size_t i = 0; i < CoopSzeneLeute.size() && CoopSzeneLogZeilen < 60; i++) {
            oCNpc* n = CoopSzeneLeute[i];
            if (!n || std::find(vorher.begin(), vorher.end(), n) != vorher.end())
                continue;
            OthelloCompatLog("[%lld s, %s] Szene: %s bewegt sich hier selbst - der eigene Held wartet auf ihn (P482)", DiagSeconds(), DiagRole(),
                n->GetObjectName().ToChar());
            CoopSzeneLogZeilen++;
        }

        static oCMsgConversation* vorherWartet = NULL;   // nur Zeigervergleich
        if (wartet != vorherWartet) {
            vorherWartet = wartet;
            CoopSzeneSeitMs = CurrentMs;
        }
        else if (wartet && CurrentMs >= CoopSzeneSeitMs + 30000 && CoopSzeneLogZeilen < 60) {
            oCNpc* n = (oCNpc*)wartet->target;
            int befehle = 0;
            std::string art = "-";
            if (zCEventManager* em = n ? n->GetEM(TRUE) : NULL) {
                befehle = em->GetNumMessages();
                if (befehle > 0) {
                    if (zCEventMessage* m = em->GetEventMessage(0))
                        if (!m->IsDeleted())
                            art = zSTRING(m->MD_GetSubTypeString(m->GetSubType())).ToChar();
                }
            }
            OthelloCompatLog("[%lld s, %s] Szene: der Held wartet seit 30 s auf %s - %d Befehle, zuerst %s (P482)", DiagSeconds(), DiagRole(),
                n ? n->GetObjectName().ToChar() : "?", befehle, art.c_str());
            CoopSzeneLogZeilen++;
            CoopSzeneSeitMs = CurrentMs + 3600000;   // je Wartezeit nur eine Zeile
        }
    }

    bool CoopSzeneMit(zCVob* vob) {
        if (!vob || !ClientThread || ServerThread || CoopSzeneAus)
            return false;
        if (CoopSzeneMs != CurrentMs) {
            CoopSzeneMs = CurrentMs;
            CoopSzeneSammeln();
        }
        return std::find(CoopSzeneLeute.begin(), CoopSzeneLeute.end(), (oCNpc*)vob) != CoopSzeneLeute.end();
    }

    float GetDistance3D(float aX, float aY, float aZ, float bX, float bY, float bZ)
    {
        float distX = aX - bX;
        float distY = aY - bY;
        float distZ = aZ - bZ;
        return sqrt(distX * distX + distY * distY + distZ * distZ);
    };

    bool IgnoredSyncNpc(zCVob* npc) {
        auto name = npc->GetObjectName();

        for (unsigned int i = 0; i < IgnoredSyncNpcsCount; i++)
        {
            if (strcmp(name.ToChar(), IgnoredSyncNpcs[i]) == 0)
                return true;
        }

        return false;
    }

    // u150 (P153): Reihenfolge fuer die Nummern gleichnamiger NPCs. Bis u149 zaehlte die Weltliste, und deren Reihenfolge weicht nach dem Laden
    // zwischen den PCs ab, weil jeder seine eigene Weltdatei laedt (Testlauf: 71 % der Gruppen in Gothic 1, 18 % in Othello, 22 % in Gothic 2
    // vertauscht). Derselbe Name meinte dann zwei verschiedene Figuren: Der Tod eines Monsters traf beim Partner sein Gegenstueck, und das blieb
    // in dessen Spielstand. Jetzt zaehlen Lebende zuerst, danach die Lage. Allgemein.
    void CoopNpcNameOrder(std::vector<oCNpc*>& order) {
        std::stable_sort(order.begin(), order.end(), [](oCNpc* a, oCNpc* b) {
            const bool deadA = a->IsDead(), deadB = b->IsDead();
            if (deadA != deadB)
                return deadB;
            const zVEC3 pa = a->GetPositionWorld(), pb = b->GetPositionWorld();
            if (pa.n[0] != pb.n[0])
                return pa.n[0] < pb.n[0];
            if (pa.n[2] != pb.n[2])
                return pa.n[2] < pb.n[2];
            return pa.n[1] < pb.n[1];
        });
    }

    bool CoopSpawnListHas(oCNpc* npc);   // v43: CoopFarSync.cpp

    // u300 (P416, Bossprobe New Balance 25.12.2026, Absturz beim Mitspieler): Die DLL der Mod haelt sich auf jedem PC eine unsichtbare Hilfsfigur
    // (GIANT_RAT, 10000 LP): nie in der Welt, in keiner Spawn-Liste, vom Speichern ausgenommen; bei jedem Speichern loescht die Mod sie und legt sie
    // neu an. GT gab ihr einen Namen und behandelte sie wie einen NPC (gemeldet, getoetet, wiederbelebt). So ein Objekt bekommt keinen. Allgemein
    static bool CoopIstHilfsfigur(oCNpc* npc) {
        return npc->vobLeafList.GetNum() == 0 && npc->dontWriteIntoArchive && !CoopSpawnListHas(npc);
    }

    bool CoopGestaltVerborgen(oCNpc* npc);   // u301 (NB26): CoopGestalt.cpp

    void BuildGlobalNpcList() {
        PluginState = "BuildGlobalNpcList";

        auto* list = CoopWorldNpcListFirst(ogame->GetGameWorld());
        // u302 (NB36, P438): bis u301 "noch kein Tagesablauf gemerkt". In einer Welt ohne Tagesablaeufe (Insel der Wassermagier in New
        // Balance) blieb es damit bei jedem Durchlauf der erste, und spaeter eingesetzte NPCs galten als beim Laden vorhanden.
        const bool firstRun = !NamenErstlaufFertig;
        int diagRtnEntries = 0;
        int diagWorldNpcs = 0;

        if (firstRun) {
            auto* rtnList = rtnMan->rtnList.next;
            while (rtnList) {
                auto rtn = rtnList->data;
                diagRtnEntries++;
                if (NpcToFirstRoutineWp.count(rtn->npc) == 0) {
                    NpcToFirstRoutineWp[rtn->npc] = rtn->wpname.ToChar();
                }
                rtnList = rtnList->next;
            }

            while (list) {
                auto npc = list->data;
                if (!CoopIstHilfsfigur(npc))   // u300 (P416)
                    NamesCounter[string(npc->GetObjectName())] += 1;
                list = list->next;
            }
        }

        std::vector<oCNpc*> order;
        for (list = CoopWorldNpcListFirst(ogame->GetGameWorld()); list; list = list->next)
            order.push_back(list->data);
        if (firstRun)
            CoopNpcNameOrder(order);

        for (oCNpc* npc : order) {
            diagWorldNpcs++;

            if (npc->IsAPlayer() || IsCoopPlayer(npc->GetObjectName()) || IgnoredSyncNpc(npc) || NpcToUniqueNameList.count(npc) ||
                CoopIstHilfsfigur(npc) || CoopGestaltVerborgen(npc))   // u301 (NB26): der eigene Held, solange er verwandelt ist
                continue;

            auto objectName = string(npc->GetObjectName());
            CStringA name = "";
            if (firstRun && NamesCounter[objectName] == 1) {   // u258 (P309): einziger seiner Art - nur beim ersten Lauf nach dem Laden
                name = objectName;
            }
            else {
                auto secondUniquePart = npc->wpname ? string(npc->wpname) : string("UNKNOW");
                if (NpcToFirstRoutineWp.count(npc) > 0 && !NpcToFirstRoutineWp[npc].IsEmpty()) {
                    secondUniquePart = NpcToFirstRoutineWp[npc];
                }
                if (!firstRun) {
                    secondUniquePart = npc->wpname ? string::Combine("DYNAMIC-%s", string(npc->wpname)) : string("DYNAMIC");
                }
                name = string::Combine("%s-%s", string(npc->GetObjectName()), secondUniquePart);
                NamesCounter[name] += 1;
            }

            auto uniqueName = string::Combine("%s-%i", name, NamesCounter[name]);
            // u258 (P309, Xeres-Volltest 14.11.): nach dem Laden hiess eine Molerat-Leiche "MOLERAT-1" (einzige ihrer Art beim ersten
            // Lauf), ein spaeter eingesetzter Molerat bekam denselben Namen (NamesCounter blieb 1) - zwei NPCs gleichen Namens; beim
            // Client wurde die eigene, eben eingefuegte Kopie nie uebernommen und griff den Helden bis zum Tod an. Spaeter erzeugte NPCs
            // heissen jetzt immer "<Objekt>-DYNAMIC-<Wegpunkt>-n" (oben), und kein Name wird vergeben, den schon ein anderer NPC traegt.
            // Allgemein.
            for (int g = 0; g < 1000; g++) {
                auto taken = UniqueNameToNpcList.find(uniqueName);
                if (taken == UniqueNameToNpcList.end() || !taken->second || taken->second == npc)
                    break;
                NamesCounter[name] += 1;
                uniqueName = string::Combine("%s-%i", name, NamesCounter[name]);
            }
            UniqueNameToNpcList[uniqueName] = npc;
            NpcToUniqueNameList[npc] = uniqueName;
            CoopDiagNameAssigned(uniqueName, npc, firstRun);
        }

        NamenErstlaufFertig = true;
        CoopDiagListBuilt(firstRun, diagWorldNpcs, diagRtnEntries);
    }

    // u51 (Durchsicht u50, Befund 1): Uhrzeit des Hosts samt Spieltag uebernehmen. Bis u50 kamen nur Stunde und Minute an -
    // oCWorldTimer::SetTime (G2A 0x00780E40, G1 0x006D7C00) schreibt nur worldTime (+0), der Tag (+4) blieb. Stand der Client kurz
    // nach Mitternacht vor dem Host, setzte ihn der Host auf 23:59 des schon neuen Tags zurueck, und er zaehlte Mitternacht ein
    // zweites Mal (Pruefrunde Lauf 5, Schritt 114: Host Tag 0 01:40, Client Tag 2 01:39); auch allein Schlafen blieb im Tag stehen.
    // Jetzt auch der Tag (oCWorldTimer::SetDay G2A 0x00780DE0, G1 0x006D7BA0 - schreibt nur +4). day < 0: Partner vor u51, wie
    // bisher nur die Uhrzeit. Allgemein (G1/G2).
    // u83: Abstand der Uhr des Hosts zur eigenen in Spielminuten (Tag mitgerechnet, also auch ueber Mitternacht; day < 0: nur die Uhrzeit)
    int CoopHostTimeDiffMin(int day, int h, int m) {
        int d0 = 0, h0 = 0, m0 = 0;
        if (ogame)
            ogame->GetTime(d0, h0, m0);
        return ((day >= 0 ? day : d0) * 1440 + h * 60 + m) - (d0 * 1440 + h0 * 60 + m0);
    }

    // u83 (Nutzer: "sollten wir mal die Uhrzeit des Clients tatsaechlich mit dem Host synchronisieren"): t = genaue Spielzeit des
    // Hosts (oCWorldTimer::worldTime). Bis u82 kamen alle 10 s nur Stunde und Minute - der Client sprang auf den Minutenanfang
    // zurueck und lief dazwischen frei (Dauerlauf u78 mit dem Host auf x2, u80: bis 5 Spielminuten voraus; an einer Grenze des
    // Tagesablaufs wechselten seine NPCs so im 10-s-Takt hin und her, Harad pendelte 40 m - harte Spruenge). Jetzt jede Sekunde genau;
    // ein Sprung ueber 30 Spielminuten (der Host hat geschlafen) startet die Tagesablaeufe neu wie im Weltprozess. t < 0: Partner vor
    // u83, wie bisher nur Stunde und Minute.
    // u204 (P232): eigene Uhr-Anfrage an den Host offen (Schlafen bzw. Skript beim Client, CoopDialogSync.cpp CoopExtWldSetTime) - bis der
    // Host die neue Uhr meldet, keine abweichende Host-Uhr uebernehmen (sonst sprang der Client zurueck und startete die Tagesablaeufe
    // zweimal neu). Hoechstens 30 s, dann gilt wieder die Uhr des Hosts (aelterer Host ohne P232).
    static long long CoopTimeHoldUntilMs = 0;

    void CoopApplyHostTime(int day, int h, int m, const char* why, float t = -1.f) {
        if (!ogame || h < 0 || h > 23 || m < 0 || m > 59)
            return;
        if (CoopTimeHoldUntilMs) {
            if (abs(CoopHostTimeDiffMin(day, h, m)) <= 2)
                CoopTimeHoldUntilMs = 0;   // der Host hat sie uebernommen
            else if (CurrentMs < CoopTimeHoldUntilMs)
                return;
            else {
                CoopTimeHoldUntilMs = 0;
                OthelloCompatLog("[%lld s, %s] Uhrzeit: der Host hat die hier gestellte Uhr nicht uebernommen - gilt wieder seine (P232)",
                    DiagSeconds(), DiagRole());
            }
        }
        oCWorldTimer* timer = ogame->GetWorldTimer();
        if (!timer)
            return;
        int d0 = 0, h0 = 0, m0 = 0;
        ogame->GetTime(d0, h0, m0);
        const int diff = CoopHostTimeDiffMin(day, h, m);
        if (day >= 0 && day != d0) {
            timer->SetDay(day);
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 10))
                OthelloCompatLog("[%lld s, %s] Uhrzeit: Spieltag %d -> %d wie beim Host (%02d:%02d -> %02d:%02d, %s)", DiagSeconds(),
                    DiagRole(), d0, day, h0, m0, h, m, why);
        }
        if (t >= 0.f)
            timer->worldTime = t;
        else
            timer->SetTime(h, m);
        if (abs(diff) >= 2) {   // u83: groessere Korrektur melden (zeigt, wie weit die Uhren auseinanderlaufen)
            static CoopDiagBudget big = { 0, 0 };
            if (CoopDiagAllow(big, 20))
                OthelloCompatLog("[%lld s, %s] Uhrzeit: %+d Spielminuten zum Host - uebernommen (hier Tag %d %02d:%02d, Host Tag %d %02d:%02d, %s)%s",
                    DiagSeconds(), DiagRole(), diff, d0, h0, m0, day, h, m, why, abs(diff) > 30 ? " - Tagesablaeufe neu" : "");
        }
        if (abs(diff) > 30 && rtnMan)
            rtnMan->RestartRoutines();
    }

    // u83: kleine Korrektur (hoechstens 2 Spielminuten) - die gilt auch im Gespraech, eine grosse wartet bis zu dessen Ende
    bool CoopHostTimeSmall(int day, int h, int m) {
        return abs(CoopHostTimeDiffMin(day, h, m)) <= 2;
    }

    // u186 (Test-Fenster 05.11.: die PC-Uhr sprang um 14:31 eine Stunde zurueck - Zeitzone geaendert, danach Abgleich mit time.windows.com;
    // in den laufenden Spielen verschoben sich damit alle Fristen um diese Stunde: Test-Ende, Stillstand, Gespraechssperren, Kapitel-Warten):
    // GetCurrentMs misst nur noch Abstaende, mit der monotonen Uhr (steady_clock, auf Windows QueryPerformanceCounter - auch zwischen den
    // Prozessen eines PCs gleich, z. B. Weltprozess). Geprueft: Kein Zeitpunkt geht ans Netz oder in eine Datei (nur Abstaende wie
    // "vor_s"), die Truhen-Epoche wird nur auf Gleichheit verglichen; Uhrzeiten (Spielstaende, Logs, Dateien) kommen weiter aus
    // GetLocalTime, time und FILETIME. Allgemein.
    // u187 (Hinweis Test-Fenster): steady_clock zaehlt ab dem Hochfahren des PCs - eine Frist "jetzt > x + N" mit x = 0 ("noch nie") griffe
    // dann in den ersten N ms nach dem Hochfahren nicht. Darum ein fester Versatz (Uhrzeit beim ersten Aufruf minus steady): Die Werte
    // liegen wie bisher in der Groessenordnung der Unix-Zeit, der Gang bleibt monoton.
    long long GetCurrentMs() {
        using namespace std::chrono;
        static const long long offset = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()
            - duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count() + offset;
    }

    static int GetPartyMemberID() {
        zCPar_Symbol* sym = parser->GetSymbol("AIV_PARTYMEMBER");
        if (!sym)
#if ENGINE >= Engine_G2
            return 15;
#else
            return 36;
#endif
        int id;
        sym->GetValue(id, 0);
        return id;
    }

    static int GetFriendDefaultInstanceId() {
        auto instId = parser->GetIndex(FriendInstanceId);

        return instId;
    }
}