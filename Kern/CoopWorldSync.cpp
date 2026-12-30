// Supported with union (c) 2020 Union team
// Union SOURCE file

#include <intrin.h>   // _ReturnAddress
#include <set>

namespace GOTHIC_ENGINE {

    // --- Welt-Abgleich: Truhen und Gegenstaende (v13, 18.10.2026) -------------------------------
    //
    // Bis v12 gleicht GT nur NPCs ab; Truhen und Gegenstaende am Boden laufen auf jedem PC fuer sich.
    // Regel jetzt: der Host fuehrt den Bestand. Wer etwas tut, meldet es dem Host; der Host aendert
    // seine Welt und verteilt das Ergebnis an alle.
    //
    // Truhen (oCMobContainer):
    //   Oeffnen (Open 0x006843D0): Inhalt merken, SYNC_CHEST_OPEN an alle = Sperre; bei den anderen
    //   verweigert oCMobLockable::CanInteractWith (0x00681FC0) dann das Benutzen.
    //   Schliessen (Close 0x00684490): Client -> SYNC_CHEST_CLOSE mit der Differenz an den Host; der
    //   wendet sie an und schickt den vollen Inhalt als SYNC_CHEST_STATE an alle. Schliesst der Host
    //   selbst, schickt er gleich STATE. Das Bedienfeld arbeitet direkt auf containList (Open ruft
    //   items->vfunc+28(&containList)), daher genuegt der Vergleich Oeffnen/Schliessen - das deckt
    //   auch "alles nehmen" u. ae. von zUtilities ab.
    // Gegenstaende am Boden (v14):
    //   Test v13: weder normales Aufheben noch Quickloot kam an. Quickloot ist ein eigenes Plugin
    //   (UNION_QUICKLOOT.DLL in ScriptsOthello4.0_de.vdf) und ruft kein DoTakeVob, sondern legt direkt
    //   ins Inventar (oCNpcInventory::Insert). Darum jetzt unabhaengig vom Weg: ein freier Gegenstand
    //   verlaesst die Welt (oCWorld::RemoveVob 0x006D6EF0, GT-Hook in Hooks.cpp) und landet kurz darauf
    //   im Inventar eines NPCs (oCNpcInventory::Insert 0x0066C7D0 - der vtable-Platz gehoert zUnionUtils,
    //   das das Original weiter aufruft; dazu oCNpc::PutInInv 0x006A4FF0 als zweite Stelle).
    //   Spieler -> Client: SYNC_ITEM_TAKE an den Host, der seinen Gegenstand entfernt und SYNC_ITEM_GONE
    //   an alle schickt; Host: gleich SYNC_ITEM_GONE. Aufnahmen durch NPCs auf dem Host ebenso (die
    //   NPCs des Clients sind Abbilder). Von Spielern fallen gelassene Gegenstaende (RX_DROPPED_ITEM_*):
    //   das Fallenlassen bleibt beim alten GT-Weg (SYNC_DROPITEM), das Aufheben laeuft seit v18 hier mit,
    //   zugeordnet ueber den eindeutigen Objektnamen (Feld "o"), weil die Kopie beim anderen PC woanders
    //   liegt. Der alte GT-Weg (SYNC_TAKEITEM, nur ueber DoTakeVob und die Coop-Figur) griff bei Quickloot nie.
    //   Truhen ohne Oeffnen (Quickloot): Insert/Remove der Truhe (0x00683E80/EB0/F40) merken den
    //   Inhalt vorher; im naechsten Frame wird die Differenz wie beim Schliessen gemeldet.
    // Abgleich beim Verbinden und nach Weltwechsel:
    //   Client -> SYNC_WORLD_REQUEST; der Host schickt alle Truhen (SYNC_CHEST_BULK) und alle
    //   Gegenstaende am Boden (SYNC_ITEM_BULK). Der Client entfernt, was der Host nicht mehr hat
    //   (nur entfernen; weicht mehr als ein Viertel ab, Abbruch - vermutlich anderer Spielstand).
    //
    // Zuordnung ueber Weltdatei + Position: Truhen stehen fest, Gegenstaende aus der .zen liegen auf
    // beiden PCs an derselben Stelle. Alle benutzten Engine-Funktionen sind unter Othello unveraendert
    // (Speicherabbild gegen GothicMod.exe; auch vtable-Plaetze und virtuelle Aufrufstellen von
    // Open/Close/CanInteractWith/Insert/Remove geprueft). Ausgabe: system\GothicCoopOthello.log.

    // u12: Zustaende und Hilfsfunktionen bis "Senden" ohne Haken - in allen Engines gebaut, der Testlauf (CoopSelfTest.cpp)
    // braucht sie auch, wenn das Modul (G2A) noch aus ist. Ab "Senden" gilt die Freigabe (COOP_BUILD(World)).

    typedef std::map<std::string, int> CoopBestand;   // Instanzname -> Gesamtmenge

    struct CoopChestLock {
        std::string owner;
        long long since;
    };

    struct CoopItemBulk {
        int expected = -1;
        int received = 0;
        std::map<std::string, std::vector<zVEC3>> host;
    };

    static std::map<std::string, CoopChestLock> ChestLocks;              // Positionsschluessel -> Sperre
    static std::map<oCMobContainer*, CoopBestand> ChestOpenSnapshot;     // lokal geoeffnete Truhen
    static std::map<oCMobContainer*, std::vector<std::string>> ChestPendingDiffs;   // Host: waehrend er selbst offen hat
    static CoopItemBulk ItemBulk;
    static long long WorldLoadedMs = 0;
    static bool WorldRequestSent = false;
    static long long WorldBulkAtMs = 0;
    static long long ChestBusyMsgMs = 0;
    static unsigned long WorldSyncLines = 0;

    // v14: Gegenstand verlaesst die Welt -> landet er gleich in einem Inventar, ist er aufgehoben.
    struct CoopWorldGone {
        std::string inst;
        zVEC3 pos;
        long long ms;
        int amount = 1;
        std::string obj;   // Objektname, nur bei fallen gelassenen (RX_DROPPED_ITEM_*)
    };
    static std::map<oCItem*, CoopWorldGone> RecentWorldRemovals;   // je mit AddRef gehalten
    static std::map<oCItem*, long long> ReportedStillInWorld;      // schon gemeldet, Entfernen folgt noch (AddRef)
    // u70 (Dauertest u67: "HOST nahm ITPL_MUSHROOM_01 bei 31335_3889_-20391 - hier nicht gefunden", 30 min spaeter nahm der Client
    // genau dort einen Pilz, den es beim Host nicht mehr gab - doppelt): Entfernungen, die hier nicht gleich gingen (inst, Lage,
    // bis wann) - der Gegenstand kann spaeter auftauchen (eben geladen, noch nicht "frei"). Alle 2 s neu suchen, 2 min lang;
    // Laden leert die Liste (danach gleicht der Weltbestand ab)
    struct CoopPendingGone {
        std::string inst, by;
        zVEC3 pos;
        long long sinceMs = 0;
    };
    static std::vector<CoopPendingGone> PendingGone;
    static long long PendingGoneCheckMs = 0;
    static std::map<oCMobContainer*, CoopBestand> ChestDirty;      // Truhe ohne Oeffnen veraendert: Stand vorher
    static int ChestHookDepth = 0;
    static oCMobContainer* ChestFokus = NULL;                      // u308 (P487): Truhe im Fokus, siehe ChestFokusPulse
    static int WorldSyncApplying = 0;                              // > 0: eigene Aenderung, nicht melden
    void CoopWorldSyncEigene(int d) { WorldSyncApplying += d; }   // u300 (P415): RemoteNpc.cpp, angezeigte Runen und Fackeln
    static oCMobContainer* CoopTruheObj = NULL;                    // u97: gemeinsame Coop-Truhe (CoopTruhe.cpp) - keine Welt-Truhe
    static unsigned long WorldSyncDiagLines = 0;

    // v15: Pluendern toter/bewusstloser NPCs. Gezaehlt wird, was in diesem Frame aus ihrem Inventar
    // genommen wurde UND im Inventar des Spielers ankam (so zaehlen Skript-Aenderungen nicht mit).
    static std::map<std::string, CoopBestand> LootRemovals;        // GT-Name des NPCs -> Instanz -> Menge
    static CoopBestand PlayerReceived;                             // Instanz -> Menge (nicht aus der Welt)
    static int NpcInvHookDepth = 0;

    static void WorldSyncLog(const char* fmt, ...) {
        if (WorldSyncLines >= 800)
            return;
        WorldSyncLines++;
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] Welt-Sync: %s", DiagSeconds(), DiagRole(), buf);
    }

    // Diagnose fuer den naechsten Test: welcher Weg nimmt Gegenstaende (begrenzt auf 120 Zeilen).
    static void WorldSyncDiag(const char* fmt, ...) {
        if (WorldSyncDiagLines >= 120)
            return;
        WorldSyncDiagLines++;
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] Welt-Sync Diagnose: %s", DiagSeconds(), DiagRole(), buf);
    }

    // CoopModuleOf: u8 nach CoopCore.cpp (auch CoopMenuInject.cpp braucht es, wenn das Welt-Modul in einer Engine aus ist)

    bool CoopRuleWorld();   // v75: CoopDifficulty.cpp - Abgleich "Gegenstaende/Truhen" (Regel des Hosts)
    bool CoopLeadIsMine(oCNpc* npc);   // u296 (P406): CoopCombatLead.cpp - NPC, den dieser Client fuehrt

    static bool WorldSyncBase() {
        return (ServerThread || ClientThread) && !IsCoopPaused && !IsLoadingLevel && !WorldEditMode
            && ogame && ogame->GetGameWorld() && player && !(MyselfId == "_player_");
    }

    // v75: "Gegenstaende/Truhen aus" (Einstellungen -> COOP -> Abgleich, Host gibt vor) schaltet alles hier ab - jeder hat seine
    // eigenen Truhen und Gegenstaende am Boden.
    static bool WorldSyncAktiv() {
        return WorldSyncBase() && CoopRuleWorld();
    }

    // CoopWorldName: u11 in CoopCore.cpp

    static long CoopRound(float v) {
        return (long)floor(v + 0.5f);
    }

    static std::string CoopPosKey(const zVEC3& p) {
        char b[64];
        _snprintf(b, sizeof(b), "%ld_%ld_%ld", CoopRound(p.n[0]), CoopRound(p.n[1]), CoopRound(p.n[2]));
        b[sizeof(b) - 1] = 0;
        return b;
    }

    static json CoopPosJson(const zVEC3& p) {
        return json::array({ (int)CoopRound(p.n[0]), (int)CoopRound(p.n[1]), (int)CoopRound(p.n[2]) });
    }

    static bool CoopPosFromJson(const json& j, zVEC3& p) {
        if (!j.is_array() || j.size() != 3 || !j[0].is_number() || !j[1].is_number() || !j[2].is_number())
            return false;
        p = zVEC3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
        return true;
    }

    static float CoopDist(const zVEC3& a, const zVEC3& b) {
        const float dx = a.n[0] - b.n[0], dy = a.n[1] - b.n[1], dz = a.n[2] - b.n[2];
        return sqrtf(dx * dx + dy * dy + dz * dz);
    }

    static std::string CoopItemInst(oCItem* it) {
        return std::string(it->GetInstanceName().ToChar());
    }

    static int CoopItemAmount(oCItem* it) {
        return it->amount > 0 ? it->amount : 1;
    }

    // Haelt ein NPC den Gegenstand in einem Slot (Hand, Mund, Fackel ...)? Solche Gegenstaende haengen
    // im Vob-Baum NICHT unter dem NPC (Test v14: Essen/Bier der NPCs galt als "frei"). Massgeblich ist
    // TNpcSlot::vob (+30h) in oCNpc::invSlot (+9E8h); RemoveFromSlot (0x006A5F50) ruft DisableVob,
    // solange der Slot noch auf den Gegenstand zeigt (0x006A6133).
    static void CoopCollectSlotVobs(std::set<zCVob*>& out) {
        for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next) {
            oCNpc* npc = l->data;
            if (!npc)
                continue;
            for (int i = 0; i < npc->invSlot.GetNumInList(); i++) {
                TNpcSlot* s = npc->invSlot.GetSafe(i);
                if (s && s->vob)
                    out.insert(s->vob);
            }
        }
    }

    static bool CoopItemInNpcSlot(oCItem* it) {
        for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next) {
            oCNpc* npc = l->data;
            if (!npc)
                continue;
            for (int i = 0; i < npc->invSlot.GetNumInList(); i++) {
                TNpcSlot* s = npc->invSlot.GetSafe(i);
                if (s && s->vob == it)
                    return true;
            }
        }
        return false;
    }

    static bool CoopItemIsDropped(oCItem* it) {
        return it && it->GetObjectName().StartWith("RX_DROPPED_ITEM_");
    }

    // u157 (P162): Geschoss - von oCAIArrow::SetupAIVob gemerkt (Haken unten), bis es die Welt verlaesst, oder noch mit Pfeil-KI.
    // Es bleibt nie liegen: Trifft es, legt Gothic es ins Inventar des Getroffenen, sonst blendet die KI es aus und
    // zCVob::DoFrameActivity nimmt es aus der Welt. Der Partner hat es nie - weder melden noch als Aufheben werten.
    static std::map<oCItem*, long long> Projectiles;   // je mit AddRef gehalten
    static long long ProjectilesCheckMs = 0;
    int CoopProjectileSkips = 0;                       // Testlauf: Geschosse, die nicht als Aufheben galten

    static bool CoopItemIsProjectile(oCItem* it) {
        return it && (Projectiles.count(it) || (it->callback_ai && zDYNAMIC_CAST<oCAIArrowBase>(it->callback_ai)));
    }

    static void ProjectilesClear() {
        for (auto const& kv : Projectiles)
            kv.first->Release();
        Projectiles.clear();
    }

    // Liegt der Gegenstand frei in der Welt? Nicht: ausserhalb der Welt, in einem NPC-Slot oder als Kind
    // eines NPCs im Vob-Baum. slots: vorab gesammelt (Bestand/Abgleich), sonst wird die NPC-Liste durchsucht.
    // allowDropped: von Spielern fallen gelassene (RX_DROPPED_ITEM_<Zufall>, GT benennt sie beim Fallenlassen,
    // der andere PC legt eine Kopie gleichen Namens bei der Coop-Figur ab) zaehlen mit - nur beim Aufheben;
    // im Bestand/Abgleich nicht, denn ihre Lage ist auf beiden PCs verschieden (v18).
    static bool CoopItemLiegtFrei(oCItem* it, const std::set<zCVob*>* slots = NULL, bool allowDropped = false) {
        if (!it || !it->GetHomeWorld())
            return false;
        if (!allowDropped && CoopItemIsDropped(it))
            return false;
        zCTree<zCVob>* node = it->globalVobTreeNode;
        zCTree<zCVob>* parent = node ? node->GetParent() : NULL;
        zCVob* parentVob = parent ? parent->GetData() : NULL;
        if (parentVob && zDYNAMIC_CAST<oCNpc>(parentVob))
            return false;
        if (slots ? slots->count(it) != 0 : CoopItemInNpcSlot(it))
            return false;
        return true;
    }

    // --- Bestand einer Truhe ------------------------------------------------------------------

    static CoopBestand ChestBestand(oCMobContainer* c) {
        CoopBestand b;
        for (zCListSort<oCItem>* n = c->containList.next; n; n = n->next) {
            if (n->data)
                b[CoopItemInst(n->data)] += CoopItemAmount(n->data);
        }
        return b;
    }

    // u308 (P487): Bestand eines NPC-Inventars (Schnellpluendern leert es mit ClearInventory, ohne Remove)
    static CoopBestand NpcInvBestand(oCNpcInventory* inv) {
        CoopBestand b;
        if (!inv)
            return b;
#if ENGINE >= Engine_G2
        for (zCListSort<oCItem>* n = inv->inventory.next; n; n = n->next) {
            if (n->data)
                b[CoopItemInst(n->data)] += CoopItemAmount(n->data);
        }
#else
        for (int k = 0; k < INV_MAX; k++)
            for (zCListSort<oCItem>* n = inv->inventory[k].next; n; n = n->next) {
                if (n->data)
                    b[CoopItemInst(n->data)] += CoopItemAmount(n->data);
            }
#endif
        return b;
    }

    static std::string BestandText(const CoopBestand& b) {
        std::string s;
        char num[16];
        for (auto const& kv : b) {
            if (kv.second == 0)
                continue;
            _snprintf(num, sizeof(num), "%d", kv.second);
            num[sizeof(num) - 1] = 0;
            s += kv.first;
            s += ':';
            s += num;
            s += ';';
        }
        return s;
    }

    static CoopBestand BestandAusText(const std::string& s) {
        CoopBestand b;
        size_t start = 0;
        while (start < s.size()) {
            size_t end = s.find(';', start);
            if (end == std::string::npos)
                end = s.size();
            const std::string part = s.substr(start, end - start);
            const size_t colon = part.rfind(':');
            if (colon != std::string::npos && colon > 0)
                b[part.substr(0, colon)] += atoi(part.c_str() + colon + 1);
            start = end + 1;
        }
        return b;
    }

    static std::string DiffText(const CoopBestand& vorher, const CoopBestand& nachher) {
        CoopBestand d;
        for (auto const& kv : nachher) {
            auto f = vorher.find(kv.first);
            const int alt = f == vorher.end() ? 0 : f->second;
            if (kv.second != alt)
                d[kv.first] = kv.second - alt;
        }
        for (auto const& kv : vorher) {
            if (!nachher.count(kv.first))
                d[kv.first] = -kv.second;
        }
        return BestandText(d);
    }

    // u98 (P120): Gegenstand aus einer Truhe nehmen und freigeben. Nicht oCMobContainer::Remove (G2A 0x00725FF0, G1 0x00683EB0):
    // das gibt ihn zwar frei, legt ihn aber vorher ueber oCWorld::InsertVobInWorld in die Listen der Welt (voblist und
    // voblist_items, je mit eigenem Verweis) - wer ihn nicht gleich in ein Inventar oder die Welt legt, laesst ihn dort liegen, bis
    // die Welt verworfen wird (Befund u97, Disassembly beider Engines). Hier nur aus containList (der Knoten wie in Remove ueber
    // Gothics Speicher-Pool) und den Verweis der Truhe frei - die Haken auf Remove sehen das nicht. Allgemein (G1/G2).
    static void CoopChestDropItem(oCMobContainer* c, oCItem* it) {
        c->containList.Remove(it);
        it->Release();
    }

    // Menge einer Instanz in der Truhe um delta aendern. Rueckgabe: tatsaechlich geaenderte Menge.
    // Insert nimmt eine Referenz, CoopChestDropItem gibt sie frei (u98: bis u97 Remove - siehe dort).
    static int ChestAdjustRaw(oCMobContainer* c, const std::string& inst, int delta);
    static int ChestAdjust(oCMobContainer* c, const std::string& inst, int delta) {
        WorldSyncApplying++;   // die eigenen Insert/Remove nicht als Quickloot melden
        if (c == ChestFokus) ChestFokus = NULL;   // u308 (P487): auch nicht als Schnellpluendern (CoopChestDropItem geht an den Haken vorbei)
        const int r = ChestAdjustRaw(c, inst, delta);
        WorldSyncApplying--;
        return r;
    }

    static int ChestAdjustRaw(oCMobContainer* c, const std::string& inst, int delta) {
        if (delta < 0) {
            int need = -delta;
            std::vector<oCItem*> its;
            for (zCListSort<oCItem>* n = c->containList.next; n; n = n->next) {
                if (n->data && CoopItemInst(n->data) == inst)
                    its.push_back(n->data);
            }
            for (oCItem* it : its) {
                if (need <= 0)
                    break;
                const int a = CoopItemAmount(it);
                if (a > need) {
                    it->amount = a - need;
                    need = 0;
                }
                else {
                    need -= a;
                    CoopChestDropItem(c, it);   // u98 (P120): nicht Remove - kein Rest in den Listen der Welt
                }
            }
            return -delta - need;
        }
        if (delta > 0) {
            for (zCListSort<oCItem>* n = c->containList.next; n; n = n->next) {
                oCItem* it = n->data;
                if (it && (it->flags & ITM_FLAG_MULTI) && CoopItemInst(it) == inst) {
                    it->amount = CoopItemAmount(it) + delta;
                    return delta;
                }
            }
            const int idx = parser->GetIndex(zSTRING(inst.c_str()));
            if (idx < 0)
                return 0;
            int made = 0;
            while (made < delta && made < 500) {
                oCItem* it = CreateCoopItem(idx);
                if (!it)
                    break;
                const bool multi = (it->flags & ITM_FLAG_MULTI) != 0;
                it->amount = multi ? (delta - made) : 1;
                made += it->amount;
                c->Insert(it);
                it->Release();
            }
            return made;
        }
        return 0;
    }

    // Diff "INST:n;INST:-n" anwenden. Rueckgabe: Fehlmenge (angefordert, aber nicht vorhanden).
    static int ChestApplyDiff(oCMobContainer* c, const std::string& diff) {
        int fehlt = 0;
        for (auto const& kv : BestandAusText(diff)) {
            const int done = ChestAdjust(c, kv.first, kv.second);
            if (kv.second < 0 && done < -kv.second)
                fehlt += -kv.second - done;
        }
        return fehlt;
    }

    static int ChestSetBestand(oCMobContainer* c, const CoopBestand& ziel) {
        const CoopBestand ist = ChestBestand(c);
        int changes = 0;
        for (auto const& kv : ist) {
            auto f = ziel.find(kv.first);
            const int t = f == ziel.end() ? 0 : f->second;
            if (t != kv.second) {
                ChestAdjust(c, kv.first, t - kv.second);
                changes++;
            }
        }
        for (auto const& kv : ziel) {
            if (kv.second > 0 && !ist.count(kv.first)) {
                ChestAdjust(c, kv.first, kv.second);
                changes++;
            }
        }
        return changes;
    }

    static oCMobContainer* FindChest(const zVEC3& p) {
        zCArray<zCVob*> vobs = CollectVobsInRadius(p, 150);
        oCMobContainer* best = NULL;
        float bestD = 100.f;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            oCMobContainer* c = zDYNAMIC_CAST<oCMobContainer>(vobs.GetSafe(i));
            if (!c)
                continue;
            const float d = CoopDist(c->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                best = c;
            }
        }
        return best;
    }

    // --- u137 (P134): Mechanismen - Tueren, Schalter, Winden und alles mit Ausloeser ---------------------------------------
    //
    // Testlauf b54 (DLL u136): Der Client setzte den Portalring am Schloss ein (Mob OBERMEGAMASTER_IMGAME_STARTER, Zustand 1), beim Host blieb
    // der Mob auf Zustand 0, sein Ring verschwand als Missions-Gegenstand trotzdem. Beim Laden gilt der Stand des Hosts: Portal zu, Ring weg,
    // Sackgasse. Dasselbe bei Tempeltuer, Vinos Keller, Fokus-Sockeln, Steinplatten (zCCodeMaster zaehlte je PC) und jedem Hebel.
    // Engine (Disassembly G2A 0x00720C80, G1 0x0067F300): oCMobInter::OnEndStateChange(npc, von, nach) schickt bei nach 1 OnTrigger, bei nach 0
    // OnUntrigger an sich selbst (von dort an die Vobs namens triggerTarget), danach das Zustandsskript.
    // Jetzt: benutzt der eigene Held so einen Mob, gehen Lage, von, nach und Schloss an die anderen (Client ueber den Host); dort Schloss und
    // Zustand setzen, dann derselbe Ausloeser an dieselben Ziele. Der Zustand steht nicht im Spielstand, Mover und Trigger schon - darum
    // bleibt das Portal nach dem Laden offen. Weltdaten G2A und G1 (tools: Vob-Baum der .ZEN): Ketten aus zCTrigger, zCTriggerList,
    // zCMessageFilter, zCCodeMaster, zCMover, oCTriggerScript, zCCSCamera, Ton- und Effekt-Vobs.
    //
    // Als Ausloeser (vobInstigator) geht beim Partner NULL durch die Kette: zCTrigger::CanBeActivatedNow (G2A 0x00610220) laesst NULL immer zu,
    // waehrend der eigene Held dort als PC, eine Figur als NPC, der Mob als Objekt gefiltert wuerde (NEWWORLD: viele Trigger ohne NPC oder Objekt).
    // Wld_SendTrigger gibt den Vob selbst an (G2A 0x006DDEE0), ein Mover sich selbst (0x00611896) - NULL kommt also nur von hier.
    // Daran erkennen die Haken unten die Kette: oCTriggerScript laeuft nur beim Benutzer (ADW_PORTALTEMPEL_FOCUS_FUNC nimmt dem Helden den
    // Fokus und zaehlt hoch, EVT_ORNAMENT_* legen NPCs an - Variablen, Tagebuch, Spawns und Trigger daraus kommen schon ueber Story-Takt und
    // Host-Ereignisse), die Kamerafahrt auch (riss den Partner sonst aus dem Kampf). Grenze: ein Skript hinter einem Mover bekommt den Mover
    // als Ausloeser und laeuft auf beiden Seiten (nur G1 OLDMINE: EVT_TRIGGERSCRIPT_CRAWLERCAVE).
    // Truhen laufen weiter ueber SYNC_CHEST_*; Baenke, Betten, Leitern und Herde aendern an der Welt nichts.
    // u138 (P136): Feuerstellen auch nicht, obwohl die Fackelhalter in G1 ein Ziel tragen (WORLD.ZEN: "TORCHSCRIPT", kein solcher Vob): Die Flamme setzt
    // oCMobFire::OnTrigger, hier stuende der Mob auf 1 ohne Flamme und liesse sich nicht mehr anzuenden.
    bool CoopRuleQuests();   // CoopDifficulty.cpp

    static long long MobChainUntilMs = 0;    // bis dahin ist ein NULL-Ausloeser die Kette eines abgeglichenen Mechanismus
    static int CoopMobSkipScripts = 0, CoopMobSkipCams = 0;   // Testlauf (CoopSelfTest.cpp)
    static int CoopCamStopped = 0;           // u138 (P136): Kamerafahrten, die laut Spielstand noch liefen
    static std::map<std::string, std::vector<json>> MobPending;   // Benutzt in einer anderen Welt: Welt -> Ereignisse, bis ich dorthin komme
    // u145 (P146, Testlauf b102, ISLE_INVISIBLEWALL_CODEMASTER_01, zwei Schalter in fester Reihenfolge): Griffen beide zum selben Hebel, loeste er auf jedem PC zweimal aus. Client: "SWITCH_01 von HOST
    // (Paket): Zustand 0 -> 1 (hier gerade benutzt - Zustand bleibt), 1 Ziele", dann das Ende der eigenen Benutzung; Host: "SWITCH_01 von FRIEND_1 (Paket): Zustand 1 -> 1, 1 Ziele".
    // zCCodeMaster::OnTrigger (G2A 0x00619300) traegt jeden Ausloeser ungeprueft ein; der zweite passt nicht zur Liste, der Meister meldet den Fehlschlag und setzt zurueck. Danach standen beide Hebel
    // auf 1, der Zaehler auf 0, die Wand blieb zu. Ein Tor mit 2STATE_TOGGLE ginge auf und gleich wieder zu. Jetzt zaehlen beide Griffe als einer:
    // - Steht der eigene Held am Mob, wartet die Benutzung des Partners bis zum Ende seiner. Endet die in denselben Zustand, hat die Engine hier ausgeloest und der Partner dort: nichts senden.
    //   Bricht er ab, gilt sie danach wie sonst.
    // - Haben sich die Griffe gekreuzt, steht der Mob hier schon so und hat den Zustand eben erst bekommen: kein Ausloeser, nicht weiterreichen.
    // Steht er ohne frische Aenderung schon so (auseinandergelaufen, oder er dreht hier noch zurueck), loest das Paket weiter aus, damit die Ketten gleich bleiben.
    static const long long MOB_BOTH_MS = 10000;
    static std::vector<json> MobBusyQueue;   // kam, waehrend der eigene Held am Mob stand
    static std::map<oCMobInter*, std::pair<int, long long>> MobChanged;   // Mob (nur als Schluessel) -> letzter Zustand, Zeit

    static void MobNoteChanged(oCMobInter* m, int to) {
        const long long now = GetCurrentMs();
        for (auto it = MobChanged.begin(); it != MobChanged.end();) {
            if (now - it->second.second > MOB_BOTH_MS)
                it = MobChanged.erase(it);
            else
                ++it;
        }
        MobChanged[m] = std::make_pair(to, now);
    }

    static bool MobBothAtOnce(oCMobInter* m, int to) {
        auto f = MobChanged.find(m);
        return m->state == to && f != MobChanged.end() && f->second.first == to && GetCurrentMs() - f->second.second <= MOB_BOTH_MS;
    }

    static bool MobSyncBase() {
        return WorldSyncBase() && (CoopRuleWorld() || CoopRuleQuests());   // der Ring faellt unter "Quests", die Tuer unter "Gegenstaende/Truhen"
    }

    static bool MobSyncRelevant(oCMobInter* m) {
        if (!m || zDYNAMIC_CAST<oCMobContainer>(m) || zDYNAMIC_CAST<oCMobFire>(m))
            return false;
        return !m->triggerTarget.IsEmpty() || zDYNAMIC_CAST<oCMobDoor>(m) || zDYNAMIC_CAST<oCMobSwitch>(m) || zDYNAMIC_CAST<oCMobWheel>(m);
    }

    static oCMobInter* FindMob(const zVEC3& p) {
        zCArray<zCVob*> vobs = CollectVobsInRadius(p, 150);
        oCMobInter* best = NULL;
        float bestD = 100.f;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            oCMobInter* m = zDYNAMIC_CAST<oCMobInter>(vobs.GetSafe(i));
            if (!MobSyncRelevant(m))
                continue;
            const float d = CoopDist(m->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                best = m;
            }
        }
        return best;
    }

    static oCItem* FindLooseItem(const std::string& inst, const zVEC3& p, float maxDist, bool (*auslassen)(oCItem*) = NULL) {   // u307 (P474): auslassen
        const int idx = parser->GetIndex(zSTRING(inst.c_str()));
        if (idx < 0)
            return NULL;
        zCArray<zCVob*> vobs = CollectVobsInRadius(p, (int)maxDist + 50);
        oCItem* best = NULL;
        float bestD = maxDist;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            oCItem* it = zDYNAMIC_CAST<oCItem>(vobs.GetSafe(i));
            if (!it || it->GetInstance() != idx || !CoopItemLiegtFrei(it) || (auslassen && auslassen(it)))
                continue;
            const float d = CoopDist(it->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                best = it;
            }
        }
        return best;
    }

    // v18: fallen gelassener Gegenstand - ueber den eindeutigen Namen, erst in der Naehe, dann in der ganzen
    // Welt (die Kopie beim anderen PC liegt dort, wo dessen Coop-Figur stand, also nicht an derselben Stelle).
    static oCItem* FindDroppedItem(const std::string& obj, const zVEC3& p) {
        const zSTRING name(obj.c_str());
        zCArray<zCVob*> vobs = CollectVobsInRadius(p, 3000);
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            oCItem* it = zDYNAMIC_CAST<oCItem>(vobs.GetSafe(i));
            if (it && it->GetObjectName() == name && CoopItemLiegtFrei(it, NULL, true))
                return it;
        }
        zCArray<zCVob*> all;
        ogame->GetGameWorld()->SearchVobListByBaseClass(oCItem::classDef, all, NULL);
        for (int i = 0; i < all.GetNumInList(); i++) {
            oCItem* it = zDYNAMIC_CAST<oCItem>(all.GetSafe(i));
            if (it && it->GetObjectName() == name && CoopItemLiegtFrei(it, NULL, true))
                return it;
        }
        return NULL;
    }

    static void RemoveWorldItem(oCItem* it) {
        if (player && player->GetFocusVob() == it)
            player->ClearFocusVob();
        WorldSyncApplying++;   // nicht als eigenes Aufheben werten
        it->RemoveVobFromWorld();
        WorldSyncApplying--;
    }

#if COOP_BUILD(World)   // u3: bis u2 nur G1 - Freigabe je Engine in CoopCore.cpp; u12: erst ab hier (Hilfsfunktionen oben immer)

    // --- Senden ---------------------------------------------------------------------------------

    static void WorldSyncSend(json& j, int type) {
        j["type"] = type;
        j["id"] = MyselfId.ToChar();
        j["w"] = CoopWorldName();
        CoopTraceCount(TRACE_SENT, type);
        ReadyToSendJsons.enqueue(j);
    }

    static void SendChestState(oCMobContainer* c, const std::string& by) {
        json j;
        j["k"] = CoopPosJson(c->GetPositionWorld());
        j["lk"] = c->locked ? 1 : 0;
        j["c"] = BestandText(ChestBestand(c));
        j["by"] = by;
        WorldSyncSend(j, SYNC_CHEST_STATE);
    }

    // u137 (P134): Stand aller Mechanismen im Weltbestand - fuer einen Client, der neu dazukommt oder sich neu abgleicht. Nur Zustand und Schloss,
    // keine Ausloeser: Mover und Trigger bringt der Spielstand mit
    static void SendMobBulk() {
        zCArray<zCVob*> mobs;
        ogame->GetGameWorld()->SearchVobListByBaseClass(oCMobInter::classDef, mobs, NULL);
        json batch = json::array();
        int n = 0;
        for (int i = 0; i < mobs.GetNumInList(); i++) {
            oCMobInter* m = zDYNAMIC_CAST<oCMobInter>(mobs.GetSafe(i));
            if (!MobSyncRelevant(m))
                continue;
            json s;
            s["k"] = CoopPosJson(m->GetPositionWorld());
            s["s"] = (int)m->state;
            if (oCMobLockable* l = zDYNAMIC_CAST<oCMobLockable>(m))
                s["lk"] = l->locked ? 1 : 0;
            batch.push_back(s);
            n++;
            if (batch.size() >= 40) {
                json j;
                j["s"] = batch;
                WorldSyncSend(j, SYNC_MOB_BULK);
                batch = json::array();
            }
        }
        if (!batch.empty()) {
            json j;
            j["s"] = batch;
            WorldSyncSend(j, SYNC_MOB_BULK);
        }
        WorldSyncLog("Mechanismen gesendet (%s): %d", CoopWorldName().c_str(), n);
    }

    // u291 (P386, Nutzer 18.11.: "Tueren sind nicht synchronisiert immer noch scheinbar, in Archolos vor allem"): laufender Tuer-Abgleich. Der Host schickt alle 30 s Zustand und Schloss
    // der Tueren im Umkreis von 30 m um jeden Coop-Spieler in dieser Welt (Format wie der Bestand, Marke "d"); der Client wendet sie wie den Bestand an (MobReceive). Das deckt auch
    // Schlossaenderungen ohne Oeffnen und Tuer-Benutzungen ab, die verloren gingen.
    static void SendDoorBulk() {
        oCWorld* world = ogame->GetGameWorld();
        std::vector<zVEC3> centers;
        centers.push_back(player->GetPositionWorld());
        for (auto const& pn : PlayerNpcs) {
            if (pn.first && pn.first != player && pn.first->GetHomeWorld() == world)
                centers.push_back(pn.first->GetPositionWorld());
        }
        std::set<oCMobDoor*> seen;
        json batch = json::array();
        int n = 0;
        for (size_t c = 0; c < centers.size(); c++) {
            zCArray<zCVob*> vobs = CollectVobsInRadius(centers[c], 3000);
            for (int i = 0; i < vobs.GetNumInList(); i++) {
                oCMobDoor* m = zDYNAMIC_CAST<oCMobDoor>(vobs.GetSafe(i));
                if (!MobSyncRelevant(m) || !seen.insert(m).second)
                    continue;
                json s;
                s["k"] = CoopPosJson(m->GetPositionWorld());
                s["s"] = (int)m->state;
                s["lk"] = m->locked ? 1 : 0;
                batch.push_back(s);
                n++;
                if (batch.size() >= 40) {
                    json j;
                    j["s"] = batch;
                    j["d"] = 1;
                    WorldSyncSend(j, SYNC_MOB_BULK);
                    batch = json::array();
                }
            }
        }
        if (!batch.empty()) {
            json j;
            j["s"] = batch;
            j["d"] = 1;
            WorldSyncSend(j, SYNC_MOB_BULK);
        }
        static int doorLogs = 0;
        if (n && doorLogs++ < 12)
            WorldSyncLog("Tueren-Abgleich gesendet (%s): %d Tueren im Umkreis von 30 m um %d Spieler", CoopWorldName().c_str(), n, (int)centers.size());
    }

    static void SendWorldBulk() {
        oCWorld* world = ogame->GetGameWorld();

        zCArray<zCVob*> chests;
        world->SearchVobListByClass(oCMobContainer::classDef, chests, NULL);
        json batch = json::array();
        for (int i = 0; i < chests.GetNumInList(); i++) {
            oCMobContainer* c = zDYNAMIC_CAST<oCMobContainer>(chests.GetSafe(i));
            if (!c)
                continue;
            json s;
            s["k"] = CoopPosJson(c->GetPositionWorld());
            s["lk"] = c->locked ? 1 : 0;
            s["c"] = BestandText(ChestBestand(c));
            batch.push_back(s);
            if (batch.size() >= 40) {
                json j;
                j["s"] = batch;
                WorldSyncSend(j, SYNC_CHEST_BULK);
                batch = json::array();
            }
        }
        if (!batch.empty()) {
            json j;
            j["s"] = batch;
            WorldSyncSend(j, SYNC_CHEST_BULK);
        }

        zCArray<zCVob*> items;
        world->SearchVobListByBaseClass(oCItem::classDef, items, NULL);
        std::vector<std::string> parts(1);
        int inPart = 0, loose = 0;
        char buf[160];
        std::set<zCVob*> slots;
        CoopCollectSlotVobs(slots);
        for (int i = 0; i < items.GetNumInList(); i++) {
            oCItem* it = zDYNAMIC_CAST<oCItem>(items.GetSafe(i));
            if (!CoopItemLiegtFrei(it, &slots))
                continue;
            const zVEC3 p = it->GetPositionWorld();
            _snprintf(buf, sizeof(buf), "%s,%ld,%ld,%ld;", it->GetInstanceName().ToChar(), CoopRound(p.n[0]), CoopRound(p.n[1]), CoopRound(p.n[2]));
            buf[sizeof(buf) - 1] = 0;
            parts.back() += buf;
            loose++;
            if (++inPart >= 400) {
                parts.push_back(std::string());
                inPart = 0;
            }
        }
        if (parts.size() > 1 && parts.back().empty())
            parts.pop_back();
        for (size_t k = 0; k < parts.size(); k++) {
            json j;
            j["part"] = (int)k;
            j["of"] = (int)parts.size();
            j["s"] = parts[k];
            WorldSyncSend(j, SYNC_ITEM_BULK);
        }
        WorldSyncLog("Bestand gesendet (%s): %d Truhen, %d Gegenstaende am Boden in %d Teilen",
            CoopWorldName().c_str(), chests.GetNumInList(), loose, (int)parts.size());
        SendMobBulk();   // u137
    }

    // u137 (P134): eigener Held hat einen Mechanismus benutzt (Haken unten)
    static void MobSendUse(oCMobInter* m, int from, int to, bool log = true) {
        json j;
        j["k"] = CoopPosJson(m->GetPositionWorld());
        j["f"] = from;
        j["t"] = to;
        if (oCMobLockable* l = zDYNAMIC_CAST<oCMobLockable>(m))
            j["lk"] = l->locked ? 1 : 0;
        if (!m->triggerTarget.IsEmpty())
            j["z"] = m->triggerTarget.ToChar();   // u147 (P150)
        if (ServerThread)
            j["by"] = MyselfId.ToChar();
        WorldSyncSend(j, SYNC_MOB_STATE);
        if (log)
            WorldSyncLog("Mechanismus %s bei %s: Zustand %d -> %d, Ziel \"%s\" - an den Partner", m->GetObjectName().ToChar(),
            CoopPosKey(m->GetPositionWorld()).c_str(), from, to, m->triggerTarget.ToChar());
    }

    // --- Eigene Handlungen (aus den Hooks) ------------------------------------------------------

    static void ChestOpenedLocal(oCMobContainer* c) {
        ChestOpenSnapshot[c] = ChestBestand(c);
        json j;
        j["k"] = CoopPosJson(c->GetPositionWorld());
        WorldSyncSend(j, SYNC_CHEST_OPEN);
        WorldSyncLog("Truhe %s geoeffnet: %s", CoopPosKey(c->GetPositionWorld()).c_str(), BestandText(ChestOpenSnapshot[c]).c_str());
    }

    static void ChestClosedLocal(oCMobContainer* c) {
        auto f = ChestOpenSnapshot.find(c);
        if (f == ChestOpenSnapshot.end())
            return;
        const CoopBestand vorher = f->second;
        ChestOpenSnapshot.erase(f);
        const std::string key = CoopPosKey(c->GetPositionWorld());

        if (!WorldSyncAktiv()) {
            ChestPendingDiffs.erase(c);
            return;
        }

        const std::string diff = DiffText(vorher, ChestBestand(c));
        if (ServerThread) {
            // Waehrend der Host offen hatte, eingegangene Client-Aenderungen jetzt nachholen.
            auto p = ChestPendingDiffs.find(c);
            if (p != ChestPendingDiffs.end()) {
                for (auto const& d : p->second) {
                    const int fehlt = ChestApplyDiff(c, d);
                    WorldSyncLog("Truhe %s: zurueckgestellte Aenderung %s angewendet%s", key.c_str(), d.c_str(), fehlt ? " (KONFLIKT: fehlte)" : "");
                }
                ChestPendingDiffs.erase(p);
            }
            SendChestState(c, MyselfId.ToChar());
        }
        else {
            json j;
            j["k"] = CoopPosJson(c->GetPositionWorld());
            j["lk"] = c->locked ? 1 : 0;
            j["d"] = diff;
            WorldSyncSend(j, SYNC_CHEST_CLOSE);
        }
        WorldSyncLog("Truhe %s geschlossen, Aenderung: %s", key.c_str(), diff.empty() ? "-" : diff.c_str());
    }

    int CoopHostNpcGoneSent = 0;   // u157: Testlauf - Aufheben durch NPCs des Hosts, an alle gemeldet

    // Ein NPC hat einen Gegenstand aus der Welt genommen: Spieler -> melden (Client an den Host, Host an
    // alle), NPC auf dem Host -> an alle. NPCs auf dem Client und Coop-Figuren: nichts (Abbilder).
    static void ReportPickup(oCNpc* owner, const CoopWorldGone& g, const char* via) {
        if (!owner || !WorldSyncAktiv())
            return;
        const bool selbst = owner == player;
        const bool hostNpc = ServerThread && !selbst && !owner->IsAPlayer() && !IsCoopPlayer(owner->GetObjectName());
        if (!selbst && !hostNpc)
            return;
        json j;
        j["i"] = g.inst;
        j["p"] = CoopPosJson(g.pos);
        j["n"] = g.amount;
        if (!g.obj.empty())
            j["o"] = g.obj;   // fallen gelassen: Zuordnung ueber den eindeutigen Namen (v18)
        if (ServerThread) {
            j["by"] = selbst ? std::string(MyselfId.ToChar()) : std::string("HOST_NPC");
            WorldSyncSend(j, SYNC_ITEM_GONE);
            if (!selbst)
                CoopHostNpcGoneSent++;
        }
        else {
            WorldSyncSend(j, SYNC_ITEM_TAKE);
        }
        if (selbst)
            WorldSyncLog("aufgehoben (%s): %s bei %s", via, g.inst.c_str(), CoopPosKey(g.pos).c_str());
    }

    static bool NpcDropTakenEarly(oCItem* it);   // u158: unten bei den NPC-Gegenstaenden

    // Aus dem RemoveVob-Hook (Hooks.cpp) bzw. dem DisableVob-Platz, vor dem Original: freien Gegenstand
    // vormerken (AddRef).
    void CoopWorldSyncItemLeavesWorld(zCVob* vob, const void* ret, const char* how) {
        if (WorldSyncApplying || !vob || !WorldSyncAktiv())
            return;
        oCItem* it = zDYNAMIC_CAST<oCItem>(vob);
        if (!it)
            return;
        auto rep = ReportedStillInWorld.find(it);
        if (rep != ReportedStillInWorld.end()) {   // schon beim Einlegen ins Inventar gemeldet
            ReportedStillInWorld.erase(rep);
            it->Release();
            return;
        }
        if (CoopItemIsProjectile(it)) {   // u157 (P162): Geschoss im Ziel (Inventar des Getroffenen) oder ausgeblendet - kein Aufheben
            auto pr = Projectiles.find(it);
            if (pr != Projectiles.end()) {
                Projectiles.erase(pr);
                it->Release();
            }
            CoopProjectileSkips++;
            return;
        }
        if (NpcDropTakenEarly(it))   // u158: NPC-Gegenstand vor der Meldung aufgehoben - der Partner hatte ihn nie
            return;
        if (!CoopItemLiegtFrei(it, NULL, true) || RecentWorldRemovals.count(it))
            return;
        CoopWorldGone g;
        g.inst = CoopItemInst(it);
        g.pos = it->GetPositionWorld();
        g.ms = CurrentMs;
        g.amount = CoopItemAmount(it);
        if (CoopItemIsDropped(it))
            g.obj = it->GetObjectName().ToChar();
        it->AddRef();
        RecentWorldRemovals[it] = g;
        char mod[96];
        CoopModuleOf(ret, mod, sizeof(mod));
        WorldSyncDiag("%s verlaesst die Welt bei %s (%s, Aufrufer %s)", g.inst.c_str(), CoopPosKey(g.pos).c_str(), how, mod);
    }

    // Gegenstand kommt in das Inventar von owner. checkWorld: liegt er noch in der Welt, gilt er schon
    // jetzt als aufgehoben (Reihenfolge Einlegen -> Entfernen).
    static void ItemIntoInventory(oCNpc* owner, oCItem* item, const char* via, const void* ret, bool checkWorld) {
        if (!item || !owner || WorldSyncApplying)
            return;
        if (CoopItemIsProjectile(item) && !RecentWorldRemovals.count(item)) {   // u157 (P162): Geschoss im Ziel - der Partner hatte es nie
            CoopProjectileSkips++;
            return;
        }
        auto f = RecentWorldRemovals.find(item);
        if (f != RecentWorldRemovals.end()) {
            const CoopWorldGone g = f->second;
            RecentWorldRemovals.erase(f);
            ReportPickup(owner, g, via);
            item->Release();
            return;
        }
        if (!checkWorld || !WorldSyncAktiv())
            return;
        char mod[96];
        if (CoopItemLiegtFrei(item, NULL, true) && NpcDropTakenEarly(item))   // u158: erst ins Inventar, dann aus der Welt
            return;
        if (CoopItemLiegtFrei(item, NULL, true)) {
            CoopWorldGone g;
            g.inst = CoopItemInst(item);
            g.pos = item->GetPositionWorld();
            g.ms = CurrentMs;
            g.amount = CoopItemAmount(item);
            if (CoopItemIsDropped(item))
                g.obj = item->GetObjectName().ToChar();
            ReportPickup(owner, g, via);
            if (!ReportedStillInWorld.count(item)) {
                item->AddRef();
                ReportedStillInWorld[item] = CurrentMs;
            }
            CoopModuleOf(ret, mod, sizeof(mod));
            WorldSyncDiag("%s ins Inventar, lag noch in der Welt (%s, Aufrufer %s)", g.inst.c_str(), via, mod);
        }
        else if (owner == player) {
            PlayerReceived[CoopItemInst(item)] += CoopItemAmount(item);   // fuer das Pluendern (FlushNpcLoot)
            CoopModuleOf(ret, mod, sizeof(mod));
            WorldSyncDiag("%s ins Inventar des Spielers, nicht aus der Welt (%s, Aufrufer %s)", CoopItemInst(item).c_str(), via, mod);
        }
    }

    // --- v15: Leichen / Bewusstlose pluendern ---------------------------------------------------

    static bool NpcLootRelevant(oCNpcInventory* inv, oCNpc*& owner) {
        owner = inv ? inv->owner : NULL;
        if (!owner || owner == player || WorldSyncApplying || !WorldSyncAktiv())
            return false;
        if (!owner->IsDead() && !owner->IsUnconscious())
            return false;
        return !IsCoopPlayer(owner->GetObjectName());
    }

    static void NpcLootRecord(oCNpc* owner, const std::string& inst, int n) {
        if (n <= 0 || inst.empty())
            return;
        auto f = NpcToUniqueNameList.find(owner);
        if (f == NpcToUniqueNameList.end()) {
            WorldSyncDiag("Pluendern: %s aus %s - NPC hat keinen GT-Namen, nicht abgleichbar", inst.c_str(), owner->GetInstanceName().ToChar());
            return;
        }
        LootRemovals[std::string(f->second.ToChar())][inst] += n;
    }

    // u302 (NB32, P432): Beim Speichern packt New Balance die Inventare aller NPCs und des Helden aus und wieder ein. Fuer die Haken sah das wie
    // Pluendern aus: Gold und Traenke verschwinden aus einer Leiche, im selben Bild "bekommt" der eigene Held dieselben Gegenstaende - und der
    // Partner leerte seine Leiche. Alle 122 Meldungen der Testlaeufe vom 25.12. kamen so zustande, eine echte war nicht dabei. Was seit dem
    // letzten Durchgang mit einem Speichern zusammenfiel, zaehlt deshalb nicht. Allgemein (Gothic 1/2 ohne die Mod: nie beobachtet)
    static bool LootSpeichern = false;
    static unsigned long CoopLootMeldungen = 0;   // Selbsttest: gesendete Pluender-Meldungen

    void CoopLootSaveBegin() {
        LootSpeichern = true;
    }

    static void FlushNpcLoot() {
        if (LootSpeichern) {
            LootSpeichern = false;
            static CoopDiagBudget b = { 0, 0 };
            if (!LootRemovals.empty() && CoopDiagAllow(b, 10))
                WorldSyncLog("Speichern: Inventar von %u Leichen aus- und eingepackt - kein Pluendern (P432)", (unsigned)LootRemovals.size());
            LootRemovals.clear();
            PlayerReceived.clear();
            return;
        }
        if (!LootRemovals.empty()) {
            for (auto const& npcKv : LootRemovals) {
                CoopBestand taken;
                for (auto const& kv : npcKv.second) {
                    auto pr = PlayerReceived.find(kv.first);
                    const int got = pr == PlayerReceived.end() ? 0 : pr->second;
                    const int n = kv.second < got ? kv.second : got;
                    if (n > 0) {
                        taken[kv.first] = n;
                        pr->second -= n;
                    }
                }
                if (taken.empty())
                    continue;
                json j;
                j["n"] = npcKv.first;
                j["d"] = BestandText(taken);
                if (ServerThread)
                    j["by"] = MyselfId.ToChar();
                WorldSyncSend(j, SYNC_NPC_LOOT);
                CoopLootMeldungen++;
                WorldSyncLog("gepluendert: %s -> %s", npcKv.first.c_str(), BestandText(taken).c_str());
            }
            LootRemovals.clear();
        }
        PlayerReceived.clear();
    }

    // Beim anderen PC: Gegenstaende aus dem Inventar des NPCs entfernen - wie die Engine bei
    // Npc_RemoveInvItem: RemoveFromInv (legt ab, Ausgeruestetes wird abgelegt), dann RemoveVob.
    static int NpcRemoveItems(oCNpc* npc, const std::string& inst, int n) {
        int done = 0;
        WorldSyncApplying++;
        const zSTRING zinst(inst.c_str());
        for (int guard = 0; done < n && guard < 64; guard++) {
            oCItem* it = npc->IsInInv(zinst, 1);
            if (!it)
                break;
            const int a = CoopItemAmount(it);
            const int take = (n - done) < a ? (n - done) : a;
            oCItem* r = npc->RemoveFromInv(it, take);
            if (!r)
                break;
            done += take;
            ogame->GetGameWorld()->RemoveVob(r);
        }
        WorldSyncApplying--;
        return done;
    }

    // v16: Die Waffe einer Leiche liegt auf dem einen PC am Boden (beim Sterben fallen gelassen), auf dem
    // anderen steckt sie noch im Inventar (Test v15: CS_ESKORTE2-1 - der Client hob das Schwert vom Boden
    // auf, beim Host war es in der Leiche, der Host bekam es beim Pluendern ein zweites Mal). Darum beim
    // Fehlen am jeweils anderen Ort suchen: Boden -> Inventar toter/bewusstloser NPCs in der Naehe und
    // umgekehrt. Nur gleiche Instanz, nur innerhalb von 500, nur tote/bewusstlose NPCs.
    static oCNpc* FindDeadNpcWithItem(const std::string& inst, const zVEC3& p, float maxDist) {
        oCNpc* best = NULL;
        float bestD = maxDist;
        const zSTRING zinst(inst.c_str());
        for (zCListSort<oCNpc>* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l; l = l->next) {
            oCNpc* npc = l->data;
            if (!npc || npc == player || IsCoopPlayer(npc->GetObjectName()))
                continue;
            if (!npc->IsDead() && !npc->IsUnconscious())
                continue;
            const float d = CoopDist(npc->GetPositionWorld(), p);
            if (d >= bestD || !npc->IsInInv(zinst, 1))
                continue;
            bestD = d;
            best = npc;
        }
        return best;
    }

    static int RemoveFromDeadNpcNear(const std::string& inst, int n, const zVEC3& p, std::string& who) {
        oCNpc* npc = FindDeadNpcWithItem(inst, p, 500.f);
        if (!npc)
            return 0;
        auto f = NpcToUniqueNameList.find(npc);
        who = f != NpcToUniqueNameList.end() ? std::string(f->second.ToChar()) : std::string(npc->GetInstanceName().ToChar());
        return NpcRemoveItems(npc, inst, n);
    }

    static int RemoveLooseNear(const std::string& inst, int n, const zVEC3& p) {
        int done = 0;
        for (int guard = 0; done < n && guard < 16; guard++) {
            oCItem* it = FindLooseItem(inst, p, 500.f);
            if (!it)
                break;
            const int a = CoopItemAmount(it);
            if (a > n - done) {
                it->amount = a - (n - done);   // Stapel am Boden nur verkleinern
                done = n;
            }
            else {
                done += a;
                RemoveWorldItem(it);
            }
        }
        return done;
    }

    // u308 (P487, ein Spieler, 29.12.: "u can loot somethign with quickloot and the items will still be there for your partner"): Das Schnellpluendern von
    // New Balance legt dem Helden jeden Gegenstand neu an und leert die Liste der Truhe selbst, ohne oCMobContainer::Remove - die Haken sahen es
    // nicht, erst Oeffnen und Schliessen glich ab. Darum wird der Inhalt der Truhe im Fokus des eigenen Helden je Bild verglichen (billiger
    // Stempel). Aendert er sich an den Haken vorbei, gilt der Stand vom Bild davor als "vorher". Allgemein (alle Spiele)
    static oCMobContainer* ChestFokusTest = NULL;   // nur Coop-Test: diese Truhe statt der im Fokus
    static CoopBestand ChestFokusBestand;
    static unsigned ChestFokusStempel = 0;
    static zVEC3 ChestFokusPos;

    static unsigned ChestStempel(oCMobContainer* c) {
        unsigned h = 17;
        for (zCListSort<oCItem>* n = c->containList.next; n; n = n->next)
            h = h * 31 + (unsigned)n->data + (n->data ? (unsigned)n->data->amount : 0);
        return h;
    }

    static void ChestFokusPulse() {
        oCMobContainer* c = ChestFokusTest ? ChestFokusTest : player ? zDYNAMIC_CAST<oCMobContainer>(player->GetFocusVob()) : NULL;
        if (ChestFokus && ChestFokus != c) {   // Blick gewechselt, vielleicht gleich nach dem Pluendern: die alte Truhe noch einmal vergleichen.
            oCMobContainer* alt = ChestFokus;   // Der Zeiger gilt nur, wenn sie noch in der Welt steht
            ChestFokus = NULL;
            if (FindChest(ChestFokusPos) == alt && !ChestOpenSnapshot.count(alt) && !ChestDirty.count(alt) && ChestStempel(alt) != ChestFokusStempel)
                ChestDirty[alt] = ChestFokusBestand;
        }
        if (!c || c == CoopTruheObj || ChestOpenSnapshot.count(c) || ChestDirty.count(c)) {
            ChestFokus = NULL;   // offenes Fenster und Haken melden selbst
            return;
        }
        const unsigned h = ChestStempel(c);
        if (c == ChestFokus && h == ChestFokusStempel)
            return;
        if (c == ChestFokus)
            ChestDirty[c] = ChestFokusBestand;   // FlushChestDirty meldet den Unterschied
        ChestFokus = c;
        ChestFokusPos = c->GetPositionWorld();
        ChestFokusStempel = h;
        ChestFokusBestand = ChestBestand(c);
    }

    // Truhe ohne geoeffnetes Fenster veraendert (Quickloot, Skripte): Stand vorher merken.
    static void ChestChangeBegin(oCMobContainer* c) {
        if (c == ChestFokus) ChestFokus = NULL;   // u308 (P487): die Haken melden selbst
        if (ChestHookDepth++ > 0)
            return;   // Remove(item, n) ruft Remove(item) - nur der aeussere Aufruf zaehlt
        if (WorldSyncApplying || !c || ChestOpenSnapshot.count(c) || ChestDirty.count(c) || !WorldSyncAktiv())
            return;
        ChestDirty[c] = ChestBestand(c);
    }

    static void ChestChangeEnd() {
        ChestHookDepth--;
    }

    static void FlushChestDirty() {
        if (ChestDirty.empty())
            return;
        std::map<oCMobContainer*, CoopBestand> dirty;
        dirty.swap(ChestDirty);
        for (auto const& kv : dirty) {
            oCMobContainer* c = kv.first;
            const std::string diff = DiffText(kv.second, ChestBestand(c));
            if (diff.empty())
                continue;
            if (ServerThread) {
                SendChestState(c, MyselfId.ToChar());
            }
            else {
                json j;
                j["k"] = CoopPosJson(c->GetPositionWorld());
                j["lk"] = c->locked ? 1 : 0;
                j["d"] = diff;
                WorldSyncSend(j, SYNC_CHEST_CLOSE);
            }
            WorldSyncLog("Truhe %s ohne Oeffnen geaendert (Quickloot?): %s", CoopPosKey(c->GetPositionWorld()).c_str(), diff.c_str());
        }
    }

    static void ExpireWorldRemovals() {
        for (auto it = RecentWorldRemovals.begin(); it != RecentWorldRemovals.end();) {
            if (CurrentMs > it->second.ms + 2000) {
                WorldSyncDiag("%s verliess die Welt, kam in kein Inventar", it->second.inst.c_str());
                it->first->Release();
                it = RecentWorldRemovals.erase(it);
            }
            else
                ++it;
        }
        for (auto it = ReportedStillInWorld.begin(); it != ReportedStillInWorld.end();) {
            if (CurrentMs > it->second + 2000) {
                it->first->Release();
                it = ReportedStillInWorld.erase(it);
            }
            else
                ++it;
        }
    }

    // --- Empfang (aus ProcessCoopPacket, Hauptfaden) --------------------------------------------

    bool CoopWorldSyncHandles(int type) {
        return (type >= SYNC_CHEST_OPEN && type <= SYNC_NPC_LOOT) || type == SYNC_MOB_STATE || type == SYNC_MOB_BULK ||   // u137
            type == SYNC_ITEM_SPAWN;   // u156
    }

    static bool MobApplyLock(oCMobInter* m, int lk) {
        oCMobLockable* l = zDYNAMIC_CAST<oCMobLockable>(m);
        if (!l || lk < 0 || (lk != 0) == (l->locked != 0))
            return false;
        l->SetLocked(lk);
        return true;
    }

    // u306 (P466, erster Lauf der Testinstanzen in New Balance: der Host oeffnete die Tuer in Xardas' Turm, beim Client meldete sie Zustand 1 - er kam acht Minuten
    // nicht hindurch; Nutzer schon am 18.11.: "Tueren sind nicht synchronisiert immer noch scheinbar"): Gothic rueckt Animationen nur bei wachen Vobs weiter
    // (zCVob::DoFrameActivity, G2A 0x00602C60, G1 0x005D75A0). Einen Mob weckt sonst StartInteraction seines Benutzers, StartStateChange und StartAni tun es
    // nicht. Beim Partner stand die Tuer also auf "offen", der Fluegel blieb zu - sichtbar und fuer die Kollision -, ein Hebel ruehrte sich nicht. Jetzt
    // wecken und nach der Bewegung wieder schlafen legen wie StopInteraction. Was von selbst zurueckgeht (rewind), legt Gothic schlafen (oCMobInter::OnTick)
    struct CoopMobWach { long long bis, ruhig; };   // spaetestens dann schlafen; seit wann in der Haltung des Zustands (0 = noch in Bewegung)
    static std::map<oCMobInter*, CoopMobWach> MobWach;

    static void MobWecken(oCMobInter* m) {
        m->SetSleeping(FALSE);
        if (m->rewind)
            return;
        if (!MobWach.count(m))
            m->AddRef();
        const CoopMobWach w = { GetCurrentMs() + 30000, 0 };
        MobWach[m] = w;
    }

    static void MobWachPulse() {
        const long long now = GetCurrentMs();
        for (auto it = MobWach.begin(); it != MobWach.end();) {
            oCMobInter* m = it->first;
            const bool benutzt = m->npcsCurrent > 0;   // dann uebernimmt Gothic (StopInteraction)
            zCModel* model = m->GetModel();
            if (!it->second.ruhig && (!model || model->IsAnimationActive(zSTRING(("S_S" + std::to_string((int)m->state)).c_str()))))
                it->second.ruhig = now;
            if (!benutzt && now < it->second.bis && (!it->second.ruhig || now < it->second.ruhig + 1000)) {
                ++it;
                continue;
            }
            if (!benutzt && m->GetHomeWorld())
                m->SetSleeping(TRUE);
            m->Release();
            it = MobWach.erase(it);
        }
    }

    // u137 (P134): Benutzung beim Partner nachvollziehen. Benutzt jemand anderes den Mob gerade (der eigene Held wartet in MobApplyEvent, u145), bleibt der Zustand ihm; der
    // Ausloeser gilt trotzdem - sonst liefen die Welten auseinander
    static void MobApplyUse(oCMobInter* m, int from, int to, int lk, const std::string& by, const char* why) {
        const bool lockChanged = MobApplyLock(m, lk);
        const bool busy = m->npcsCurrent > 0;
        const int was = m->state;
        if (!busy && was != to) {
            m->StartStateChange(NULL, from, to);   // nur die Animation des Mobs (ohne Benutzer wie beim Zurueckdrehen in oCMobInter::OnTick)
            m->state = m->state_target = to;
            MobWecken(m);   // u306 (P466)
        }
        int targets = 0;
        if ((to == 0 || to == 1) && !m->triggerTarget.IsEmpty() && m->GetHomeWorld()) {
            MobChainUntilMs = GetCurrentMs() + 300000;   // Verzoegerungen in der Kette (fireDelaySec, zCTriggerList)
            zCArray<zCVob*> ziele;
            m->GetHomeWorld()->SearchVobListByName(m->triggerTarget, ziele);
            for (int i = 0; i < ziele.GetNumInList(); i++) {
                zCVob* v = ziele.GetSafe(i);
                if (!v)
                    continue;
                if (to == 1)
                    v->GetEM()->OnTrigger(m, NULL);
                else
                    v->GetEM()->OnUntrigger(m, NULL);
                targets++;
            }
        }
        MobNoteChanged(m, to);   // u145 (P146)
        WorldSyncLog("Mechanismus %s bei %s von %s (%s): Zustand %d -> %d%s%s, %d Ziele (\"%s\")", m->GetObjectName().ToChar(),
            CoopPosKey(m->GetPositionWorld()).c_str(), by.c_str(), why, was, to, busy ? " (hier gerade benutzt - Zustand bleibt)" : "",
            lockChanged ? (lk ? " [verschlossen]" : " [aufgeschlossen]") : "", targets, m->triggerTarget.ToChar());
    }

    static int MobEventLock(const json& e) {
        return e.contains("lk") && e.at("lk").is_number() ? e.at("lk").get<int>() : -1;
    }

    // u147 (P150, Testlauf b112, Irdorath: "Mechanismus -17455_1658_28652 von HOST: hier nicht gefunden", davor "bei -17455_2162_28652 ... Zustand 0 -> 1"): Das Schloss der letzten Tuer sitzt auf dem Mover
    // EVT_FINAL_DOOR_MOBSI_MOVER_01 und faehrt beim Benutzen 5 m nach unten. Das zweite Paket traegt die neue Lage; beim Partner ist es noch unterwegs, sein Mob blieb auf Zustand 1. Daher auch ueber das Ziel suchen
    static oCMobInter* MobOfEvent(const json& e, const zVEC3& p) {
        oCMobInter* m = FindMob(p);
        if (m || !e.contains("z") || !e.at("z").is_string())
            return m;
        const std::string target = e.at("z").get<std::string>();
        zCArray<zCVob*> vobs = CollectVobsInRadius(p, 1500);
        float bestD = 1500.f;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            oCMobInter* c = zDYNAMIC_CAST<oCMobInter>(vobs.GetSafe(i));
            if (!MobSyncRelevant(c) || target != c->triggerTarget.ToChar())
                continue;
            const float d = CoopDist(c->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                m = c;
            }
        }
        return m;
    }

    // --- u146 (P147): Ausloeser, die ein Geschoss beruehrt -------------------------------------------------------------------
    //
    // Testlauf b107, Irdorath: Der Client schiesst durch ISLE_BIGBRIDGE_FAR_TRIGGER_01 und _02, seine Bruecke ISLE_BIGBRIDGE_01 faehrt aus, beim Host keine Zeile, die Luecke zwischen DI_DRACONIANAREA_21 und _18
    // bleibt, und die Figur des Clients laeuft dort durch die Luft. Nach dem Laden gilt der Stand des Hosts. Diese Ausloeser sind keine Mobs: Der Pfeil beruehrt sie (zCTrigger::OnTouch, G2A 0x00610640, Filter
    // respondToObject), das geschieht nur auf dem PC des Schuetzen.
    // Jetzt: Beruehrt ein eigenes Geschoss (Pfeil, Zauber) so einen Ausloeser, gehen Lage und Name ueber das Mechanismus-Paket an die anderen (Client ueber den Host, andere Welt wartet); dort ActivateTrigger(NULL).
    // NULL laesst CanBeActivatedNow immer zu, und die Haken unten erkennen daran die Kette (Skript und Kamera nur beim Benutzer). Ist der Ausloeser dort schon verbraucht, weil der Partner selbst getroffen hat,
    // loest er nicht noch einmal aus. Geschosse von NPCs des Hosts gelten wie bei den Mobs mit: Die Welt ist dieselbe, beim Client sind sie Abbilder.
    // Levelwechsel und Teleport bleiben je PC: In G1 reagiert OLDMINE_2_WORLD auch auf Objekte, beim Partner wuerde er die Welt wechseln. Eine Figur oder ein Held, der einen Ausloeser betritt, bleibt je PC (Liste 6e).
    static bool HitTriggerRelevant(zCTrigger* t) {
        if (!t || t->triggerTarget.IsEmpty())
            return false;
        zCClassDef* c = t->_GetClassDef();
        return c == zCTrigger::classDef || c == zCTriggerList::classDef || c == oCTriggerScript::classDef;
    }

    static zCVob* HitTriggerShooter(zCVob* other) {
        if (oCVisualFX* fx = zDYNAMIC_CAST<oCVisualFX>(other))
            return fx->GetOrigin();
        oCAIArrow* a = other->callback_ai ? zDYNAMIC_CAST<oCAIArrow>(other->callback_ai) : NULL;
        return a ? (zCVob*)a->owner : NULL;
    }

    static zCTrigger* HitTriggerFind(const zVEC3& p, const std::string& name) {
        zCArray<zCVob*> vobs;
        if (name.empty())
            vobs = CollectVobsInRadius(p, 150);
        else
            ogame->GetGameWorld()->SearchVobListByName(zSTRING(name.c_str()), vobs);
        zCTrigger* best = NULL;
        float bestD = 100.f;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            zCTrigger* t = zDYNAMIC_CAST<zCTrigger>(vobs.GetSafe(i));
            if (!HitTriggerRelevant(t))
                continue;
            const float d = CoopDist(t->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                best = t;
            }
        }
        return best;
    }

    static void HitTriggerSend(zCTrigger* t, const char* wie) {
        json j;
        j["k"] = CoopPosJson(t->GetPositionWorld());
        j["hit"] = t->GetObjectName().ToChar();
        if (ServerThread)
            j["by"] = MyselfId.ToChar();
        WorldSyncSend(j, SYNC_MOB_STATE);
        WorldSyncLog("Ausloeser %s bei %s: %s, Ziel \"%s\", noch %d - an den Partner", t->GetObjectName().ToChar(), CoopPosKey(t->GetPositionWorld()).c_str(), wie,
            t->triggerTarget.ToChar(), (int)t->countCanBeActivated);
    }

    // u158 (P163, Liste 6e): Betritt ein Held einen Ausloeser (reactToOnTouch, respondToPC), lief die Kette nur auf seinem PC, und was ein NPC
    // des Hosts ausloest (respondToNPC), nur beim Host: GT setzt Figuren und Abbilder mit SetPositionWorld bei ausgeschalteter Kollision
    // (RemoteNpc::UpdatePosition), sie beruehren beim Partner nichts. Betroffen sind vor allem Tore und Fallen - Gothic II: Haupttor des Alten
    // Lagers (OLDWORLD, EVT_OC_MAINGATE_TRIGGER), Geheimkammer der Paladine und Speerfalle der Diebesinsel (NEWWORLD), Fallen im Adanos-Tempel
    // (ADDONWORLD, 19 Ausloeser); Liste aus den .zen (zen_ausloeser.py). Jetzt meldet der Haken auf zCTrigger::OnTouch auch die Beruehrung durch
    // den eigenen Helden und beim Host durch NPCs wie ein Geschoss (beim Partner ActivateTrigger(NULL), Skript und Kamera der Kette nur beim
    // Ausloesenden). Beruehrt eine Figur oder ein Abbild einen solchen Ausloeser doch (Animation), loest das nichts aus: Das meldet der PC des
    // Helden bzw. der Host - sonst feuerte er doppelt. Ist der Client allein in seiner Welt, sind seine NPCs echt.
    int CoopTouchSent = 0, CoopTouchSkips = 0;   // Testlauf

    static void HitTriggerApply(const json& e, const std::string& by, const char* why) {
        zVEC3 p;
        if (!CoopPosFromJson(e.at("k"), p))
            return;
        const std::string name = e.at("hit").get<std::string>();
        zCTrigger* t = HitTriggerFind(p, name);
        if (!t) {
            WorldSyncLog("Ausloeser %s bei %s von %s: hier nicht gefunden", name.c_str(), CoopPosKey(p).c_str(), by.c_str());
            return;
        }
        const int was = t->countCanBeActivated;
        const bool can = !t->IsOnTimer() && t->CanBeActivatedNow(NULL);
        if (can) {
            MobChainUntilMs = GetCurrentMs() + 300000;   // wie beim Mob
            t->ActivateTrigger(NULL);
        }
        WorldSyncLog("Ausloeser %s bei %s von %s (%s): %s, noch %d -> %d, Ziel \"%s\"", name.c_str(), CoopPosKey(p).c_str(), by.c_str(), why, can ? "ausgeloest" : "hier schon verbraucht oder gesperrt",
            was, (int)t->countCanBeActivated, t->triggerTarget.ToChar());
    }

    // Einmal je Welt, fuer den Dauerlauf: Was kann ein Geschoss hier ausloesen?
    static void HitTriggerList() {
        static std::string seen;
        const std::string w = CoopWorldName();
        if (seen == w || IsLoadingLevel || CurrentMs < WorldLoadedMs + 3000 || !ogame->GetGameWorld())
            return;
        seen = w;
        zCArray<zCVob*> vobs;
        ogame->GetGameWorld()->SearchVobListByBaseClass(zCTrigger::classDef, vobs, NULL);
        int synced = 0, other = 0;
        std::string names;
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            zCTrigger* t = zDYNAMIC_CAST<zCTrigger>(vobs.GetSafe(i));
            if (!t || !t->filterFlags.reactToOnTouch || !t->filterFlags.respondToObject || t->triggerTarget.IsEmpty())
                continue;
            if (!HitTriggerRelevant(t)) {
                other++;
                continue;
            }
            if (synced++ < 12)
                names += std::string(names.empty() ? "" : ", ") + t->GetObjectName().ToChar();
        }
        WorldSyncLog("Ausloeser fuer Geschosse in %s: %d im Abgleich (%s), %d andere Klassen", w.c_str(), synced, names.c_str(), other);
    }

    // --- u167 (P174, Liste 6n): Mover, die selbst auf Beruehrung reagieren -----------------------------------------------------
    // zCMover hat ein eigenes OnTouch (G1 0x005E6410, G2A 0x00613340), der Haken auf zCTrigger::OnTouch (P163) sieht es nicht. Tritt ein
    // Held auf so einen Mover (Gothic 1: Zielsteine und Tor im Schlaefertempel, zwei Mover in WORLD; Gothic II: Vinos Kellertuer), bewegte
    // er sich nur auf dessen PC - im Schlaefertempel haengt das Raetsel daran. Jetzt wie P163: Loest die Beruehrung durch den eigenen Helden
    // (beim Host auch durch einen NPC) den Mover aus - sein Zustand ist danach ein anderer -, gehen Name, Lage, neuer Zustand und Schloss
    // ueber das Mechanismus-Paket hinaus. Der Partner ruft TriggerMover(NULL); bei Zweizustands-Movern nur, wenn seiner nicht schon in diese
    // Richtung laeuft (beide zugleich), und ein beim Absender aufgeschlossener Mover ist auch hier offen. Figur und Abbild loesen einen
    // ruhenden Mover nicht aus (das meldet der PC des Helden bzw. der Host). Allgemein (G1/G2)
    int CoopMoverTouchSent = 0;   // Testlauf

    struct MoverSnap {
        int st, kf, trig;
        float adv, open;
        char lk;
    };

    static MoverSnap MoverSnapOf(zCMover* m) {
        MoverSnap s = { (int)m->moverState, m->actKeyframe, m->numTriggerEvents, m->advanceDir, m->stayOpenTimeDest, m->moverLocked };
        return s;
    }

    static bool MoverSnapSame(const MoverSnap& a, const MoverSnap& b) {
        return a.st == b.st && a.kf == b.kf && a.trig == b.trig && a.adv == b.adv && a.open == b.open && a.lk == b.lk;
    }

    static bool MoverResting(zCMover* m) {
        return m->sleepingMode == zVOB_SLEEPING || m->advanceDir == 0;
    }

    static zCMover* MoverFind(const zVEC3& p, const std::string& name) {
        zCArray<zCVob*> vobs;
        if (name.empty())
            vobs = CollectVobsInRadius(p, 300);
        else
            ogame->GetGameWorld()->SearchVobListByName(zSTRING(name.c_str()), vobs);
        zCMover* best = NULL;
        float bestD = name.empty() ? 300.f : 5000.f;   // ein Mover mit Namen darf schon woanders stehen (anderer Zustand)
        for (int i = 0; i < vobs.GetNumInList(); i++) {
            zCMover* m = zDYNAMIC_CAST<zCMover>(vobs.GetSafe(i));
            if (!m)
                continue;
            const float d = CoopDist(m->GetPositionWorld(), p);
            if (d < bestD) {
                bestD = d;
                best = m;
            }
        }
        return best;
    }

    static void MoverTouchApply(const json& e, const std::string& by, const char* why) {
        zVEC3 p;
        if (!CoopPosFromJson(e.at("k"), p))
            return;
        const std::string name = e.at("mov").get<std::string>();
        zCMover* m = MoverFind(p, name);
        if (!m) {
            WorldSyncLog("Mover %s bei %s von %s: hier nicht gefunden", name.c_str(), CoopPosKey(p).c_str(), by.c_str());
            return;
        }
        const int st = e.value("st", -1), was = (int)m->moverState;
        const bool openThere = st == zCMover::MOVER_STATE_OPENING || st == zCMover::MOVER_STATE_OPEN;
        const bool openHere = was == zCMover::MOVER_STATE_OPENING || was == zCMover::MOVER_STATE_OPEN;
        if (m->moverBehavior == zCMover::MB_2STATE_TOGGLE && st >= 0 && openThere == openHere) {
            WorldSyncLog("Mover %s bei %s von %s (%s): dort Zustand %d, hier %d - laeuft schon so, nicht noch einmal", name.c_str(),
                CoopPosKey(p).c_str(), by.c_str(), why, st, was);
            return;
        }
        if (m->moverLocked && e.value("lk", 1) == 0)
            m->moverLocked = 0;   // beim Absender aufgeschlossen
        MobChainUntilMs = GetCurrentMs() + 300000;   // wie beim Ausloeser: Kette ohne Skript und Kamera
        m->TriggerMover(NULL);
        WorldSyncLog("Mover %s bei %s von %s (%s): ausgeloest, Zustand %d -> %d (dort %d)", name.c_str(), CoopPosKey(p).c_str(), by.c_str(), why,
            was, (int)m->moverState, st);
    }

    // u145 (P146): false, wenn die Benutzung nur die eigene wiederholt - dann auch nicht weiterreichen
    static bool MobApplyEvent(const json& e, const std::string& by, const char* why) {
        if (e.contains("hit")) {   // u146 (P147)
            HitTriggerApply(e, by, why);
            return true;
        }
        if (e.contains("mov")) {   // u167 (P174)
            MoverTouchApply(e, by, why);
            return true;
        }
        zVEC3 p;
        if (!CoopPosFromJson(e.at("k"), p))
            return true;
        oCMobInter* m = MobOfEvent(e, p);
        if (!m) {
            WorldSyncLog("Mechanismus %s von %s: hier nicht gefunden", CoopPosKey(p).c_str(), by.c_str());
            return true;
        }
        const int from = e.at("f").get<int>(), to = e.at("t").get<int>();
        if (MobBothAtOnce(m, to)) {
            MobApplyLock(m, MobEventLock(e));
            WorldSyncLog("Mechanismus %s bei %s von %s (%s): Zustand %d -> %d, hier eben genauso - beide zugleich, kein zweiter Ausloeser", m->GetObjectName().ToChar(),
                CoopPosKey(m->GetPositionWorld()).c_str(), by.c_str(), why, from, to);
            return false;
        }
        if (player && player->interactMob == m) {
            json g = e;
            g["by"] = by;
            g["w"] = CoopWorldName();
            MobBusyQueue.push_back(g);
            WorldSyncLog("Mechanismus %s bei %s von %s (%s): Zustand %d -> %d, eigener Held steht daran - wartet bis zum Ende", m->GetObjectName().ToChar(),
                CoopPosKey(m->GetPositionWorld()).c_str(), by.c_str(), why, from, to);
            return true;
        }
        MobApplyUse(m, from, to, MobEventLock(e), by, why);
        return true;
    }

    // u145 (P146): Die eigene Benutzung endet wie die wartende des Partners. true: Die Engine hat hier ausgeloest, der Partner dort, also nichts senden
    static bool MobBusyTake(oCMobInter* m, int to) {
        zVEC3 p;
        for (size_t i = 0; i < MobBusyQueue.size(); i++) {
            const json e = MobBusyQueue[i];
            if (e.at("t").get<int>() != to || !CoopPosFromJson(e.at("k"), p) || MobOfEvent(e, p) != m)
                continue;
            MobBusyQueue.erase(MobBusyQueue.begin() + i);
            MobApplyLock(m, MobEventLock(e));
            WorldSyncLog("Mechanismus %s bei %s: eigene Benutzung endet wie die von %s (Zustand %d) - ein Ausloeser, nichts an den Partner", m->GetObjectName().ToChar(),
                CoopPosKey(m->GetPositionWorld()).c_str(), e.at("by").get<std::string>().c_str(), to);
            return true;
        }
        return false;
    }

    // u145 (P146): Der eigene Held ist fort, ohne dass seine Benutzung so endete: Jetzt gilt die des Partners
    static void MobBusyFlush() {
        if (MobBusyQueue.empty() || IsLoadingLevel)
            return;
        std::vector<json> q;
        q.swap(MobBusyQueue);
        for (const json& e : q) {
            const std::string w = e.at("w").get<std::string>();
            if (w != CoopWorldName()) {
                MobPending[w].push_back(e);
                continue;
            }
            zVEC3 p;
            oCMobInter* m = CoopPosFromJson(e.at("k"), p) ? MobOfEvent(e, p) : NULL;
            if (m && player && player->interactMob == m)
                MobBusyQueue.push_back(e);
            else
                MobApplyEvent(e, e.at("by").get<std::string>(), "nach der eigenen Benutzung");
        }
    }

    static void MobReceive(json& e, const std::string& id, int type) {
        if (!MobSyncBase())
            return;
        const std::string w = e.contains("w") && e["w"].is_string() ? e["w"].get<std::string>() : std::string();
        if (type == SYNC_MOB_BULK) {
            if (ServerThread || w != CoopWorldName() || !e["s"].is_array())
                return;
            int found = 0, missing = 0, changed = 0;
            zVEC3 p;
            for (auto const& s : e["s"]) {
                if (!s.is_object() || !s.contains("k") || !CoopPosFromJson(s.at("k"), p))
                    continue;
                oCMobInter* m = FindMob(p);
                if (!m) {
                    missing++;
                    continue;
                }
                found++;
                const int lk = s.contains("lk") && s.at("lk").is_number() ? s.at("lk").get<int>() : -1;
                oCMobLockable* l = zDYNAMIC_CAST<oCMobLockable>(m);
                if (l && lk >= 0 && (lk != 0) != (l->locked != 0)) {
                    l->SetLocked(lk);
                    changed++;
                }
                const int st = s.contains("s") && s.at("s").is_number() ? s.at("s").get<int>() : (int)m->state;
                if (st != m->state && m->npcsCurrent <= 0) {
                    m->state = m->state_target = st;
                    if (zCModel* model = m->GetModel()) {
                        const int ani = model->GetAniIDFromAniName(zSTRING(("S_S" + std::to_string(st)).c_str()));
                        if (ani >= 0)
                            model->StartAni(ani, 0);
                    }
                    MobWecken(m);   // u306 (P466)
                    changed++;
                }
            }
            static int doorLogs = 0;   // u291 (P386): laufender Tuer-Abgleich (Marke "d"), Log nur bei Aenderungen
            if (e.contains("d")) {
                if (changed && doorLogs++ < 40)
                    WorldSyncLog("Tueren-Abgleich: %d geaendert (%d zugeordnet, %d hier nicht gefunden)", changed, found, missing);
            }
            else if (changed || missing)
                WorldSyncLog("Mechanismen-Abgleich: %d zugeordnet, %d geaendert, %d hier nicht gefunden", found, changed, missing);
            return;
        }
        // Client -> Host ohne "by"; der Host wendet an und verteilt mit "by". Die automatisch weitergeleitete Client-Fassung ignorieren die anderen Clients.
        const bool relay = e.contains("by") && e["by"].is_string();
        const std::string by = relay ? e["by"].get<std::string>() : id;
        if ((!ServerThread && !relay) || by == MyselfId.ToChar())
            return;
        bool passOn = true;
        if (w != CoopWorldName()) {
            auto& q = MobPending[w];
            if (q.size() < 200) {
                json g = e;
                g["by"] = by;
                q.push_back(g);
            }
            WorldSyncLog("Mechanismus von %s in %s, ich in %s - gilt, sobald ich dorthin komme (%d warten)", by.c_str(), w.c_str(), CoopWorldName().c_str(), (int)q.size());
        }
        else
            passOn = MobApplyEvent(e, by, "Paket");
        if (ServerThread && !relay && passOn) {
            json j = e;
            j["by"] = id;
            j["type"] = type;
            j["id"] = MyselfId.ToChar();
            CoopTraceCount(TRACE_SENT, type);
            ReadyToSendJsons.enqueue(j);   // "w" bleibt die Welt des Benutzers
        }
    }

    static void MobPendingFlush() {
        if (MobPending.empty() || IsLoadingLevel || CurrentMs < WorldLoadedMs + 3000)
            return;
        auto f = MobPending.find(CoopWorldName());
        if (f == MobPending.end())
            return;
        const std::vector<json> q = f->second;
        MobPending.erase(f);
        for (const json& e : q)
            MobApplyEvent(e, e.at("by").get<std::string>(), "nachgeholt");
    }

    // Laden eines Spielstands: was der gespeicherte Stand kennt, gilt; Warteliste verwerfen (Plugin.cpp)
    void CoopWorldSyncSaveLoaded() {
        if (!MobPending.empty())
            WorldSyncLog("Mechanismen: %d Welten mit wartenden Ereignissen verworfen (Spielstand geladen)", (int)MobPending.size());
        MobPending.clear();
        MobBusyQueue.clear();   // u145 (P146)
        MobChanged.clear();
    }

    static void ReleaseLock(const std::string& key, const std::string& owner) {
        auto f = ChestLocks.find(key);
        if (f != ChestLocks.end() && f->second.owner == owner)
            ChestLocks.erase(f);
    }

    static void ApplyChestState(oCMobContainer* c, const json& s, const char* why) {
        const std::string key = CoopPosKey(c->GetPositionWorld());
        if (ChestOpenSnapshot.count(c)) {
            WorldSyncLog("Truhe %s (%s): selbst geoeffnet, Stand folgt nach dem Schliessen", key.c_str(), why);
            return;
        }
        const CoopBestand ziel = BestandAusText(s.at("c").get<std::string>());
        const std::string vorher = BestandText(ChestBestand(c));
        const int changes = ChestSetBestand(c, ziel);
        const int lk = s.contains("lk") && s.at("lk").is_number() ? s.at("lk").get<int>() : (c->locked ? 1 : 0);
        const bool lockChanged = (lk != 0) != (c->locked != 0);
        if (lockChanged)
            c->SetLocked(lk);
        if (changes || lockChanged)
            WorldSyncLog("Truhe %s (%s): %s -> %s%s", key.c_str(), why, vorher.empty() ? "leer" : vorher.c_str(),
                BestandText(ChestBestand(c)).c_str(), lockChanged ? (lk ? " [verschlossen]" : " [aufgeschlossen]") : "");
        if (c == ChestFokus) ChestFokus = NULL;   // u308 (P487): die Haken melden selbst
    }

    static void ReconcileItems() {
        oCWorld* world = ogame->GetGameWorld();
        zCArray<zCVob*> items;
        // u299 (NB17): samt abgeleiteter Klassen - New Balance legt Gegenstaende als oCItemEx an, die genaue Suche fand sie nicht
        world->SearchVobListByBaseClass(oCItem::classDef, items, NULL);
        std::map<std::string, std::vector<oCItem*>> mine;
        int total = 0;
        std::set<zCVob*> slots;
        CoopCollectSlotVobs(slots);
        for (int i = 0; i < items.GetNumInList(); i++) {
            oCItem* it = zDYNAMIC_CAST<oCItem>(items.GetSafe(i));
            if (!CoopItemLiegtFrei(it, &slots))
                continue;
            mine[CoopItemInst(it)].push_back(it);
            total++;
        }

        int hostTotal = 0, hostOnly = 0;
        for (auto const& kv : ItemBulk.host) {
            hostTotal += (int)kv.second.size();
            if (!mine.count(kv.first))
                hostOnly += (int)kv.second.size();
        }

        std::vector<oCItem*> weg;
        for (auto& kv : mine) {
            auto h = ItemBulk.host.find(kv.first);
            const size_t n = h == ItemBulk.host.end() ? 0 : h->second.size();
            std::vector<bool> used(n, false);
            for (oCItem* it : kv.second) {
                const zVEC3 p = it->GetPositionWorld();
                int best = -1;
                float bestD = 250.f;
                for (size_t k = 0; k < n; k++) {
                    if (used[k])
                        continue;
                    const float d = CoopDist(p, h->second[k]);
                    if (d < bestD) {
                        bestD = d;
                        best = (int)k;
                    }
                }
                if (best >= 0)
                    used[best] = true;
                else
                    weg.push_back(it);
            }
            for (size_t k = 0; k < n; k++)
                if (!used[k])
                    hostOnly++;
        }

        if (weg.size() > 50 && weg.size() * 4 > (size_t)total) {
            WorldSyncLog("Gegenstaende: ABGLEICH ABGEBROCHEN - hier %d, Host %d, %d fehlen beim Host (anderer Spielstand?)",
                total, hostTotal, (int)weg.size());
            ChatLog(CoopTr("Welt-Abgleich: Gegenst" "\xE4" "nde weichen stark vom Host ab (anderer Spielstand?) - nicht angeglichen.", "World sync: items differ a lot from the host (other save?) - not matched."));
            return;
        }
        for (oCItem* it : weg) {
            if (WorldSyncLines < 300)
                WorldSyncLog("Gegenstand %s bei %s entfernt (beim Host nicht mehr da)", CoopItemInst(it).c_str(), CoopPosKey(it->GetPositionWorld()).c_str());
            RemoveWorldItem(it);
        }
        WorldSyncLog("Gegenstaende abgeglichen: hier %d, Host %d, entfernt %d, nur beim Host %d (nicht erzeugt)",
            total, hostTotal, (int)weg.size(), hostOnly);
    }

    static void ReceiveItemBulk(const json& e) {
        const int part = e.at("part").get<int>();
        const int of = e.at("of").get<int>();
        if (part == 0) {
            ItemBulk = CoopItemBulk();
            ItemBulk.expected = of;
        }
        if (ItemBulk.expected != of)
            return;   // Teil eines alten Durchlaufs
        const std::string s = e.at("s").get<std::string>();
        size_t start = 0;
        while (start < s.size()) {
            size_t end = s.find(';', start);
            if (end == std::string::npos)
                end = s.size();
            const std::string entry = s.substr(start, end - start);
            start = end + 1;
            const size_t c1 = entry.find(',');
            if (c1 == std::string::npos)
                continue;
            long x = 0, y = 0, z = 0;
            if (sscanf(entry.c_str() + c1 + 1, "%ld,%ld,%ld", &x, &y, &z) != 3)
                continue;
            ItemBulk.host[entry.substr(0, c1)].push_back(zVEC3((float)x, (float)y, (float)z));
        }
        ItemBulk.received++;
        if (part == of - 1) {
            if (ItemBulk.received == of)
                ReconcileItems();
            else
                WorldSyncLog("Gegenstaende: nur %d von %d Teilen empfangen - kein Abgleich", ItemBulk.received, of);
            ItemBulk = CoopItemBulk();
        }
    }

    // --- u156 (P161): Gegenstaende, die NPCs in die Welt bringen ---------------------------------------------------------------
    //
    // Befund (Liste 6i, Testlaeufe u150-u155): "HOST_NPC nahm ITAMBOLT ... hier nicht gefunden" 99-mal in Gothic 1, dazu Pfeile und
    // Schwerter, in Gothic II Bauernknueppel - beim Client lag nichts. Geschosse der NPCs gibt es nur beim Host: NPCs schiessen ueber
    // die KI-Nachricht (oCNpc::EV_ShootAt -> DoShootArrow -> oCAIArrow::SetupAIVob), die Abbilder beim Client spielen nur die
    // Animation. Was aus der Hand faellt (oCNpc::DropFromSlot: K.o., Tod, Fackel beim Waffeziehen, Animations-Ereignisse, belegter
    // Slot; dazu DoDropVob, DoThrowVob), fiel bei Host und Client je fuer sich, verschieden weit - beim Abbild auch Werkzeuge aus
    // abgebrochenen Mob-Animationen (Schmiedehammer, bis 9 Stueck nur beim Client), und der Client hob zwei Orkaexte auf, wo der
    // Host eine hatte. Jetzt fuehrt der Host auch hier den Bestand: Was ein NPC (kein Spieler, keine Figur) beim Host in die Welt
    // bringt, meldet er, sobald es liegt, mit Lage an die Clients seiner Welt (SYNC_ITEM_SPAWN); dort entsteht es an derselben
    // Stelle. Was ein Abbild beim Client fallen laesst oder wirft, nimmt der Client im naechsten Takt wieder aus der Welt (nicht in
    // der Funktion selbst - RemoveFromSlot gibt den Gegenstand an seine Aufrufer zurueck). Ist der Client allein in seiner Welt,
    // sind seine NPCs echt - dann nichts davon. Allgemein (G1/G2).
    // u157 (P162): Geschosse nicht - u156 meldete auch sie (Haken auf oCAIArrow::SetupAIVob). Testlauf b174 und die Diagnose der
    // G1-Laeufe u150-u155: Ein Pfeil bleibt nie liegen. Trifft er, legt Gothic ihn ins Inventar des Getroffenen (oCNpc::PutInInv,
    // DisableVob aus 0x006A5138 - 16-mal), verfehlt er, blendet oCAIArrowBase::DoAI ihn aus und zCVob::DoFrameActivity nimmt ihn
    // aus der Welt (0x005D778E - 8-mal). Ein gemeldeter Fehlschuss waere beim Client fuer immer liegen geblieben. Und die Treffer
    // galten als "Aufheben": "HOST_NPC nahm ITAMBOLT ... hier nicht gefunden" - siehe CoopItemIsProjectile.
    struct CoopNpcDrop {
        std::string by, how;
        std::string uname;   // u291 (P383): eindeutiger Name des NPCs (z. B. ORG_842_SHRIKE-1) - der Client sucht damit seine Kopie
        long long sinceMs = 0;
        zVEC3 last;
        int still = 0;
        bool puppet = false;   // Client: Abbild - wieder aus der Welt
        bool taken = false;    // u158: vor der Meldung aufgehoben
    };
    static std::map<oCItem*, CoopNpcDrop> NpcDrops;   // je mit AddRef gehalten
    int CoopNpcDropsSent = 0, CoopNpcDropsRemoved = 0, CoopNpcDropsSpawned = 0;   // Testlauf

    // u158: Hebt jemand beim Host einen NPC-Gegenstand auf, bevor er liegt (und gemeldet ist), hatte der Partner ihn nie - kein Aufheben
    // melden (Testlauf b174, Gothic 1: "HOST_NPC nahm ITMW_1H_SWORD_02 ... hier nicht gefunden" mitten unter vier gemeldeten Schwertern).
    // Freigegeben wird er im Takt (NpcDropsPulse), nicht hier mitten im Aufheben.
    int CoopNpcDropTakenEarly = 0;   // Testlauf

    static bool NpcDropTakenEarly(oCItem* it) {
        auto f = ServerThread ? NpcDrops.find(it) : NpcDrops.end();
        if (f == NpcDrops.end() || f->second.puppet || f->second.taken)
            return false;
        f->second.taken = true;
        CoopNpcDropTakenEarly++;
        // u291 (P383, Nutzer 18.11.: "Axt bei Gegner ist zweimal gedroppt"): der Partner hat die Waffe im Inventar der NPC-Kopie behalten
        // (das Abbild laesst sie nur per Animation fallen) - die Kopie dort um ein Stueck verringern, nichts anlegen ("k" = nur Kopie)
        if (!f->second.uname.empty()) {
            json j;
            j["i"] = CoopItemInst(it);
            j["n"] = 1;
            j["p"] = CoopPosJson(it->GetPositionWorld());
            j["by"] = f->second.by;
            j["u"] = f->second.uname;
            j["k"] = 1;
            WorldSyncSend(j, SYNC_ITEM_SPAWN);
        }
        WorldSyncLog("%s: %s (%s) aufgehoben, bevor es lag - nicht an den Partner (er hatte es nie)", f->second.by.c_str(), CoopItemInst(it).c_str(), f->second.how.c_str());
        return true;
    }

    // u307 (P474): Client - was hier zu einer Meldung des Hosts gehoert (angelegt oder erkannt), mit seiner Lage; nur als Schluessel benutzt
    static std::map<oCItem*, zVEC3> NpcDropsHier;

    static bool NpcDropVergeben(oCItem* it) {
        if (NpcDrops.count(it))
            return true;
        auto h = NpcDropsHier.find(it);
        return h != NpcDropsHier.end() && CoopDist(h->second, it->GetPositionWorld()) < 5.f;
    }

    static void NpcDropsClear() {
        for (auto const& kv : NpcDrops)
            kv.first->Release();
        NpcDrops.clear();
        NpcDropsHier.clear();   // u307 (P474)
    }

    // Haken (Hooks.cpp DoDropVob; unten DropFromSlot, DoThrowVob): npc hat vob eben in die Welt gebracht
    void CoopNpcDropNote(oCNpc* npc, zCVob* vob, const char* how) {
        oCItem* it = vob ? zDYNAMIC_CAST<oCItem>(vob) : NULL;
        if (!it || !npc || npc == player || WorldSyncApplying || NpcDrops.count(it) || !WorldSyncAktiv() || CoopItemIsProjectile(it))
            return;
        if (PlayerNpcs.count(npc) || IsCoopPlayer(npc->GetObjectName()) || CoopItemIsDropped(it))
            return;   // Spieler und Figuren: eigene Wege (SYNC_DROPITEM)
        const bool puppet = !ServerThread;
        if (puppet && CoopClientAlone())
            return;
        char name[64];
        CDiagName(npc, name, sizeof(name));
        CoopNpcDrop d;
        d.by = name;
        d.how = how;
        {
            auto un = NpcToUniqueNameList.find(npc);
            if (un != NpcToUniqueNameList.end())
                d.uname = un->second.ToChar();
        }
        d.sinceMs = CurrentMs;
        d.last = it->GetPositionWorld();
        d.puppet = puppet;
        it->AddRef();
        NpcDrops[it] = d;
    }

    // Host: liegt der Gegenstand (0,5 s ohne Bewegung, spaetestens nach 15 s), geht er an die Clients; Client: Abbild-Gegenstand weg
    static void NpcDropsPulse() {
        static long long next = 0;
        if (NpcDrops.empty() || CurrentMs < next)
            return;
        next = CurrentMs + 250;
        zCWorld* w = ogame->GetGameWorld();
        for (auto i = NpcDrops.begin(); i != NpcDrops.end();) {
            oCItem* it = i->first;
            CoopNpcDrop& d = i->second;
            bool done = false;
            if (it->GetHomeWorld() != w || d.taken)
                done = true;   // aufgehoben oder zerstoert
            else if (d.puppet) {
                if (CoopItemLiegtFrei(it)) {
                    const std::string inst = CoopItemInst(it);
                    const zVEC3 p = it->GetPositionWorld();
                    RemoveWorldItem(it);
                    CoopNpcDropsRemoved++;
                    WorldSyncLog("%s: %s (%s) beim Abbild bei %s - hier wieder entfernt, der Host meldet seinen", d.by.c_str(), inst.c_str(),
                        d.how.c_str(), CoopPosKey(p).c_str());
                }
                done = true;
            }
            else if (!CoopItemLiegtFrei(it))
                done = CurrentMs > d.sinceMs + 15000;   // noch in der Hand bzw. steckt im Ziel
            else {
                const zVEC3 p = it->GetPositionWorld();
                if (CoopDist(p, d.last) < 2.f)
                    d.still++;
                else {
                    d.still = 0;
                    d.last = p;
                }
                if (d.still >= 2 || CurrentMs > d.sinceMs + 15000) {
                    json j;
                    j["i"] = CoopItemInst(it);
                    j["n"] = CoopItemAmount(it);
                    j["p"] = CoopPosJson(p);
                    j["by"] = d.by;
                    if (!d.uname.empty())
                        j["u"] = d.uname;   // u291 (P383)
                    WorldSyncSend(j, SYNC_ITEM_SPAWN);
                    CoopNpcDropsSent++;
                    WorldSyncLog("%s: %s (%s) liegt bei %s - an den Partner", d.by.c_str(), CoopItemInst(it).c_str(), d.how.c_str(), CoopPosKey(p).c_str());
                    done = true;
                }
            }
            if (done) {
                it->Release();
                i = NpcDrops.erase(i);
            }
            else
                ++i;
        }
    }

    // Client: Gegenstand an der Stelle des Hosts anlegen - wie Wld_InsertItem (G2A 0x006E0520): erst die Lage, dann AddVob (sonst steht
    // er im BSP dort, wo AddVob ihn einfuegte, und CollectVobsInBBox3D findet ihn an seiner Stelle nicht), eigenen Verweis frei
    static void ReceiveItemSpawn(json& e) {
        zVEC3 p;
        if (ServerThread || !CoopPosFromJson(e["p"], p) || !e.contains("i") || !e["i"].is_string())
            return;
        const std::string inst = e["i"].get<std::string>();
        const std::string by = e.contains("by") && e["by"].is_string() ? e["by"].get<std::string>() : std::string();
        const int amount = e.contains("n") && e["n"].is_number() ? e["n"].get<int>() : 1;
        const std::string uname = e.contains("u") && e["u"].is_string() ? e["u"].get<std::string>() : std::string();
        const bool nurKopie = e.contains("k") && e["k"].is_number() && e["k"].get<int>() != 0;
        // u291 (P383): die Kopie des NPCs hier hat die Waffe noch im Inventar - ein Stueck weg (nichts tun, wenn sie sie nicht hat)
        auto kopieVerringern = [&](const char* wie) {
            if (uname.empty())
                return;
            auto un = UniqueNameToNpcList.find(string(uname.c_str()));
            oCNpc* kopie = un != UniqueNameToNpcList.end() ? un->second : NULL;
            if (!kopie || kopie == player || PlayerNpcs.count(kopie) || !kopie->GetHomeWorld())
                return;
            const int vorher = NpcRemoveItems(kopie, inst, 1);
            static CoopDiagBudget kopieBudget = { 0, 0 };
            if (vorher && CoopDiagAllow(kopieBudget, 30))
                WorldSyncLog("%s: %s - Kopie hier um ein Stueck verringert (%s, P383)", uname.c_str(), inst.c_str(), wie);
        };
        if (nurKopie) {
            kopieVerringern("Host hob es auf, bevor es lag");
            return;
        }
        // u307 (P474, Testlauf b378 in New Balance: vier Goblins fielen dicht beieinander, die vierte Keule lag 25 cm neben der dritten - "liegt hier schon", der Client
        // sah nur drei; im Lauf davor beim Aufheben "HOST nahm ITMW_1H_BAU_MACE ... hier nicht gefunden"): ein Stueck gehoert nur zu einer Meldung
        oCItem* da = FindLooseItem(inst, p, 50.f, NpcDropVergeben);
        if (da) {
            NpcDropsHier[da] = da->GetPositionWorld();
            WorldSyncLog("%s: %s bei %s vom Host - liegt hier schon", by.c_str(), inst.c_str(), CoopPosKey(p).c_str());
            kopieVerringern("lag hier schon");   // u291 (P383): auch dann hat die Kopie die Waffe noch im Inventar
            return;
        }
        const int idx = parser->GetIndex(zSTRING(inst.c_str()));
        oCItem* it = idx >= 0 ? CreateCoopItem(idx) : NULL;
        if (!it) {
            WorldSyncLog("%s: %s bei %s vom Host - Instanz hier unbekannt", by.c_str(), inst.c_str(), CoopPosKey(p).c_str());
            return;
        }
        it->amount = amount > 1 ? amount : 1;
        WorldSyncApplying++;
        it->SetPositionWorld(p);
        ogame->GetGameWorld()->AddVob(it);
        WorldSyncApplying--;
        NpcDropsHier[it] = it->GetPositionWorld();   // u307 (P474)
        it->Release();
        CoopNpcDropsSpawned++;
        WorldSyncLog("%s: %s bei %s vom Host - hier angelegt", by.c_str(), inst.c_str(), CoopPosKey(p).c_str());
        kopieVerringern("Host liess es fallen");
    }

    void CoopWorldSyncReceive(json& e, const std::string& id) {
        const int type = e["type"].get<int>();
        try {
            if (type == SYNC_MOB_STATE || type == SYNC_MOB_BULK) {   // u137: eigene Regel und eigene Weltpruefung
                MobReceive(e, id, type);
                return;
            }
            if (!WorldSyncAktiv())
                return;
            const std::string w = e.contains("w") && e["w"].is_string() ? e["w"].get<std::string>() : std::string();
            if (w != CoopWorldName())
                return;   // andere Welt (z. B. Mine) - gilt hier nicht
            zVEC3 p;

            switch (type) {
            case SYNC_CHEST_OPEN:
            {
                if (!CoopPosFromJson(e["k"], p))
                    return;
                ChestLocks[CoopPosKey(p)] = { id, CurrentMs };
                break;
            }
            case SYNC_CHEST_CLOSE:
            {
                if (!CoopPosFromJson(e["k"], p))
                    return;
                const std::string key = CoopPosKey(p);
                ReleaseLock(key, id);
                if (!ServerThread)
                    break;   // Clients warten auf SYNC_CHEST_STATE vom Host
                oCMobContainer* c = FindChest(p);
                if (!c) {
                    WorldSyncLog("Truhe %s von %s: hier nicht gefunden", key.c_str(), id.c_str());
                    break;
                }
                const std::string diff = e["d"].get<std::string>();
                if (ChestOpenSnapshot.count(c)) {
                    ChestPendingDiffs[c].push_back(diff);   // Host hat sie gerade selbst offen
                    WorldSyncLog("Truhe %s von %s: %s zurueckgestellt (Host hat sie offen)", key.c_str(), id.c_str(), diff.c_str());
                    break;
                }
                const int fehlt = ChestApplyDiff(c, diff);
                if (e.contains("lk") && e["lk"].is_number() && e["lk"].get<int>() == 0 && c->locked)
                    c->SetLocked(0);
                WorldSyncLog("Truhe %s von %s: %s angewendet%s", key.c_str(), id.c_str(), diff.empty() ? "-" : diff.c_str(),
                    fehlt ? " (KONFLIKT: Teile fehlten beim Host)" : "");
                SendChestState(c, id);
                break;
            }
            case SYNC_CHEST_STATE:
            {
                if (!CoopPosFromJson(e["k"], p))
                    return;
                if (e.contains("by") && e["by"].is_string())
                    ReleaseLock(CoopPosKey(p), e["by"].get<std::string>());
                if (ServerThread)
                    break;
                oCMobContainer* c = FindChest(p);
                if (!c) {
                    WorldSyncLog("Truhe %s (Host-Stand): hier nicht gefunden", CoopPosKey(p).c_str());
                    break;
                }
                ApplyChestState(c, e, "Host-Stand");
                break;
            }
            case SYNC_CHEST_BULK:
            {
                if (ServerThread || !e["s"].is_array())
                    break;
                int found = 0, missing = 0;
                for (auto const& s : e["s"]) {
                    if (!s.is_object() || !s.contains("k") || !CoopPosFromJson(s.at("k"), p))
                        continue;
                    oCMobContainer* c = FindChest(p);
                    if (!c) {
                        missing++;
                        continue;
                    }
                    found++;
                    ApplyChestState(c, s, "Abgleich");
                }
                if (missing)
                    WorldSyncLog("Truhen-Abgleich: %d zugeordnet, %d hier nicht gefunden", found, missing);
                break;
            }
            case SYNC_ITEM_TAKE:
            {
                if (!ServerThread || !CoopPosFromJson(e["p"], p))
                    break;
                const std::string inst = e["i"].get<std::string>();
                const int amount = e.contains("n") && e["n"].is_number() ? e["n"].get<int>() : 1;
                const std::string obj = e.contains("o") && e["o"].is_string() ? e["o"].get<std::string>() : std::string();
                oCItem* it = obj.empty() ? FindLooseItem(inst, p, 200.f) : FindDroppedItem(obj, p);
                if (it) {
                    RemoveWorldItem(it);
                    WorldSyncLog("%s nahm %s bei %s%s - beim Host entfernt", id.c_str(), inst.c_str(), CoopPosKey(p).c_str(), obj.empty() ? "" : " (fallen gelassen)");
                }
                else if (!obj.empty()) {
                    WorldSyncLog("%s nahm fallen gelassenes %s (%s) - beim Host nicht gefunden", id.c_str(), inst.c_str(), obj.c_str());
                }
                else {
                    std::string who;
                    const int n = RemoveFromDeadNpcNear(inst, amount, p, who);
                    if (!n) {
                        WorldSyncLog("%s nahm %s bei %s - beim Host nicht (mehr) vorhanden", id.c_str(), inst.c_str(), CoopPosKey(p).c_str());
                        break;
                    }
                    WorldSyncLog("%s nahm %s bei %s - lag beim Host nicht am Boden, aus der Leiche %s entfernt (%d/%d)",
                        id.c_str(), inst.c_str(), CoopPosKey(p).c_str(), who.c_str(), n, amount);
                }
                json j;
                j["i"] = inst;
                j["p"] = e["p"];
                j["n"] = amount;
                if (!obj.empty())
                    j["o"] = obj;
                j["by"] = id;
                WorldSyncSend(j, SYNC_ITEM_GONE);
                break;
            }
            case SYNC_ITEM_GONE:
            {
                if (ServerThread || !CoopPosFromJson(e["p"], p))
                    break;
                const std::string by = e.contains("by") && e["by"].is_string() ? e["by"].get<std::string>() : std::string();
                if (by == MyselfId.ToChar())
                    break;   // selbst genommen, hier schon weg
                const std::string inst = e["i"].get<std::string>();
                const int amount = e.contains("n") && e["n"].is_number() ? e["n"].get<int>() : 1;
                const std::string obj = e.contains("o") && e["o"].is_string() ? e["o"].get<std::string>() : std::string();
                oCItem* it = obj.empty() ? FindLooseItem(inst, p, 200.f) : FindDroppedItem(obj, p);
                if (it) {
                    RemoveWorldItem(it);
                    if (by != "HOST_NPC")
                        WorldSyncLog("%s nahm %s bei %s%s - hier entfernt", by.c_str(), inst.c_str(), CoopPosKey(p).c_str(), obj.empty() ? "" : " (fallen gelassen)");
                    break;
                }
                if (!obj.empty()) {
                    WorldSyncLog("%s nahm fallen gelassenes %s (%s) - hier nicht gefunden", by.c_str(), inst.c_str(), obj.c_str());
                    break;
                }
                std::string who;
                const int n = RemoveFromDeadNpcNear(inst, amount, p, who);
                if (n)
                    WorldSyncLog("%s nahm %s bei %s - lag hier nicht am Boden, aus der Leiche %s entfernt (%d/%d)",
                        by.c_str(), inst.c_str(), CoopPosKey(p).c_str(), who.c_str(), n, amount);
                else {
                    WorldSyncLog("%s nahm %s bei %s - hier nicht gefunden, suche 2 min weiter", by.c_str(), inst.c_str(), CoopPosKey(p).c_str());
                    CoopPendingGone g;   // u70
                    g.inst = inst;
                    g.by = by;
                    g.pos = p;
                    g.sinceMs = CurrentMs;
                    if (PendingGone.size() < 200)
                        PendingGone.push_back(g);
                }
                break;
            }
            case SYNC_ITEM_BULK:
            {
                if (!ServerThread)
                    ReceiveItemBulk(e);
                break;
            }
            case SYNC_ITEM_SPAWN:   // u156 (P161)
                ReceiveItemSpawn(e);
                break;
            case SYNC_NPC_LOOT:
            {
                // Client -> Host ohne "by"; der Host wendet an und verteilt mit "by". Die automatisch
                // weitergeleitete Client-Fassung (ohne "by") ignorieren die anderen Clients.
                const std::string name = e.at("n").get<std::string>();
                const std::string d = e.at("d").get<std::string>();
                const bool relay = e.contains("by") && e["by"].is_string();
                const std::string by = relay ? e["by"].get<std::string>() : id;
                if (!ServerThread && !relay)
                    break;
                if (by == MyselfId.ToChar())
                    break;   // selbst gepluendert, hier schon weg
                auto f = UniqueNameToNpcList.find(string(name.c_str()));
                oCNpc* npc = f == UniqueNameToNpcList.end() ? NULL : f->second;
                if (!npc) {
                    WorldSyncLog("%s pluenderte %s (%s) - NPC hier nicht gefunden", by.c_str(), name.c_str(), d.c_str());
                }
                else {
                    std::string done;
                    char num[16];
                    for (auto const& kv : BestandAusText(d)) {
                        const int n = NpcRemoveItems(npc, kv.first, kv.second);
                        // Fehlt etwas im Inventar, liegt es hier vielleicht neben der Leiche (beim Sterben fallen gelassen).
                        const int boden = n < kv.second ? RemoveLooseNear(kv.first, kv.second - n, npc->GetPositionWorld()) : 0;
                        if (boden)
                            _snprintf(num, sizeof(num), "%d+%d/%d", n, boden, kv.second);
                        else
                            _snprintf(num, sizeof(num), "%d/%d", n, kv.second);
                        num[sizeof(num) - 1] = 0;
                        done += kv.first + ":" + num + ";";
                    }
                    WorldSyncLog("%s pluenderte %s - hier entfernt %s", by.c_str(), name.c_str(), done.c_str());
                }
                if (ServerThread && !relay) {
                    json j;
                    j["n"] = name;
                    j["d"] = d;
                    j["by"] = id;
                    WorldSyncSend(j, SYNC_NPC_LOOT);
                }
                break;
            }
            case SYNC_WORLD_REQUEST:
            {
                if (ServerThread) {
                    WorldBulkAtMs = CurrentMs + 500;
                    WorldSyncLog("%s bittet um den Weltbestand", id.c_str());
                }
                break;
            }
            }
        }
        catch (std::exception& ex) {
            CoopErrorLog("Welt-Sync", ex.what(), CoopUpdateTypeName(type));
        }
    }

    void CoopWorldSyncPeerGone(const std::string& name) {
        for (auto it = ChestLocks.begin(); it != ChestLocks.end();) {
            if (it->second.owner == name)
                it = ChestLocks.erase(it);
            else
                ++it;
        }
    }

    void CoopWorldSyncWorldLoaded() {
        for (auto const& kv : RecentWorldRemovals)
            kv.first->Release();
        RecentWorldRemovals.clear();
        for (auto const& kv : ReportedStillInWorld)
            kv.first->Release();
        ReportedStillInWorld.clear();
        for (auto const& kv : MobWach)   // u306 (P466)
            kv.first->Release();
        MobWach.clear();
        ChestDirty.clear();
        ChestFokus = ChestFokusTest = NULL;   // u308 (P487): Zeiger der alten Welt gelten nicht mehr
        ChestLocks.clear();
        ChestOpenSnapshot.clear();
        ChestPendingDiffs.clear();
        ItemBulk = CoopItemBulk();
        PendingGone.clear();   // u70: der geladene Stand gilt, der Weltbestand gleicht gleich ab
        NpcDropsClear();       // u156: Gegenstaende der alten Welt
        ProjectilesClear();    // u157
        WorldRequestSent = false;
        WorldLoadedMs = GetCurrentMs();
        WorldBulkAtMs = ServerThread ? WorldLoadedMs + 3000 : 0;
    }

    static void CoopInstallDisableVobHook();
    void CoopResyncRequest(const char* why);   // CoopSaveSync.cpp (v39)

    // v39: nach "Restoring world synchronization" den Weltbestand gleich neu anfragen
    void CoopWorldSyncRequestAgain() {
        WorldRequestSent = false;
        WorldLoadedMs = CurrentMs - 3000;
    }

    // u291 (P386): alle 30 s Tueren im Umkreis der Coop-Spieler abgleichen (nur Host, nur mit Mitspieler in dieser Welt)
    static void MobDoorSyncPulse() {
        static long long nextMs = 0;
        if (!ServerThread || PlayerNpcs.empty())
            return;
        if (!nextMs || CurrentMs > nextMs + 60000) {
            nextMs = CurrentMs + 30000;
            return;
        }
        if (CurrentMs < nextMs)
            return;
        nextMs = CurrentMs + 30000;
        SendDoorBulk();
    }

    void CoopFokusSperrePuls();   // u291 (P381), u297 (P408): Hooks.cpp
    void CoopWorldSyncPulse() {
        CoopFokusSperrePuls();   // u291 (P381), u297 (P408): Mitspieler mit gezogener Waffe nicht im Fokus
        CoopInstallDisableVobHook();   // einmal, im Hauptfaden, nach dem Laden aller Plugins
        ExpireWorldRemovals();
        MobWachPulse();   // u306 (P466)
        if (MobSyncBase()) {
            MobPendingFlush();   // u137: in dieser Welt Benutztes, waehrend ich anderswo war
            MobBusyFlush();      // u145 (P146)
            HitTriggerList();    // u146 (P147)
            MobDoorSyncPulse();  // u291 (P386)
        }
        // v75: Regel "Gegenstaende/Truhen" - wieder an: Bestand neu anfragen; aus: den vollen Stand (Lage, HP, Ausruestung) nach dem
        // Laden/Verbinden trotzdem anfordern (hing bisher an der Weltbestand-Anfrage)
        static bool ruleWas = true;
        const bool rule = CoopRuleWorld();
        if (rule && !ruleWas)
            CoopWorldSyncRequestAgain();
        ruleWas = rule;
        if (!rule && WorldSyncBase() && ClientThread && !ServerThread && !WorldRequestSent && CurrentMs > WorldLoadedMs + 3000) {
            WorldRequestSent = true;
            WorldSyncLog("Gegenst" "\xE4" "nde/Truhen nicht abgeglichen (Einstellung) - nur den vollen Stand angefordert");
            CoopResyncRequest("nach dem Laden bzw. Verbinden");
        }
        if (!WorldSyncAktiv()) {
            ChestDirty.clear();
            ChestFokus = NULL;   // u308 (P487)
            LootRemovals.clear();
            PlayerReceived.clear();
            NpcDropsClear();   // u156
            ProjectilesClear();   // u157
            return;
        }
        ChestFokusPulse();   // u308 (P487): Schnellpluendern an den Truhen-Haken vorbei
        FlushChestDirty();
        FlushNpcLoot();
        NpcDropsPulse();   // u156 (P161)
        if (!Projectiles.empty() && CurrentMs >= ProjectilesCheckMs) {   // u157 (P162): ohne Abschied aus der Welt (Laden, Fehler): nach 60 s vergessen
            ProjectilesCheckMs = CurrentMs + 2000;
            zCWorld* w = ogame->GetGameWorld();
            for (auto i = Projectiles.begin(); i != Projectiles.end();) {
                if (i->first->GetHomeWorld() != w || CurrentMs > i->second + 60000) {
                    i->first->Release();
                    i = Projectiles.erase(i);
                }
                else
                    ++i;
            }
        }
        if (!PendingGone.empty() && CurrentMs >= PendingGoneCheckMs && !IsLoadingLevel) {   // u70: verspaetete Entfernungen
            PendingGoneCheckMs = CurrentMs + 2000;
            for (size_t i = PendingGone.size(); i-- > 0;) {
                const CoopPendingGone& g = PendingGone[i];
                oCItem* it = FindLooseItem(g.inst, g.pos, 200.f);
                if (it) {
                    RemoveWorldItem(it);
                    WorldSyncLog("%s nahm %s bei %s - hier nachtraeglich entfernt (%lld s nach der Meldung)", g.by.c_str(), g.inst.c_str(),
                        CoopPosKey(g.pos).c_str(), (CurrentMs - g.sinceMs) / 1000);
                }
                if (it || CurrentMs > g.sinceMs + 120000)
                    PendingGone.erase(PendingGone.begin() + i);
            }
        }
        if (ClientThread && !WorldRequestSent && CurrentMs > WorldLoadedMs + 3000) {
            json j;
            WorldSyncSend(j, SYNC_WORLD_REQUEST);
            WorldRequestSent = true;
            WorldSyncLog("Weltbestand beim Host angefragt (%s)", CoopWorldName().c_str());
            CoopResyncRequest("nach dem Laden bzw. Verbinden");   // v39: Lage, HP, Ausruestung aller Figuren/NPCs neu
        }
        if (ServerThread && WorldBulkAtMs && CurrentMs >= WorldBulkAtMs) {
            WorldBulkAtMs = 0;
            SendWorldBulk();
        }
    }

    // --- Hooks ----------------------------------------------------------------------------------

    void __fastcall oCMobContainer_Open_Coop(oCMobContainer* _this, void* vtable, oCNpc* npc);
    CInvoke<void(__thiscall*)(oCMobContainer*, oCNpc*)> Ivk_oCMobContainer_Open_Coop(CoopAddr::oCMobContainer_Open, &oCMobContainer_Open_Coop, COOP_IVK(World));
    void __fastcall oCMobContainer_Open_Coop(oCMobContainer* _this, void* vtable, oCNpc* npc) {
        const bool warOffen = _this && _this->items;
        Ivk_oCMobContainer_Open_Coop(_this, npc);
        if (_this && _this != CoopTruheObj && !warOffen && _this->items && npc && npc == player && WorldSyncAktiv())   // u97
            ChestOpenedLocal(_this);
    }

    bool CoopTruheCloseVerhindern(oCMobContainer* m, oCNpc* npc, const void* ret);   // u270 (P335): CoopTruhe.cpp
    void __fastcall oCMobContainer_Close_Coop(oCMobContainer* _this, void* vtable, oCNpc* npc);
    CInvoke<void(__thiscall*)(oCMobContainer*, oCNpc*)> Ivk_oCMobContainer_Close_Coop(CoopAddr::oCMobContainer_Close, &oCMobContainer_Close_Coop, COOP_IVK(World));
    void __fastcall oCMobContainer_Close_Coop(oCMobContainer* _this, void* vtable, oCNpc* npc) {
        if (CoopTruheCloseVerhindern(_this, npc, _ReturnAddress()))   // u270 (P335): Coop-Truhe bleibt beim Rechtsklick offen
            return;
        Ivk_oCMobContainer_Close_Coop(_this, npc);
        if (_this && _this != CoopTruheObj && npc && npc == player)   // u97: die Coop-Truhe gleicht CoopTruhe.cpp ab
            ChestClosedLocal(_this);
    }

    // v14: Beim Aufheben entfernt die Engine den Gegenstand NICHT mit RemoveVob, sondern schaltet ihn mit
    // oCWorld::DisableVob ab (vtable +70h; DoTakeVob 0x006A0DB2, PutInInv 0x006A5135; keine direkten
    // Aufrufer). Den Eingang (0x006D7250) hat schon der D3D11-Renderer (g1_avx2.dll, E9-Sprung) - darum
    // nicht dort einhaken, sondern den vtable-Platz umbiegen und an den bisherigen Inhalt weiterreichen.
    typedef void(__thiscall* CoopDisableVobFn)(oCWorld*, zCVob*);
    static CoopDisableVobFn CoopOrigDisableVob = NULL;

    static void __fastcall CoopDisableVobHook(oCWorld* world, void* edx, zCVob* vob) {
        CoopWorldSyncItemLeavesWorld(vob, _ReturnAddress(), "DisableVob");
        CoopOrigDisableVob(world, vob);
    }

    static void CoopInstallDisableVobHook() {
        static bool done = false;
        if (done)
            return;
        done = true;
        DWORD* const vtable = (DWORD*)CoopAddr::vt_oCWorld();   // oCWorld-vtable (G1 0x007DE8CC), Platz 0 = _GetClassDef
        DWORD* const slot = vtable + CoopAddr::vtslot_oCWorld_DisableVob / 4;   // u2: G1 +0x70, G2/G2A +0x74 (SDK)
        if (!IsReadableMemory(vtable, CoopAddr::vtslot_oCWorld_DisableVob + 4) || vtable[0] != CoopAddr::oCWorld_GetClassDef) {
            OthelloCompatLog("Welt-Sync: oCWorld-vtable nicht erkannt (%08X) - DisableVob nicht eingehakt", IsReadableMemory(vtable, 4) ? vtable[0] : 0);
            return;
        }
        const DWORD before = *slot;
        DWORD old = 0;
        if (!VirtualProtect(slot, 4, PAGE_READWRITE, &old)) {
            OthelloCompatLog("Welt-Sync: VirtualProtect fuer DisableVob-Platz fehlgeschlagen (%lu)", GetLastError());
            return;
        }
        CoopOrigDisableVob = (CoopDisableVobFn)before;
        *slot = (DWORD)&CoopDisableVobHook;
        VirtualProtect(slot, 4, old, &old);
        char mod[96];
        CoopModuleOf((const void*)before, mod, sizeof(mod));
        // u13: Platz aus der Engine-Tabelle (bis u12 stand hier fest die G1-Stelle 007DE93C; G2A 0083E1E8)
        OthelloCompatLog("Welt-Sync: oCWorld::DisableVob (vtable-Platz %08X) eingehakt, bisher %08X (%s)", (unsigned)(DWORD)slot, before, mod);
    }

    // v14: Gegenstand kommt ins Inventar (Quickloot ruft das direkt, die Engine ueber die vtable ->
    // zUnionUtils -> Original).
    oCItem* __fastcall oCNpcInventory_Insert_Coop(oCNpcInventory* _this, void* vtable, oCItem* item);
    CInvoke<oCItem*(__thiscall*)(oCNpcInventory*, oCItem*)> Ivk_oCNpcInventory_Insert_Coop(CoopAddr::oCNpcInventory_Insert, &oCNpcInventory_Insert_Coop, COOP_IVK(World));
    oCItem* __fastcall oCNpcInventory_Insert_Coop(oCNpcInventory* _this, void* vtable, oCItem* item) {
        if (_this && item)
            ItemIntoInventory(_this->owner, item, "Inventar-Insert", _ReturnAddress(), true);
        return Ivk_oCNpcInventory_Insert_Coop(_this, item);
    }

    // Zweite Stelle (normales Aufheben: DoTakeVob -> RemoveVob -> PutInInv), falls Insert nicht erreicht wird.
    oCItem* __fastcall oCNpc_PutInInv_Coop(oCNpc* _this, void* vtable, oCItem* item);
    CInvoke<oCItem*(__thiscall*)(oCNpc*, oCItem*)> Ivk_oCNpc_PutInInv_Coop(CoopAddr::oCNpc_PutInInv, &oCNpc_PutInInv_Coop, COOP_IVK(World));
    oCItem* __fastcall oCNpc_PutInInv_Coop(oCNpc* _this, void* vtable, oCItem* item) {
        const void* ret = _ReturnAddress();
        oCItem* r = Ivk_oCNpc_PutInInv_Coop(_this, item);
        if (_this && item && RecentWorldRemovals.count(item))   // nur Zeigervergleich, die Liste haelt eine Referenz
            ItemIntoInventory(_this, item, "PutInInv", ret, false);
        return r;
    }

    // Truhen ohne Fenster (Quickloot): Inhalt vor der Aenderung merken, gemeldet wird im naechsten Frame.
    void __fastcall oCMobContainer_Insert_Coop(oCMobContainer* _this, void* vtable, oCItem* item);
    CInvoke<void(__thiscall*)(oCMobContainer*, oCItem*)> Ivk_oCMobContainer_Insert_Coop(CoopAddr::oCMobContainer_Insert, &oCMobContainer_Insert_Coop, COOP_IVK(World));
    void __fastcall oCMobContainer_Insert_Coop(oCMobContainer* _this, void* vtable, oCItem* item) {
        if (_this && _this == CoopTruheObj) {   // u97
            Ivk_oCMobContainer_Insert_Coop(_this, item);
            return;
        }
        ChestChangeBegin(_this);
        Ivk_oCMobContainer_Insert_Coop(_this, item);
        ChestChangeEnd();
    }

    void __fastcall oCMobContainer_Remove_Coop(oCMobContainer* _this, void* vtable, oCItem* item);
    CInvoke<void(__thiscall*)(oCMobContainer*, oCItem*)> Ivk_oCMobContainer_Remove_Coop(CoopAddr::oCMobContainer_Remove, &oCMobContainer_Remove_Coop, COOP_IVK(World));
    void __fastcall oCMobContainer_Remove_Coop(oCMobContainer* _this, void* vtable, oCItem* item) {
        if (_this && _this == CoopTruheObj) {   // u97
            Ivk_oCMobContainer_Remove_Coop(_this, item);
            return;
        }
        ChestChangeBegin(_this);
        Ivk_oCMobContainer_Remove_Coop(_this, item);
        ChestChangeEnd();
    }

    oCItem* __fastcall oCMobContainer_RemoveN_Coop(oCMobContainer* _this, void* vtable, oCItem* item, int n);
    CInvoke<oCItem*(__thiscall*)(oCMobContainer*, oCItem*, int)> Ivk_oCMobContainer_RemoveN_Coop(CoopAddr::oCMobContainer_RemoveN, &oCMobContainer_RemoveN_Coop, COOP_IVK(World));
    oCItem* __fastcall oCMobContainer_RemoveN_Coop(oCMobContainer* _this, void* vtable, oCItem* item, int n) {
        if (_this && _this == CoopTruheObj)   // u97
            return Ivk_oCMobContainer_RemoveN_Coop(_this, item, n);
        ChestChangeBegin(_this);
        oCItem* r = Ivk_oCMobContainer_RemoveN_Coop(_this, item, n);
        ChestChangeEnd();
        return r;
    }

    // v15: Aus dem Inventar eines toten/bewusstlosen NPCs genommen (Pluender-Fenster: oCNpcContainer::Remove
    // 0x0066B310 -> RemoveFromInv -> vtable +34h; Quickloot: RemoveFromInv). Nur der aeussere Aufruf zaehlt.
    oCItem* __fastcall oCNpcInventory_RemoveN_Coop(oCNpcInventory* _this, void* vtable, oCItem* item, int n);
    CInvoke<oCItem*(__thiscall*)(oCNpcInventory*, oCItem*, int)> Ivk_oCNpcInventory_RemoveN_Coop(CoopAddr::oCNpcInventory_RemoveN, &oCNpcInventory_RemoveN_Coop, COOP_IVK(World));
    oCItem* __fastcall oCNpcInventory_RemoveN_Coop(oCNpcInventory* _this, void* vtable, oCItem* item, int n) {
        oCNpc* owner = NULL;
        const bool rec = NpcInvHookDepth == 0 && item && n > 0 && NpcLootRelevant(_this, owner);
        const std::string inst = rec ? CoopItemInst(item) : std::string();
        NpcInvHookDepth++;
        oCItem* r = Ivk_oCNpcInventory_RemoveN_Coop(_this, item, n);
        NpcInvHookDepth--;
        if (rec && r)
            NpcLootRecord(owner, inst, n);
        return r;
    }

    void __fastcall oCNpcInventory_Remove_Coop(oCNpcInventory* _this, void* vtable, oCItem* item);
    CInvoke<void(__thiscall*)(oCNpcInventory*, oCItem*)> Ivk_oCNpcInventory_Remove_Coop(CoopAddr::oCNpcInventory_Remove, &oCNpcInventory_Remove_Coop, COOP_IVK(World));
    void __fastcall oCNpcInventory_Remove_Coop(oCNpcInventory* _this, void* vtable, oCItem* item) {
        oCNpc* owner = NULL;
        const bool rec = NpcInvHookDepth == 0 && item && NpcLootRelevant(_this, owner);
        const std::string inst = rec ? CoopItemInst(item) : std::string();
        const int n = rec ? CoopItemAmount(item) : 0;
        NpcInvHookDepth++;
        Ivk_oCNpcInventory_Remove_Coop(_this, item);
        NpcInvHookDepth--;
        if (rec)
            NpcLootRecord(owner, inst, n);
    }

    // u308 (P487): Schnellpluendern einer Leiche in New Balance - die Gegenstaende entstehen beim Helden neu, danach leert ClearInventory das
    // Inventar am Stueck, ohne Remove zu rufen. Gezaehlt wird wie oben nur, was im selben Bild beim eigenen Helden ankam (FlushNpcLoot)
    void __fastcall oCNpcInventory_ClearInventory_Coop(oCNpcInventory* _this, void* vtable);
    CInvoke<void(__thiscall*)(oCNpcInventory*)> Ivk_oCNpcInventory_ClearInventory_Coop(CoopAddr::oCNpcInventory_ClearInventory, &oCNpcInventory_ClearInventory_Coop, COOP_IVK(World));
    void __fastcall oCNpcInventory_ClearInventory_Coop(oCNpcInventory* _this, void* vtable) {
        oCNpc* owner = NULL;
        CoopBestand weg;
        if (NpcInvHookDepth == 0 && NpcLootRelevant(_this, owner))
            weg = NpcInvBestand(_this);
        NpcInvHookDepth++;
        Ivk_oCNpcInventory_ClearInventory_Coop(_this);
        NpcInvHookDepth--;
        for (auto const& kv : weg)
            NpcLootRecord(owner, kv.first, kv.second);
    }

    // u13 (E6b, Gothic 2): Teilmenge aus dem Pluender-Fenster. G2A oCItemContainer::Remove(item, n) (0x007094E0): ist der Stapel
    // groesser als n, setzt sie nur item->amount herab (0x00709524) und legt fuer den Spieler einen neuen Gegenstand an - ohne
    // oCNpcContainer::Remove -> RemoveFromInv -> oCNpcInventory::Remove, die Haken oben sehen das nicht (ganze Stapel schon:
    // 0x0070BAE3 RemoveFromInv). G2 nimmt beim Pluendern je Tastendruck eines - Gold und Pfeile gingen so verloren.
    // Nur fuer das Fenster einer Leiche bzw. eines Bewusstlosen (vtable oCNpcContainer). G1: Adresse 0, kein Haken.
    oCItem* __fastcall oCItemContainer_RemoveN_Coop(oCItemContainer* _this, void* vtable, oCItem* item, int n);
    CInvoke<oCItem*(__thiscall*)(oCItemContainer*, oCItem*, int)> Ivk_oCItemContainer_RemoveN_Coop(CoopAddr::oCItemContainer_RemoveN,
        &oCItemContainer_RemoveN_Coop, CoopAddr::oCItemContainer_RemoveN ? COOP_IVK(World) : IVK_DISABLED);
    oCItem* __fastcall oCItemContainer_RemoveN_Coop(oCItemContainer* _this, void* vtable, oCItem* item, int n) {
        oCNpc* owner = NULL;
        bool rec = false;
        if (NpcInvHookDepth == 0 && _this && item && n > 0 && item->amount > n && *(DWORD*)_this == (DWORD)vftable_oCNpcContainer::GetAddress()) {
            owner = ((oCNpcContainer*)_this)->owner;
            oCNpcInventory* inv = owner ? &owner->inventory2 : NULL;
            oCNpc* o2 = NULL;
            rec = inv && NpcLootRelevant(inv, o2) && o2 == owner;
        }
        const std::string inst = rec ? CoopItemInst(item) : std::string();
        NpcInvHookDepth++;
        oCItem* r = Ivk_oCItemContainer_RemoveN_Coop(_this, item, n);
        NpcInvHookDepth--;
        if (rec && r)
            NpcLootRecord(owner, inst, n);
        return r;
    }

    // Truhe, die ein anderer Spieler gerade offen hat: nicht benutzbar.
    int __fastcall oCMobLockable_CanInteractWith_Coop(oCMobLockable* _this, void* vtable, oCNpc* npc);
    CInvoke<int(__thiscall*)(oCMobLockable*, oCNpc*)> Ivk_oCMobLockable_CanInteractWith_Coop(CoopAddr::oCMobLockable_CanInteractWith, &oCMobLockable_CanInteractWith_Coop,
        COOP_IVK(World));
    int __fastcall oCMobLockable_CanInteractWith_Coop(oCMobLockable* _this, void* vtable, oCNpc* npc) {
        if (npc && npc == player && !ChestLocks.empty() && WorldSyncAktiv()) {
            oCMobContainer* c = zDYNAMIC_CAST<oCMobContainer>(_this);
            if (c && !ChestOpenSnapshot.count(c)) {
                auto f = ChestLocks.find(CoopPosKey(c->GetPositionWorld()));
                if (f != ChestLocks.end()) {
                    if (CurrentMs > f->second.since + 300000) {
                        ChestLocks.erase(f);   // Sperre veraltet (5 min)
                    }
                    else {
                        if (CurrentMs > ChestBusyMsgMs + 3000) {
                            ChestBusyMsgMs = CurrentMs;
                            ChatLog(string::Combine(CoopTr("Diese Truhe benutzt gerade %s.", "%s is using this chest."), string(f->second.owner.c_str())));
                        }
                        return FALSE;
                    }
                }
            }
        }
        return Ivk_oCMobLockable_CanInteractWith_Coop(_this, npc);
    }

    // u137 (P134): Mechanismus benutzt. Der eigene Held immer; NPCs des Hosts nur mit Ausloeser - Tueren benutzen sie je PC fuer sich, ein Hebel aendert die
    // Welt. NPCs beim Client sind Abbilder.
    static void MobEndStateChange(oCMobInter* m, oCNpc* npc, int from, int to) {
        if (!m || !npc || from == to || !MobSyncBase() || !MobSyncRelevant(m))
            return;
        // u291 (P386, Nutzer 18.11.: "Tueren sind nicht synchronisiert immer noch scheinbar, in Archolos vor allem"): Tueren, die NPCs des Hosts benutzen, gehen auch an die Clients
        // (dort sind NPCs Abbilder und oeffnen nie eine Tuer). Hoechstens 10 je Sekunde, nur mit Mitspieler in dieser Welt; den Rest gleicht MobDoorSyncPulse alle 30 s ab.
        if (npc != player && ServerThread && !PlayerNpcs.empty() && !PlayerNpcs.count(npc) && zDYNAMIC_CAST<oCMobDoor>(m) && m->triggerTarget.IsEmpty()) {
            static long long windowMs = 0;
            static int inWindow = 0, doorSent = 0, doorDropped = 0;
            if (CurrentMs - windowMs >= 1000) {
                windowMs = CurrentMs;
                inWindow = 0;
            }
            if (inWindow < 10) {
                inWindow++;
                MobSendUse(m, from, to, doorSent < 15);
                doorSent++;
                MobNoteChanged(m, to);
            }
            else if (doorDropped++ < 5)
                WorldSyncLog("NPC-Tuer %s bei %s: zu viele je Sekunde, gleicht der Tueren-Abgleich aus", m->GetObjectName().ToChar(), CoopPosKey(m->GetPositionWorld()).c_str());
            return;
        }
        // u296 (P406, Nutzer 21.11.: "Tueren sind vielleicht auch nicht synchronisiert"): Tuer-Benutzungen von Held und Host-NPCs (P386) kommen an;
        // offen war nur, was ein vom Client gefuehrter NPC tut (seit P390 auch ausserhalb des Kampfs: Raum raeumen, Wecken, Dieb) - das gab es nur
        // auf seinem PC. Der Client meldet solche Tueren jetzt wie den eigenen Helden
        if (npc != player && ClientThread && !ServerThread && !PlayerNpcs.count(npc) && CoopLeadIsMine(npc) && zDYNAMIC_CAST<oCMobDoor>(m) &&
            m->triggerTarget.IsEmpty()) {
            MobSendUse(m, from, to);
            MobNoteChanged(m, to);
            return;
        }
        if (npc == player || (ServerThread && !PlayerNpcs.count(npc) && !m->triggerTarget.IsEmpty())) {
            if (npc != player || !MobBusyTake(m, to))   // u145 (P146)
                MobSendUse(m, from, to);
            MobNoteChanged(m, to);
        }
    }

    void __fastcall oCMobInter_OnEndStateChange_Coop(oCMobInter* _this, void* vtable, oCNpc* npc, int from, int to);
    CInvoke<void(__thiscall*)(oCMobInter*, oCNpc*, int, int)> Ivk_oCMobInter_OnEndStateChange_Coop(CoopAddr::oCMobInter_OnEndStateChange, &oCMobInter_OnEndStateChange_Coop,
        COOP_IVK(World));
    void __fastcall oCMobInter_OnEndStateChange_Coop(oCMobInter* _this, void* vtable, oCNpc* npc, int from, int to) {
        Ivk_oCMobInter_OnEndStateChange_Coop(_this, npc, from, to);
        MobEndStateChange(_this, npc, from, to);
    }

    // u143 (P144): Tueren kamen oben nie an. oCMobLockable::OnEndStateChange (G2A 0x00724330, G1 0x00682600) hat den Rumpf von oCMobInter::OnEndStateChange im
    // Maschinencode eingebaut, statt ihn aufzurufen; u137 nahm das Gegenteil an. Testlauf u141: neunmal "benutzen DOOR_FRONT", keine Zeile "Mechanismus"
    void __fastcall oCMobLockable_OnEndStateChange_Coop(oCMobLockable* _this, void* vtable, oCNpc* npc, int from, int to);
    CInvoke<void(__thiscall*)(oCMobLockable*, oCNpc*, int, int)> Ivk_oCMobLockable_OnEndStateChange_Coop(CoopAddr::oCMobLockable_OnEndStateChange, &oCMobLockable_OnEndStateChange_Coop,
        COOP_IVK(World));
    void __fastcall oCMobLockable_OnEndStateChange_Coop(oCMobLockable* _this, void* vtable, oCNpc* npc, int from, int to) {
        Ivk_oCMobLockable_OnEndStateChange_Coop(_this, npc, from, to);
        MobEndStateChange(_this, npc, from, to);
    }

    // u148 (P151, Testlauf b116, Othello, Weltprozess von Host und Client, erstes Bild nach OLDMINE -> WORLD: "C0000005 bei GothicMod.exe+0x9C9B9 (Lesen von 0x00000068)" in zCAICamera::AI_Normal, camVob = NULL): Der Fall
    // aus P143, aber WpGhost (CoopWorldProcess.cpp) sah nichts, denn zCAICamera::GetCurrent hatte ihren Vob; es rechnet also eine andere Kamera-KI. Darum am Eingang von DoAI: ohne Vob dieses Bild auslassen. Die Zeile
    // nennt die Zeiger, die Ursache ist weiter offen
    int CoopCamNoVobSkips = 0;   // Testlauf (CoopSelfTest.cpp)

    void __fastcall zCAICamera_DoAI_Coop(zCAICamera* _this, void* vtable, zCVob* vob, int& deleted);
    CInvoke<void(__thiscall*)(zCAICamera*, zCVob*, int&)> Ivk_zCAICamera_DoAI_Coop(CoopAddr::zCAICamera_DoAI, &zCAICamera_DoAI_Coop, COOP_IVK(World));
    void __fastcall zCAICamera_DoAI_Coop(zCAICamera* _this, void* vtable, zCVob* vob, int& deleted) {
        if (_this->camVob) {
            Ivk_zCAICamera_DoAI_Coop(_this, vob, deleted);
            return;
        }
        if (CoopCamNoVobSkips++ < 5)
            OthelloCompatLog("[%lld s, %s] Absturzschutz: Kamera-KI %p ohne Kamera-Vob, Bild ausgelassen (Zaehler %d, ihr Vob %p, aktuelle KI %p; oCGame: KI %p, Vob %p)", DiagSeconds(), DiagRole(), (void*)_this, _this->refCtr, (void*)vob,
                (void*)zCAICamera::GetCurrent(), ogame ? (void*)ogame->GetCameraAI() : NULL, ogame ? (void*)ogame->GetCameraVob() : NULL);
    }

    // u146 (P147): Vor dem Original pruefen, denn danach ist der Ausloeser womoeglich verbraucht
    void __fastcall zCTrigger_OnTouch_Coop(zCTrigger* _this, void* vtable, zCVob* other);
    CInvoke<void(__thiscall*)(zCTrigger*, zCVob*)> Ivk_zCTrigger_OnTouch_Coop(CoopAddr::zCTrigger_OnTouch, &zCTrigger_OnTouch_Coop, COOP_IVK(World));
    void __fastcall zCTrigger_OnTouch_Coop(zCTrigger* _this, void* vtable, zCVob* other) {
        bool send = false;
        const char* wie = "Geschoss";
        if (other && _this->filterFlags.reactToOnTouch && player && MobSyncBase() && HitTriggerRelevant(_this)) {
            if (zCVob* shooter = HitTriggerShooter(other)) {
                oCNpc* npc = zDYNAMIC_CAST<oCNpc>(shooter);
                send = npc && (npc == player || (ServerThread && !PlayerNpcs.count(npc))) && !_this->IsOnTimer() && _this->CanBeActivatedNow(other);
            }
            else if (oCNpc* npc = zDYNAMIC_CAST<oCNpc>(other)) {   // u158 (P163): Held oder NPC betritt den Ausloeser
                if (npc != player && (PlayerNpcs.count(npc) || (!ServerThread && !CoopClientAlone()))) {
                    CoopTouchSkips++;   // Figur bzw. Abbild: das meldet der PC des Helden bzw. der Host
                    static CoopDiagBudget budget = { 0, 0 };
                    if (CoopDiagAllow(budget, 20))
                        WorldSyncLog("Ausloeser %s: von %s %s betreten - hier nicht, das meldet %s", _this->GetObjectName().ToChar(),
                            PlayerNpcs.count(npc) ? "der Figur" : "dem Abbild", npc->GetObjectName().ToChar(), PlayerNpcs.count(npc) ? "sein PC" : "der Host");
                    return;
                }
                send = (npc == player || ServerThread) && !_this->IsOnTimer() && _this->CanBeActivatedNow(other);
                wie = npc == player ? "vom Helden betreten" : "von einem NPC betreten";
            }
        }
        Ivk_zCTrigger_OnTouch_Coop(_this, other);
        if (send) {
            HitTriggerSend(_this, wie);
            if (strcmp(wie, "Geschoss"))
                CoopTouchSent++;
        }
    }

    // u167 (P174): Mover beruehrt - Zustand vorher und nachher, ausgeloest hat er, wenn er sich danach unterscheidet
    void __fastcall zCMover_OnTouch_Coop(zCMover* _this, void* vtable, zCVob* other);
    CInvoke<void(__thiscall*)(zCMover*, zCVob*)> Ivk_zCMover_OnTouch_Coop(CoopAddr::zCMover_OnTouch, &zCMover_OnTouch_Coop, COOP_IVK(World));
    void __fastcall zCMover_OnTouch_Coop(zCMover* _this, void* vtable, zCVob* other) {
        oCNpc* npc = other ? zDYNAMIC_CAST<oCNpc>(other) : NULL;
        if (!npc || !player || !MobSyncBase() || !_this->filterFlags.reactToOnTouch) {
            Ivk_zCMover_OnTouch_Coop(_this, other);
            return;
        }
        const bool rest = MoverResting(_this);
        if (npc != player && (PlayerNpcs.count(npc) || (!ServerThread && !CoopClientAlone()))) {
            if (!rest) {   // laeuft schon: nur Blocker-Logik, die loest nichts aus
                Ivk_zCMover_OnTouch_Coop(_this, other);
                return;
            }
            CoopTouchSkips++;
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 20))
                WorldSyncLog("Mover %s: von %s %s beruehrt - hier nicht, das meldet %s", _this->GetObjectName().ToChar(),
                    PlayerNpcs.count(npc) ? "der Figur" : "dem Abbild", npc->GetObjectName().ToChar(), PlayerNpcs.count(npc) ? "sein PC" : "der Host");
            return;
        }
        const MoverSnap before = MoverSnapOf(_this);
        Ivk_zCMover_OnTouch_Coop(_this, other);
        if (!rest || !(npc == player || ServerThread) || MoverSnapSame(before, MoverSnapOf(_this)))
            return;
        json j;
        j["k"] = CoopPosJson(_this->GetPositionWorld());
        j["mov"] = _this->GetObjectName().ToChar();
        j["st"] = (int)_this->moverState;
        j["lk"] = _this->moverLocked ? 1 : 0;
        if (ServerThread)
            j["by"] = MyselfId.ToChar();
        WorldSyncSend(j, SYNC_MOB_STATE);
        CoopMoverTouchSent++;
        WorldSyncLog("Mover %s bei %s: %s beruehrt, Zustand %d -> %d - an den Partner", _this->GetObjectName().ToChar(),
            CoopPosKey(_this->GetPositionWorld()).c_str(), npc == player ? "vom Helden" : "von einem NPC", before.st, (int)_this->moverState);
    }

    static bool MobChainNow(zCVob* instigator) {
        return !instigator && MobChainUntilMs && GetCurrentMs() < MobChainUntilMs;
    }

    zCPar_Symbol* CoopNbAusgangVor(oCTriggerScript* ts);   // u303 (NB43)
    void CoopNbAusgangNach(zCPar_Symbol* merker);

    // Skript in der Kette beim Partner: nur weiterreichen (zCTrigger::TriggerTarget), nicht ausfuehren
    void __fastcall oCTriggerScript_TriggerTarget_Coop(oCTriggerScript* _this, void* vtable, zCVob* instigator);
    CInvoke<void(__thiscall*)(oCTriggerScript*, zCVob*)> Ivk_oCTriggerScript_TriggerTarget_Coop(CoopAddr::oCTriggerScript_TriggerTarget, &oCTriggerScript_TriggerTarget_Coop,
        COOP_IVK(World));
    void __fastcall oCTriggerScript_TriggerTarget_Coop(oCTriggerScript* _this, void* vtable, zCVob* instigator) {
        if (MobChainNow(instigator)) {
            CoopMobSkipScripts++;
            WorldSyncLog("Mechanismus: Skript %s (%s) laeuft nur beim Benutzer", _this->scriptFunc.ToChar(), _this->GetObjectName().ToChar());
            _this->zCTrigger::TriggerTarget(instigator);
            return;
        }
        // u303 (NB43, P447): Ausgang einer Arena von New Balance, solange der Mitspieler darin kaempft (Mods\ModNewBalanceFern.cpp)
        struct Ausgang {
            zCPar_Symbol* merker;
            Ausgang(oCTriggerScript* ts) : merker(CoopNbAusgangVor(ts)) {}
            ~Ausgang() { CoopNbAusgangNach(merker); }
        } ausgang(_this);
        Ivk_oCTriggerScript_TriggerTarget_Coop(_this, instigator);
    }

    void __fastcall zCCSCamera_OnTrigger_Coop(zCCSCamera* _this, void* vtable, zCVob* other, zCVob* instigator);
    CInvoke<void(__thiscall*)(zCCSCamera*, zCVob*, zCVob*)> Ivk_zCCSCamera_OnTrigger_Coop(CoopAddr::zCCSCamera_OnTrigger, &zCCSCamera_OnTrigger_Coop, COOP_IVK(World));
    // u219: ausgeloeste Kamerafahrten, nach Namen (die Vobs gehen mit der Welt - kein Zeiger ueber einen Weltwechsel)
    static std::set<std::string> CoopCamNamen;

    void __fastcall zCCSCamera_OnTrigger_Coop(zCCSCamera* _this, void* vtable, zCVob* other, zCVob* instigator) {
        if (MobChainNow(instigator)) {
            CoopMobSkipCams++;
            WorldSyncLog("Mechanismus: Kamerafahrt %s nur beim Benutzer", _this->GetObjectName().ToChar());
            return;
        }
        Ivk_zCCSCamera_OnTrigger_Coop(_this, other, instigator);
        if (_this && !_this->GetObjectName().IsEmpty())
            CoopCamNamen.insert(_this->GetObjectName().ToChar());
    }

    // u219 (Aufnahme Archolos 08.11.: die Schlussszene des Prologs laeuft ueber die Kamerafahrten SHIP_FINAL_01 bis 08, ausgeloest auf
    // beiden PCs; dazwischen sprachen beide Testinstanzen den Kapitaen an, liefen und speicherten - die Szene kam nie zu Ende): laeuft gerade eine
    // Kamerafahrt (zCCSCamera::started)? Wie das Spiel selbst, das in einer Kamerafahrt nicht speichert (u138). die Testinstanz schaut dann zu
    // (BotInSequence). Hoechstens alle 250 ms neu nachgesehen
    bool CoopKamerafahrtLaeuft(std::string* name) {
        static long long naechste = 0;
        static bool laeuft = false;
        static std::string welche;
        const long long jetzt = GetCurrentMs();
        if (jetzt >= naechste) {
            naechste = jetzt + 250;
            laeuft = false;
            welche.clear();
            zCWorld* w = ogame ? ogame->GetGameWorld() : NULL;
            for (auto it = CoopCamNamen.begin(); w && it != CoopCamNamen.end();) {
                zCCSCamera* c = zDYNAMIC_CAST<zCCSCamera>(w->SearchVobByName(zSTRING(it->c_str())));
                if (!c) {   // nicht in dieser Welt (mehr)
                    it = CoopCamNamen.erase(it);
                    continue;
                }
                if (c->started && !laeuft) {
                    laeuft = true;
                    welche = *it;
                }
                ++it;
            }
        }
        if (name)
            *name = welche;
        return laeuft;
    }

    void __fastcall zCCSCamera_OnUntrigger_Coop(zCCSCamera* _this, void* vtable, zCVob* other, zCVob* instigator);
    CInvoke<void(__thiscall*)(zCCSCamera*, zCVob*, zCVob*)> Ivk_zCCSCamera_OnUntrigger_Coop(CoopAddr::zCCSCamera_OnUntrigger, &zCCSCamera_OnUntrigger_Coop, COOP_IVK(World));
    void __fastcall zCCSCamera_OnUntrigger_Coop(zCCSCamera* _this, void* vtable, zCVob* other, zCVob* instigator) {
        if (MobChainNow(instigator)) {
            CoopMobSkipCams++;
            return;
        }
        Ivk_zCCSCamera_OnUntrigger_Coop(_this, other, instigator);
    }

    // u138 (P136): Absturz nach dem Laden - vom Test-Fenster (G2, u136 + b59, 31.10. 00:32): Der Weltprozess lud Slot 6 und stuerzte im ersten Bild ab, C0000005 bei
    // Gothic2.exe+0xD65D8 (zCKBSpline::Interpolate0, Lesen von 0xFFFFFFF8) aus zCCSCamera::OnTick. Slot 6 entstand 6 s, nachdem der Host den Portalring eingesetzt hatte: mitten in der Kamerafahrt.
    // zCCSCamera::Unarchive (G2A 0x004BFBC0, G1 0x004B6930) liest aus einem Spielstand "started", die Kurven posSpl/targetSpl entstehen aber nur in EV_Play; OnTick rechnet dann mit der leeren
    // Kurve. Das Spiel selbst speichert in einer Kamerafahrt nicht, gemeinsames Speichern und Auto-Sicherung schon - und so ein Slot stuerzt bei jedem Laden ab. Beim Lesen stoppen:
    // heilt auch vorhandene Spielstaende. Das Gleiche im Spielstand zu verhindern reichte nicht, die Slots gibt es schon.
    void __fastcall zCCSCamera_Unarchive_Coop(zCCSCamera* _this, void* vtable, zCArchiver& arc);
    CInvoke<void(__thiscall*)(zCCSCamera*, zCArchiver&)> Ivk_zCCSCamera_Unarchive_Coop(CoopAddr::zCCSCamera_Unarchive, &zCCSCamera_Unarchive_Coop, COOP_IVK(World));
    void __fastcall zCCSCamera_Unarchive_Coop(zCCSCamera* _this, void* vtable, zCArchiver& arc) {
        Ivk_zCCSCamera_Unarchive_Coop(_this, arc);
        if (_this && _this->started) {
            _this->started = FALSE;
            _this->paused = FALSE;
            _this->gotoTimeMode = FALSE;
            CoopCamStopped++;
            OthelloCompatLog("[%lld s, %s] Absturzschutz: Kamerafahrt %s stand im Spielstand als laufend - gestoppt (ohne ihre Kurve stuerzt sie im ersten Bild ab)", DiagSeconds(), DiagRole(),
                _this->GetObjectName().ToChar());
        }
    }

    // u156 (P161): aus der Hand in die Welt - aus DropAllInHand (K.o., Tod) und RemoveFromSlot mit Fallenlassen (Fackel beim
    // Waffeziehen, Animations-Ereignisse, belegter Slot); DropFromSlot( zSTRING const& ) springt hierher
    oCVob* __fastcall oCNpc_DropFromSlot_Coop(oCNpc* _this, void* vtable, TNpcSlot* slot);
    CInvoke<oCVob*(__thiscall*)(oCNpc*, TNpcSlot*)> Ivk_oCNpc_DropFromSlot_Coop(CoopAddr::oCNpc_DropFromSlot, &oCNpc_DropFromSlot_Coop, COOP_IVK(World));
    oCVob* __fastcall oCNpc_DropFromSlot_Coop(oCNpc* _this, void* vtable, TNpcSlot* slot) {
        oCVob* v = Ivk_oCNpc_DropFromSlot_Coop(_this, slot);
        CoopNpcDropNote(_this, v, "aus der Hand");
        return v;
    }

    // u279 (P355, Test Othello u273 16.11.: "Die Schuesse des Mitspielers sind nicht sichtbar, z. B. Bogen"): Geschosse gibt es nur auf dem
    // PC des Schuetzen (P162) - die Figur beim anderen spielte nur die Bogen-Animation, ein Pfeil flog nie. Jetzt meldet der Schuetze jeden
    // Schuss (eigener Held; beim Host auch seine NPCs - bei Clients schiessen deren Abbilder nicht) mit Geschoss, Start und Ziel, und der
    // andere PC laesst ein reines Bild-Objekt (zCVob mit dem Aussehen des Geschosses, ohne Kollision, Physik und Strahltest) diese Strecke
    // fliegen. Kein Gegenstand, kein Schaden - den Treffer meldet der Schuetze wie bisher
    static const float SCHUSS_TEMPO = 4000.0f;   // cm/s
    static const float SCHUSS_WEITE = 4000.0f;   // ohne Ziel: 40 m in Flugrichtung
    struct CoopSchaupfeil {
        zCVob* vob;
        zVEC3 von, nach;
        long long start;
        float dauer;   // ms
    };
    static std::vector<CoopSchaupfeil> CoopSchaupfeile;
    static int CoopSchuesseGesendet = 0, CoopSchuesseGezeigt = 0;

    static void CoopSchussSenden(oCItem* geschoss, zCVob* schuetze, zCVob* ziel) {
        if (!geschoss || !schuetze || !player || !(ServerThread || ClientThread) || IsCoopPaused || IsLoadingLevel)
            return;
        oCNpc* s = zDYNAMIC_CAST<oCNpc>(schuetze);
        if (!s || (s != player && !(ServerThread && !PlayerNpcs.count(s))))
            return;
        const zVEC3 start = geschoss->GetPositionWorld();
        // u293 (P393, Nutzer 19.11.: "Man sieht nicht die Pfeile vom Client"; Client-Log 1025 s und 1032 s: "Schuss von eigenem Helden
        // (ITAMARROW, 1 m)"): das Ziel, das die Engine dem Pfeil gab, lag 1 m vom Start (der Schuetze selbst bzw. zu nah) - beim Partner
        // flog der Schaupfeil 1 m in 25 ms. Ziel nur, wenn es weit genug weg und nicht der Schuetze ist, sonst Blickrichtung des Schuetzen.
        // u296 (P401, Nutzer 21.11.: "Pfeile vom Client fliegen schief beim Host"): Gothic legt den Pfeil quer in die Hand. oCAIArrow::SetupAIVob
        // (G2A 0x006A10E0) setzt die Lage der rechten Hand (GetTrafoModelNodeToWorld, PostRotateY(-90)); geflogen wird in Richtung dieser Lage.
        // Ohne gueltiges Ziel nahm GT geschoss->GetAtVectorWorld() - 90 Grad daneben. Jetzt die Richtung wie die Engine.
        zVEC3 ende;
        const bool zielOk = ziel && ziel != schuetze && (ziel->GetPositionWorld() - start).Length() >= 300.0f;
        if (zielOk)
            ende = ziel->GetPositionWorld();
        else {
            if (ziel) {
                static CoopDiagBudget zielLog = { 0, 0 };
                if (CoopDiagAllow(zielLog, 10))
                    OthelloCompatLog("[%lld s, %s] Schaupfeil: Ziel %s %.0f cm vom Start - Richtung der Hand genommen (P393, P401)", DiagSeconds(), DiagRole(),
                        ziel == schuetze ? "Schuetze selbst" : ziel->GetObjectName().ToChar(), (ziel->GetPositionWorld() - start).Length());
            }
            zMAT4 hand = s->GetTrafoModelNodeToWorld(zSTRING("ZS_RIGHTHAND"));
            hand.PostRotateY(-90.0f);
            zVEC3 flug = hand.GetAtVector();
            if (flug.Length() < 0.5f)
                flug = s->GetAtVectorWorld();
            flug.Normalize();
            ende = start + flug * SCHUSS_WEITE;
        }
        json j;
        j["type"] = SYNC_SCHUSS;
        j["id"] = MyselfId.ToChar();
        j["w"] = CoopWorldName();
        j["i"] = geschoss->GetInstanceName().ToChar();
        j["p"] = { start[0], start[1], start[2] };
        j["e"] = { ende[0], ende[1], ende[2] };
        ReadyToSendJsons.enqueue(j);
        CoopSchuesseGesendet++;
        static CoopDiagBudget sendLog = { 0, 0 };
        if (CoopDiagAllow(sendLog, 10))
            OthelloCompatLog("[%lld s, %s] Schaupfeil: Schuss von %s (%s, %.0f m) an den Partner (P355)", DiagSeconds(), DiagRole(),
                s == player ? "eigenem Helden" : s->GetObjectName().ToChar(), geschoss->GetInstanceName().ToChar(), (ende - start).Length() / 100.0f);
    }

    void CoopSchussEmpfangen(json& e, const std::string& id) {
        if (!ogame || !ogame->GetGameWorld() || !player || !parser || IsLoadingLevel)
            return;
        const std::string w = e.contains("w") && e["w"].is_string() ? e["w"].get<std::string>() : std::string();
        if (w != CoopWorldName() || !e.contains("i") || !e["i"].is_string() || !e.contains("p") || !e.contains("e") ||
            !e["p"].is_array() || !e["e"].is_array() || e["p"].size() != 3 || e["e"].size() != 3)
            return;
        const zVEC3 von(e["p"][0].get<float>(), e["p"][1].get<float>(), e["p"][2].get<float>());
        const zVEC3 nach(e["e"][0].get<float>(), e["e"][1].get<float>(), e["e"][2].get<float>());
        zVEC3 richtung = nach - von;
        const float weg = richtung.Length();
        if (weg < 50.0f || (von - player->GetPositionWorld()).Length() > 6000.0f || CoopSchaupfeile.size() >= 20)
            return;   // zu kurz, weiter als 60 m weg oder schon 20 in der Luft
        const int idx = parser->GetIndex(zSTRING(e["i"].get<std::string>().c_str()));
        if (idx < 0)
            return;
        oCItem* it = CreateCoopItem(idx);
        if (!it)
            return;
        // u294 (P396, Othello-Test u292: "Man sieht nicht die Pfeile vom Client"): oCItem::InitByScript setzt das Aussehen erst beim Einfuegen
        // in die Welt (spart Speicher im Inventar), GetVisual() war hier immer NULL - oCItem::CreateVisual (G1 0x006713F0, G2A 0x00711930)
        // setzt es aus dem Dateinamen
        it->CreateVisual();   // u294 (P396): ohne das blieb bild NULL
        zCVisual* bild = it->GetVisual();
        if (bild) {
            zCVob* v = new zCVob();
            v->SetVisual(bild);
            v->SetPhysicsEnabled(FALSE);
            v->collDetectionStatic = FALSE;
            v->collDetectionDynamic = FALSE;
            v->ignoredByTraceRay = TRUE;
            ogame->GetGameWorld()->AddVob(v);
            v->SetPositionWorld(von);
            richtung.Normalize();
            v->SetHeadingAtWorld(richtung);
            // u296 (P401): Netz liegt laengs der lokalen X-Achse, die Engine dreht nach dem Ausrichten um +90 (oCAIArrow::SetupAIVob mit Ziel)
            zMAT4 lage = v->trafoObjToWorld;
            lage.PostRotateY(90.0f);
            v->SetTrafoObjToWorld(lage);
            CoopSchaupfeil s;
            s.vob = v;
            s.von = von;
            s.nach = nach;
            s.start = CurrentMs;
            s.dauer = weg / SCHUSS_TEMPO * 1000.0f;
            CoopSchaupfeile.push_back(s);
            CoopSchuesseGezeigt++;
            static CoopDiagBudget zeigLog = { 0, 0 };
            if (CoopDiagAllow(zeigLog, 10))
                OthelloCompatLog("[%lld s, %s] Schaupfeil: Schuss von %s (%s, %.0f m) - fliegt %.0f ms (P355)", DiagSeconds(), DiagRole(),
                    id.c_str(), e["i"].get<std::string>().c_str(), weg / 100.0f, s.dauer);
        }
        else {
            static CoopDiagBudget ohneLog = { 0, 0 };   // u294 (P396)
            if (CoopDiagAllow(ohneLog, 5))
                OthelloCompatLog("[%lld s, %s] Schaupfeil: %s ohne Aussehen - nicht gezeigt (P396)", DiagSeconds(), DiagRole(),
                    e["i"].get<std::string>().c_str());
        }
        it->Release();
    }

    // je Bild: Schaupfeile weiter, am Ziel (oder ohne Welt, z. B. nach Laden/Weltwechsel) weg
    void CoopSchussPulse() {
        for (size_t i = 0; i < CoopSchaupfeile.size();) {
            CoopSchaupfeil& s = CoopSchaupfeile[i];
            const float t = s.dauer > 1.0f ? (float)(CurrentMs - s.start) / s.dauer : 1.0f;
            if (t >= 1.0f || !s.vob->GetHomeWorld()) {
                if (s.vob->GetHomeWorld())
                    s.vob->RemoveVobFromWorld();
                s.vob->Release();
                CoopSchaupfeile.erase(CoopSchaupfeile.begin() + i);
                continue;
            }
            s.vob->SetPositionWorld(s.von + (s.nach - s.von) * t);
            i++;
        }
    }

    // u281 (P361, Test Othello u278 17.11.: "Level-Up wird beim Mitspieler nicht angezeigt"): Othellos B_GiveXP zeigt "N STUFE ERREICHT!"
    // nur auf dem eigenen Bildschirm - vom Aufstieg des Partners sah man nichts. Jetzt meldet jeder den Aufstieg seines Helden, der Partner
    // zeigt "<Name> hat Stufe N erreicht!" oben in der Mitte und im Chat. Nach dem Laden (der eigene Held wird wiederhergestellt) 20 s keine
    // Meldung
    static int CoopStufeZuletzt = -1;
    static long long CoopStufeRuhigBis = 0;

    void CoopStufeNachLaden() {
        CoopStufeZuletzt = -1;
        CoopStufeRuhigBis = GetCurrentMs() + 20000;
    }

    void CoopStufePulse() {
        if (!player || IsLoadingLevel || CoopHeroSwapped() || !(ServerThread || ClientThread)) {
            CoopStufeZuletzt = -1;
            return;
        }
        const int lvl = player->level;
        if (CoopStufeZuletzt < 0 || lvl <= CoopStufeZuletzt || CurrentMs < CoopStufeRuhigBis) {
            CoopStufeZuletzt = lvl;
            return;
        }
        CoopStufeZuletzt = lvl;
        json j;
        j["type"] = SYNC_STUFE;
        j["id"] = MyselfId.ToChar();
        j["l"] = lvl;
        j["n"] = MyNickname.ToChar();
        ReadyToSendJsons.enqueue(j);
        OthelloCompatLog("[%lld s, %s] Stufe: eigener Held erreicht Stufe %d - an den Partner (P361)", DiagSeconds(), DiagRole(), lvl);
    }

    void CoopStufeEmpfangen(json& e, const std::string& id) {
        if (!player || !e.contains("l") || !e["l"].is_number_integer())
            return;
        const int lvl = e["l"].get<int>();
        const std::string wer = e.contains("n") && e["n"].is_string() && !e["n"].get<std::string>().empty() ? e["n"].get<std::string>() : id;
        char b[200];
        _snprintf(b, sizeof(b), CoopTr("%s hat Stufe %d erreicht!", "%s reached level %d!"), wer.c_str(), lvl);
        b[sizeof(b) - 1] = 0;
        zCOLOR farbe(197, 164, 71, 255);
        if (screen)
            screen->PrintTimedCX(1640, zSTRING(b), 5000.0f, &farbe);
        ChatLog(string(b), farbe);
        OthelloCompatLog("[%lld s, %s] Stufe: %s erreicht Stufe %d - angezeigt (P361)", DiagSeconds(), DiagRole(), wer.c_str(), lvl);
    }

    // u281 (P362, Test Othello u278 17.11.: "Bogen kann man immer noch manchmal nicht rausziehen, obwohl ausgeruestet"; u273 Log Client 428 s:
    // "ZS_RIGHTHAND=ITAMARROW (nicht im Inventar)" bei weggestecktem Bogen): P353 raeumt nur beim K.o. auf. Liegt Munition in einer Hand des
    // eigenen Helden, obwohl keine Waffe gezogen ist, kommt sie jetzt (je Sekunde geprueft) zurueck ins Inventar - sonst laesst sich die
    // Fernkampfwaffe nicht mehr ziehen
    void CoopHandRestePulse() {
        static long long naechste = 0;
        if (!player || CurrentMs < naechste)
            return;
        naechste = CurrentMs + 1000;
        if (IsLoadingLevel || player->GetWeaponMode() != NPC_WEAPON_NONE || player->interactItem || player->GetBodyState() > BS_SPRINT ||
            CoopHeroSwapped())
            return;
        static const char* const haende[] = { "ZS_RIGHTHAND", "ZS_LEFTHAND" };
        for (const char* hand : haende) {
            TNpcSlot* s = player->GetInvSlot(zSTRING(hand));
            oCItem* g = s && s->vob ? zDYNAMIC_CAST<oCItem>(s->vob) : NULL;
            if (!g || !(g->mainflag & ITM_CAT_MUN))
                continue;
            const std::string nm = g->GetInstanceName().ToChar();
            const bool imInventar = CoopInInventory(player, g);
            g->AddRef();
#if ENGINE >= Engine_G2
            player->RemoveFromSlot(s, FALSE, TRUE);
#else
            player->RemoveFromSlot(s, FALSE);
#endif
            if (!imInventar)
                player->PutInInv(g);
            g->Release();
            OthelloCompatLog("[%lld s, %s] Hand: Geschoss %s lag ohne gezogene Waffe in %s - %s (P362)", DiagSeconds(), DiagRole(), nm.c_str(),
                hand, imInventar ? "aus der Hand genommen" : "zurueck ins Inventar");
        }
    }

    // u157 (P162): Geschoss merken, bis es die Welt verlaesst (CoopItemIsProjectile). Einziger Aufrufer ist oCNpc::DoShootArrow
    // (G1 0x006A0CC8, G2A 0x00744971) - NPCs und Spieler; der Schuetze ist das zweite Argument.
    void __fastcall oCAIArrow_SetupAIVob_Coop(oCAIArrow* _this, void* vtable, zCVob* arrow, zCVob* shooter, zCVob* target);
    CInvoke<void(__thiscall*)(oCAIArrow*, zCVob*, zCVob*, zCVob*)> Ivk_oCAIArrow_SetupAIVob_Coop(CoopAddr::oCAIArrow_SetupAIVob, &oCAIArrow_SetupAIVob_Coop,
        COOP_IVK(World));
    void __fastcall oCAIArrow_SetupAIVob_Coop(oCAIArrow* _this, void* vtable, zCVob* arrow, zCVob* shooter, zCVob* target) {
        Ivk_oCAIArrow_SetupAIVob_Coop(_this, arrow, shooter, target);
        oCItem* it = arrow ? zDYNAMIC_CAST<oCItem>(arrow) : NULL;
        if (it && WorldSyncAktiv() && !Projectiles.count(it)) {
            it->AddRef();
            Projectiles[it] = CurrentMs;
        }
        CoopSchussSenden(it, shooter, target);   // u279 (P355): Schaupfeil beim Partner
    }

    // u173 (P180): LoA-Lauf u170 (Client, 04.11. 17:16, nach 43 min): Zugriffsfehler in oCNpc::DoShootArrow +0x10B (G2A 0x007447BB,
    // Lesen von 0x264 = oCItem::munition) ueber oCNpc::OnMessage -> EV_ShootAt -> FinalizeAim -> RobustTrace. Der Schuetze hatte keine
    // angelegte Fernkampfwaffe (GetEquippedRangedWeapon NULL) - beim Client fehlt sie einem Abbild, dessen Bogenhaltung vom Host kam bzw.
    // dessen Kampf er fuehrt (Kampf-Uebergabe, v72). Ohne Waffe kein Schuss: DoShootArrow liefert dann 0, die Engine liest nichts. Allgemein.
    static int CoopShootGuards = 0;
    int __fastcall oCNpc_DoShootArrow_Coop(oCNpc* _this, void* vtable, int autoAim);
    CInvoke<int(__thiscall*)(oCNpc*, int)> Ivk_oCNpc_DoShootArrow_Coop(CoopAddr::oCNpc_DoShootArrow, &oCNpc_DoShootArrow_Coop, COOP_IVK(World));
    // u177: LoA-Lauf u174 (Client, 19:52): derselbe Absturz trotz Haken - DoShootArrow liest die Munition der Waffe IN DER HAND
    // (G2A 0x0074471C bzw. 0x007447BB: GetSlotItem(NPC_NODE_LEFTHAND) im Bogen-, GetSlotItem(NPC_NODE_RIGHTHAND) im Armbrust-Modus,
    // dann [Waffe+0x264]), nicht die angelegte. Beim Abbild war die Armbrust angelegt, die Hand aber leer. Jetzt beides pruefen
    // u263 (P316, Othello-Sitzung des Nutzers 14.11. mit u260: "Bogenschiessen ist irgendwie nicht moeglich weder als Host noch als
    // Client es fliegen einfach keine Pfeile" - Log: "Schuss ohne Fernkampfwaffe abgefangen: PC_HERO (Kampfmodus 5, Held)" bei Host und
    // Client, ebenso bei den Schuetzen ORG_818_RATFORD und ORG_819_DRAX): in Othello liefert GetEquippedRangedWeapon beim gezogenen Bogen
    // NULL - der Haken hielt jeden Schuss an. Entscheidend ist die Waffe in der Hand (u177): im Bogen-/Armbrust-Modus zaehlt nur noch sie,
    // die angelegte Waffe nur ausserhalb dieser Modi. Allgemein
    int __fastcall oCNpc_DoShootArrow_Coop(oCNpc* _this, void* vtable, int autoAim) {
        if (_this) {
            const char* node = _this->fmode == 5 ? "ZS_LEFTHAND" : _this->fmode == 6 ? "ZS_RIGHTHAND" : NULL;   // Bogen links, Armbrust rechts
            const bool emptyHand = node && !_this->GetSlotItem(zSTRING(node));
            const bool noWeapon = !node && !_this->GetEquippedRangedWeapon();
            if (noWeapon || emptyHand) {
                if (++CoopShootGuards <= 20)
                    WorldSyncLog("Schuss %s abgefangen: %s (Kampfmodus %d, %s) - kein Pfeil, sonst Zugriffsfehler (P180)",
                        noWeapon ? "ohne Fernkampfwaffe" : "mit leerer Hand", _this->GetInstanceName().ToChar(), (int)_this->fmode,
                        _this == player ? "Held" : "NPC");
                return 0;
            }
        }
        return Ivk_oCNpc_DoShootArrow_Coop(_this, autoAim);
    }

    // u173 (P180): Testschritt (CoopSelfTest.cpp) - DoShootArrow mit einem NPC ohne Fernkampfwaffe; Rueckgabe: Zahl der Abfaenge vorher
    int CoopShootGuardCount() {
        return CoopShootGuards;
    }

    int __fastcall oCNpc_DoThrowVob_Coop(oCNpc* _this, void* vtable, zCVob* vob, float force);
    CInvoke<int(__thiscall*)(oCNpc*, zCVob*, float)> Ivk_oCNpc_DoThrowVob_Coop(CoopAddr::oCNpc_DoThrowVob, &oCNpc_DoThrowVob_Coop, COOP_IVK(World));
    int __fastcall oCNpc_DoThrowVob_Coop(oCNpc* _this, void* vtable, zCVob* vob, float force) {
        if (vob)
            vob->AddRef();   // wie bei DoDropVob (P114): stirbt er darin, nicht unter den Haenden
        const int r = Ivk_oCNpc_DoThrowVob_Coop(_this, vob, force);
        if (r)
            CoopNpcDropNote(_this, vob, "geworfen");
        if (vob)
            vob->Release();
        return r;
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)
    int CoopShootGuardCount() { return -1; }   // u173 (P180)
    int CoopNpcDropsSent = 0, CoopNpcDropsRemoved = 0, CoopNpcDropsSpawned = 0;   // u156
    int CoopHostNpcGoneSent = 0;                                                    // u157
    int CoopTouchSent = 0, CoopTouchSkips = 0, CoopNpcDropTakenEarly = 0;           // u158
    void CoopNpcDropNote(oCNpc*, zCVob*, const char*) {}
    void CoopWorldSyncEigene(int) {}   // u300 (P415)
    void CoopWorldSyncItemLeavesWorld(zCVob*, const void*, const char*) {}
    bool CoopWorldSyncHandles(int) { return false; }
    void CoopWorldSyncReceive(json&, const std::string&) {}
    void CoopWorldSyncPeerGone(const std::string&) {}
    void CoopWorldSyncWorldLoaded() {}
    void CoopWorldSyncPulse() {}
    void CoopSchussEmpfangen(json&, const std::string&) {}   // u279 (P355)
    void CoopSchussPulse() {}
    void CoopStufeNachLaden() {}   // u281 (P361)
    void CoopStufePulse() {}
    void CoopStufeEmpfangen(json&, const std::string&) {}
    void CoopHandRestePulse() {}   // u281 (P362)
    void CoopWorldSyncRequestAgain() {}   // u12: Testlauf (G2A)
    void CoopWorldSyncSaveLoaded() {}     // u137
#endif
}
