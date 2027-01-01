// Supported with union (c) 2020 Union team
// Union SOURCE file

#include <deque>
#include <functional>

#include "CoopAufraeumen.h"   // u307 (P479)

namespace GOTHIC_ENGINE {

    // v75: Abgleich-Regeln aus dem Menue, im Coop die des Hosts (CoopDifficulty.cpp)
    bool CoopRuleSaves();
    int CoopRuleAutoSaveMinutes();
    bool CoopRuleTakeOnConnect();
    void CoopRulesSendSoon();
    void CoopResyncRequest(const char* why);   // weiter unten (v39)

    // --- Gemeinsames Speichern und Laden (v17) + Stand uebernehmen (v19), 18.10.2026 -------------
    //
    // Ziel (Nutzer): beide PCs sind immer auf demselben Stand; niemand laedt allein und zerschiesst
    // damit den gemeinsamen Fortschritt. Dazu ein Archiv aller Sicherungen auf beiden PCs.
    //
    // v17:
    // - Speichert einer (Menue, Schnellspeichern von zUtilities/Othello), speichert der andere sofort
    //   in denselben Slot mit. Beide Staende bekommen dieselbe Kennung (COOPSYNC.TXT im Slot) und
    //   werden ins Archiv saves_...\coop_archiv\<Kennung>\ kopiert. Seit u307 (P479) duennt CoopAufraeumen.h das Archiv aus.
    // - Der Host speichert alle coopAutoSaveMinutes (Standard 10) automatisch, reihum in die
    //   reservierten Slots coopSaveSlots (Standard 6-9); der Client speichert mit.
    // - Liste im Spiel (bis u236 F9, F8/Shift+F8 blaettern, zweimal Enter laedt): ab u237 nur noch im Menue (Esc > Spielstand
    //   waehlen, MENU_COOP_LOAD) - der Partner laedt mit.
    // - Bevor ein Slot auf Wunsch des Partners ueberschrieben wird und darin ein Stand ohne Kennung
    //   liegt, wird er als "vorher_..." archiviert.
    // v19 (Stufe 2):
    // - Wer laedt, gibt die WELT vor: der andere uebernimmt die Welt des Ladenden (Story, Quests,
    //   Tagebuch, Truhen, NPCs) und behaelt seinen eigenen HELDEN - so, wie der zu dieser Sicherung war
    //   (COOPHERO.TXT, bei jedem Speichern mitgeschrieben). Fehlen ihm die Dateien, holt er sie ueber das
    //   Netz (FILE_REQ/FILE_PART/FILE_END) nach coop_archiv\<Kennung>__von_<Absender>\.
    // - Beim Verbinden (coopTakeHostStateOnConnect) und per Taste (coopSyncKey, Standard F6) speichern
    //   beide gemeinsam, danach uebernimmt der Client die Host-Welt mit seinem Helden.
    // - Sicherung: die eigene Welt jedes PCs bleibt je Kennung archiviert; vor jeder Uebernahme wird der
    //   aktuelle Stand zusaetzlich gesichert (coopBackupBeforeLoad). Ist der Host-Stand kaputt, laedt der
    //   Client seine eigene Sicherung (Liste im Menue) - dann uebernimmt der Host diese Welt.
    //
    // Erkennung ueber die Union-Rueckrufe: Union leitet alle Engine-Aufrufe von oCGame::WriteSavegame
    // (0x00428A16, 0x0063CEEF, 0x006435E7) und LoadSavegame (0x00428D04, 0x00643660) ueber SHW32.DLL
    // und meldet Game_SaveBegin/End bzw. Game_LoadBegin_SaveGame mit SaveLoadGameInfo.slotID - auch fuer
    // das Schnellspeichern. Selbst ausgeloest wird ueber CGameManager::Write_Savegame/Read_Savegame
    // (0x00428790/0x00428B50, wie zUtilities). Die Archivkopie entsteht einen Frame nach Game_SaveEnd,
    // weil Write_Savegame SAVEINFO.SAV und THUMB.SAV erst nach WriteSavegame schreibt.
    //
    // v76 "wasserdicht I" (Bericht gt-fix\SPIELSTAND-BERICHT.md, 21.10.2026). Am Speicherabbild geprueft: Gothic leert den Slot
    // bei jedem Speichern selbst (oCGame::WriteSavegame 0x0063AD80 -> CopyFromCurrent 0x00435F70 -> Dir_Copy 0x00444780 ->
    // Dir_Clear(slot, "*.*") 0x004445D0, alle unveraendert) - GTs Dateien im Slot verschwinden dabei mit.
    // - Feste PC-Kennung (coop_archiv\COOPPC.TXT) statt der Rolle HOST/FRIEND_n: srcpc/bypc in COOPSYNC.TXT, "pc" in jedem Paket,
    //   Partnerkopien <Kennung>__von_<PC>. Nach Neuverbinden (FRIEND_2) oder Rollentausch passte die Rolle nicht mehr (S1).
    // - Manifest je Stand (COOPFILES.TXT: Groesse und CRC32 jeder Spieldatei): Archiv erst in <Kennung>.part, pruefen, dann
    //   umbenennen, nie ueberschreiben; Uebertragung prueft Reihenfolge, Groesse, CRC und Manifest; zwischengespeicherte Kopien
    //   werden geprueft (S2, S13). Textdateien ueber .tmp mit Endmarke (S11).
    // - Slot sicher ersetzen: nach savegameN.neu kopieren und pruefen, dann tauschen - nichts Altes bleibt liegen (S4).
    // - Pause (Wunsch des Nutzers): Shift+F2 -> erst gemeinsame Sicherung, dann Pause. In Pause und bei Verbindungsstoerung
    //   speichert und laedt der Client nur fuer sich ("dann werden auch keine Sicherungen fuer den gemeinsamen Coop angelegt").
    //   Fortsetzen, Wiederverbinden: der Client uebernimmt die AKTUELLE Host-Welt, sein Held wird auf den Stand bei Pausenbeginn
    //   bzw. Verbindungsabbruch gesetzt (Variante b) - nichts doppelt, der Host verliert nichts. Danach speichert der Client
    //   seine eigene Kopie dieser Kennung (Host-Welt + eigener Held). Bricht die Verbindung ab, sichert der Host sofort.
    // - Kleinkram: Warteschlange fuer SAVE_REQ (S8), Speicherzeit in COOPSYNC.TXT (S9), Merker bei Verbindungsende und Neuem
    //   Spiel leeren (S10), gescheiterte Uebernahme mit Warnung im Bild (S5, Teil).

    // v93: Eintrag der Liste "Spielstand waehlen" (CoopMenuLobby.cpp) - ein gemeinsamer Stand aus dem Coop-Archiv bzw. einem Slot
    struct CoopListEntry {
        std::string sid, name, time, kind, run;   // sid leer = lokaler Stand ohne Kennung (Slot mit COOPRUN.TXT)
        bool both = false;                        // Liste: der Partner hat ihn auch
        std::string dir;        // eigene Kopie (Slot- oder Archivordner, mit \ am Ende) - Bild und Angaben fuer die Vorschau
        int slot = 0;           // Slot mit dieser Kennung (eigene Kopie), 0 = nur im Archiv
        std::string key;        // Sortierung "JJJJMMTThhmm" + Unix-Zeit
        // u280 (P357): kind "bk" = Zeile "beim Partner" - meine Kopie dieses Stands liegt nur noch als Sicherung bei ihm (u55); from/pc =
        // seine Spieler- und PC-Kennung. partnerBk = ihm fehlt seine Kopie, hier liegt seine Sicherung (er holt sie beim Laden zurueck)
        std::string from, pc;
        bool partnerBk = false;
    };
    void CoopSaveSyncListJoint(std::vector<CoopListEntry>& out);
    int CoopSaveSyncPrepareSlot(const std::string& sid, std::string& why);
    bool CoopSaveSyncAskLoadSid(const std::string& sid);
    bool CoopSelfTestRunning();   // CoopSelfTest.cpp - u236 (P281): Testsicherung im Coop-Testlauf bleibt nacheinander
    std::string CoopSaveSyncCurrentRun();
    void CoopSaveSyncSetRun(const std::string& run, const char* why);
    std::string CoopSaveSyncNewRun(const std::string& partnerName);
    void CoopSaveSyncNotePartnerNick(const std::string& nick);
    std::string CoopLogZeilen();   // u307 (P480): CoopDialogSync.cpp
    void CoopLogGeladen(const std::string& datei);   // u307 (P480): CoopDialogSync.cpp
    static int CoopLogSlot = -1;   // u307 (P480): dieser Slot wird gerade geladen
    void CoopSaveSyncKnownRuns(std::set<std::string>& out);
    // u15: CoopDialogSync.cpp - Heldenwerte in globalen Skriptvariablen (D10, zur Laufzeit erkannt) als "NAME" bzw. "NAME[idx]"
    void CoopHeroVarsCapture(std::vector<std::pair<std::string, int>>& out);
    int CoopHeroVarsApply(const std::vector<std::pair<std::string, int>>& in);
    // u150 (P154): CoopDialogSync.cpp - Gildenfortschritt des eigenen Helden (Werte aus Gilden-Infos, erzaehlte Gilden-Infos, Tagebuch-Themen)
    void CoopHeroGuildCapture(std::vector<std::string>& out);
    void CoopHeroGuildNote(const std::vector<std::string>& in);
    int CoopHeroGuildApply(const std::vector<std::string>& in, std::string& text);
    // u154 (P159): Stand vor dem ersten Gilden-Info; Gildenfortschritt des Hosts, bei dem der eigene Held nie dabei war
    void CoopHeroGuildBaseReset();
    int CoopHeroGuildMerge(std::vector<std::string>& own, const std::vector<std::string>& host, bool fromWorld, std::string& text);
    int CoopHeroGuildNpcsAgain(const std::vector<std::string>& in);   // u160 (P167)
    const std::vector<std::string>& CoopModHeroFiles();   // u299 (NB6): Mods\CoopMods.cpp - Dateien des eigenen Helden
    // u299 (NB7): Mods\CoopMods.cpp - Zusatzwerte je NPC der Mod-DLL (New Balance, 400 Ganzzahlen je NPC-Objekt)
    int CoopNpcExtraCount();
    int CoopNpcExtraGet(oCNpc*, int);
    void CoopNpcExtraSet(oCNpc*, int, int);
    bool CoopNewGameStartPending(std::string& why);   // u299 (NB8): CoopNewGame.cpp - laeuft das Startgespraech der Mod noch
    const std::string& CoopModSaveFlag();   // u299 (NB9): Mods/CoopMods.cpp - "saveFlag" des Profils (leer = die Mod nennt nichts)

#if COOP_BUILD(Save)   // u3: bis u2 nur G1 - Freigabe je Engine in CoopCore.cpp

    struct CoopSaveMeta {
        std::string sid, kind, name, by, world, time, src;   // src: wessen Welt in diesem Stand steckt
        std::string srcpc, bypc, srcname;                     // v76: feste PC-Kennung der Welt / des Ausloesers, Spielername
        std::string mh;                                       // v76: Pruefsumme des Manifests (Paket: welcher Inhalt dazugehoert)
        int slot = -1;
        bool take = false;                                    // SAVE_REQ: danach Welt des Absenders uebernehmen
        bool list = false;                                    // LOAD_REQ (v29): bewusst aus der F9-Liste - gewaehlte Welt gilt
        bool hs = false;                                      // u299 (NB8): LOAD_REQ, der Held aus dem Stand gilt (Spielstart)
        int ask = 0;                                          // LOAD_REQ (v90): 1 Ladewunsch eines Clients, 2 Host hat keine Kopie
        long long stime = 0;                                  // Speicherzeit (Unix-Sekunden); v76 auch in COOPSYNC.TXT
        std::string run;                                      // v93: Durchlauf (JJJJ-MM-TT_hh-mm-ss_Host_Mitspieler), leer = aelter
        long long beginn = 0;                                 // u307 (P472): Beginn dieses Spiels (Unix-Sekunden, Uhr des Hosts), 0 = unbekannt
    };

    // Eigener Held (v19): alles, was beim Uebernehmen einer fremden Welt erhalten bleibt.
    struct CoopHeroItem {
        std::string inst;
        int amount = 1;
        bool active = false;
    };
    struct CoopHero {
        bool valid = false;
        int atr[NPC_ATR_MAX] = {};
        int level = 0;
        unsigned long exp = 0, expNext = 0, lp = 0;
        int guild = 0, trueGuild = 0;
        int talSkill[NPC_TAL_MAX] = {}, talValue[NPC_TAL_MAX] = {};
        int aiv[COOP_AIV_MAX] = {};   // u3: G1 50, G2 100 (COOPHERO.TXT schreibt so viele, wie die Engine hat)
#if ENGINE >= Engine_G2
        // u15 (G2): Trefferchancen stehen in G2 neben den Talenten (C_NPC.HitChance, oCNpc::Get/SetHitChance), und gelernte
        // Fertigkeiten in globalen Skriptvariablen (PLAYER_TALENT_ALCHEMY/SMITH/RUNES/TAKEANIMALTROPHY ...). Beides gehoert dem
        // eigenen Helden und ginge beim Uebernehmen eines fremden Stands verloren.
        bool hasHit = false;
        int hit[NPC_HITCHANCE_MAX] = {};
        std::vector<std::pair<std::string, int>> hvars;
#endif
        bool hasExtra = false;   // u299 (NB7): Zusatzwerte je NPC (New Balance)
        std::vector<std::pair<int, int>> extra;   // u299 (NB7): Nummer, Wert (nur Werte ungleich 0)
        bool hasProt = false;   // u307 (P481): Schutzwerte; Traenke mit Zeit (Name, Rest in ms)
        int prot[oEDamageIndex_MAX] = {};
        bool hasBuffs = false;
        std::vector<std::pair<std::string, int>> buffs;
        std::vector<std::string> gstate;   // u150 (P154): Gildenfortschritt (CoopDialogSync.cpp)
        std::vector<CoopHeroItem> items;
        // v22: eigene Lage - sonst steht man nach der Uebernahme dort, wo der Held des anderen stand
        bool hasPos = false;
        float pos[3] = {}, at[3] = {};
        std::string world;
        bool exact = false;   // v89: Lage gehoert zu genau diesem Stand (sonst neben den Helden des Stands, CoopPlaceBesideHost)
        std::string pc;       // u159 (P165): PC, dessen Held das ist (COOPHERO.TXT ab u159; leer = aelter)
    };

    // Uebernahme einer fremden Welt (laeuft ueber mehrere Frames)
    struct CoopTakeJob {
        bool active = false;
        std::string sid, src, name;
        std::string srcpc, srcKey;   // v76: PC der Welt; Schluessel fuer Partnerkopie/Empfang (PC, bei alten Paketen die Rolle)
        std::string mh;              // v76: Manifest-Pruefsumme laut Auftrag (leer = unbekannt)
        bool targeted = false;       // v76: Ladeauftrag nur fuer mich (Verbinden, Fortsetzen, Hauptmenue) - danach eigene Kopie
        int slot = -1;
        int step = 0;                // 0 Sicherung, 1 Dateien, 2 laden
        long long since = 0;
        bool backupWanted = true;
        bool requested = false;
        CoopHero hero;
        bool heroNow = false;        // u154 (P159): Held aus der laufenden eigenen Welt (StartTakeJob, "aktueller Stand")
        std::string run;             // v93: Durchlauf - die Partnerkopie kommt in dessen Archiv-Ordner
    };

    static std::vector<int> CoopSaveSlots;
    static int CoopAutoSaveMinutes = 10;
    static bool CoopTakeOnConnect = true, CoopBackupBeforeLoad = true;
    static int CoopPeerCount = 0;
    static long long CoopLastSaveMs = 0;
    static long long CoopNextAutoTryMs = 0;
    static int CoopAutoSaveZahl = 0;              // u105 (Testlauf P127): so oft automatisch gesichert
    static int CoopAutoSaveSlot = -1;             //                       Slot der letzten Auto-Sicherung
    static long long CoopAutoSaveFaelligMs = 0;   //                       wann die letzte faellig wurde (Frage an die Clients)
    static long long CoopFirstActiveMs = 0;
    static bool CoopConnectTakeSent = false;
    static bool CoopSavingForAuto = false;
    static std::string CoopSavingKind;                // "abgleich" bei Host-Sicherung fuer eine Uebernahme
    static bool CoopSavingTake = false;
    static bool CoopHostSyncPending = false;          // Host: Abgleichs-Sicherung steht an
    static long long CoopHostSyncSince = 0;
    static bool CoopBackupSavePending = false;        // Sicherung vor Uebernahme laeuft
    static std::string CoopActiveRemoteSid;           // gesetzt, waehrend wir auf Wunsch des Partners speichern/laden
    static std::string CoopActiveRemoteKind;

    static int PendingArchiveSlot = -999;
    static long long PendingArchiveMs = 0;
    static std::string PendingArchiveSid, PendingArchiveKind, PendingArchiveTakeSrc;
    static std::string PendingArchiveBy, PendingArchiveByPc, PendingArchiveTakeSrcPc, PendingArchiveTakeMh;   // v76
    static bool PendingArchiveRemote = false, PendingArchiveTake = false;
    static std::string CoopActiveRemoteBy, CoopActiveRemoteByPc;   // v76: Ausloeser beim Mitspeichern (frueher aus RemoteSave)
    static std::string CoopActiveRemoteRun, PendingArchiveRun;     // v93: Durchlauf beim Mitspeichern bzw. des zu archivierenden Stands

    static bool RemoteLoadPending = false;
    static bool RemoteLoadTargeted = false;           // v76: Ladeauftrag mit "to" (nur fuer mich)
    static std::deque<CoopSaveMeta> RemoteSaveQueue;  // v76 (S8): mitzuspeichernde Staende - vorher ein Platz, ein zweiter verdraengte den ersten
    static CoopSaveMeta RemoteSave, RemoteLoad;

    // v76: Pause, Stoerung, Abbruch, Uebernahme beim Verbinden/Fortsetzen (Variante b)
    static bool PausePending = false;                 // Client: Shift+F2 gedrueckt, gemeinsame Sicherung laeuft
    static long long PauseSince = 0;
    static bool Disturbed = false;                    // Client: seit 5 s nichts vom Host (ENet, auch keine Pings)
    static long long DisturbSince = 0;
    static CoopHero DisturbHero;                      // eigener Held bei Beginn der Stoerung
    static CoopHero DivergedHero;                     // eigener Held bei Pausenbeginn bzw. Verbindungsabbruch - gilt bei der naechsten Uebernahme
    static std::string DivergedWhy;
    static bool JoinPending = false;                  // Client: wartet auf den Ladeauftrag des Hosts (Verbinden/Fortsetzen)
    static std::string JoinWhy;
    static long long JoinSince = 0;
    static int JoinTries = 0;
    static bool TakeLoadTargeted = false;             // der laufende Ladevorgang kommt aus einem gezielten Auftrag
    static bool JoinLoadNow = false;                  // Ladevorgang auf Wunsch des Partners laeuft
    static std::string PostTakeSidNext, PostTakeSid;  // nach gezielter Uebernahme: eigene Kopie dieser Kennung speichern
    static int PostTakeSlotNext = -1, PostTakeSlot = -1;
    static std::string PostTakeByNext, PostTakeBy, PostTakeByPcNext, PostTakeByPc, PostTakeNameNext, PostTakeName;
    static long long PostTakeAt = 0;
    static bool CoopDesyncWarn = false;               // Uebernahme gescheitert - Staende weichen ab (Anzeige im Bild)
    static long long CoopTakeErrorMs = 0;
    static bool HostPauseSavePending = false, HostAbortSavePending = false;   // Host: Sicherung fuer Pause / nach Abbruch
    static long long HostPauseSaveUntil = 0, HostAbortSaveUntil = 0;
    static std::string HostPauseSaveFor, HostAbortSaveFor;
    static bool RemoteLoadHostWins = false;   // v29: Client laedt gemeinsamen Stand -> Host laedt seine Kopie, Client uebernimmt sie
    static std::string CoopLastLoadSid;       // u30: Kennung des zuletzt geladenen Stands (eigener Ladevorgang oder Uebernahme) - Testlauf
    static int TestSaveSlot = -1;             // u30: Testsicherung des Coop-Testlaufs, am Ende des Bilds (HandleTestSave)
    static std::string TestSaveKind = "test"; // u47: Art und Name dieser Sicherung (Weltwechsel: "weltwechsel")
    static std::string TestSaveName = "Coop-Test ";
    static long long TestSaveSetMs = 0;       // u237 (P282): seit wann sie wartet (der Mitspieler kann gerade nicht mitspeichern)
    // u293 (P391): Menue-Speichern wartet auf den Mitspieler
    static int MenuSaveWaitSlot = -1;
    static std::string MenuSaveWaitName;
    static long long MenuSaveWaitSince = 0;
    static bool CoopOwnSaveCall = false;      // u237 (P282): CoopDoSave ruft Write_Savegame - der Haken laesst das durch
    static bool CoopOwnLoadCall = false;      // u302 (NB29, P428): der Coop laedt selbst - der Haken auf Read_Savegame laesst das durch
    static unsigned CoopSaveBeginZahl = 0;    // u299 (NB9): so oft hat das Spiel wirklich mit dem Speichern begonnen
    static long long CoopSaveAbgelehntBis = 0;   // u299 (NB9): bis dahin kein neuer Versuch (die Mod lehnt ab)
    static bool SaveStatePeers();             // u237 (P282): Speicherbereitschaft (unten, bei CoopCheckResult)
    static void SaveStateSend(bool ok, const std::string& why, bool inv = false);
    // u47 (P88): Sicherung vor dem Betreten einer Welt (CoopWorlds.cpp CoopEnterGate) - danach die Weltdatei dieser Welt von dem
    // holen, der dort ist bzw. zuletzt dort war
    struct CoopEnterJob {
        bool on = false;
        std::string world;   // Zielwelt (Dateiname wie CoopWorldName)
        std::string from;    // Spieler, dessen Stand gilt (HOST, FRIEND_n)
        std::string sid;     // Kennung der Sicherung (nach dem Archivieren)
        int slot = -1;
        long long since = 0;
        bool acked = false, ackOk = false;
    };
    static CoopEnterJob EnterJob;
    static long long RemoteSaveSince = 0;

    static CoopTakeJob TakeJob;

    // u39 (P81): Weltstand-Tausch - Weltdatei des Partners zu einer gemeinsamen Sicherung holen (WxPulse, weiter unten)
    struct CoopWxJob {
        std::string sid, world;      // Kennung; Welt, in der der Partner beim Speichern war ("NEWWORLD\NEWWORLD.ZEN")
        std::string from, frompc;    // seine Spieler- und PC-Kennung
        std::string run;             // Durchlauf (Archiv-Ordner)
        int slot = -1;               // eigener Slot dieser Kennung
        long long stime = 0;         // eigene Speicherzeit (Unix)
        bool requested = false;
        long long since = 0;
    };
    static std::deque<CoopWxJob> WxQueue;

    // u55: Sicherung beim Partner - jeder PC holt nach einer gemeinsamen Sicherung den Stand des Partners zu dieser Kennung
    // (<Kennung>__von_<PC>) bzw. holt seine eigene Kopie von dort zurueck, wenn sie ihm fehlt (BkPulse, weiter unten)
    struct CoopBkJob {
        std::string sid, from, frompc, run;   // Kennung; Spieler- und PC-Kennung des Partners; Durchlauf
        bool back = false;                    // zurueckholen: meine eigene Kopie aus der Sicherung beim Partner
        bool requested = false;
        long long since = 0;
    };
    static std::deque<CoopBkJob> BkQueue;
    static std::deque<json> BkOutQueue;               // u55: Stuecke fuer den Partner - gedrosselt, nie vor einer Uebernahme
    static long long BkOutMs = 0;
    static std::string CoopLastRestoredSid;           // u55: zuletzt aus der Sicherung beim Partner zurueckgeholte eigene Kopie
    static std::string RemoteLoadRestoreSid;          // u55: Ladeauftrag wartet auf die eigene Kopie aus der Sicherung beim Partner
    static long long RemoteLoadRestoreUntil = 0;
    static std::string CoopLastSavedSid;              // u39: Kennung der letzten eigenen gemeinsamen Sicherung
    static int CoopAufraeumNeu = 0;                   // u307 (P479): Sicherungen seit dem letzten Aufraeumen
    static std::string PendingArchiveOtherWorld;      // u39: Welt des Ausloesers beim Mitspeichern (aus SAVE_REQ)
    // u227 (P270): gleichzeitiges Mitspeichern - SAVE_REQ schon bei Game_SaveBegin (CoopSaveSyncOnSaveBegin)
    static std::string EarlySid;                      // Kennung, die der Partner schon zum Mitspeichern bekam
    static int EarlySlot = -1;
    static long long EarlyMs = 0;
    static bool PendingArchiveEarly = false;          // SAVE_REQ dieser Sicherung ging schon beim Speicherbeginn raus
    static std::vector<std::pair<json, std::string>> DeferredAcks;   // Antworten, die auf das eigene Archiv warten (Paket, Absender)

    static std::string CoopTakeError;                 // v40: letzter Fehlschlag einer Uebernahme (Anzeige im Hauptmenue)
    static bool PendingHeroApply = false;
    // PendingMoveReset (v25): u10 nach CoopPlace.cpp
    static bool PendingHeroLocalOk = false;           // F9-Liste: eigener Ladevorgang mit fremder Welt
    static long long PendingHeroSetMs = 0;            // angewendet wird erst nach einem Ladevorgang danach
    static CoopHero PendingHero;
    static std::string PendingHeroSrc;
    static long long CoopLoadEndMs = 0;

    struct CoopFileIn {
        std::string dir;     // Zielordner (.part)
        int files = 0;       // v71: fertige Dateien (vorher: begonnene - Test v69 zeigte 48 s lang "10 Dateien" bei halber 11.)
        int filesTotal = 0;                        // v71: laut Absender
        long long bytes = 0, total = 0, raw = 0;   // v71: empfangen / gesamt wie gesendet (ggf. gepackt) / entpackt
        long long startMs = 0, lastMs = 0, logMs = 0;
        bool failed = false;
        std::string why;                           // v76: Grund des Fehlschlags
        std::string curFile;                       // v76: laufende Datei - Stuecke muessen lueckenlos der Reihe nach kommen
        int nextIdx = 0;
        bool hasCrc = false;
        unsigned crc = 0;                          // v76: CRC32 und Groesse der Datei laut Absender
        long long fileSize = -1;
    };
    static std::map<std::string, CoopFileIn> FilesIn;   // Schluessel sid|src
    static std::deque<json> FileOutQueue;

    // v71: Clients im Hauptmenue, die den laufenden Stand des Hosts laden (Host im Spiel). Der Host legt dafuer eine
    // gemeinsame Sicherung an und schickt jedem dieser Clients danach einen Ladeauftrag ("to"). Nur fuer sie ausgeloest,
    // speichern die Spielenden nur mit und laden nicht neu (CoopHostSyncMenuOnly).
    // v76: ebenso Clients, die im Spiel verbinden oder nach der Pause fortsetzen (STATE_REQ "connect"/"resume") - ohne Vorab-Frage.
    static std::set<std::string> TakePeers;
    static bool CoopHostSyncMenuOnly = false;   // v76: gilt allgemein "nur gezielt" (Hauptmenue, Verbinden, Fortsetzen)
    static bool CoopSyncSaveMenuOnly = false;   // gilt fuer die gerade geschriebene Sicherung (FinishPendingArchive)
    static bool TakePeersStandHero = false;   // u299 (NB8): Spielstart - der Held aus dem Stand des Hosts gilt
    static long long CoopTakeChatMs = 0;        // v71: Fortschritt im Chat (Uebernahme im Spiel)

    // --- v71: Spielstand-Dateien gepackt uebertragen (Windows-Kompression, cabinet.dll ab Windows 8) ---------------------
    // Test v69 (20.10.): Ein Mitspieler ueber das Internet holte 8,6 MB mit gut 100 KB/s, sah 48 s lang nur "(10 Dateien)"
    // und trennte kurz vor dem Ende. Gemessen an savegame8: XPRESS-Huffman 8,6 -> 3,1 MB (36 %), 29 ms packen, 13 ms entpacken.
    // cabinet.dll wird erst zur Laufzeit geladen (fehlt sie, geht alles ungepackt); gepackt wird nur, wenn der Anfordernde in
    // FILE_REQ "z" meldet.
    typedef BOOL(WINAPI* CoopZipCreateFn)(DWORD, void*, void**);
    typedef BOOL(WINAPI* CoopZipRunFn)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*);
    typedef BOOL(WINAPI* CoopZipCloseFn)(void*);
    struct CoopZipApi {
        bool tried = false;
        CoopZipCreateFn createC = NULL, createD = NULL;
        CoopZipRunFn compress = NULL, decompress = NULL;
        CoopZipCloseFn closeC = NULL, closeD = NULL;
    };
    static CoopZipApi CoopZip;
    static const DWORD COOP_ZIP_ALG = 4;   // COMPRESS_ALGORITHM_XPRESS_HUFF

    static bool CoopZipReady() {
        if (!CoopZip.tried) {
            CoopZip.tried = true;
            HMODULE m = LoadLibraryA("cabinet.dll");
            if (m) {
                CoopZip.createC = (CoopZipCreateFn)GetProcAddress(m, "CreateCompressor");
                CoopZip.createD = (CoopZipCreateFn)GetProcAddress(m, "CreateDecompressor");
                CoopZip.compress = (CoopZipRunFn)GetProcAddress(m, "Compress");
                CoopZip.decompress = (CoopZipRunFn)GetProcAddress(m, "Decompress");
                CoopZip.closeC = (CoopZipCloseFn)GetProcAddress(m, "CloseCompressor");
                CoopZip.closeD = (CoopZipCloseFn)GetProcAddress(m, "CloseDecompressor");
            }
        }
        return CoopZip.createC && CoopZip.createD && CoopZip.compress && CoopZip.decompress && CoopZip.closeC && CoopZip.closeD;
    }

    // Packt nur, wenn es kleiner wird.
    static bool CoopZipPack(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out) {
        if (in.empty() || !CoopZipReady())
            return false;
        void* h = NULL;
        if (!CoopZip.createC(COOP_ZIP_ALG, NULL, &h) || !h)
            return false;
        SIZE_T need = 0;
        CoopZip.compress(h, &in[0], in.size(), NULL, 0, &need);   // Groesse erfragen (FALSE, ERROR_INSUFFICIENT_BUFFER)
        bool ok = false;
        if (need > 0) {
            out.resize(need);
            SIZE_T got = 0;
            ok = CoopZip.compress(h, &in[0], in.size(), &out[0], need, &got) && got > 0 && got < in.size();
            if (ok)
                out.resize(got);
        }
        CoopZip.closeC(h);
        return ok;
    }

    static bool CoopZipUnpack(const std::vector<std::uint8_t>& in, size_t rawSize, std::vector<std::uint8_t>& out) {
        if (in.empty() || !rawSize || !CoopZipReady())
            return false;
        void* h = NULL;
        if (!CoopZip.createD(COOP_ZIP_ALG, NULL, &h) || !h)
            return false;
        out.resize(rawSize);
        SIZE_T got = 0;
        const bool ok = CoopZip.decompress(h, &in[0], in.size(), &out[0], rawSize, &got) && got == rawSize;
        CoopZip.closeD(h);
        return ok;
    }

    static bool CoopReadWholeFile(const std::string& path, std::vector<std::uint8_t>& data) {
        data.clear();
        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return false;
        fseek(f, 0, SEEK_END);
        const long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        bool ok = size >= 0;
        if (size > 0) {
            data.resize(size);
            ok = fread(&data[0], 1, size, f) == (size_t)size;
        }
        fclose(f);
        return ok;
    }


    static void SaveSyncLog(const char* fmt, ...) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] Speicher-Sync: %s", DiagSeconds(), DiagRole(), buf);
    }

    // v40: Wartephase im Hauptmenue (CoopMenuLobby.cpp) - dort gibt es noch keine Spielsitzung (ogame = NULL, erst
    // CGameManager::Read_Savegame legt sie an), Ladeauftrag und Dateiuebertragung muessen aber schon laufen.
    static bool CoopSaveSyncInMenu = false;

    // v75: "Spielstaende getrennt" (Einstellungen -> COOP -> Abgleich, Host gibt vor) schaltet alles hier ab - jeder speichert und
    // laedt selbst, nichts wird mitgespeichert, uebernommen, archiviert oder uebertragen.
    static bool SaveSyncAktiv() {
        return (ServerThread || ClientThread) && !WorldEditMode && (ogame || CoopSaveSyncInMenu) && gameMan && !(MyselfId == "_player_")
            && CoopRuleSaves();
    }

    static std::string CoopMe() {
        return std::string(MyselfId.ToChar());
    }

    // --- Pfade und Dateien -----------------------------------------------------------------------

    static std::string CoopSavesDir() {
        static std::string dir;
        if (!dir.empty())
            return dir;
        std::string s = zoptions ? std::string(zoptions->GetDirString(DIR_SAVEGAMES).ToChar()) : std::string();
        if (s.find(':') == std::string::npos) {   // relativ: zum Spielordner (Elternordner von system)
            std::string root = GothicExeFolderPath;
            const size_t p = root.find_last_of("\\/");
            if (p != std::string::npos)
                root = root.substr(0, p);
            s = (!s.empty() && (s[0] == '\\' || s[0] == '/')) ? root + s : root + "\\" + s;
        }
        if (!s.empty() && s[s.size() - 1] != '\\' && s[s.size() - 1] != '/')
            s += '\\';
        dir = s;
        SaveSyncLog("Spielstandordner %s (Archiv: coop_archiv)", dir.c_str());
        return dir;
    }

    static std::string CoopSlotDir(int slot) {
        return CoopSavesDir() + std::string(TSaveLoadGameInfo::GetSaveSlotName(slot).ToChar()) + "\\";
    }

    // --- u196 (P206): LeGos Handle-Zaehler passend zur PermMem-Datei ----------------------------------------------------------
    // LeGo zaehlt seine Objekte (new/wrap: NEXTHANDLE += 1, dann Eintrag unter dieser Nummer) und speichert sie in SCRPTSAVE.SAV
    // ("HNDL:<n>"), den Zaehler mit den Skript-Variablen in SAVEDAT.SAV. Bis u195 schrieb GT ihn nach einer Uebernahme als
    // "Heldenwert" auf den eigenen alten Stand zurueck (P206, CoopDialogSync.cpp) - in den Staenden der Clients steht seitdem z. B.
    // NEXTHANDLE 151 bei Handles bis 180. Geladen bekommen neue Objekte dann belegte Nummern: LoAs LOA_CHANGEHPBAR (INIT_GLOBAL)
    // holte ueber wrap/getPtr ein fremdes Objekt und stuerzte in zCView::InsertBack ab (u177, u194, u195). Darum beim Ladebeginn,
    // bevor Gothic die Dateien liest: liegt der Zaehler unter dem groessten gespeicherten Handle, auf dieses anheben (Slot und
    // "current", wohin Gothic den Slot kopiert). Nur wenn beide Dateien zusammenpassen; sonst nichts angefasst. Allgemein (LeGo-Mods).
    static int CoopLegoMaxHandle(const std::string& file) {
        FILE* f = fopen(file.c_str(), "rb");
        if (!f)
            return -1;
        std::string t;
        char buf[65536];
        size_t k;
        while ((k = fread(buf, 1, sizeof(buf), f)) > 0 && t.size() < (64u << 20))
            t.append(buf, k);
        fclose(f);
        if (t.compare(0, 11, "PermMem::v2") != 0 && t.compare(0, 11, "PermMem::v1") != 0)
            return -1;
        int mx = -1;
        for (size_t p = t.find("HNDL:"); p != std::string::npos; p = t.find("HNDL:", p + 5))
            if (p == 0 || t[p - 1] == '\n') {
                const int v = atoi(t.c_str() + p + 5);
                if (v > mx)
                    mx = v;
            }
        return mx;
    }

    // Stelle des Werts von NEXTHANDLE in SAVEDAT.SAV (zCArchiver binaer: 01 <Laenge 16 Bit> NEXTHANDLE 12 <4> 02 <Anzahl 1> 12 <4> 02
    // <Wert>), -1 = nicht in dieser Form gefunden
    static long CoopLegoNextHandleAt(const std::string& d, int& value) {
        static const char name[] = "NEXTHANDLE";
        const size_t n = sizeof(name) - 1;
        for (size_t p = d.find(name); p != std::string::npos; p = d.find(name, p + 1)) {
            if (p < 3 || (unsigned char)d[p - 3] != 0x01 || (unsigned char)d[p - 2] != n || d[p - 1] != 0)
                continue;
            const size_t q = p + n;
            if (q + 20 > d.size() || (unsigned char)d[q] != 0x12 || (unsigned char)d[q + 5] != 0x02 || (unsigned char)d[q + 10] != 0x12 ||
                (unsigned char)d[q + 15] != 0x02)
                continue;
            int cnt = 0;
            memcpy(&cnt, d.data() + q + 6, 4);
            if (cnt != 1)
                continue;
            memcpy(&value, d.data() + q + 16, 4);
            return (long)(q + 16);
        }
        return -1;
    }

    static void CoopLegoHandleRepairDir(const std::string& dir, const std::string& what) {
        const int mx = CoopLegoMaxHandle(dir + "SCRPTSAVE.SAV");
        if (mx <= 0)
            return;   // kein LeGo-Stand in diesem Ordner
        const std::string sd = dir + "SAVEDAT.SAV";
        FILE* f = fopen(sd.c_str(), "rb");
        if (!f)
            return;
        std::string d;
        char buf[65536];
        size_t k;
        while ((k = fread(buf, 1, sizeof(buf), f)) > 0 && d.size() < (256u << 20))
            d.append(buf, k);
        fclose(f);
        int val = 0;
        const long at = CoopLegoNextHandleAt(d, val);
        if (at < 0) {
            SaveSyncLog("LeGo-Zaehler (P206): %s - NEXTHANDLE in SAVEDAT.SAV nicht in der erwarteten Form, nichts geaendert", what.c_str());
            return;
        }
        if (val >= mx)
            return;
        f = fopen(sd.c_str(), "r+b");
        bool ok = f && fseek(f, at, SEEK_SET) == 0 && fwrite(&mx, 4, 1, f) == 1;
        if (f)
            ok = fclose(f) == 0 && ok;
        SaveSyncLog("LeGo-Zaehler (P206): %s - NEXTHANDLE %d, LeGos gespeicherte Objekte reichen bis Handle %d: %s", what.c_str(), val, mx,
            ok ? "auf das groesste Handle angehoben (sonst bekommen neue Objekte belegte Nummern)" : "FEHLER beim Schreiben");
    }

    void CoopLegoHandleRepair(int slot) {
        if (slot < 0)
            return;
        CoopLegoHandleRepairDir(CoopSlotDir(slot), "Slot " + std::to_string(slot));
        CoopLegoHandleRepairDir(CoopSavesDir() + "current\\", "current (Slot " + std::to_string(slot) + ")");
    }

    // u134 (P129): Spielstandordner ohne Pfad - "Saves", unter Othello (-game:othelloz.ini) "SAVES_OTHELLOZ". Test- und Weltordner brauchen
    // denselben Namen wie das Hauptspiel; mit festem "Saves" fand das zweite Gothic unter Othello seinen Slot nicht
    static std::string CoopSavesLeaf() {
        std::string s = CoopSavesDir();
        if (!s.empty())
            s.erase(s.size() - 1);
        const size_t p = s.find_last_of("\\/");
        s = p == std::string::npos ? s : s.substr(p + 1);
        return s.empty() ? std::string("Saves") : s;
    }

    static std::string CoopArchiveRoot() {
        const std::string a = CoopSavesDir() + "coop_archiv\\";
        CreateDirectoryA(a.c_str(), NULL);
        return a;
    }

    static bool CoopDirExists(const std::string& d) {
        const DWORD a = GetFileAttributesA(d.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    }

    static bool CoopFileExists(const std::string& f) {
        const DWORD a = GetFileAttributesA(f.c_str());
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }

    // --- v93: Durchlauf-Ordner im Archiv -----------------------------------------------------------------------------------
    // Nutzer: "nur die Spielstaende, die bei beiden vorhanden sind ... auch lokale Sicherungen, die aus diesem Playthrough
    // stammten ... am besten Unterordner anlegen mit genauer Bezeichnung, z. B. Timestamp_Name_NameDesMitspielers" (Plan
    // gt-fix\PLAN-SPIELSTAENDE-DURCHLAUF.md). Neue Staende liegen in coop_archiv\<Durchlauf>\<Kennung>\ bzw.
    // ...\<Kennung>__von_<PC>\; ein Durchlauf-Ordner traegt COOPRUN.TXT. Aeltere Staende bleiben direkt in coop_archiv\ (nichts
    // verschoben). Technische Sicherungen (vorUebernahme_, vorher_, rest_) bleiben im Hauptordner. CoopArchiveFind sucht einen
    // Stand ueberall (Verzeichnis gemerkt; fehlt ein Name, hoechstens alle 500 ms neu gelesen), CoopArchivePath bildet den Ort
    // fuer einen neuen. Allgemein GT.
    static std::map<std::string, std::string> CoopArchiveIndex;   // GROSS(Ordnername) -> Ordner mit "\"
    static std::vector<std::string> CoopArchiveRunDirs;            // Durchlauf-Ordner mit "\"
    static bool CoopArchiveIndexValid = false;
    static long long CoopArchiveScanMs = 0;

    static std::string CoopUpperName(const std::string& s) {
        std::string r = s;
        for (auto& c : r)
            c = (char)toupper((unsigned char)c);
        return r;
    }

    static void CoopArchiveScan() {
        CoopArchiveIndex.clear();
        CoopArchiveRunDirs.clear();
        const std::string root = CoopArchiveRoot();
        auto scan = [&](const std::string& base, bool top) {
            WIN32_FIND_DATAA fd;
            HANDLE h = FindFirstFileA((base + "*").c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE)
                return;
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
                    continue;
                const std::string n = fd.cFileName;
                const std::string d = base + n + "\\";
                if (top && CoopFileExists(d + "COOPRUN.TXT")) {
                    CoopArchiveRunDirs.push_back(d);
                    continue;
                }
                CoopArchiveIndex[CoopUpperName(n)] = d;
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        };
        scan(root, true);
        for (size_t i = 0; i < CoopArchiveRunDirs.size(); i++)
            scan(CoopArchiveRunDirs[i], false);
        CoopArchiveIndexValid = true;
        CoopArchiveScanMs = GetCurrentMs();
    }

    // Ordner eines archivierten Stands (Kennung bzw. Kennung__von_PC), leer = gibt es nicht
    static std::string CoopArchiveFind(const std::string& name) {
        if (!CoopArchiveIndexValid)
            CoopArchiveScan();
        auto it = CoopArchiveIndex.find(CoopUpperName(name));
        if (it != CoopArchiveIndex.end() && CoopDirExists(it->second))
            return it->second;
        if (GetCurrentMs() > CoopArchiveScanMs + 500) {   // neu entstanden oder verschoben?
            CoopArchiveScan();
            it = CoopArchiveIndex.find(CoopUpperName(name));
            if (it != CoopArchiveIndex.end() && CoopDirExists(it->second))
                return it->second;
        }
        return std::string();
    }

    // Ort fuer einen neuen Archivstand: im Ordner des Durchlaufs, ohne Durchlauf bzw. fuer technische Sicherungen im Hauptordner
    static std::string CoopArchivePath(const std::string& name, const std::string& run) {
        const bool technical = !name.compare(0, 14, "vorUebernahme_") || !name.compare(0, 7, "vorher_") || !name.compare(0, 5, "rest_");
        return CoopArchiveRoot() + (run.empty() || technical ? std::string() : run + "\\") + name + "\\";
    }

    // Kopie der Welt eines anderen PCs fuer eine Kennung - vorhandene ueberall, neue im Ordner des Durchlaufs
    static std::string CoopPartnerCopyDir(const std::string& sid, const std::string& src, const std::string& run = std::string()) {
        const std::string name = sid + "__von_" + src;
        const std::string found = CoopArchiveFind(name);
        return !found.empty() ? found : CoopArchivePath(name, run);
    }

    static std::string SaveSyncUpper(const std::string& s) {
        std::string r = s;
        for (auto& c : r)
            c = (char)toupper((unsigned char)c);
        return r;
    }

    // v76 (S11): Text ueber <Datei>.tmp schreiben und dann ersetzen - ein Absturz mitten im Schreiben laesst die alte Datei stehen
    static bool CoopWriteTextAtomic(const std::string& path, const std::string& text) {
        const std::string tmp = path + ".tmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f)
            return false;
        const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size() && fflush(f) == 0;
        fclose(f);
        if (!ok || !MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileA(tmp.c_str());
            return false;
        }
        return true;
    }

    static long long CoopUnixNow() {
        return (long long)time(NULL);
    }

    // Alle Dateien (flach) kopieren. Rueckgabe: Anzahl, -1 bei Fehler.
    static int CoopCopyDir(const std::string& from, const std::string& to) {
        CreateDirectoryA(to.c_str(), NULL);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((from + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return -1;
        int n = 0;
        bool ok = true;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            if (CopyFileA((from + fd.cFileName).c_str(), (to + fd.cFileName).c_str(), FALSE))
                n++;
            else
                ok = false;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        return ok ? n : -1;
    }

    static bool CoopReadMeta(const std::string& dir, CoopSaveMeta& m) {
        FILE* f = fopen((dir + "COOPSYNC.TXT").c_str(), "r");
        if (!f)
            return false;
        char line[512];
        int ver = 1;
        bool end = false;
        while (fgets(line, sizeof(line), f)) {
            std::string l = line;
            while (!l.empty() && (l[l.size() - 1] == '\n' || l[l.size() - 1] == '\r'))
                l.erase(l.size() - 1);
            const size_t eq = l.find('=');
            if (eq == std::string::npos)
                continue;
            const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
            if (k == "sid") m.sid = v;
            else if (k == "kind") m.kind = v;
            else if (k == "name") m.name = v;
            else if (k == "by") m.by = v;
            else if (k == "world") m.world = v;
            else if (k == "time") m.time = v;
            else if (k == "src") m.src = v;
            else if (k == "slot") m.slot = atoi(v.c_str());
            else if (k == "srcpc") m.srcpc = v;      // v76
            else if (k == "bypc") m.bypc = v;
            else if (k == "srcname") m.srcname = v;
            else if (k == "stime") m.stime = _atoi64(v.c_str());
            else if (k == "run" && v.find_first_of("\\/:*?\"<>|") == std::string::npos && v.find("..") == std::string::npos)
                m.run = v;   // v93: wird ein Ordnername - nur sichere Zeichen
            else if (k == "beginn") m.beginn = _atoi64(v.c_str());   // u307 (P472)
            else if (k == "v") ver = atoi(v.c_str());
            else if (k == "end") end = true;
        }
        fclose(f);
        // v17-Staende haben kein src: das ist immer die eigene Welt des PCs, auf dem sie liegen
        // ("by" war der Ausloeser, nicht der Besitzer der Welt).
        // v76: ab Fassung 2 mit Endmarke - eine halb geschriebene Datei gilt als fehlend (der Slot wird dann vorher gesichert)
        if (m.sid.empty() || (ver >= 2 && !end)) {
            const int slot = m.slot;
            m = CoopSaveMeta();
            m.slot = slot;
            return false;
        }
        return true;
    }

    static void CoopWriteMeta(const std::string& dir, const CoopSaveMeta& m) {
        char b[2048];
        _snprintf(b, sizeof(b), "v=2\nsid=%s\nkind=%s\nname=%s\nby=%s\nworld=%s\ntime=%s\nsrc=%s\nslot=%d\nsrcpc=%s\nbypc=%s\nsrcname=%s\nstime=%lld\nrun=%s\nbeginn=%lld\nend=1\n",
            m.sid.c_str(), m.kind.c_str(), m.name.c_str(), m.by.c_str(), m.world.c_str(), m.time.c_str(), m.src.c_str(), m.slot,
            m.srcpc.c_str(), m.bypc.c_str(), m.srcname.c_str(), m.stime, m.run.c_str(), m.beginn);
        b[sizeof(b) - 1] = 0;
        CoopWriteTextAtomic(dir + "COOPSYNC.TXT", b);
    }

    // v55: letzte Aenderung einer Datei in Unix-Sekunden (0 = fehlt)
    static long long CoopFileUnixTime(const std::string& f) {
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (!GetFileAttributesExA(f.c_str(), GetFileExInfoStandard, &a))
            return 0;
        ULARGE_INTEGER u;
        u.LowPart = a.ftLastWriteTime.dwLowDateTime;
        u.HighPart = a.ftLastWriteTime.dwHighDateTime;
        if (u.QuadPart < 116444736000000000ULL)
            return 0;
        return (long long)((u.QuadPart - 116444736000000000ULL) / 10000000ULL);
    }

    static std::string CoopNowText(const char* fmt) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char b[64];
        if (!strcmp(fmt, "sid"))
            _snprintf(b, sizeof(b), "%04d-%02d-%02d_%02d-%02d-%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        else
            _snprintf(b, sizeof(b), "%02d.%02d.%04d %02d:%02d", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute);
        b[sizeof(b) - 1] = 0;
        return b;
    }

    static std::string CoopSlotName(int slot) {
        oCSavegameInfo* info = ogame && ogame->savegameManager ? ogame->savegameManager->GetSavegame(slot) : NULL;
        return info ? std::string(info->m_Name.ToChar()) : std::string();
    }

    // --- v76: feste PC-Kennung -----------------------------------------------------------------------------------------
    // Rollen (HOST/FRIEND_n) wechseln mit jedem Verbinden und Rollentausch; gespeichert wird darum die Kennung des PCs. Sie liegt im
    // Archiv (nicht in Gothic.ini - die schreibt Gothic erst beim Beenden, nach einem Absturz waere sie weg).

    static std::string CoopPcIdValue;
    static std::map<std::string, std::string> CoopPcRole;   // PC-Kennung -> aktuelle Spieler-Kennung (aus Speicher-Paketen und hello)

    static bool CoopPcIdValid(const std::string& s) {
        if (s.size() != 12)
            return false;
        for (char c : s)
            if (!isxdigit((unsigned char)c))
                return false;
        return true;
    }

    static std::string CoopMyPc() {
        if (!CoopPcIdValue.empty())
            return CoopPcIdValue;
        const std::string file = CoopArchiveRoot() + "COOPPC.TXT";
        if (FILE* f = fopen(file.c_str(), "r")) {
            char line[64] = {};
            if (fgets(line, sizeof(line), f)) {
                std::string s = line;
                while (!s.empty() && (s[s.size() - 1] == '\n' || s[s.size() - 1] == '\r' || s[s.size() - 1] == ' '))
                    s.erase(s.size() - 1);
                if (CoopPcIdValid(s))
                    CoopPcIdValue = SaveSyncUpper(s);
            }
            fclose(f);
        }
        if (CoopPcIdValue.empty()) {
            unsigned long long h = 1469598103934665603ULL;   // FNV-1a ueber Zeit, Zaehler, Prozess und Rechnername
            auto mix = [&](const void* p, size_t len) {
                const unsigned char* b = (const unsigned char*)p;
                for (size_t i = 0; i < len; i++) {
                    h ^= b[i];
                    h *= 1099511628211ULL;
                }
            };
            LARGE_INTEGER q;
            QueryPerformanceCounter(&q);
            mix(&q, sizeof(q));
            FILETIME ft;
            GetSystemTimeAsFileTime(&ft);
            mix(&ft, sizeof(ft));
            const DWORD pid = GetCurrentProcessId();
            mix(&pid, sizeof(pid));
            char comp[MAX_COMPUTERNAME_LENGTH + 1] = {};
            DWORD n = sizeof(comp);
            if (GetComputerNameA(comp, &n))
                mix(comp, n);
            char b[32];
            _snprintf(b, sizeof(b), "%012llX", h & 0xFFFFFFFFFFFFULL);
            b[sizeof(b) - 1] = 0;
            CoopPcIdValue = b;
            const bool ok = CoopWriteTextAtomic(file, CoopPcIdValue + "\n");
            SaveSyncLog("neue PC-Kennung %s (coop_archiv\\COOPPC.TXT%s)", CoopPcIdValue.c_str(), ok ? "" : " - SCHREIBEN FEHLGESCHLAGEN");
        }
        return CoopPcIdValue;
    }

    static void CoopNotePc(const std::string& pc, const std::string& role) {
        if (pc.empty() || role.empty() || pc == CoopMyPc())
            return;
        auto it = CoopPcRole.find(pc);
        if (it != CoopPcRole.end() && it->second == role)
            return;
        for (auto i = CoopPcRole.begin(); i != CoopPcRole.end();) {   // dieselbe Rolle hatte vorher ein anderer PC
            if (i->second == role && i->first != pc)
                i = CoopPcRole.erase(i);
            else
                ++i;
        }
        CoopPcRole[pc] = role;
        SaveSyncLog("PC %s spielt als %s", pc.c_str(), role.c_str());
    }

    // Aktuelle Spieler-Kennung eines PCs (leer = nicht verbunden bzw. unbekannt)
    static std::string CoopRoleOfPc(const std::string& pc) {
        if (pc.empty())
            return std::string();
        if (pc == CoopMyPc())
            return CoopMe();
        auto it = CoopPcRole.find(pc);
        return it != CoopPcRole.end() ? it->second : std::string();
    }

    // Gehoert die Welt dieses Stands diesem PC? Ab v76 nach PC-Kennung; aeltere Staende (ohne srcpc) wie bisher nach Rolle.
    static bool CoopMetaMine(const CoopSaveMeta& m) {
        if (!m.srcpc.empty())
            return m.srcpc == CoopMyPc();
        return m.src.empty() || m.src == CoopMe();
    }

    // Schluessel der Partnerkopie <Kennung>__von_<Schluessel>: PC-Kennung, bei Staenden vor v76 die Rolle
    static std::string CoopSrcKey(const CoopSaveMeta& m) {
        return !m.srcpc.empty() ? m.srcpc : m.src;
    }

    // --- v76: Manifest (COOPFILES.TXT) - Groesse und CRC32 jeder Spieldatei eines Stands ------------------------------------

    static unsigned CoopCrc32(const std::uint8_t* p, size_t n, unsigned crc) {
        static unsigned table[256];
        static bool init = false;
        if (!init) {
            for (unsigned i = 0; i < 256; i++) {
                unsigned c = i;
                for (int k = 0; k < 8; k++)
                    c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
            init = true;
        }
        crc = ~crc;
        for (size_t i = 0; i < n; i++)
            crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
        return ~crc;
    }

    static bool CoopFileCrc(const std::string& path, long long& size, unsigned& crc) {
        size = 0;
        crc = 0;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return false;
        std::vector<std::uint8_t> buf(256 * 1024);
        size_t got;
        while ((got = fread(&buf[0], 1, buf.size(), f)) > 0) {
            crc = CoopCrc32(&buf[0], got, crc);
            size += (long long)got;
        }
        const bool ok = !ferror(f);
        fclose(f);
        return ok;
    }

    // Spieldateien: alles ausser GTs eigenen Dateien (COOP*.TXT) und Resten (*.tmp)
    static bool CoopIsGameFile(const std::string& name) {
        const std::string u = SaveSyncUpper(name);
        if (u.compare(0, 4, "COOP") == 0)
            return false;
        return !(u.size() > 4 && u.compare(u.size() - 4, 4, ".TMP") == 0);
    }

    struct CoopManifestFile {
        long long size = 0;
        unsigned crc = 0;
    };
    typedef std::map<std::string, CoopManifestFile> CoopManifest;   // Dateiname (gross) -> Groesse, CRC32

    static bool CoopManifestBuild(const std::string& dir, CoopManifest& m) {
        m.clear();
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        bool ok = true;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !CoopIsGameFile(fd.cFileName))
                continue;
            CoopManifestFile e;
            if (!CoopFileCrc(dir + fd.cFileName, e.size, e.crc))
                ok = false;
            m[SaveSyncUpper(fd.cFileName)] = e;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        return ok && !m.empty();
    }

    static std::string CoopManifestHash(const CoopManifest& m) {
        std::string s;
        for (auto const& e : m) {
            char b[300];
            _snprintf(b, sizeof(b), "%s|%lld|%08X\n", e.first.c_str(), e.second.size, e.second.crc);
            b[sizeof(b) - 1] = 0;
            s += b;
        }
        char h[16];
        _snprintf(h, sizeof(h), "%08X", CoopCrc32((const std::uint8_t*)s.data(), s.size(), 0));
        h[sizeof(h) - 1] = 0;
        return h;
    }

    static bool CoopManifestWrite(const std::string& dir, const CoopManifest& m) {
        std::string s = "v=1\n";
        for (auto const& e : m) {
            char b[300];
            _snprintf(b, sizeof(b), "f=%s|%lld|%08X\n", e.first.c_str(), e.second.size, e.second.crc);
            b[sizeof(b) - 1] = 0;
            s += b;
        }
        s += "end=1\n";
        return CoopWriteTextAtomic(dir + "COOPFILES.TXT", s);
    }

    static bool CoopManifestRead(const std::string& dir, CoopManifest& m) {
        m.clear();
        FILE* f = fopen((dir + "COOPFILES.TXT").c_str(), "r");
        if (!f)
            return false;
        char line[400];
        bool end = false;
        while (fgets(line, sizeof(line), f)) {
            std::string l = line;
            while (!l.empty() && (l[l.size() - 1] == '\n' || l[l.size() - 1] == '\r'))
                l.erase(l.size() - 1);
            if (l == "end=1") {
                end = true;
                continue;
            }
            if (l.compare(0, 2, "f=") != 0)
                continue;
            const size_t a = l.find('|', 2);
            const size_t b = a == std::string::npos ? a : l.find('|', a + 1);
            if (b == std::string::npos)
                continue;
            CoopManifestFile e;
            e.size = _atoi64(l.substr(a + 1, b - a - 1).c_str());
            e.crc = strtoul(l.substr(b + 1).c_str(), NULL, 16);
            m[SaveSyncUpper(l.substr(2, a - 2))] = e;
        }
        fclose(f);
        if (!end || m.empty()) {
            m.clear();
            return false;
        }
        return true;
    }

    // Manifest lesen; fehlt es (Stand vor v76), aus den Dateien bilden und dazuschreiben
    static bool CoopManifestEnsure(const std::string& dir, CoopManifest& m) {
        if (CoopManifestRead(dir, m))
            return true;
        if (!CoopManifestBuild(dir, m))
            return false;
        CoopManifestWrite(dir, m);
        return true;
    }

    // Stimmen die Spieldateien in dir mit dem Manifest ueberein - keine fehlt, keine zu viel, Groesse und CRC gleich?
    static bool CoopManifestCheck(const std::string& dir, const CoopManifest& want, std::string& why) {
        CoopManifest have;
        if (!CoopManifestBuild(dir, have) && have.empty()) {
            why = "keine lesbaren Spieldateien";
            return false;
        }
        for (auto const& e : want) {
            auto it = have.find(e.first);
            if (it == have.end()) {
                why = e.first + " fehlt";
                return false;
            }
            if (it->second.size != e.second.size || it->second.crc != e.second.crc) {
                why = e.first + " weicht ab (Groesse/Pruefsumme)";
                return false;
            }
        }
        for (auto const& e : have)
            if (!want.count(e.first)) {
                why = e.first + " gehoert nicht dazu";
                return false;
            }
        return true;
    }

    // Nur GTs eigene Zwischenordner (*.part, *.neu, *.alt) leeren und entfernen - nie einen Slot oder Archivstand
    static void CoopRemoveTempDir(const std::string& dirWithSlash) {
        std::string d = dirWithSlash;
        if (!d.empty() && d[d.size() - 1] == '\\')
            d.erase(d.size() - 1);
        const std::string u = SaveSyncUpper(d);
        auto ends = [&](const char* x) { const size_t n = strlen(x); return u.size() > n && u.compare(u.size() - n, n, x) == 0; };
        if (!ends(".PART") && !ends(".NEU") && !ends(".ALT"))
            return;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((d + "\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    continue;
                const std::string f = d + "\\" + fd.cFileName;
                SetFileAttributesA(f.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(f.c_str());
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        RemoveDirectoryA(d.c_str());
    }

    // Ordner beiseitelegen statt loeschen: <Ordner>_<Grund>_<Zeit>.part (Listen zeigen .part nicht, die Daten bleiben)
    static void CoopSetAside(const std::string& dirWithSlash, const char* why) {
        std::string d = dirWithSlash;
        if (!d.empty() && d[d.size() - 1] == '\\')
            d.erase(d.size() - 1);
        const std::string to = d + "_" + why + "_" + CoopNowText("sid") + ".part";
        const bool ok = MoveFileA(d.c_str(), to.c_str()) != 0;
        CoopArchiveIndexValid = false;   // v93
        SaveSyncLog("%s beiseitegelegt (%s)%s", d.c_str(), why, ok ? "" : " - UMBENENNEN FEHLGESCHLAGEN");
    }

    // v76 (S13): neue eigene Kennung - sekundengenau wie bisher, bei Gleichstand mit Zaehler. v93: auch in Durchlauf-Ordnern pruefen
    static std::string CoopNewSid(const std::string& prefix) {
        const std::string root = CoopArchiveRoot();
        const std::string base = prefix + CoopNowText("sid") + "_" + CoopMe();
        std::string sid = base;
        for (int k = 2; !CoopArchiveFind(sid).empty() || !CoopArchiveFind(sid + ".part").empty() || CoopDirExists(root + sid + "\\"); k++)
            sid = base + "-" + std::to_string(k);
        return sid;
    }

    // --- v93: Durchlauf -------------------------------------------------------------------------------------------------------
    // Kennung JJJJ-MM-TT_hh-mm-ss_<Host>_<Mitspieler> (Namen nur Buchstaben, Ziffern, -). Der Host legt sie beim gemeinsamen
    // neuen Spiel an (CoopNewGame.cpp schickt sie mit LOBBY newgame) bzw. bei der ersten gemeinsamen Sicherung eines Stands ohne
    // Durchlauf. Laden setzt den Durchlauf des Stands, der Mitspieler uebernimmt ihn aus den Paketen des Hosts.
    static std::string CoopCurrentRun;
    static std::string CoopPartnerNick;   // Spielername des Partners (Pakete: srcname, LOBBY hello nick)

    static std::string CoopRunNamePart(const std::string& s) {
        std::string r;
        for (char c : s)
            if (isalnum((unsigned char)c) || c == '-' || (unsigned char)c >= 0xC0)
                r += c;
        if (r.size() > 24)
            r.resize(24);
        return r.empty() ? std::string("Spieler") : r;
    }

    static std::string CoopRunNew(const std::string& hostName, const std::string& partnerName) {
        return CoopNowText("sid") + "_" + CoopRunNamePart(hostName) + "_" + CoopRunNamePart(partnerName);
    }

    // u307 (P472): wann das laufende Spiel begonnen hat ("Neues Spiel", Unix-Sekunden, Uhr des Hosts) - steht in COOPSYNC.TXT und reist mit jedem Speicher- und Ladeauftrag.
    // 0 = unbekannt (Staende aelterer Fassungen), dann bleibt alles wie vorher
    static long long CoopSpielBeginn = 0;

    static void CoopRunSet(const std::string& run, const char* why) {
        if (run == CoopCurrentRun)
            return;
        SaveSyncLog("Durchlauf %s (%s, vorher %s)", run.empty() ? "-" : run.c_str(), why, CoopCurrentRun.empty() ? "-" : CoopCurrentRun.c_str());
        CoopCurrentRun = run;
    }

    // Ordner eines Durchlaufs mit COOPRUN.TXT anlegen (einmal)
    static std::string CoopRunPcOf(const std::string& role) {   // PC-Kennung einer Rolle (ich selbst oder aus den Paketen)
        if (role == CoopMe())
            return CoopMyPc();
        for (auto const& e : CoopPcRole)
            if (e.second == role)
                return e.first;
        return std::string();
    }

    static void CoopRunFolderEnsure(const std::string& run) {
        if (run.empty())
            return;
        const std::string d = CoopArchiveRoot() + run + "\\";
        if (CoopFileExists(d + "COOPRUN.TXT"))
            return;
        CreateDirectoryA(d.c_str(), NULL);
        std::string host, partner;   // Namen aus der Kennung: Datum_Zeit_Host_Mitspieler
        const size_t a = run.find('_', 11);
        const size_t b = a == std::string::npos ? a : run.find('_', a + 1);
        if (b != std::string::npos) {
            host = run.substr(a + 1, b - a - 1);
            partner = run.substr(b + 1);
        }
        std::string s = "v=1\nrun=" + run + "\nhost=" + host + "\npartner=" + partner + "\nhostpc=" + CoopRunPcOf("HOST") +
            "\nangelegt=" + CoopNowText("time") + "\nvon=" + CoopMyPc() + "\nend=1\n";
        CoopWriteTextAtomic(d + "COOPRUN.TXT", s);
        CoopArchiveIndexValid = false;
        SaveSyncLog("Durchlauf-Ordner angelegt: coop_archiv\\%s", run.c_str());
    }

    // v76 (S2, S13): Archivstand einmal schreiben und pruefen - erst nach <Kennung>.part kopieren, Manifest der Quelle dazu
    // (meta: COOPSYNC.TXT dieses Archivstands), die Kopie gegen das Manifest pruefen, dann umbenennen. Gibt es den Stand schon,
    // bleibt er unveraendert. Rueckgabe: Dateien (vorhandener Stand: seine Dateien), -1 Fehler; mh = Manifest-Pruefsumme.
    // v93: neuer Stand in den Ordner seines Durchlaufs (run aus meta bzw. COOPSYNC.TXT der Quelle; ohne: Hauptordner)
    static int CoopArchiveDir(const std::string& from, const std::string& sid, const CoopSaveMeta* meta, std::string* mh) {
        const std::string existing = CoopArchiveFind(sid);
        if (!existing.empty()) {
            CoopManifest old;
            if (mh && CoopManifestEnsure(existing, old))
                *mh = CoopManifestHash(old);
            SaveSyncLog("Archiv %s gibt es schon - bleibt unveraendert", sid.c_str());
            return (int)old.size() > 0 ? (int)old.size() : 1;
        }
        std::string run = meta ? meta->run : std::string();
        if (!meta) {
            CoopSaveMeta src;
            if (CoopReadMeta(from, src))
                run = src.run;
        }
        std::string target = CoopArchivePath(sid, run);
        target.erase(target.size() - 1);   // ohne "\" (wie bisher)
        if (!run.empty() && target != CoopArchiveRoot() + sid)   // nicht im Hauptordner (technische Sicherung)
            CoopRunFolderEnsure(run);
        CoopManifest m;
        if (!CoopManifestBuild(from, m)) {
            SaveSyncLog("Archiv %s: Spieldateien in %s nicht lesbar", sid.c_str(), from.c_str());
            return -1;
        }
        const std::string part = target + ".part\\";
        CoopRemoveTempDir(part);   // Rest eines frueheren Versuchs
        const int n = CoopCopyDir(from, part);
        std::string why;
        if (n <= 0)
            why = "Kopie fehlgeschlagen";
        else {
            if (meta)
                CoopWriteMeta(part, *meta);
            if (!CoopManifestWrite(part, m))
                why = "Manifest nicht schreibbar";
            else
                CoopManifestCheck(part, m, why);
        }
        if (why.empty() && !MoveFileA((target + ".part").c_str(), target.c_str()))
            why = "Umbenennen fehlgeschlagen";
        CoopArchiveIndexValid = false;   // v93
        if (!why.empty()) {
            SaveSyncLog("Archiv %s FEHLGESCHLAGEN: %s (Rest bleibt in %s.part)", sid.c_str(), why.c_str(), sid.c_str());
            return -1;
        }
        if (!run.empty())
            SaveSyncLog("Archiv %s im Durchlauf %s", sid.c_str(), run.c_str());
        if (mh)
            *mh = CoopManifestHash(m);
        return n;
    }

    // Liegt der Stand eines Slots schon im Archiv (eigene Kopie oder Partnerkopie seiner Kennung)? v93: auch in Durchlauf-Ordnern
    static bool CoopSidArchived(const CoopSaveMeta& m) {
        if (m.sid.empty())
            return false;
        if (CoopMetaMine(m))
            return !CoopArchiveFind(m.sid).empty();
        return !CoopArchiveFind(m.sid + "__von_" + CoopSrcKey(m)).empty();
    }

    // Vor dem Ueberschreiben sichern, was nicht im Archiv liegt: Stand ohne Kennung (z. B. allein gespeichert) und - v76 - auch
    // einen Stand mit Kennung, deren Archiv fehlt (z. B. Archiv fehlgeschlagen).
    static void CoopBackupForeignSlot(int slot) {
        const std::string dir = CoopSlotDir(slot);
        if (!CoopDirExists(dir) || !CoopFileExists(dir + "SAVEINFO.SAV"))
            return;
        CoopSaveMeta m;
        const bool meta = CoopReadMeta(dir, m);
        if (meta && CoopSidArchived(m))
            return;
        // u299 (NB9): bei einem neuen Versuch nach einer Ablehnung laege der Stand schon im Archiv - nicht noch einmal
        static std::map<int, long long> gesichert;
        const long long stand = CoopFileUnixTime(dir + "SAVEINFO.SAV");
        if (stand != 0 && gesichert[slot] == stand)
            return;
        CoopSaveMeta b = meta ? m : CoopSaveMeta();
        b.sid = CoopNewSid("vorher_slot" + std::to_string(slot) + "_");
        b.kind = "vorher";
        b.name = CoopSlotName(slot);
        b.by = CoopMe();
        b.bypc = CoopMyPc();
        if (!meta) {
            b.src = CoopMe();
            b.srcpc = CoopMyPc();
            b.srcname = MyNickname.ToChar();
            b.stime = CoopFileUnixTime(dir + "SAVEINFO.SAV");
        }
        b.time = CoopNowText("time");
        b.slot = slot;
        const int n = CoopArchiveDir(dir, b.sid, &b, NULL);
        if (n > 0)
            gesichert[slot] = stand;   // u299 (NB9)
        SaveSyncLog("Slot %d enthielt einen Stand %s - vorher archiviert als %s (%d Dateien)", slot,
            meta ? ("ohne Archiv (" + m.sid + ")").c_str() : "ohne Kennung", b.sid.c_str(), n);
    }

    // Alle Dateien eines Slots entfernen (nur im Rueckfall von CoopSlotReplace - sein Inhalt ist dann im Archiv, wie bei Gothics
    // eigenem Dir_Clear vor dem Speichern)
    static void CoopClearSlotFiles(int slot) {
        const std::string d = CoopSlotDir(slot);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((d + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            const std::string f = d + fd.cFileName;
            SetFileAttributesA(f.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(f.c_str());
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }

    // v76 (S4): Slot sicher ersetzen. Wie Gothic (Dir_Clear vor dem Kopieren) bleibt nichts Altes liegen - etwa die Datei eines Levels,
    // den der neue Stand nie betreten hat -, und ein Absturz mitten im Kopieren laesst den alten Slot stehen. Ablauf: nicht
    // archivierten Inhalt sichern (vorher_...), neue Dateien nach savegameN.neu, gegen das Manifest der Quelle pruefen, eigene
    // Zusaetze (extra: Kennung, Held, Schnellleiste), dann savegameN -> .alt und .neu -> savegameN. Rueckgabe: Dateien, -1 Fehler.
    static int CoopSlotReplace(int slot, const std::string& from, const std::function<void(const std::string&)>& extra, std::string& why) {
        CoopManifest m;
        if (!CoopManifestEnsure(from, m)) {
            why = "Quelle ohne lesbare Spieldateien";
            return -1;
        }
        std::string base = CoopSlotDir(slot);
        base.erase(base.size() - 1);
        const std::string neu = base + ".neu", alt = base + ".alt";
        CoopBackupForeignSlot(slot);
        CoopRemoveTempDir(neu + "\\");
        if (CoopDirExists(alt + "\\")) {   // Rest eines abgebrochenen Tauschs: nie verwerfen, ins Archiv schieben
            const std::string rest = CoopArchiveRoot() + "rest_slot" + std::to_string(slot) + "_" + CoopNowText("sid") + ".part";
            MoveFileA(alt.c_str(), rest.c_str());
            SaveSyncLog("Rest eines frueheren Slot-Tauschs nach %s verschoben", rest.c_str());
        }
        const int n = CoopCopyDir(from, neu + "\\");
        if (n <= 0)
            why = "Kopie fehlgeschlagen";
        else
            CoopManifestCheck(neu + "\\", m, why);
        if (!why.empty()) {
            CoopRemoveTempDir(neu + "\\");
            return -1;
        }
        DeleteFileA((neu + "\\COOPFILES.TXT").c_str());   // im Slot ohne Manifest (extra aendert z. B. die Schnellleiste)
        if (extra)
            extra(neu + "\\");
        const bool hadSlot = CoopDirExists(base + "\\");
        if (hadSlot && !MoveFileA(base.c_str(), alt.c_str())) {
            // Slot laesst sich nicht umbenennen (Datei offen?) - wie Gothic leeren und hineinkopieren
            SaveSyncLog("Slot %d: Tausch nicht moeglich (Fehler %lu) - leeren und kopieren", slot, GetLastError());
            CoopClearSlotFiles(slot);
            const int k = CoopCopyDir(neu + "\\", base + "\\");
            CoopRemoveTempDir(neu + "\\");
            if (k <= 0) {
                why = "Kopie in den Slot fehlgeschlagen";
                return -1;
            }
            return k;
        }
        if (!MoveFileA(neu.c_str(), base.c_str())) {
            why = "Umbenennen fehlgeschlagen";
            if (hadSlot)
                MoveFileA(alt.c_str(), base.c_str());
            return -1;
        }
        if (hadSlot)
            CoopRemoveTempDir(alt + "\\");
        return n;
    }

    // Reservierter Slot fuer die naechste Auto-Sicherung: der am laengsten nicht beschriebene.
    static int CoopNextReservedSlot() {
        int best = CoopSaveSlots.empty() ? 9 : CoopSaveSlots[0];
        FILETIME bestTime = { 0xFFFFFFFF, 0xFFFFFFFF };
        for (int s : CoopSaveSlots) {
            WIN32_FILE_ATTRIBUTE_DATA a;
            if (!GetFileAttributesExA((CoopSlotDir(s) + "SAVEINFO.SAV").c_str(), GetFileExInfoStandard, &a))
                return s;   // leer
            if (CompareFileTime(&a.ftLastWriteTime, &bestTime) < 0) {
                bestTime = a.ftLastWriteTime;
                best = s;
            }
        }
        return best;
    }

    // --- Held sichern / wiederherstellen (v19) -----------------------------------------------------

    static void CoopForEachInvItem(std::vector<oCItem*>& out) {
        out.clear();
        player->inventory2.UnpackAllItems();
#if ENGINE >= Engine_G2
        // u3: G2/G2A haben eine Liste statt INV_MAX Kategorien (SDK oInventory.h; COOP-FIXES Abschnitt 6, Hinweis F2)
        for (zCListSort<oCItem>* n = player->inventory2.inventory.next; n; n = n->next)
            if (n->data)
                out.push_back(n->data);
#else
        for (int c = 0; c < INV_MAX; c++) {
            for (zCListSort<oCItem>* n = player->inventory2.inventory[c].next; n; n = n->next)
                if (n->data)
                    out.push_back(n->data);
        }
#endif
    }

    bool CoopSkriptHeld(int idx, bool mitHeld, const int* zahlen, int n, int& wert);   // u307 (P481): CoopDialogSync.cpp

    // u307 (P481): Traenke und Speisen mit Zeit (LeGo-Buffs, in Archolos 17). Fehlt eine der Funktionen, bleibt "arten" leer, und alles hier tut nichts
    struct CoopBuffs {
        int hat = -1, setze = -1, weg = -1, zeiger = -1, zeit = -1, ende = 0;   // BUFF_HAS, BUFF_APPLYEXT, BUFF_REMOVEALL, GETPTR, TIMERGT; Abstand von LCBUFF._ENDTIME
        std::vector<int> arten;                                                  // Symbolnummern der Buff-Instanzen
    };

    static const CoopBuffs& CoopBuffsLesen() {
        static CoopBuffs b;
        static int zahl = -1;
        const int n = parser ? parser->symtab.table.GetNum() : 0;
        if (n == zahl)
            return b;
        zahl = n;
        b = CoopBuffs();
        if (!n)
            return b;
        const int art = parser->GetIndex(zSTRING("LCBUFF")), feld = parser->GetIndex(zSTRING("LCBUFF._ENDTIME"));
        b.hat = parser->GetIndex(zSTRING("BUFF_HAS"));
        b.setze = parser->GetIndex(zSTRING("BUFF_APPLYEXT"));
        b.weg = parser->GetIndex(zSTRING("BUFF_REMOVEALL"));
        b.zeiger = parser->GetIndex(zSTRING("GETPTR"));
        b.zeit = parser->GetIndex(zSTRING("TIMERGT"));
        if (art < 0 || feld < 0 || b.hat < 0 || b.setze < 0 || b.weg < 0 || b.zeiger < 0 || b.zeit < 0)
            return b;
        zCPar_Symbol* klasse = parser->symtab.table[art];
        b.ende = parser->symtab.table[feld]->offset;
        for (int i = 0; i < n; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || s->type != zPAR_TYPE_INSTANCE || !(s->flags & zPAR_FLAG_CONST) || strchr(s->name.ToChar(), '.'))
                continue;
            zCPar_Symbol* p = s->parent;
            for (int k = 0; k < 4 && p && p != klasse; k++)
                p = p->parent;
            if (p == klasse)
                b.arten.push_back(i);
        }
        SaveSyncLog("Traenke mit Zeit: %d Arten in dieser Mod (P481)", (int)b.arten.size());
        return b;
    }

    static int CoopBuffRest(const CoopBuffs& b, int art) {   // Restzeit in ms, 0 = der eigene Held hat ihn nicht
        int jetzt = 0, griff = 0, zeiger = 0;
        if (!CoopSkriptHeld(b.hat, true, &art, 1, griff) || !griff || !CoopSkriptHeld(b.zeiger, false, &griff, 1, zeiger) || !zeiger || !CoopSkriptHeld(b.zeit, false, NULL, 0, jetzt))
            return 0;
        const int rest = *(int*)(zeiger + b.ende) - jetzt;
        return rest > 0 ? rest : 0;
    }

    static CoopHero CoopHeroCapture() {
        CoopHero h;
        if (!player)
            return h;
        for (int a = 0; a < NPC_ATR_MAX; a++)
            h.atr[a] = player->GetAttribute(a);
        h.level = player->level;
        h.exp = player->experience_points;
        h.expNext = player->experience_points_next_level;
        h.lp = player->learn_points;
        h.guild = player->GetGuild();
        h.trueGuild = player->GetTrueGuild();   // Othello verlegt das Feld (0x7A6 -> 0xA34), die Funktion ist angepasst
        for (int t = 1; t < NPC_TAL_MAX; t++) {
            h.talSkill[t] = player->GetTalentSkill(t);
            h.talValue[t] = player->GetTalentValue(t);
        }
        for (int i = 0; i < COOP_AIV_MAX; i++)
            h.aiv[i] = player->aiscriptvars[i];
        if (CoopNpcExtraCount() > 0) {   // u299 (NB7): Zusatzwerte des eigenen Helden
            h.hasExtra = true;
            for (int nr = 0; nr < CoopNpcExtraCount(); nr++) {
                const int wert = CoopNpcExtraGet(player, nr);
                if (wert != 0)
                    h.extra.push_back({ nr, wert });
            }
        }
#if ENGINE >= Engine_G2
        for (int i = 1; i < NPC_HITCHANCE_MAX; i++)   // u15
            h.hit[i] = player->GetHitChance(i);
        h.hasHit = true;
        CoopHeroVarsCapture(h.hvars);
#endif
        CoopHeroGuildCapture(h.gstate);   // u150 (P154)
        const zVEC3 p = player->GetPositionWorld();
        const zVEC3 a = player->GetAtVectorWorld();
        for (int k = 0; k < 3; k++) {
            h.pos[k] = p.n[k];
            h.at[k] = a.n[k];
        }
        h.world = CoopWorldName();
        h.hasPos = !h.world.empty();
        std::vector<oCItem*> inv;
        CoopForEachInvItem(inv);
        for (oCItem* it : inv) {
            CoopHeroItem e;
            e.inst = CoopItemInst(it);
            e.amount = CoopItemAmount(it);
            e.active = it->HasFlag(ITM_FLAG_ACTIVE) != 0;
            h.items.push_back(e);
        }
        for (int i = 0; i < oEDamageIndex_MAX; i++)   // u307 (P481)
            h.prot[i] = player->protection[i];
        h.hasProt = true;
        const CoopBuffs& buffs = CoopBuffsLesen();
        for (int art : buffs.arten)
            if (const int rest = CoopBuffRest(buffs, art))
                h.buffs.push_back(std::make_pair(std::string(parser->symtab.table[art]->name.ToChar()), rest));
        h.hasBuffs = true;
        h.valid = true;
        h.exact = true;   // v89: aktuelle Lage im laufenden Spiel
        return h;
    }

    // v76 (S11): ueber .tmp geschrieben, Fassung 2 mit Endmarke - ein halber Held (Gegenstaende fehlen) wird nie eingesetzt
    static void CoopHeroWrite(const std::string& dir, const CoopHero& h) {
        if (!h.valid)
            return;
        // u159 (P165): COOPHERO.TXT schreibt jeder PC nur fuer seinen eigenen Helden (eigene Sicherung, Uebernahme) - die PC-Kennung
        // zeigt beim Laden eines Slots mit fremder Welt, ob der Held darin der eigene ist
        std::string s = "v=2\npc=" + CoopMyPc() + "\natr=";
        char b[400];
        for (int a = 0; a < NPC_ATR_MAX; a++) {
            _snprintf(b, sizeof(b), "%d%s", h.atr[a], a + 1 < NPC_ATR_MAX ? "," : "\n");
            s += b;
        }
        _snprintf(b, sizeof(b), "level=%d\nexp=%lu\nexpnext=%lu\nlp=%lu\nguild=%d\ntrueguild=%d\ntal=", h.level, h.exp, h.expNext, h.lp, h.guild, h.trueGuild);
        s += b;
        for (int t = 1; t < NPC_TAL_MAX; t++) {
            _snprintf(b, sizeof(b), "%d:%d:%d;", t, h.talSkill[t], h.talValue[t]);
            s += b;
        }
        s += "\naiv=";
        for (int i = 0; i < COOP_AIV_MAX; i++) {
            _snprintf(b, sizeof(b), "%d%s", h.aiv[i], i + 1 < COOP_AIV_MAX ? "," : "\n");
            s += b;
        }
        if (h.hasExtra) {   // u299 (NB7): Zusatzwerte je NPC; CoopHeroRead liest Zeilen bis 1023 Zeichen
            size_t anfang = s.size();
            s += "nx=";
            for (auto const& e : h.extra) {
                _snprintf(b, sizeof(b), "%d:%d;", e.first, e.second);
                if (s.size() - anfang + strlen(b) > 900) {
                    s += "\n";
                    anfang = s.size();
                    s += "nx=";
                }
                s += b;
            }
            s += "\n";
        }
#if ENGINE >= Engine_G2
        if (h.hasHit) {   // u15
            s += "hit=";
            for (int i = 1; i < NPC_HITCHANCE_MAX; i++) {
                _snprintf(b, sizeof(b), "%d%s", h.hit[i], i + 1 < NPC_HITCHANCE_MAX ? "," : "\n");
                s += b;
            }
        }
        for (auto const& hv : h.hvars) {
            _snprintf(b, sizeof(b), "hvar=%s %d\n", hv.first.c_str(), hv.second);
            b[sizeof(b) - 1] = 0;
            s += b;
        }
#endif
        for (auto const& g : h.gstate)   // u150 (P154)
            s += "gs=" + g + "\n";
        if (h.hasPos) {
            _snprintf(b, sizeof(b), "pos=%.1f,%.1f,%.1f\nat=%.4f,%.4f,%.4f\nworld=%s\n", h.pos[0], h.pos[1], h.pos[2], h.at[0], h.at[1], h.at[2], h.world.c_str());
            b[sizeof(b) - 1] = 0;
            s += b;
        }
        for (auto const& e : h.items) {
            _snprintf(b, sizeof(b), "item=%s %d %d\n", e.inst.c_str(), e.amount, e.active ? 1 : 0);
            b[sizeof(b) - 1] = 0;
            s += b;
        }
        if (h.hasProt) {   // u307 (P481): Schutzwerte
            s += "prot=";
            for (int i = 0; i < oEDamageIndex_MAX; i++) {
                _snprintf(b, sizeof(b), "%d%s", h.prot[i], i + 1 < oEDamageIndex_MAX ? "," : "\n");
                s += b;
            }
        }
        if (h.hasBuffs) {   // u307 (P481): Traenke mit Zeit, NAME:REST;
            s += "buff=";
            for (auto const& e : h.buffs) {
                _snprintf(b, sizeof(b), "%s:%d;", e.first.c_str(), e.second);
                s += b;
            }
            s += "\n";
        }
        s += "end=1\n";
        if (!CoopWriteTextAtomic(dir + "COOPHERO.TXT", s))
            SaveSyncLog("COOPHERO.TXT in %s nicht schreibbar", dir.c_str());
    }

    static bool CoopHeroRead(const std::string& dir, CoopHero& h) {
        FILE* f = fopen((dir + "COOPHERO.TXT").c_str(), "r");
        if (!f)
            return false;
        char line[1024];
        bool any = false;
        int ver = 1;
        bool end = false;
        while (fgets(line, sizeof(line), f)) {
            std::string l = line;
            while (!l.empty() && (l[l.size() - 1] == '\n' || l[l.size() - 1] == '\r'))
                l.erase(l.size() - 1);
            const size_t eq = l.find('=');
            if (eq == std::string::npos)
                continue;
            const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
            if (k == "v") ver = atoi(v.c_str());   // v76
            else if (k == "end") end = true;
            else if (k == "atr") {
                int a = 0;
                for (const char* p = v.c_str(); *p && a < NPC_ATR_MAX; a++) {
                    h.atr[a] = atoi(p);
                    p = strchr(p, ',');
                    if (!p) break;
                    p++;
                }
                any = true;
            }
            else if (k == "level") h.level = atoi(v.c_str());
            else if (k == "exp") h.exp = strtoul(v.c_str(), NULL, 10);
            else if (k == "expnext") h.expNext = strtoul(v.c_str(), NULL, 10);
            else if (k == "lp") h.lp = strtoul(v.c_str(), NULL, 10);
            else if (k == "guild") h.guild = atoi(v.c_str());
            else if (k == "trueguild") h.trueGuild = atoi(v.c_str());
            else if (k == "pc") h.pc = v;   // u159 (P165)
            else if (k == "gs") h.gstate.push_back(v);   // u150 (P154)
            else if (k == "tal") {
                size_t s = 0;
                while (s < v.size()) {
                    size_t e = v.find(';', s);
                    if (e == std::string::npos) e = v.size();
                    int t = 0, sk = 0, va = 0;
                    if (sscanf(v.substr(s, e - s).c_str(), "%d:%d:%d", &t, &sk, &va) == 3 && t > 0 && t < NPC_TAL_MAX) {
                        h.talSkill[t] = sk;
                        h.talValue[t] = va;
                    }
                    s = e + 1;
                }
            }
            else if (k == "nx") {   // u299 (NB7): Zusatzwerte je NPC, mehrere Zeilen moeglich
                h.hasExtra = true;
                size_t s2 = 0;
                while (s2 < v.size()) {
                    size_t e = v.find(';', s2);
                    if (e == std::string::npos) e = v.size();
                    int nr = 0, wert = 0;
                    if (sscanf(v.substr(s2, e - s2).c_str(), "%d:%d", &nr, &wert) == 2)
                        h.extra.push_back({ nr, wert });
                    s2 = e + 1;
                }
            }
            else if (k == "aiv") {
                int i = 0;
                for (const char* p = v.c_str(); *p && i < COOP_AIV_MAX; i++) {
                    h.aiv[i] = atoi(p);
                    p = strchr(p, ',');
                    if (!p) break;
                    p++;
                }
            }
#if ENGINE >= Engine_G2
            else if (k == "hit") {   // u15
                int i = 1;
                for (const char* p = v.c_str(); *p && i < NPC_HITCHANCE_MAX; i++) {
                    h.hit[i] = atoi(p);
                    p = strchr(p, ',');
                    if (!p) break;
                    p++;
                }
                h.hasHit = true;
            }
            else if (k == "hvar") {
                char nm[128];
                int val = 0;
                if (sscanf(v.c_str(), "%127s %d", nm, &val) == 2)
                    h.hvars.push_back({ std::string(nm), val });
            }
#endif
            else if (k == "prot") {   // u307 (P481): Schutzwerte; hasProt nur, wenn alle da sind
                int a = 0;
                bool ganz = true;
                for (const char* p = v.c_str(); *p && a < oEDamageIndex_MAX; a++) {
                    char* ende = NULL;
                    const long wert = strtol(p, &ende, 10);
                    if (ende == p) {
                        ganz = false;
                        break;
                    }
                    h.prot[a] = (int)wert;
                    p = strchr(ende, ',');
                    if (!p) {
                        a++;   // u311 (P506): auch der letzte Wert zaehlt, hinter ihm steht kein Komma. Bis u310 galt die Zeile nie als vollstaendig, und der Mitspieler behielt die Schutzwerte des Hosts
                        break;
                    }
                    p++;
                }
                if (ganz && a == oEDamageIndex_MAX)
                    h.hasProt = true;
            }
            else if (k == "buff") {   // u307 (P481): Traenke mit Zeit, NAME:REST;
                h.hasBuffs = true;
                size_t s2 = 0;
                while (s2 < v.size()) {
                    size_t e = v.find(';', s2);
                    if (e == std::string::npos)
                        e = v.size();
                    const size_t d = v.rfind(':', e);
                    if (d != std::string::npos && d > s2) {
                        const int rest = atoi(v.substr(d + 1, e - d - 1).c_str());
                        if (rest > 0)
                            h.buffs.push_back({ v.substr(s2, d - s2), rest });
                    }
                    s2 = e + 1;
                }
            }
            else if (k == "pos") {
                if (sscanf(v.c_str(), "%f,%f,%f", &h.pos[0], &h.pos[1], &h.pos[2]) == 3)
                    h.hasPos = true;
            }
            else if (k == "at") {
                sscanf(v.c_str(), "%f,%f,%f", &h.at[0], &h.at[1], &h.at[2]);
            }
            else if (k == "world") {
                h.world = v;
            }
            else if (k == "item") {
                char inst[128];
                int amount = 1, active = 0;
                if (sscanf(v.c_str(), "%127s %d %d", inst, &amount, &active) >= 2) {
                    CoopHeroItem e;
                    e.inst = inst;
                    e.amount = amount > 0 ? amount : 1;
                    e.active = active != 0;
                    h.items.push_back(e);
                }
            }
        }
        fclose(f);
        if (any && ver >= 2 && !end) {   // v76: abgebrochen geschrieben
            SaveSyncLog("COOPHERO.TXT in %s ist unvollstaendig (ohne Endmarke) - nicht verwendet", dir.c_str());
            any = false;
            h = CoopHero();
        }
        h.valid = any;
        return any;
    }

    // v89 Platz neben dem Helden des Stands (CoopFloorBelow, CoopClearLine, CoopPlaceBesideHost): u10 nach CoopPlace.cpp

    void CoopMissionReset(int quietMs);   // u96: CoopDialogSync.cpp - Missions-Gegenstaende nach der Uebernahme neu zaehlen

    // u168 (P175): Lage des Helden dieses Stands, gemerkt beim ersten Einsetzen nach einem Laden (LoadBegin vergisst sie). In langen
    // Testlaeufen wurde der eigene Held nach dem Laden ein zweites Mal eingesetzt. Da stand der Spieler
    // schon an der eigenen Lage, die galt als die des Helden des Stands, die eigene Lage als "zu nah" - der Held kam 2,5 m daneben an den
    // Rand einer Klippe, lief nach der Uebernahme in seiner Blickrichtung aus und starb am Sturz (24 m). Jedes weitere Einsetzen ohne Laden
    // dazwischen misst jetzt gegen dieselbe Lage. Allgemein.
    static oCNpc* StandHeroNpc = NULL;
    static zVEC3 StandHeroPos, StandHeroAt;

    void CoopSaveSyncStandHeroForget() {
        StandHeroNpc = NULL;
    }

    static bool CoopStandHeroRef(zVEC3& pos, zVEC3& at) {
        const bool again = StandHeroNpc != NULL && StandHeroNpc == player;
        if (!again) {
            StandHeroNpc = player;
            StandHeroPos = player->GetPositionWorld();
            StandHeroAt = player->GetAtVectorWorld();
        }
        pos = StandHeroPos;
        at = StandHeroAt;
        return again;
    }

    // v22/v89: eigene Lage wiederherstellen (nur in derselben Welt). v23: NICHT ueber ResetPos - der vtable-Platz ist unter Othello eine
    // andere Funktion mit zwei Argumenten (Absturz), siehe CoopResetPosSafe. v25: hier (evtl. noch im Lade-Rueckruf) nur versetzen; die
    // Bewegung setzt das Original-ResetPos im ersten Spielbild danach an derselben Stelle zurueck (HandleMoveReset) - sonst konnte man sich
    // nicht bewegen (Test v24). v89: nur die eigene Lage GENAU dieses Stands, und nur mit Abstand zum Helden des Stands - sonst daneben
    // (CoopPlaceBesideHost). u168: eigene Funktion (Testschritt)
    static std::string CoopHeroPlace(const CoopHero& h, const zVEC3& hostPos, const zVEC3& hostAt) {
        std::string lage;
        PendingMoveReset = true;
        bool placed = false;
        const char* why = "keine eigene Lage";
        if (h.hasPos && h.world == CoopWorldName()) {
            const float ex = h.pos[0] - hostPos.n[0], ey = h.pos[1] - hostPos.n[1], ez = h.pos[2] - hostPos.n[2];
            const float d = sqrtf(ex * ex + ey * ey + ez * ez);
            if (!h.exact)
                why = "Lage aus einem anderen Stand";
            else if (d < 150.f)
                why = "eigene Lage zu nah am Helden des Stands";
            else {
                const zVEC3 p(h.pos[0], h.pos[1], h.pos[2]);
                player->SetCollDet(FALSE);
                player->SetPositionWorld(p);
                player->SetCollDet(TRUE);
                const zVEC3 a(h.at[0], h.at[1], h.at[2]);
                if (a.n[0] != 0.f || a.n[2] != 0.f)
                    player->SetHeadingAtWorld(a);
                lage = "eigene Lage wiederhergestellt";
                placed = true;
            }
        }
        else if (h.hasPos)
            why = "Lage aus anderer Welt";
        if (!placed) {
            std::string how;
            CoopPlaceBesideHost(hostPos, hostAt, how);
            lage = std::string(why) + " - " + how;
        }
        return lage;
    }

    // u168 (P175): Testschritt "Eigener Held erneut eingesetzt" (CoopSelfTest.cpp) - nur die Lage, wie beim zweiten Einsetzen: Der Held
    // des Stands stand beim Laden 10 m seitlich, der eigene steht schon an seiner Lage. Danach der alte Merker und die alte Stelle
    bool CoopSaveSyncTestHeroAgain(float& moved, std::string& how) {
        if (!player)
            return false;
        oCNpc* keepNpc = StandHeroNpc;
        const zVEC3 keepPos = StandHeroPos, keepAt = StandHeroAt;
        const zVEC3 here = player->GetPositionWorld(), at = player->GetAtVectorWorld();
        StandHeroNpc = player;
        StandHeroPos = zVEC3(here.n[0] + 1000.f, here.n[1], here.n[2]);
        StandHeroAt = at;
        CoopHero h;
        h.valid = true;
        h.exact = true;
        h.hasPos = true;
        for (int i = 0; i < 3; i++) {
            h.pos[i] = here.n[i];
            h.at[i] = at.n[i];
        }
        h.world = CoopWorldName();
        zVEC3 hp, ha;
        const bool again = CoopStandHeroRef(hp, ha);
        how = CoopHeroPlace(h, hp, ha) + (again ? "" : " (nicht als erneutes Einsetzen erkannt)");
        moved = CoopDist(player->GetPositionWorld(), here);
        if (moved > 5.f) {
            player->SetCollDet(FALSE);
            player->SetPositionWorld(here);
            player->SetCollDet(TRUE);
            player->SetHeadingAtWorld(at);
        }
        StandHeroNpc = keepNpc;
        StandHeroPos = keepPos;
        StandHeroAt = keepAt;
        return true;
    }

    // Auf den (frisch geladenen) Helden anwenden. Eigene Aenderungen laufen unter WorldSyncApplying,
    // damit die Welt-Sync-Hooks (Inventar, Welt) sie nicht als Spieleraktion melden.
    static void CoopHeroApply(const CoopHero& h) {
        if (!player)
            return;
        // v89: Lage des Helden dieses Stands (bei der Uebernahme der Host) - vor allem anderen merken. u168 (P175): nur beim ersten Einsetzen
        // nach dem Laden, ein weiteres misst gegen dieselbe Lage
        zVEC3 hostPos, hostAt;
        const bool again = CoopStandHeroRef(hostPos, hostAt);
        if (!h.valid) {   // kein eigener Held gefunden: der Held aus dem Stand bleibt - aber nicht genau auf dem Host
            std::string how;
            PendingMoveReset = true;
            CoopPlaceBesideHost(hostPos, hostAt, how);
            SaveSyncLog("kein eigener Held - Held aus dem Stand bleibt, %s", how.c_str());
            return;
        }
        WorldSyncApplying++;
        // u91 (Dauerlauf u90: beim Client nach jeder Uebernahme beim ersten Ziehen ein geloeschtes Schwert in ZS_SWORD, Zaehler
        // -998): die Uebernahme laedt den Stand des Hosts, dessen Held oft die Waffe gezogen hat. Hier wurde das Schwert aus dem
        // Inventar genommen und geloescht, waehrend ZS_RIGHTHAND es noch hielt; beim naechsten Ziehen tauschte SetWeaponMode2 es nach
        // ZS_SWORD. Jetzt zuerst wegstecken (die Waffe geht in ihren Inventar-Slot, UnequipItem nimmt sie dort heraus) und die Haende
        // leeren: ein Gegenstand des Inventars in einem Slot ausserhalb des Inventars (Hand) kommt mit RemoveFromSlot(slot, 0) aus
        // Slot und Welt (G2A 0x0074A340, G1 0x006A5F50: nur der Verweis des Slots wird frei), der des Inventars bleibt bis zum
        // Ablegen. Allgemein.
        const int weaponMode = player->GetWeaponMode();
        if (weaponMode != NPC_WEAPON_NONE)
            player->SetWeaponMode2(NPC_WEAPON_NONE);
        int hands = 0;
        for (int i = 0; i < player->invSlot.GetNumInList(); i++) {
            TNpcSlot* s = player->invSlot.GetSafe(i);
            if (!s || !s->vob || s->inInventory || !CoopInInventory(player, s->vob))
                continue;
#if ENGINE >= Engine_G2
            player->RemoveFromSlot(s, FALSE, TRUE);
#else
            player->RemoveFromSlot(s, FALSE);
#endif
            hands++;
        }
        if (weaponMode != NPC_WEAPON_NONE || hands)
            SaveSyncLog("eigener Held: vorher Waffe weggesteckt (Modus %d), %d Gegenstand/Gegenst\xE4nde aus den H\xE4nden", weaponMode, hands);
        std::vector<oCItem*> inv;
        CoopForEachInvItem(inv);
        for (oCItem* it : inv)
            if (it->HasFlag(ITM_FLAG_ACTIVE))
                player->UnequipItem(it);
        // u93 (P117, Dauerlauf u92: wieder ein geloeschtes Schwert in ZS_SWORD, Zaehler -998, beim ersten Ziehen 70 s nach einer
        // Uebernahme - ohne gezogene Waffe und ohne Gegenstand des Inventars in den Haenden): nach dem Ablegen jeden Slot pruefen. Haelt
        // einer noch einen Gegenstand des Inventars (Guertel, Ruecken, Schild), kommt er mit RemoveFromSlot(slot, 0) heraus (bei Inventar-
        // Slots nimmt das das Modell vom Knoten und gibt nur den Verweis des Slots frei). Haelt eine Hand etwas, das nicht im Inventar
        // steht (vom Helden des geladenen Stands), hielt es bis jetzt nur der Slot - SetWeaponMode2 gab es beim Ziehen frei und legte das
        // geloeschte Objekt nach ZS_SWORD. Jetzt mit eigenem Verweis aus dem Slot nehmen und den Verweis freigeben (es bleibt, wenn noch
        // jemand es haelt, z. B. oCNpc::interactItem - SetInteractItem zaehlt mit). Allgemein.
        int leftInv = 0, foreign = 0;
        std::string slotsText;
        for (int i = 0; i < player->invSlot.GetNumInList(); i++) {
            TNpcSlot* s = player->invSlot.GetSafe(i);
            if (!s || !s->vob)
                continue;
            zCVob* v = s->vob;
            const bool mine = CoopInInventory(player, v);
            if (!mine && s->inInventory)
                continue;   // kein Gegenstand des Inventars in einem Inventar-Slot - bleibt
            if (slotsText.size() < 300)
                slotsText += (slotsText.empty() ? "" : ", ") + std::string(s->name.ToChar()) + "=" + CoopVobLabel(v) + (mine ? "" : " (nicht im Inventar)");
            if (!mine)
                v->AddRef();
#if ENGINE >= Engine_G2
            player->RemoveFromSlot(s, FALSE, TRUE);
#else
            player->RemoveFromSlot(s, FALSE);
#endif
            if (mine)
                leftInv++;
            else {
                v->Release();
                foreign++;
            }
        }
        if (leftInv || foreign)
            SaveSyncLog("eigener Held: nach dem Ablegen %d Gegenstand/Gegenst\xE4nde des Inventars und %d fremde noch in Slots (%s) - herausgenommen",
                leftInv, foreign, slotsText.c_str());
        // u307 (P481): Traenke mit Zeit gehoeren dem Helden aus dem geladenen Stand, nicht mir. Beenden, solange er noch seine Nummer (NPC_GETID) hat; seine Werte ersetzen wir gleich
        const CoopBuffs& buffs = CoopBuffsLesen();
        int egal = 0, buffsAn = 0;
        for (int art : buffs.arten)
            CoopSkriptHeld(buffs.weg, true, &art, 1, egal);
        CoopForEachInvItem(inv);
        int removed = 0;
        for (oCItem* it : inv) {
            oCItem* r = player->RemoveFromInv(it, CoopItemAmount(it));
            if (r) {
                ogame->GetGameWorld()->RemoveVob(r);
                removed++;
            }
        }

        player->level = h.level;
        player->experience_points = h.exp;
        player->experience_points_next_level = h.expNext;
        player->learn_points = h.lp;
        player->SetGuild(h.guild);
        player->SetTrueGuild(h.trueGuild);
        for (int t = 1; t < NPC_TAL_MAX; t++) {
            // v21: GetTalent* liefert -1 fuer Talente, die es nicht gibt (G1: 12-16) - nicht anlegen
            if (h.talSkill[t] >= 0)
                player->SetTalentSkill(t, h.talSkill[t]);
            if (h.talValue[t] >= 0)
                player->SetTalentValue(t, h.talValue[t]);
        }
        // u307 (P481): LeGo merkt sich in AIVAR[AIV_TALENT] die Nummer des NPCs in dieser Welt (NPC_GETID; Archolos, LoA, Xeres). Mit der Nummer aus dem eigenen Stand gehoerte er zu einem
        // anderen NPC oder zu keinem, und ein Trank fand den Helden beim Ablaufen nicht mehr
        int nummer = -1;
        if (parser->GetIndex(zSTRING("NPC_GETID")) >= 0)
            if (zCPar_Symbol* s = parser->GetSymbol(zSTRING("AIV_TALENT")))
                s->GetValue(nummer, 0);
        for (int i = 0; i < COOP_AIV_MAX; i++)
            if (i != nummer)
                player->aiscriptvars[i] = h.aiv[i];
        for (auto const& e : h.buffs) {   // eigene Traenke laufen mit der Restzeit weiter; die Werte setzen wir unten fest, der Bonus zaehlt also nur einmal
            const int zahlen[] = { parser->GetIndex(zSTRING(e.first.c_str())), e.second, 0, 0 };   // BUFF, TIME, REFRESH, ADDTIME
            if (std::find(buffs.arten.begin(), buffs.arten.end(), zahlen[0]) != buffs.arten.end() && CoopSkriptHeld(buffs.setze, true, zahlen, 4, egal))
                buffsAn++;
        }

        int added = 0, equipped = 0;
        for (auto const& e : h.items) {
            const int idx = parser->GetIndex(zSTRING(e.inst.c_str()));
            if (idx < 0)
                continue;
            int left = e.amount;
            while (left > 0) {
                oCItem* it = CreateCoopItem(idx);
                if (!it)
                    break;
                const bool multi = (it->flags & ITM_FLAG_MULTI) != 0;
                it->amount = multi ? left : 1;
                left -= it->amount;
                oCItem* inInv = player->PutInInv(it);
                added++;
                if (e.active && inInv && !inInv->HasFlag(ITM_FLAG_ACTIVE)) {
                    // u303 (P453): Runen und Schriftrollen mit Equip. EquipItem (G2A 0x007323C0) setzt bei ihnen nur den Merker "angelegt",
                    // ins Zauberbuch traegt sie allein Equip ein (0x00739C90 -> oCMag_Book::Register). Nach jedem Beitritt lagen dem Client
                    // so alle Zauber nicht mehr auf den Tasten, bis er sie ab- und wieder anlegte. Allgemein (G1/G2, Mods)
                    if (inInv->mainflag & ITM_CAT_RUNE)
                        player->Equip(inInv);
                    else
                        player->EquipItem(inInv);
                    equipped++;
                }
                if (!multi && e.active)
                    break;   // nur ein Stueck ist ausgeruestet, Rest kommt als eigener Eintrag
            }
        }
        // Werte zuletzt (Maximalwerte vor den aktuellen)
        player->SetAttribute(NPC_ATR_HITPOINTSMAX, h.atr[NPC_ATR_HITPOINTSMAX]);
        player->SetAttribute(NPC_ATR_MANAMAX, h.atr[NPC_ATR_MANAMAX]);
        for (int a = 0; a < NPC_ATR_MAX; a++)
            player->SetAttribute(a, h.atr[a]);
#if ENGINE >= Engine_G2
        // u15: Trefferchancen und gelernte Fertigkeiten des eigenen Helden - nach dem Anlegen (ON_EQUIP der Gegenstaende ist durch)
        if (h.hasHit)
            for (int i = 1; i < NPC_HITCHANCE_MAX; i++)
                player->SetHitChance(i, h.hit[i]);
        const int hv = CoopHeroVarsApply(h.hvars);
        SaveSyncLog("eigener Held: %s, %d Heldenwerte in Skriptvariablen", h.hasHit ? "Trefferchancen" : "keine Trefferchancen (alter Stand)", hv);
        // u299 (NB7): Zusatzwerte je NPC - erst hier, das Anlegen einer Waffe schreibt in New Balance Bogen und Armbrust neu
        if (h.hasExtra && CoopNpcExtraCount() > 0) {
            for (int nr = 0; nr < CoopNpcExtraCount(); nr++)
                CoopNpcExtraSet(player, nr, 0);
            for (auto const& e : h.extra)
                CoopNpcExtraSet(player, e.first, e.second);
            SaveSyncLog("eigener Held: %d Zusatzwerte zurueckgesetzt", (int)h.extra.size());
        }
#endif
        // u307 (P481): Anlege-Skripte (B_ADDFIGHTSKILL) haben den Kampfstil aus der Trefferchance des fremden Helden gesetzt - Talente noch einmal, danach die Schutzwerte
        for (int t = 1; t < NPC_TAL_MAX; t++) {
            if (h.talSkill[t] >= 0)
                player->SetTalentSkill(t, h.talSkill[t]);
            if (h.talValue[t] >= 0)
                player->SetTalentValue(t, h.talValue[t]);
        }
        if (h.hasProt)
            for (int i = 0; i < oEDamageIndex_MAX; i++)
                player->protection[i] = h.prot[i];
        SaveSyncLog("eigener Held: %d von %d Traenken mit Zeit laufen weiter, Schutzwerte %s (P481)", buffsAn, (int)h.buffs.size(), h.hasProt ? "gesetzt" : "wie im geladenen Stand");
        std::string guildText;
        if (CoopHeroGuildApply(h.gstate, guildText) >= 0)   // u150 (P154)
            SaveSyncLog("eigener Gildenfortschritt: %s", guildText.c_str());
        else
            SaveSyncLog("eigener Gildenfortschritt: alter Stand ohne Angaben, es bleibt der aus dem geladenen Stand");
        WorldSyncApplying--;
        CoopMissionReset(3000);   // u96: der eigene Held kam mit seinen Missions-Gegenstaenden zurueck - nicht als Aenderung spiegeln

        CoopLookApplyOwn("eigener Held wiederhergestellt");   // v55: gewaehltes Aussehen (CoopLook.cpp)

        const std::string lage = CoopHeroPlace(h, hostPos, hostAt);   // v22/v89, u168 (P175)
        SaveSyncLog("eigener Held wiederhergestellt: Stufe %d, HP %d/%d, %d Gegenstaende (%d ausgeruestet), vorher %d entfernt, %s%s", h.level,
            h.atr[NPC_ATR_HITPOINTS], h.atr[NPC_ATR_HITPOINTSMAX], added, equipped,
            removed, lage.c_str(), again ? " (erneut eingesetzt, Bezug: Held des Stands beim Laden)" : "");
    }

    // --- Pruefen, ob gerade gespeichert werden darf -------------------------------------------------

    bool CoopKamerafahrtLaeuft(std::string* name);   // CoopWorldSync.cpp (u219)
    bool CoopAblaufLaeuft(long long withinMs);       // CoopDialogSync.cpp (u243, P290)

    // u247 (P297, Xeres-Testlauf 10.11.): Coop-Testlauf "Kamerafahrt beim Speichern" (P136) - nur die Kamerafahrt, die der Testlauf selbst
    // gestartet hat, haelt seine Testsicherung nicht auf. Seit u243 (P290) wartet jede Sicherung in einer Kamerafahrt: der Schritt danach
    // fiel immer aus, die Fahrt lief noch beim Betreten einer Welt ("gemeinsame Sicherung jetzt nicht (Kamerafahrt EVT_STARTKAMERA)"),
    // und beide Betreten-Schritte scheiterten
    static std::string TestSaveAllowCam;

    // u243 (P290, Archolos-Lauf b368 am 09.11., Nutzer: "Archolos buggt gerade oder": bei 115 s trat der Client bei, der Host machte die
    // gemeinsame Sicherung - das Spiel stand 3 s. Eben hatte der Kapitaens-Ablauf begonnen (Q101_CAPTAIN_CUTSCENEENABLE 1 -> 2, gleich darauf
    // SHIP_CAPITAN_01). Danach holten Archolos' Frame-Funktionen (LeGo, alle 75 ms) die verpassten Takte auf einmal nach, der Zaehler sprang
    // auf 7: die Kapitaens-Szene fiel beim Host aus, sein Ablauf begann gleich das Finale, der Client spielte die Szene, und P287 spielte
    // seine Kameras 30 s spaeter beim Host nach): im Einzelspiel speichert Gothic in einer Kamerafahrt nicht (u138, u219). Jetzt warten alle
    // Sicherungen des Coops (eigene, Auto-Sicherung, Mitspeichern, Beitritt), solange eine Kamerafahrt laeuft oder ein Ablauf-Zaehler der
    // Mod sich binnen 2 min aenderte. Notbremsen: eine Kamerafahrt, die laenger als 5 min laeuft, und ein Ablauf, der ohne Pause laenger als
    // 10 min laeuft, halten nicht mehr auf
    static bool CoopSzeneSperrt(std::string& why) {
        static std::string camName;
        static long long camSeit = 0, ablaufSeit = 0;
        const long long now = GetCurrentMs();
        std::string cam;
        if (CoopKamerafahrtLaeuft(&cam) && !(!cam.empty() && cam == TestSaveAllowCam)) {   // u247 (P297)
            if (cam != camName) {
                camName = cam;
                camSeit = now;
            }
            if (now - camSeit < 300000) {
                why = CoopTr("Kamerafahrt ", "camera ride ") + cam;
                return true;
            }
        }
        else
            camName.clear();
        if (CoopAblaufLaeuft(120000)) {
            if (!ablaufSeit)
                ablaufSeit = now;
            if (now - ablaufSeit < 600000) {
                why = CoopTr("Szene der Mod l" "\xE4" "uft", "mod scene running");
                return true;
            }
        }
        else
            ablaufSeit = 0;
        return false;
    }

    bool CoopNbActive();   // Mods/ModNewBalance.cpp

    // u299 (NB20): New Balance prueft beim Speichern mehr als seinen Merker (Binaercode der Hotfix-Fassung 15.10., 0x1023CCE0): eine Kamera, in
    // der sich der Held nicht bewegen darf, Zwischensequenz, Arenakampf, Arbeit an einem Geraet (Esse, Amboss ...). Ohne diese Abfragen
    // versuchte es der Coop alle 5 s, und jedes Mal erschien die Meldung der Mod. 0 = nichts davon
    static int CoopModSperreSonst() {
        static const char* const namen[3] = { "BHEROISINCUTSCENE", "RX_ARENABATTLESTARTED", "PLAYER_MOBSI_PRODUCTION" };
        if (!parser || !CoopNbActive())
            return 0;
        for (int i = 0; i < 3; i++) {
            zCPar_Symbol* s = parser->GetSymbol(zSTRING(namen[i]));
            int v = 0;
            if (s)
                s->GetValue(v, 0);
            if (v != 0)
                return i + 1;
        }
        zCAICamera* cam = zCAICamera::GetCurrent();
        return cam && !cam->playerIsMovable ? 4 : 0;
    }

    // u299 (NB9): verbietet die Mod das Speichern gerade? New Balance ersetzt CGameManager::Write_Savegame und lehnt ab (nur Meldung,
    // kein Speichern) bei gezogener Waffe, im Kampf, bei einem Boss und an manchen Orten; der Merker "saveFlag" ist dann 0. Ohne
    // "saveFlag" im Profil (Spiele ohne diese Mod) gilt hier nichts.
    static bool CoopModSperrtSpeichern() {
        const std::string& flag = CoopModSaveFlag();
        if (flag.empty() || !parser)
            return false;
        zCPar_Symbol* sym = parser->GetSymbol(zSTRING(flag.c_str()));
        if (!sym)
            return false;
        int v = 0;
        sym->GetValue(v, 0);
        return v == 0 || CoopModSperreSonst() != 0;   // u299 (NB20)
    }

    // u299 (NB17): warum die Mod gerade ablehnt - fuer Meldung, Log und Coop-Test. New Balance: Skript RX_CheckCanSavePlace (jede Sekunde) und
    // PERFRAME; oHERO_STATUS_THR/FGT heisst Gegner in der Naehe bzw. Kampf
    // u299 (NB19): Der Merker steht bis zu einer Sekunde laenger auf "nein" als sein Grund (RX_CheckCanSavePlace laeuft nur jede Sekunde). Darum
    // merkt sich der Coop, wann zuletzt eine Waffe gezogen bzw. ein Gegner da war - sonst hiess es "dieser Ort", obwohl gerade noch einer angriff
    static long long CoopModWaffeMs = 0, CoopModGegnerMs = 0;

    static void CoopModSpeicherPuls() {
        static long long naechstes = 0;
        static bool bedroht = false;
        if (CurrentMs < naechstes || !player || !ogame || !parser || IsLoadingLevel || CoopModSaveFlag().empty())
            return;
        naechstes = CurrentMs + 100;
        if (player->GetWeaponMode() != NPC_WEAPON_NONE)
            CoopModWaffeMs = CurrentMs;
        const bool jetzt = ogame->GetHeroStatus() != oHERO_STATUS_STD;
        if (jetzt)
            CoopModGegnerMs = CurrentMs;
        static CoopDiagBudget budget = { 0, 0 };
        if (jetzt && !bedroht && CoopDiagAllow(budget, 8)) {   // wer bedroht den Helden? (2. Lauf: das Speichern war im Sekundentakt gesperrt)
            std::string wer;
            for (auto* l = CoopWorldNpcListFirst(ogame->GetGameWorld()); l && wer.size() < 200; l = l->next) {
                oCNpc* n = l->data;
                if (!n || n == player || n->enemy != player || n->IsDead())
                    continue;
                const float d = (n->GetPositionWorld() - player->GetPositionWorld()).LengthApprox();
                if (d < 3000.f)
                    wer += (wer.empty() ? "" : ", ") + std::string(n->GetInstanceName().ToChar()) + " (" + n->state.curState.name.ToChar() + ", " +
                        std::to_string((int)(d / 100.f)) + " m)";
            }
            SaveSyncLog("Held bedroht (Status %d), die Mod sperrt solange das Speichern: %s (NB19)", (int)ogame->GetHeroStatus(),
                wer.empty() ? "kein NPC bis 30 m hat ihn als Gegner" : wer.c_str());
        }
        bedroht = jetzt;
    }

    static std::string CoopModSpeicherGrund() {
        auto an = [](const char* name) {
            zCPar_Symbol* s = parser->GetSymbol(zSTRING(name));
            int v = 0;
            if (s)
                s->GetValue(v, 0);
            return v != 0;
        };
        if (an("RX_SAVEGAMEBROKEN"))
            return CoopTr("Spielstand aus einer anderen Fassung der Mod", "savegame from another version of the mod");
        if (an("RX_BOSSSAVEBLOCKCOMMON"))
            return CoopTr("Bosskampf", "boss fight");
        switch (CoopModSperreSonst()) {   // u299 (NB20)
        case 1: case 4: return CoopTr("Zwischensequenz", "cutscene");
        case 2: return CoopTr("Arenakampf", "arena fight");
        case 3: return CoopTr("der Held arbeitet gerade an einem Ger" "\xE4" "t", "the hero is working at a station");
        }
        if ((player && player->GetWeaponMode() != NPC_WEAPON_NONE) || CurrentMs - CoopModWaffeMs < 2500)
            return CoopTr("Waffe gezogen", "weapon drawn");
        if ((ogame && ogame->GetHeroStatus() != oHERO_STATUS_STD) || CurrentMs - CoopModGegnerMs < 2500)
            return CoopTr("Gegner in der N" "\xE4" "he", "enemies nearby");
        return CoopTr("dieser Ort", "this place");
    }

    // u299 (NB17): fuer den Coop-Test (CoopSelfTest.cpp) - er wartet damit auf die Erlaubnis der Mod
    bool CoopSaveSyncModVerbietet(std::string& why) {
        if (!CoopModSperrtSpeichern())
            return false;
        why = CoopModSpeicherGrund();
        return true;
    }

    static bool CoopCanSaveNow(std::string& why, bool invOk = false) {
        if (IsLoadingLevel || IsSavingGame) { why = CoopTr("Laden/Speichern l" "\xE4" "uft", "loading/saving"); return false; }
        if (!player || !ogame->savegameManager) { why = CoopTr("kein Held", "no hero"); return false; }
        if (player->IsDead() || player->IsUnconscious()) { why = CoopTr("Held tot/bewusstlos", "hero dead/unconscious"); return false; }
        // u149 (P152): Lauf b118: "Slot 8 gespeichert" mit der Fleischwanze als Spieler, nach dem Laden war das Tier der Held (Gilde 23, Kampftalente 0, Inventar leer). Eigene Sicherung, Auto-Sicherung und Mitspeichern warten
        if (CoopHeroSwapped()) { why = CoopTr("Held verwandelt", "hero transformed"); return false; }
        if (IsPlayerTalkingWithAnybody() || !oCInformationManager::GetInformationManager().IsDone) { why = CoopTr("Dialog", "dialogue"); return false; }
        // u281 (P360): invOk (nur Bereitschaftsmeldung) - ein offenes eigenes Inventar (keine Truhe der Welt) schliesst GT beim Mitspeichern
        const bool invZu = invOk && player->inventory2.IsOpen() && !player->GetInteractMob();
        if (player->inventory2.IsOpen() && !invZu) { why = CoopTr("Inventar offen", "inventory open"); return false; }
        const int bs = player->GetBodyState();
        if (bs > BS_SPRINT && !(invZu && bs == BS_INVENTORY)) { why = CoopTr("Held besch" "\xE4" "ftigt (K" "\xF6" "rperzustand ", "hero busy (body state ") + std::to_string(bs) + ")"; return false; }
        // u299 (NB9): die Mod lehnt das Speichern ab - erst nach 5 s wieder versuchen
        if (CurrentMs < CoopSaveAbgelehntBis) { why = CoopTr("das Spiel lehnt das Speichern gerade ab", "the game refuses to save right now"); return false; }
        // u299 (NB9): Merker der Mod - bei offenem Inventar zaehlt er nicht (die Mod setzt ihn dann immer auf 0; der Coop schliesst das
        // Inventar und fragt danach neu)
        if (!invZu && CoopModSperrtSpeichern()) {
            why = std::string(CoopTr("die Mod erlaubt gerade kein Speichern: ", "the mod does not allow saving now: ")) + CoopModSpeicherGrund();   // u299 (NB17)
            return false;
        }
        // u299 (NB9): mit gezogener Waffe lehnt die Mod immer ab und zeigt jedes Mal ihre Meldung - so kommt es gar nicht erst zum Versuch
        if (!CoopModSaveFlag().empty() && player->GetWeaponMode() != NPC_WEAPON_NONE) { why = CoopTr("Waffe gezogen", "weapon drawn"); return false; }
        if (CoopSzeneSperrt(why))   // u243 (P290)
            return false;
        return true;
    }

    // Rueckgabe (u299 (NB9)): false, wenn die Mod das Speichern abgelehnt hat (kein Game_SaveBegin, der Slot bleibt wie er war)
    static bool CoopDoSave(int slot, const std::string& name) {
        oCSavegameInfo* info = ogame->savegameManager->GetSavegame(slot);
        const std::string altName = info ? std::string(info->m_Name.ToChar()) : std::string();   // u299 (NB9): alter Name, falls abgelehnt
        if (info)
            info->m_Name = zSTRING(name.c_str());
        const unsigned beginZahl = CoopSaveBeginZahl;   // u299 (NB9)
        CoopOwnSaveCall = true;   // u237 (P282): GT speichert selbst (geprueft bzw. Mitspeichern) - der Haken auf Write_Savegame laesst es durch
        gameMan->Write_Savegame(slot);
        CoopOwnSaveCall = false;
        if (CoopModSaveFlag().empty() || CoopSaveBeginZahl != beginZahl)
            return true;   // keine Mod mit Merker, oder das Spiel hat wirklich gespeichert
        if (info)
            info->m_Name = zSTRING(altName.c_str());   // u299 (NB9): abgelehnt - den alten Namen zurueck
        // u299 (NB20): die Mod zeigt bei jedem Versuch ihre Meldung - nach mehreren Ablehnungen seltener versuchen (5, 10, 20, hoechstens 30 s)
        static int mal = 0;
        static long long zuletzt = 0;
        mal = zuletzt && CurrentMs - zuletzt < 60000 ? mal + 1 : 1;
        zuletzt = CurrentMs;
        CoopSaveAbgelehntBis = CurrentMs + (mal <= 1 ? 5000 : mal == 2 ? 10000 : mal == 3 ? 20000 : 30000);
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            SaveSyncLog("Slot %d: die Mod hat das Speichern abgelehnt - neuer Versuch spaeter", slot);
        return false;
    }

    // v40: im Hauptmenue nicht direkt laden - CoopLobbyLoadFromMenu (CoopMenuLobby.cpp) laesst das Menue mit
    // OTHELLO_SAVEGAME_LOAD (u5: ohne Othello SAVEGAME_LOAD) schliessen, CGameManager::Menu laedt dann. CoopActiveRemoteSid bleibt
    // bis Game_LoadBegin gesetzt.
    bool CoopLobbyLoadFromMenu(int slot);
    bool CoopIngameMenuLoad(int slot);   // u91: CoopMenuLobby.cpp - im Spiel bei totem Helden ueber das Menue laden
    static bool CoopMenuLoadDeferred = false;

    // u91 (Dauerlauf u90: beide Testinstanzen lagen ueber eine Stunde tot im Hauptmenue, jeder Ladevorgang "wartet: Menue MENU_MAIN ist
    // offen"): die Weltgrenze (oCMagFrontier::DoCheck, G2A 0x00473740) setzt die Leben auf 0, ruft DoDie und spielt FishFood.bik
    // mit Sitzungsende (CGameManager::PlayVideoEx, sonst setzt nur ExitSession aus B_Extro_Avi exitSession +0x18). Solange
    // exitSession steht, ruft CGameManager::Run immer wieder Menu(0) - das Hauptmenue geht erst mit einem Ladevorgang
    // (Read_Savegame setzt exitSession zurueck) oder einem neuen Spiel weg; Warten half nie. Gelesen im laufenden Prozess: Host
    // und Client exitSession 1, zCMenu::inGameMenu 0. Bei totem Helden ist Laden ohnehin der einzige Weg. Allgemein (G1 kennt
    // exitSession nicht, dort nur der tote Held).
    static bool CoopHeroOut() {
        if (!player)
            return false;
#if ENGINE >= Engine_G2
        if (gameMan && gameMan->exitSession)
            return true;
#endif
        return player->IsDead() != 0;
    }

    // v80: im Spiel nur laden, wenn kein Menue laeuft. Game_Loop (und damit dieser Takt) laeuft auch bei offenem Spielmenue
    // (Esc-Menue, Tagebuch, Ladefenster - Sicherung 1408 s im Lademenue, Test 21.10.). Test v79: im offenen Tagebuch aus der
    // F9-Liste geladen -> Read_Savegame lief in der Menue-Schleife, das Tagebuch blieb danach aktiv, das Spiel pausiert (Spielzeit
    // stand), beim Client standen alle NPCs. Gothic selbst laedt erst, nachdem das Menue zu ist (CGameManager::Menu). Allgemein.
    // Im Hauptmenue ohne Spiel (player NULL) laedt CoopLobbyLoadFromMenu ueber das Schliessen des Menues - unveraendert.
    static long long CoopLoadMenuWaitMs = 0;
    // v90 (Test v89: "das eine Mal war ich im Dialog und dann war wieder dieser Bug, wo die Kamera so komisch ist und nicht mehr dem
    // Helden folgt"): eine Uebernahme lud mitten in einem Dialog (CS_ESKORTE2, Kamera CAMMODDIALOG). Jetzt wie beim Menue warten,
    // bis kein Dialog mehr laeuft (oCInformationManager::IsDone, IsPlayerTalkingWithAnybody); nach 15 s beendet GT den Dialog
    // (oCInformationManager::Exit wie der Dialog-Waechter) und laedt 0,7 s spaeter (Kamera zurueck). Allgemein.
    static long long CoopLoadDialogWaitMs = 0;
    static long long CoopLoadDialogExitMs = 0;
    // u100 (P122, Dauerlauf u97: der Host hing bei Lobart, 16-mal "lade gemeinsam", keiner kam durch): Exit (G2A 0x00661240,
    // G1 0x0072C530) setzt nur IsWaitingForEnd (+0x30) - zu Ende ist der Dialog erst, wenn Update beide Seiten fertig sieht und
    // OnTermination ruft (G2A 0x006631A0, G1 0x0072E430: Kamera zurueck, Bewegungssperre weg, Npc/Player leer, IsDone +0x2C). Beim
    // NPC stand hinter EV_PROCESSINFOS ein EV_LOOKAT, das nie fertig wurde - der Dialog endete nie, dieser Ladevorgang und jeder
    // weitere wartete fuer immer. Jetzt: endet er 5 s nach Exit nicht, beendet GT ihn selbst (OnTermination); haengt er auch 5 s
    // danach noch, wird trotzdem geladen (das Laden verwirft die Welt). Allgemein (G1/G2).
    static long long CoopLoadDialogTermMs = 0;
    // v101 (Durchsicht v90): ein Ladevorgang, der waehrend des Wartens wegfiel (Verbindung weg, Auftrag ueberholt), liess die
    // Zeiten stehen - der naechste Ladevorgang in einem Dialog haette ihn sofort beendet statt 15 s zu warten. Jeder Ladevorgang
    // fragt hier in jedem Bild; laenger als 2 s keine Frage = neuer Ladevorgang, Zeiten zuruecksetzen.
    static long long CoopLoadBlockAskMs = 0;
    // u155 (P160): Ladevorgaenge, die auf einen Dialog gewartet haben (Testlauf), und einmal ohne dieses Warten laden (Testlauf: das
    // Beenden beim Ladebeginn pruefen, CoopDialogWatch.cpp)
    static int CoopLoadDialogWaits = 0;
    static bool CoopLoadDialogNoWait = false;

    static bool CoopLoadBlockedByMenu(const char* what) {
        if (CurrentMs - CoopLoadBlockAskMs > 2000)
            CoopLoadMenuWaitMs = CoopLoadDialogWaitMs = CoopLoadDialogExitMs = CoopLoadDialogTermMs = 0;
        CoopLoadBlockAskMs = CurrentMs;
        zCMenu* menu = player ? zCMenu::GetActive() : NULL;
        if (menu && CoopHeroOut()) {   // u91: nicht warten - CoopDoLoad laedt ueber das Menue
#if ENGINE >= Engine_G2
            const bool ended = gameMan && gameMan->exitSession;
#else
            const bool ended = false;
#endif
            SaveSyncLog("%s: %s, Men\xFC %s offen - lade \xFC" "ber das Men\xFC%s", what, player->IsDead() ? "Held tot" : "Held lebt",
                menu->name.ToChar(), ended ? " (Sitzung beendet)" : "");
            CoopLoadMenuWaitMs = CoopLoadDialogWaitMs = CoopLoadDialogExitMs = CoopLoadDialogTermMs = 0;
            return false;
        }
        if (!menu) {
            if (CoopLoadMenuWaitMs) {
                SaveSyncLog("%s: Menue zu - lade jetzt (nach %lld s Warten)", what, (CurrentMs - CoopLoadMenuWaitMs) / 1000);
                CoopLoadMenuWaitMs = 0;
            }
        }
        else {
            if (!CoopLoadMenuWaitMs) {
                CoopLoadMenuWaitMs = CurrentMs;
                SaveSyncLog("%s wartet: Menue %s ist offen - geladen wird, sobald es zu ist", what, menu->name.ToChar());
            }
            return true;
        }
        if (!player)
            return false;
        oCInformationManager& im = oCInformationManager::GetInformationManager();
        if (!im.IsDone || IsPlayerTalkingWithAnybody()) {
            if (CoopLoadDialogNoWait) {
                CoopLoadDialogNoWait = false;
                SaveSyncLog("%s: Testlauf - lade mitten im Dialog (P160)", what);
                return false;
            }
            if (!CoopLoadDialogWaitMs) {
                CoopLoadDialogWaitMs = CurrentMs;
                CoopLoadDialogWaits++;
                SaveSyncLog("%s wartet: Dialog l\xE4uft - geladen wird nach dem Dialog (sp\xE4testens in 15 s)", what);
                ChatLog(CoopTr("Gleich wird geladen - nach dem Dialog (sp\xE4testens in 15 s).", "Loading soon - after the dialogue (within 15 s)."), zCOLOR(255, 200, 80, 255));
            }
            else if (!CoopLoadDialogExitMs && CurrentMs > CoopLoadDialogWaitMs + 15000) {
                im.Exit();
                CoopLoadDialogExitMs = CurrentMs;
                SaveSyncLog("%s: Dialog nach 15 s beendet (Exit) - lade gleich", what);
            }
            else if (CoopLoadDialogExitMs && !CoopLoadDialogTermMs && CurrentMs > CoopLoadDialogExitMs + 5000) {   // u100 (P122)
                CoopLoadDialogTermMs = CurrentMs;
                char npc[64] = "-";
                if (im.Npc)
                    CDiagName(im.Npc, npc, sizeof(npc));
                zCEventManager* em = im.Npc ? im.Npc->GetEM(0) : NULL;
                const bool term = !im.IsDone && im.Npc && im.Player;
                SaveSyncLog("%s: Dialog endet auch 5 s nach Exit nicht (NPC %s, %d Nachrichten, IsDone %d, WartetEnde %d, Kamera %s) - %s", what,
                    npc, em ? em->GetNumMessages() : -1, im.IsDone, im.IsWaitingForEnd, ogame->GetCameraAI()->GetMode().ToChar(),
                    term ? "beendet (OnTermination)" : "warte noch 5 s");
                if (term)
                    im.OnTermination();
            }
            else if (CoopLoadDialogTermMs && CurrentMs > CoopLoadDialogTermMs + 5000) {   // u100: auch das half nicht - trotzdem laden
                SaveSyncLog("%s: Dialog bzw. Dialog-Kamera auch 5 s nach OnTermination noch (IsDone %d, Kamera %s) - lade trotzdem", what,
                    im.IsDone, ogame->GetCameraAI()->GetMode().ToChar());
                CoopLoadDialogWaitMs = CoopLoadDialogExitMs = CoopLoadDialogTermMs = 0;
                return false;
            }
            return true;
        }
        if ((CoopLoadDialogExitMs && CurrentMs < CoopLoadDialogExitMs + 700) || (CoopLoadDialogTermMs && CurrentMs < CoopLoadDialogTermMs + 700))
            return true;   // nach dem Beenden die Kamera erst zurueckkehren lassen
        if (CoopLoadDialogWaitMs) {
            SaveSyncLog("%s: Dialog vorbei - lade jetzt (nach %lld s Warten%s)", what, (CurrentMs - CoopLoadDialogWaitMs) / 1000,
                CoopLoadDialogTermMs ? ", von GT beendet" : "");
            CoopLoadDialogWaitMs = 0;
        }
        CoopLoadDialogExitMs = CoopLoadDialogTermMs = 0;
        return false;
    }

    // u178 (P181): Fehler mitten im Laden. LoA-Lauf u177 (Client, Laden nach Stillstand der Testinstanz): Zugriffsfehler in
    // zCView::InsertBack (Gothic2.exe+0x3A61DF, aus einer Skriptkette) mitten in Read_Savegame. Der Fang in _Game_Loop liess die
    // halb geladene Welt weiterlaufen - danach kam kein Bild mehr, der Client stand 13 min, bis der Runner ihn beendete. Ein
    // abgebrochenes Laden ist nicht zu retten (Welt, Archiv und Skriptstapel halb): melden und Gothic beenden statt stehen bleiben.
    void CoopReadSavegameOrExit(int slot, void (*onFail)(const std::string&)) {
        CoopOwnLoadCall = true;   // u302 (NB29, P428)
        try {
            gameMan->Read_Savegame(slot);
            CoopOwnLoadCall = false;
        }
        catch (...) {
            CoopOwnLoadCall = false;
            const std::string why = "Fehler mitten im Laden von Slot " + std::to_string(slot) + " - die Welt ist nur halb geladen";
            CoopErrorLog("Laden", why.c_str(), PluginState.c_str());
            if (CoopErrorSaveDetails())
                SaveErrorDetails();
            if (onFail)
                onFail(why);   // Weltprozess: meldet es dem Host und endet
            SaveSyncLog("%s - Gothic endet (Code 0xC0DE10AD), bitte neu starten und wieder verbinden", why.c_str());
            TerminateProcess(GetCurrentProcess(), 0xC0DE10AD);
        }
    }

    static void CoopDoLoad(int slot) {
        // Slot-Infos neu von der Platte (falls aus dem Archiv kopiert); im Hauptmenue gibt es ogame noch nicht
        oCSavegameManager* sm = (ogame && ogame->savegameManager) ? ogame->savegameManager : (gameMan ? gameMan->savegameManager : NULL);
        if (sm)
            sm->Reinit();
        CoopMenuLoadDeferred = CoopLobbyLoadFromMenu(slot);
        if (CoopMenuLoadDeferred)
            return;
        // u91: Menue offen geht hier nur bei totem Helden bzw. beendeter Sitzung (CoopLoadBlockedByMenu) - nicht in der
        // Menue-Schleife laden (v80), sondern das Menue mit SAVEGAME_LOAD schliessen wie ein Spieler; CGameManager::Menu laedt
        if (player && zCMenu::GetActive() && CoopHeroOut()) {
            CoopMenuLoadDeferred = CoopIngameMenuLoad(slot);
            if (CoopMenuLoadDeferred)
                return;
        }
        CoopReadSavegameOrExit(slot, NULL);   // u178 (P181)
    }

    // --- Senden ------------------------------------------------------------------------------------

    static void SaveSyncSend(json& j, int type) {
        j["type"] = type;
        j["id"] = MyselfId.ToChar();
        if (ServerThread && !j.contains("by"))
            j["by"] = MyselfId.ToChar();
        j["pc"] = CoopMyPc();   // v76: feste PC-Kennung des Absenders (weitergeleitete Pakete behalten die des Urhebers)
        if (!j.contains("spiel")) {   // u198 (P209): Engine und Mod des Absenders (Host prueft die Anfrage des Clients)
            j["spiel"] = CoopGameKey();
            j["spielname"] = CoopGameShown();
        }
        CoopTraceCount(TRACE_SENT, type);
        ReadyToSendJsons.enqueue(j);
    }

    static void SendMetaReq(int type, const CoopSaveMeta& m, const std::string& to = std::string()) {
        json j;
        if (!to.empty())
            j["to"] = to;   // v71: Ladeauftrag nur fuer einen Client im Hauptmenue (Server.cpp sendet ihn nur dorthin); v76 auch Verbinden/Fortsetzen
        j["sid"] = m.sid;
        j["kind"] = m.kind;
        j["name"] = m.name;
        j["slot"] = m.slot;
        j["world"] = m.world;
        j["time"] = m.time;
        j["src"] = m.src.empty() ? CoopMe() : m.src;
        // v76: PC der Welt - bei eigener Welt dieser PC; ein alter Stand mit fremder Rolle und ohne srcpc bleibt ohne
        const std::string srcpc = !m.srcpc.empty() ? m.srcpc : ((m.src.empty() || m.src == CoopMe()) ? CoopMyPc() : std::string());
        if (!srcpc.empty())
            j["srcpc"] = srcpc;
        if (!m.srcname.empty())
            j["srcname"] = m.srcname;
        if (!m.mh.empty())
            j["mh"] = m.mh;
        if (m.take)
            j["take"] = 1;
        if (m.list)
            j["list"] = 1;
        if (m.hs)   // u299 (NB8)
            j["hs"] = 1;
        if (m.ask)
            j["ask"] = m.ask;   // v90
        if (m.stime > 0)
            j["stime"] = m.stime;
        if (!m.run.empty())
            j["run"] = m.run;   // v93: Durchlauf
        if (m.beginn > 0)
            j["beginn"] = m.beginn;   // u307 (P472)
        SaveSyncSend(j, type);
    }

    // v76: Stand fuer die spaetere Vorschau-Liste beschreiben (COOPINFO.TXT, je PC): Kapitel, Spieltag/Uhrzeit, Welt, Spielzeit,
    // eigener Held, Aufgaben (laufend/erledigt/gescheitert, bis zu 3 laufende Titel). Liest nur, was GT ohnehin liest.
    static std::string LobbyOthelloStamp();   // CoopMenuLobby.cpp
    static void CoopInfoWrite(const std::string& dir, int slot) {
        std::string s = "v=1\n";
        auto add = [&](const char* k, const std::string& v) {
            s += k;
            s += "=";
            s += v;
            s += "\n";
        };
        add("pc", CoopMyPc());
        add("name", MyNickname.ToChar());
        add("rolle", CoopMe());
        add("gt", COOP_FASSUNG);
        add("othello", LobbyOthelloStamp());
        int kapitel = -1;
        if (zCPar_Symbol* sym = parser ? parser->GetSymbol("KAPITEL") : NULL)
            sym->GetValue(kapitel, 0);
        add("kapitel", std::to_string(kapitel));
        int day = 0, h = 0, mi = 0;
        if (ogame)
            ogame->GetTime(day, h, mi);
        char b[64];
        _snprintf(b, sizeof(b), "%02d:%02d", h, mi);
        b[sizeof(b) - 1] = 0;
        add("tag", std::to_string(day));
        add("uhrzeit", b);
        add("welt", CoopWorldName());
        oCSavegameInfo* info = ogame && ogame->savegameManager ? ogame->savegameManager->GetSavegame(slot) : NULL;
        if (info)
            add("spielzeit", std::to_string(info->m_PlayTimeSeconds));
        if (player) {
            add("stufe", std::to_string(player->level));
            add("gilde", std::to_string(player->GetGuild()));
            // v77: Gildenname aus der Skript-Tabelle TXT_GUILDS (G1-Standard, auch in Othello) fuer die Vorschau-Liste
            zCPar_Symbol* gs = parser ? parser->GetSymbol("TXT_GUILDS") : NULL;
            const int g = player->GetGuild();
            if (gs && g >= 0 && g < (int)gs->ele) {
                zSTRING gn;
                gs->GetValue(gn, g);
                if (!gn.IsEmpty())
                    add("gildenname", gn.ToChar());
            }
            _snprintf(b, sizeof(b), "%d/%d", player->GetAttribute(NPC_ATR_HITPOINTS), player->GetAttribute(NPC_ATR_HITPOINTSMAX));
            b[sizeof(b) - 1] = 0;
            add("lp", b);
            add("ep", std::to_string(player->experience_points));
        }
        int running = 0, done = 0, failed = 0;
        std::vector<std::string> titles;
        oCLogManager& lm = oCLogManager::GetLogManager();
        for (auto* it = lm.m_lstTopics.GetNextInList(); it; it = it->GetNextInList()) {
            oCLogTopic* t = it->GetData();
            if (!t || t->m_enuSection != oCLogTopic::zELogSection_Missions)
                continue;
            if (t->m_enuStatus == oCLogTopic::zELogTopicStatus_Running) {
                running++;
                if (titles.size() < 3)
                    titles.push_back(t->m_strDescription.ToChar());
            }
            else if (t->m_enuStatus == oCLogTopic::zELogTopicStatus_Success)
                done++;
            else if (t->m_enuStatus == oCLogTopic::zELogTopicStatus_Failure)
                failed++;
        }
        _snprintf(b, sizeof(b), "%d/%d/%d", running, done, failed);
        b[sizeof(b) - 1] = 0;
        add("aufgaben", b);   // laufend/erledigt/gescheitert
        for (auto const& t : titles)
            add("aufgabe", t);
        add("end", "1");
        CoopWriteTextAtomic(dir + "COOPINFO.TXT", s);
    }

    // u39: world = eigene Welt beim Mitspeichern (der Ausloeser holt damit ggf. ihren Weltstand, WxEnqueue)
    static void SendAck(const std::string& sid, bool ok, const std::string& msg, const std::string& world) {
        json j;
        j["sid"] = sid;
        j["ok"] = ok ? 1 : 0;
        j["msg"] = msg;
        j["w"] = world;
        SaveSyncSend(j, SYNC_SAVE_ACK);
    }

    // --- Dateiuebertragung (v19) -------------------------------------------------------------------

    // Alle Dateien eines Archivordners in Stuecken zu 48 KB einreihen (gesendet wird im Pulse, gedrosselt).
    // v71: zip = der Anfordernde kann entpacken - dann jede Datei ab 4 KB gepackt, wenn es kleiner wird ("z", "raw");
    // jedes Stueck traegt die Gesamtgroesse ("tb") und Dateizahl ("tf") fuer die Fortschrittsanzeige beim Empfaenger.
    // v76: jedes Stueck traegt CRC32 und Groesse seiner Datei ("crc", "fs"), FILE_END die Manifest-Pruefsumme ("mh"). Weicht eine
    // Spieldatei vom Manifest des Archivstands ab, wird nichts gesendet (bad = Grund) - der Empfaenger laedt keinen kaputten Stand.
    // u39 (P81): only = nur diese Dateien (gross; Weltstand-Tausch) - dann fehlt der Rest des Manifests nicht, jede gesendete Datei
    // wird aber wie sonst gegen das Manifest geprueft; Stuecke und Ende tragen "wx"
    // u55: tag = Felder fuer jedes Stueck und das Ende (Sicherung beim Partner: "bk") - dann in die gedrosselte BkOutQueue
    // u140 (P139): endExtra = Felder nur fuer das Ende (Eintritts-Merker der Welt)
    static bool CoopQueueSaveFiles(const std::string& dir, const std::string& sid, const std::string& to, bool zip, std::string& bad,
        const std::set<std::string>* only = NULL, const json* tag = NULL, const json* endExtra = NULL) {
        std::deque<json>& outQ = tag ? BkOutQueue : FileOutQueue;
        auto addTag = [&](json& j) {
            if (tag)
                for (auto it = tag->begin(); it != tag->end(); ++it)
                    j[it.key()] = it.value();
        };
        struct OutFile {
            std::string name;
            std::vector<std::uint8_t> data;
            size_t raw = 0;
            unsigned crc = 0;
            bool packed = false;
        };
        std::vector<OutFile> list;
        CoopManifest man;
        const bool haveMan = CoopManifestEnsure(dir, man);
        std::set<std::string> seen;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) {
            bad = "Ordner fehlt";
            return false;
        }
        const bool canZip = zip && CoopZipReady();
        long long rawBytes = 0, sendBytes = 0;
        int packedFiles = 0;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            OutFile o;
            o.name = fd.cFileName;
            const std::string up = SaveSyncUpper(o.name);
            if (up == "COOPFILES.TXT" || (up.size() > 4 && up.compare(up.size() - 4, 4, ".TMP") == 0))
                continue;   // v76: das Manifest bildet der Empfaenger selbst; Reste nicht senden
            if (only && !only->count(up))
                continue;   // u39: Weltstand-Tausch - nur die Dateien dieser Welt
            if (!CoopReadWholeFile(dir + o.name, o.data)) {
                if (CoopIsGameFile(o.name)) {
                    bad = o.name + " nicht lesbar";
                    break;
                }
                continue;
            }
            o.raw = o.data.size();
            o.crc = o.data.empty() ? 0 : CoopCrc32(&o.data[0], o.data.size(), 0);
            if (haveMan && CoopIsGameFile(o.name)) {
                auto it = man.find(up);
                if (it == man.end() || it->second.size != (long long)o.raw || it->second.crc != o.crc) {
                    bad = o.name + " passt nicht zum Manifest";
                    break;
                }
                seen.insert(up);
            }
            std::vector<std::uint8_t> packed;
            if (canZip && o.raw >= 4096 && CoopZipPack(o.data, packed) && packed.size() + 1024 < o.raw) {
                o.data.swap(packed);
                o.packed = true;
                packedFiles++;
            }
            rawBytes += (long long)o.raw;
            sendBytes += (long long)o.data.size();
            list.push_back(std::move(o));
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        if (bad.empty() && haveMan)
            for (auto const& e : man)
                if (!seen.count(e.first) && (!only || only->count(e.first))) {
                    bad = e.first + " fehlt";
                    break;
                }
        if (bad.empty() && list.empty())
            bad = "keine Dateien";
        if (!bad.empty()) {
            SaveSyncLog("Stand %s fuer %s NICHT gesendet: %s", sid.c_str(), to.c_str(), bad.c_str());
            return false;
        }
        const size_t CHUNK = 48 * 1024;
        for (const OutFile& o : list) {
            const size_t size = o.data.size();
            const int chunks = size > 0 ? (int)((size + CHUNK - 1) / CHUNK) : 1;
            for (int i = 0; i < chunks; i++) {
                const size_t off = i * CHUNK;
                const size_t len = size > 0 ? (size - off < CHUNK ? size - off : CHUNK) : 0;
                json j;
                j["to"] = to;
                j["sid"] = sid;
                j["src"] = CoopMe();
                j["srcpc"] = CoopMyPc();   // v76
                j["f"] = o.name;
                j["i"] = i;
                j["n"] = chunks;
                j["size"] = (int)size;
                j["tb"] = sendBytes;
                j["tf"] = (int)list.size();
                j["crc"] = o.crc;          // v76: der entpackten Datei
                j["fs"] = (long long)o.raw;
                if (o.packed) {
                    j["z"] = 1;
                    j["raw"] = (long long)o.raw;
                }
                j["b"] = json::binary(std::vector<std::uint8_t>(o.data.begin() + off, o.data.begin() + off + len));
                if (only)
                    j["wx"] = 1;   // u39
                addTag(j);
                j["type"] = SYNC_FILE_PART;
                outQ.push_back(j);
            }
        }
        const int files = (int)list.size();
        json end;
        end["to"] = to;
        end["sid"] = sid;
        end["src"] = CoopMe();
        end["srcpc"] = CoopMyPc();   // v76
        end["files"] = files;
        end["tb"] = sendBytes;
        if (haveMan && !only)
            end["mh"] = CoopManifestHash(man);
        if (only)
            end["wx"] = 1;   // u39
        addTag(end);
        if (endExtra)
            for (auto it = endExtra->begin(); it != endExtra->end(); ++it)
                end[it.key()] = it.value();
        end["type"] = SYNC_FILE_END;
        outQ.push_back(end);
        char how[120];
        if (packedFiles > 0)
            _snprintf(how, sizeof(how), ", gepackt %.1f MB (%d Dateien gepackt)", sendBytes / 1048576.0, packedFiles);
        else
            _snprintf(how, sizeof(how), ", ungepackt (%s)", !zip ? "Gegenseite ohne Entpacker" : (canZip ? "lohnt nicht" : "cabinet.dll fehlt"));
        how[sizeof(how) - 1] = 0;
        SaveSyncLog("sende %s %s an %s: %d Dateien, %.1f MB%s", only ? "Weltstand zu" : tag ? "Sicherung" : "Stand", sid.c_str(), to.c_str(), files, rawBytes / 1048576.0, how);
        return files > 0;
    }

    // v71: ein Mitspieler ist weg - seine noch nicht gesendeten Dateistuecke und ein offener Ladeauftrag entfallen.
    void CoopSaveSyncPeerGone(const std::string& id) {
        size_t dropped = 0;
        for (auto it = FileOutQueue.begin(); it != FileOutQueue.end();) {
            if (it->contains("to") && (*it)["to"].is_string() && (*it)["to"].get<std::string>() == id) {
                it = FileOutQueue.erase(it);
                dropped++;
            }
            else
                ++it;
        }
        const bool menu = TakePeers.erase(id) > 0;
        if (dropped || menu)
            SaveSyncLog("%s ist weg - %u Dateistuecke verworfen%s", id.c_str(), (unsigned)dropped, menu ? ", Ladeauftrag entfaellt" : "");
        for (auto it = CoopPcRole.begin(); it != CoopPcRole.end();) {   // v76
            if (it->second == id)
                it = CoopPcRole.erase(it);
            else
                ++it;
        }
        // v76: Abbruch-Sicherung - der Host sichert sofort, sobald ein Mitspieler im Spiel wegfaellt (die uebrigen speichern mit)
        if (ServerThread && player && SaveSyncAktiv()) {
            HostAbortSavePending = true;
            HostAbortSaveUntil = CurrentMs + 60000;
            HostAbortSaveFor = id;
            SaveSyncLog("%s ist weg - Abbruch-Sicherung folgt", id.c_str());
        }
    }

    static void CoopPumpFileOut() {
        for (int k = 0; k < 24 && !FileOutQueue.empty(); k++) {
            json j = FileOutQueue.front();
            FileOutQueue.pop_front();
            const int type = j["type"].get<int>();
            SaveSyncSend(j, type);
        }
        // u55: Sicherung beim Partner im Hintergrund - ein Stueck (48 KB) je 40 ms (~1,2 MB/s), nur wenn sonst nichts wartet
        if (!BkOutQueue.empty() && FileOutQueue.empty() && CurrentMs >= BkOutMs + 40) {
            BkOutMs = CurrentMs;
            json j = BkOutQueue.front();
            BkOutQueue.pop_front();
            const int type = j["type"].get<int>();
            SaveSyncSend(j, type);
        }
    }

    // Eigene Welt einer Kennung: eigener Archivordner (src = ich) oder ein Slot mit dieser Kennung.
    static std::string CoopOwnCopyDir(const std::string& sid) {
        const std::string a = CoopArchiveFind(sid);   // v93: Hauptordner oder Durchlauf-Ordner
        // v40: Den Archivordner <Kennung>\ schreibt nur FinishPendingArchive, immer mit der eigenen Welt dieses PCs (fremde
        // Welten liegen in <Kennung>__von_<Absender>\). src darin ist die Spieler-Kennung von damals (HOST/FRIEND_n) - nach einem
        // Rollentausch der PCs oder einem Neuverbinden (dann FRIEND_2) passte sie nicht mehr, der eigene Held fehlte.
        if (!a.empty() && CoopDirExists(a))
            return a;
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {   // u15: G1 15, G2 20 Slots
            CoopSaveMeta sm;
            if (CoopReadMeta(CoopSlotDir(s), sm) && sm.sid == sid && CoopMetaMine(sm))   // v76: nach PC-Kennung
                return CoopSlotDir(s);
        }
        return std::string();
    }

    // v55: eigener Held (COOPHERO.TXT in einem eigenen Archivordner oder Slot), dessen Datei zeitlich am naechsten an stime liegt.
    // Fremde Welten (<Kennung>__von_<Absender>) und halbe Uebertragungen (.part) zaehlen nicht.
    // v76: Zeit aus COOPSYNC.TXT (stime), sonst wie bisher das Dateidatum von COOPHERO.TXT.
    static std::string CoopNearestOwnHeroDir(long long stime, long long& diff, long long beginn = 0) {
        std::string best;
        diff = -1;
        int fremd = 0;   // u307 (P472)
        auto consider = [&](const std::string& dir) {
            if (!CoopFileExists(dir + "COOPHERO.TXT"))
                return;
            CoopSaveMeta mm;
            const long long t = (CoopReadMeta(dir, mm) && mm.stime > 0) ? mm.stime : CoopFileUnixTime(dir + "COOPHERO.TXT");
            if (t <= 0)
                return;
            // u307 (P472): Stand aus einem anderen Spiel? Kennt er seinen Beginn, entscheidet der (10 min Spielraum: beim gemeinsamen Start beginnt jeder PC fuer sich),
            // sonst die Speicherzeit - vor dem Beginn dieses Spiels gab es seinen Helden noch nicht
            if (beginn > 0 && (mm.beginn > 0 ? (mm.beginn > beginn + 600 || mm.beginn + 600 < beginn) : t < beginn)) {
                fremd++;
                return;
            }
            const long long d = t > stime ? t - stime : stime - t;
            if (diff < 0 || d < diff) {
                diff = d;
                best = dir;
            }
        };
        CoopArchiveScan();   // v93: Hauptordner und Durchlauf-Ordner
        for (auto const& e : CoopArchiveIndex) {
            const std::string& n = e.first;   // GROSS
            if (n.find("__VON_") != std::string::npos || n.find(".PART") != std::string::npos)
                continue;
            consider(e.second);
        }
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {   // u15: G1 15, G2 20 Slots
            CoopSaveMeta sm;
            if (CoopReadMeta(CoopSlotDir(s), sm) && CoopMetaMine(sm))
                consider(CoopSlotDir(s));
        }
        if (fremd > 0)
            SaveSyncLog("Zeitlich naechster Held: %d eigene Staende gehoeren zu einem anderen Spiel (Beginn dieses Spiels %lld) - zaehlen nicht (P472)", fremd, beginn);
        return best;
    }

    // --- Union-Rueckrufe -----------------------------------------------------------------------------

    // v76: Client in Pause oder bei Verbindungsstoerung - speichert und laedt nur fuer sich (Nutzer: "dann werden auch keine
    // Sicherungen fuer den gemeinsamen Coop angelegt")
    static bool CoopSyncSuspended() {
        return ClientThread && !ServerThread && (IsCoopPaused || Disturbed);
    }

    // u311 (P504): Liegt in diesem Slot ein Stand? SaveBoost legt einen noch nie benutzten Slot erst nach dem Speichern im Hintergrund fertig an: Dann fehlt hier noch SAVEINFO.SAV,
    // sein Ordner "<Slot>.sbtmp" steht aber schon daneben. Was jetzt direkt in den Slot kommt, uebernimmt er in den neuen Stand (wie COOPTRUHE.TXT). Bis u310 fehlten dort beide Dateien
    static bool CoopSlotBelegt(int slot) {
        std::string d = CoopSlotDir(slot);
        if (CoopFileExists(d + "SAVEINFO.SAV"))
            return true;
        while (!d.empty() && (d.back() == '\\' || d.back() == '/'))
            d.pop_back();
        const DWORD a = GetFileAttributesA((d + ".sbtmp").c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    }

    // v93: eigene Gothic-Speicherung ohne Coop-Kennung waehrend eines Durchlaufs (Pause, Stoerung, allein weitergespielt) -
    // COOPRUN.TXT in den Slot, damit die Liste sie als lokalen Stand dieses Durchlaufs zeigen kann (kein Archiv)
    static void CoopRunTagLocal(int slot) {
        if (slot >= 1 && CoopSlotBelegt(slot))   // u307 (P480): auch ohne Mitspieler gespeichert - vielleicht wird der Stand spaeter gemeinsam geladen
            CoopWriteTextAtomic(CoopSlotDir(slot) + "COOPLOG.TXT", CoopLogZeilen());
        if (slot < 1 || CoopCurrentRun.empty())
            return;
        const std::string d = CoopSlotDir(slot);
        if (!CoopSlotBelegt(slot))
            return;
        CoopWriteTextAtomic(d + "COOPRUN.TXT", "v=1\nrun=" + CoopCurrentRun + "\ntime=" + CoopNowText("time") + "\nstime=" +
            std::to_string(CoopUnixNow()) + "\npc=" + CoopMyPc() + "\nend=1\n");
        SaveSyncLog("Slot %d: lokaler Stand im Durchlauf %s markiert", slot, CoopCurrentRun.c_str());
    }

    // Durchlauf eines Slots: gemeinsamer Stand (COOPSYNC.TXT run) bzw. lokaler Stand (COOPRUN.TXT)
    static std::string CoopSlotRun(int slot, bool* local = NULL) {
        CoopSaveMeta m;
        if (CoopReadMeta(CoopSlotDir(slot), m)) {
            if (local)
                *local = false;
            return m.run;
        }
        std::vector<std::uint8_t> d;
        std::string run;
        if (CoopReadWholeFile(CoopSlotDir(slot) + "COOPRUN.TXT", d) && !d.empty()) {
            const std::string t((const char*)&d[0], d.size());
            const size_t p = t.find("run=");
            if (p != std::string::npos) {
                run = t.substr(p + 4, t.find_first_of("\r\n", p) - p - 4);
                if (run.find_first_of("\\/:*?\"<>|") != std::string::npos || run.find("..") != std::string::npos)
                    run.clear();
            }
        }
        if (local)
            *local = !run.empty();
        return run;
    }

    // u227 (P270, Nutzer 09.11.: "nicht mehr bei beiden spielern gleichzeitig gespeichert wird sondern erst bei host und dann bei
    // client, das ist etwas ineffizient"): SAVE_REQ ging erst nach dem eigenen Speichern, einem Bild und dem Archiv raus (Archolos:
    // 18,7 MB pruefen) - der Partner speicherte Sekunden spaeter. Jetzt vergibt Game_SaveBegin die Kennung und schickt SAVE_REQ
    // sofort: beide speichern gleichzeitig. Nur fuer eigene Sicherungen der Arten "manuell" und "auto"; Abgleich mit Uebernahme,
    // Pause, Abbruch, Weltwechsel, Test und Sicherung vor einer Uebernahme bleiben nacheinander (dort muss der Stand des Ausloesers
    // zuerst fertig sein bzw. EnterJob wartet auf die Antwort zum eigenen Archiv). FinishPendingArchive schickt SAVE_REQ dann nicht
    // noch einmal; eine Antwort, die vor dem eigenen Archiv kommt, wartet darauf (DeferredAcks - sonst holte BkEnqueue den Stand
    // des Partners nicht als Sicherung). Allgemein.
    void CoopSaveSyncOnSaveBegin() {
        CoopSaveBeginZahl++;   // u299 (NB9): vor allen Abfragen zaehlen - so weiss CoopDoSave, ob wirklich gespeichert wurde
        EarlySid.clear();
        EarlySlot = -1;
        const int slot = UnionCore::SaveLoadGameInfo.slotID;
        if (slot < 0 || IsLoadingLevel || !player || !SaveSyncAktiv() || CoopSyncSuspended() || CoopBackupSavePending ||
            !CoopActiveRemoteSid.empty())
            return;
        const std::string kind = !CoopSavingKind.empty() ? CoopSavingKind : (CoopSavingForAuto ? "auto" : "manuell");
        // u236 (P281, Nutzer 09.11.: "wenn der client speichert, speichert es erst später beim host bitte fixen"): die Sicherungen der
        // Testinstanzen laufen ueber die Testsicherung (Art "test") und blieben nacheinander - der Partner speicherte 3-4 s spaeter, im Gespraech
        // laenger. Ausserhalb eines Coop-Testlaufs gilt fuer sie dasselbe wie fuer "manuell" und "auto"
        const bool testOhneLauf = kind == "test" && !CoopSelfTestRunning();
        if (kind != "manuell" && kind != "auto" && !testOhneLauf)
            return;
        if (!(ServerThread ? CoopPeerCount > 0 : (ClientThread && CoopClientState == 2)))
            return;   // niemand, der mitspeichert
        if (CoopCurrentRun.empty()) {   // wie CoopSaveSyncOnSaveEnd: erste gemeinsame Sicherung ohne Durchlauf
            const std::string me = MyNickname.ToChar();
            const std::string other = CoopPartnerNick.empty() ? std::string("Mitspieler") : CoopPartnerNick;
            CoopRunSet(ServerThread ? CoopRunNew(me, other) : CoopRunNew(other, me), "erste gemeinsame Sicherung ohne Durchlauf");
        }
        CoopSaveMeta m;
        m.sid = CoopNewSid("");
        m.kind = kind;
        m.name = CoopSlotName(slot);
        m.src = CoopMe();
        m.srcpc = CoopMyPc();
        m.srcname = MyNickname.ToChar();
        m.world = ogame && ogame->GetGameWorld() ? std::string(ogame->GetGameWorld()->GetWorldFilename().ToChar()) : std::string();
        m.time = CoopNowText("time");
        m.stime = CoopUnixNow();
        m.slot = slot;
        m.run = CoopCurrentRun;
        m.beginn = CoopSpielBeginn;   // u307 (P472)
        SendMetaReq(SYNC_SAVE_REQ, m);
        EarlySid = m.sid;
        EarlySlot = slot;
        EarlyMs = CurrentMs;
        SaveSyncLog("Slot %d: speichere (%s, %s) - der Partner speichert gleichzeitig mit (P270)", slot, kind.c_str(), m.sid.c_str());
    }

    void CoopSaveSyncOnSaveEnd() {
        const int slot = UnionCore::SaveLoadGameInfo.slotID;
        PendingArchiveEarly = false;
        if (slot < 0)
            return;   // Weltwechsel (current) o. ae.
        if (!SaveSyncAktiv()) {
            CoopRunTagLocal(slot);   // v93
            return;
        }
        if (CoopSyncSuspended() && !CoopBackupSavePending) {
            SaveSyncLog("Slot %d gespeichert - %s: nur eigener Stand (keine Coop-Kennung, kein Archiv, der Partner speichert nicht mit)", slot,
                IsCoopPaused ? "Pause" : "Verbindung gestoert");
            CoopRunTagLocal(slot);   // v93
            return;
        }
        PendingArchiveSlot = slot;
        PendingArchiveMs = CurrentMs;
        PendingArchiveRemote = !CoopActiveRemoteSid.empty();
        PendingArchiveTake = PendingArchiveRemote && RemoteSave.take && RemoteSave.sid == CoopActiveRemoteSid;
        PendingArchiveTakeSrc = PendingArchiveTake ? RemoteSave.by : std::string();
        PendingArchiveTakeSrcPc = PendingArchiveTake ? RemoteSave.bypc : std::string();
        PendingArchiveTakeMh = PendingArchiveTake ? RemoteSave.mh : std::string();
        PendingArchiveBy = PendingArchiveRemote ? CoopActiveRemoteBy : CoopMe();
        PendingArchiveByPc = PendingArchiveRemote ? CoopActiveRemoteByPc : CoopMyPc();
        // u39: Welt des Ausloesers (SAVE_REQ) - war sie eine andere, holt FinishPendingArchive deren Weltstand
        PendingArchiveOtherWorld = PendingArchiveRemote && RemoteSave.sid == CoopActiveRemoteSid ? RemoteSave.world : std::string();
        if (CoopBackupSavePending) {
            PendingArchiveSid = CoopNewSid("vorUebernahme_");
            PendingArchiveKind = "sicherung";
            PendingArchiveRemote = false;
            PendingArchiveTake = false;
            PendingArchiveBy = CoopMe();
            PendingArchiveByPc = CoopMyPc();
        }
        else {
            // u227 (P270): eigene Sicherung, deren Kennung der Partner schon beim Speicherbeginn bekam (speichert gleichzeitig)
            PendingArchiveEarly = !PendingArchiveRemote && !EarlySid.empty() && EarlySlot == slot && CurrentMs < EarlyMs + 120000;
            PendingArchiveSid = PendingArchiveRemote ? CoopActiveRemoteSid : (PendingArchiveEarly ? EarlySid : CoopNewSid(""));
            PendingArchiveKind = PendingArchiveRemote ? CoopActiveRemoteKind : (!CoopSavingKind.empty() ? CoopSavingKind : (CoopSavingForAuto ? "auto" : "manuell"));
        }
        EarlySid.clear();
        EarlySlot = -1;
        // v93: Durchlauf - beim Mitspeichern der des Ausloesers; eigene gemeinsame Sicherung ohne Durchlauf (aelterer Stand
        // weitergespielt, Verbinden im Spiel): jetzt einen anlegen
        if (PendingArchiveRemote)
            PendingArchiveRun = CoopActiveRemoteRun;
        else {
            if (CoopCurrentRun.empty() && !CoopBackupSavePending && (ServerThread || ClientThread)) {
                const std::string me = MyNickname.ToChar();
                const std::string other = CoopPartnerNick.empty() ? std::string("Mitspieler") : CoopPartnerNick;
                CoopRunSet(ServerThread ? CoopRunNew(me, other) : CoopRunNew(other, me), "erste gemeinsame Sicherung ohne Durchlauf");
            }
            PendingArchiveRun = CoopCurrentRun;
        }
        CoopLastSaveMs = CurrentMs;
    }

    static int CoopEntryVarsSlot = -1;   // u140 (P139): dieser Slot wird gerade geladen
    static bool TestLoadAlone = false;   // u159 (P165): Testlauf - der naechste eigene Ladevorgang nur fuer mich (CoopSaveSyncTestOwnLoad)

    // u159 (P165): eigener Ladevorgang eines Slots mit fremder Welt. Nach einer Uebernahme ohne eigene Kopie danach (der Partner laedt,
    // eigener Ladewunsch) liegen im Slot die Welt des Partners und darin sein Held - der eigene steht nur in der COOPHERO.TXT des Slots.
    // Testlauf b181: Der Host lud so einen Slot beim Neustart aus dem Hauptmenue und war danach ein Klon des Clients, sein Fortschritt
    // weg. Wie die F9-Liste den eigenen Helden einsetzen, auch ohne Verbindung: die COOPHERO.TXT des Slots, wenn sie von diesem PC ist
    // (vor u159 ohne PC-Kennung: Art "uebernommen"), sonst die eigene Kopie dieser Kennung, sonst die zeitlich naechste. Allgemein.
    static void OwnLoadForeignHero(int slot) {
        const std::string dir = CoopSlotDir(slot);
        CoopSaveMeta m;
        if (!CoopReadMeta(dir, m) || m.src.empty() || CoopMetaMine(m))
            return;
        CoopHero h;
        std::string from;
        if (CoopHeroRead(dir, h) && (h.pc.empty() ? m.kind == "uebernommen" : h.pc == CoopMyPc())) {
            h.exact = h.hasPos;   // die Uebernahme speichert nur die Lage genau dieses Stands mit
            from = "dem Slot";
        }
        else {
            h = CoopHero();
            const std::string own = m.sid.empty() ? std::string() : CoopOwnCopyDir(m.sid);
            if (!own.empty() && CoopHeroRead(own, h)) {
                h.exact = true;
                from = "der eigenen Kopie " + m.sid;
            }
            else {
                h = CoopHero();
                long long diff = -1;
                const long long stime = m.stime > 0 ? m.stime : CoopFileUnixTime(dir + "SAVEINFO.SAV");
                const std::string nearDir = stime > 0 ? CoopNearestOwnHeroDir(stime, diff, m.beginn) : std::string();
                if (!nearDir.empty() && CoopHeroRead(nearDir, h)) {
                    char b[64];
                    _snprintf(b, sizeof(b), " (%.1f h Abstand)", diff / 3600.0);
                    b[sizeof(b) - 1] = 0;
                    from = "dem zeitlich naechsten Stand " + nearDir + b;
                }
                else
                    h = CoopHero();
            }
        }
        if (!h.valid) {
            SaveSyncLog("lade Slot %d mit der Welt von %s (%s): kein eigener Held gefunden - es bleibt der Held aus dem Stand", slot, m.src.c_str(), m.kind.c_str());
            return;
        }
        PendingHeroApply = true;
        PendingHeroSetMs = GetCurrentMs();
        PendingHero = h;
        PendingHeroSrc = m.srcname.empty() ? m.src : m.srcname;
        SaveSyncLog("lade Slot %d mit der Welt von %s (%s): eigener Held aus %s (Stufe %d, %u Gegenstaende)", slot, m.src.c_str(), m.kind.c_str(),
            from.c_str(), h.level, (unsigned)h.items.size());
    }

    // u160 (P167): eigener Ladevorgang eines eigenen Stands - die Haltungen je Held (gs=Q) der eigenen COOPHERO.TXT gelten wieder, sobald die
    // Namensliste steht, wie nach einer Uebernahme (P156: "beim Laden gelten die eigenen"). Release-Test 0.5.0: In Gothic 1 und Othello
    // hatte der Host nach dem eigenen Laden den Wert von vor seinem Gildenfortschritt (im Stand 3, danach 2), Gothic 2 behielt ihn.
    static void OwnLoadGuildNpcs(int slot) {
        const std::string dir = CoopSlotDir(slot);
        CoopSaveMeta m;
        CoopHero h;
        if ((CoopReadMeta(dir, m) && !CoopMetaMine(m)) || !CoopHeroRead(dir, h) || (!h.pc.empty() && h.pc != CoopMyPc()))
            return;
        const int n = CoopHeroGuildNpcsAgain(h.gstate);
        if (n > 0)
            SaveSyncLog("lade Slot %d: %d Haltungen des eigenen Helden vorgemerkt (gelten, sobald die Namensliste steht)", slot, n);
    }

    void CoopSaveSyncOnLoadBegin() {
        const int slot = UnionCore::SaveLoadGameInfo.slotID;
        CoopLogSlot = slot;   // u307 (P480)
        CoopEntryVarsSlot = slot;
        const bool alone = TestLoadAlone;   // u159 (P165)
        TestLoadAlone = false;
        CoopMenuLoadDeferred = false;
        CoopLoadDialogNoWait = false;   // u155 (P160): gilt nur fuer diesen Ladevorgang
        CoopHeroGuildBaseReset();   // u154 (P159): der Stand vor den Gilden-Infos gehoert zum geladenen Stand
        if (SaveStatePeers())   // u237 (P282): waehrend des Ladens kann ich nicht mitspeichern - der Spieltakt steht, also gleich melden
            SaveStateSend(false, CoopTr("l\xE4" "dt", "loading"));
        if (slot >= 1) {   // u150 (P154): auch nach einem Neustart gelten die Werte dieses Stands weiter je Held
            CoopHero stand;
            if (CoopHeroRead(CoopSlotDir(slot), stand))
                CoopHeroGuildNote(stand.gstate);
        }
        CoopLastLoadSid.clear();   // u30
        if (!CoopActiveRemoteSid.empty()) {   // wir laden auf Wunsch des Partners
            CoopLastLoadSid = CoopActiveRemoteSid;
            SaveSyncLog("lade Slot %d auf Wunsch des Partners (%s)", slot, CoopActiveRemoteSid.c_str());
            CoopActiveRemoteSid.clear();
            JoinLoadNow = true;           // v76: Ende in CoopSaveSyncWorldLoaded (Fortsetzen, eigene Kopie)
            DivergedHero.valid = false;   // v76: der gemerkte Held ist in diesem Ladevorgang aufgegangen (oder gilt nicht mehr)
            if (!TakeLoadTargeted)
                PostTakeSidNext.clear();
            TakeLoadTargeted = false;
            return;
        }
        // Eigener Ladevorgang: ein noch offener Held gehoert nicht zu diesem Stand (ausser aus der F9-Liste)
        const bool fromList = PendingHeroLocalOk;
        if (!PendingHeroLocalOk)
            PendingHeroApply = false;
        PendingHeroLocalOk = false;
        if (slot >= 1 && !fromList)   // u159 (P165): Slot mit fremder Welt - eigener Held, auch ohne Verbindung
            OwnLoadForeignHero(slot);
        if (slot >= 1 && !PendingHeroApply)   // u160 (P167): eigener Stand - eigene Haltungen je Held neu
            OwnLoadGuildNpcs(slot);
        PostTakeSid.clear();   // v76: eigene Kopie nach einer Uebernahme - der Stand ist jetzt ein anderer
        PostTakeSidNext.clear();
        if (slot >= 1)   // v93: eigener Ladevorgang - es gilt der Durchlauf dieses Stands (auch ohne Coop; leer = aelterer Stand)
            CoopRunSet(CoopSlotRun(slot), "eigener Ladevorgang");
        if (slot >= 1) {   // u307 (P472): der Beginn gehoert zum geladenen Stand (ohne Angabe unbekannt)
            CoopSaveMeta alt;
            CoopSpielBeginn = CoopReadMeta(CoopSlotDir(slot), alt) ? alt.beginn : 0;
        }
        if (slot < 0 || !SaveSyncAktiv())
            return;
        if (CoopSyncSuspended() || alone) {   // v76: Pause/Stoerung - nur fuer mich; u159 (P165): Testlauf
            SaveSyncLog("lade Slot %d - %s: nur fuer mich, der Partner laedt nicht mit", slot, alone ? "Testlauf" : IsCoopPaused ? "Pause" : "Verbindung gestoert");
            RemoteLoadPending = false;
            RemoteSaveQueue.clear();
            TakeJob.active = false;
            return;
        }
        CoopSaveMeta m;
        CoopReadMeta(CoopSlotDir(slot), m);
        CoopLastLoadSid = m.sid;   // u30
        m.slot = slot;
        if (m.name.empty())
            m.name = CoopSlotName(slot);
        if (m.src.empty())
            m.src = CoopMe();
        if (m.sid.empty() && slot >= 1 && CoopFileExists(CoopSlotDir(slot) + "SAVEINFO.SAV")) {
            // v19: Stand ohne Kennung (z. B. vor dem Verbinden gespeichert) - jetzt eine vergeben und
            // archivieren, damit der Partner ihn uebernehmen kann.
            m.sid = CoopNewSid("geladen_");
            m.kind = "geladen";
            m.by = CoopMe();
            m.bypc = CoopMyPc();
            m.src = CoopMe();
            m.srcpc = CoopMyPc();
            m.srcname = MyNickname.ToChar();
            m.time = CoopNowText("time");
            m.stime = CoopFileUnixTime(CoopSlotDir(slot) + "SAVEINFO.SAV");
            m.run = CoopCurrentRun;   // v93: lokaler Stand eines Durchlaufs (COOPRUN.TXT) bleibt in seinem Durchlauf
            CoopWriteMeta(CoopSlotDir(slot), m);
            CoopArchiveDir(CoopSlotDir(slot), m.sid, NULL, NULL);
        }
        if (m.stime <= 0)   // v55: fuer den zeitlich naechsten Helden beim Partner; v76 bevorzugt aus COOPSYNC.TXT
            m.stime = CoopFileUnixTime(CoopSlotDir(slot) + "SAVEINFO.SAV");
        // v76: Manifest-Pruefsumme des Inhalts, den der Partner zu dieser Kennung bekommt (eigene Kopie bzw. Partnerkopie)
        if (!m.sid.empty()) {
            const std::string d = CoopMetaMine(m) ? CoopOwnCopyDir(m.sid) : CoopArchiveFind(m.sid + "__von_" + CoopSrcKey(m));   // v93
            CoopManifest man;
            if (!d.empty() && CoopDirExists(d) && CoopManifestEnsure(d, man))
                m.mh = CoopManifestHash(man);
        }
        CoopLastLoadSid = m.sid;   // u30: auch eine eben vergebene Kennung ("geladen_...")
        SendMetaReq(SYNC_LOAD_REQ, m);
        SaveSyncLog("lade Slot %d (%s, Kennung %s, Welt von %s%s) - Partner uebernimmt", slot, m.name.c_str(), m.sid.empty() ? "KEINE" : m.sid.c_str(),
            m.src.c_str(), "");
        RemoteLoadPending = false;   // ein eigener Ladevorgang ersetzt einen offenen Auftrag
        RemoteLoadHostWins = false;
        RemoteSaveQueue.clear();
        TakeJob.active = false;
    }

    void CoopSaveSyncWorldLoaded() {
        CoopLoadEndMs = GetCurrentMs();
        if (CoopLogSlot >= 1) {   // u307 (P480): Das Tagebuch kommt aus dem Stand, vielleicht in der Sprache des Partners. Der Vergleichsstand (StoryTakeBaseline) entsteht erst 3 s spaeter
            std::vector<std::uint8_t> datei;
            if (CoopReadWholeFile(CoopSlotDir(CoopLogSlot) + "COOPLOG.TXT", datei) && !datei.empty())
                CoopLogGeladen(std::string((const char*)&datei[0], datei.size()));
        }
        CoopLogSlot = -1;
        if (!JoinLoadNow)
            return;
        // v76: ein Ladevorgang auf Wunsch des Partners ist durch - Stand wieder gemeinsam
        JoinLoadNow = false;
        CoopDesyncWarn = false;
        if (!PostTakeSidNext.empty()) {   // gezielte Uebernahme: gleich danach eigene Kopie dieser Kennung speichern
            PostTakeSid = PostTakeSidNext;
            PostTakeSlot = PostTakeSlotNext;
            PostTakeBy = PostTakeByNext;
            PostTakeByPc = PostTakeByPcNext;
            PostTakeName = PostTakeNameNext;
            PostTakeAt = CoopLoadEndMs + 2500;
            PostTakeSidNext.clear();
        }
        if (JoinPending) {
            JoinPending = false;
            JoinTries = 0;
            SaveSyncLog("Uebernahme nach %s abgeschlossen", JoinWhy == "resume" ? "dem Fortsetzen" : "dem Verbinden");
        }
        if (IsCoopPaused && ClientThread && !ServerThread) {   // Fortsetzen: erst jetzt (die Welt ist die des Hosts)
            IsCoopPaused = false;
            ChatLog(CoopTr("Weltabgleich l\xE4" "uft wieder.", "Restoring world synchronization."));
            SaveSyncLog("Pause beendet - Host-Stand geladen, eigener Held vom Pausenbeginn");
        }
    }

    // v24 (Wunsch des Nutzers: "nicht erst danach"): den eigenen Helden samt Lage gleich im Lade-Rueckruf
    // Game_LoadEnd_SaveGame einsetzen, bevor das erste Bild gezeichnet wird. Die Spielstand-Datei selbst
    // (binaeres Engine-Archiv) bleibt unveraendert - auch die archivierte Kopie. Der verzoegerte Weg im
    // Pulse (HandleHeroApply) bleibt als Rueckfall, falls der Rueckruf nicht kam.
    // v76: ohne SaveSyncAktiv - der Auftrag kam aus einem Coop-Ladevorgang und gilt, auch wenn die Verbindung inzwischen weg ist.
    static void CoopHeroApply(const CoopHero& h);
    void CoopSaveSyncApplyHeroAtLoad() {
        if (!PendingHeroApply || !player)
            return;
        PendingHeroApply = false;
        CoopHeroApply(PendingHero);
        SaveSyncLog("eigener Held schon im Ladevorgang eingesetzt");
        ChatLog(string::Combine(CoopTr("Stand von %s " "\xFC" "bernommen - eigener Held wiederhergestellt.", "Took over %s's state - own hero restored."), string(PendingHeroSrc.c_str())));
    }

    void CoopSaveSyncPeerJoined() {
        CoopRulesSendSoon();   // v75: Schwierigkeit und Abgleich gleich an den Neuen (sonst bis zu 5 s spaeter)
        CoopPeerCount++;
        if (CoopPeerCount == 1)
            CoopLastSaveMs = CurrentMs;   // erste Auto-Sicherung nach dem vollen Intervall
    }

    void CoopSaveSyncPeerLeft() {
        if (CoopPeerCount > 0)
            CoopPeerCount--;
    }

    int CoopSaveSyncPeers() {   // v39: verbundene Clients (Host), fuer den Rollenwechsel in Plugin.cpp
        return CoopPeerCount;
    }

    // --- Uebernahme einer fremden Welt -----------------------------------------------------------

    // v76: Uebernahme gescheitert - Grund ins Log, im Spiel bleibt eine Warnung im Bild, bis ein Laden gelingt (S5)
    static void TakeFail(const std::string& error, const std::string& chat) {
        SaveSyncLog("Uebernahme %s abgebrochen: %s", TakeJob.sid.c_str(), error.c_str());
        if (!chat.empty())
            ChatLog(string(chat.c_str()), zCOLOR(255, 80, 80, 255));
        CoopTakeError = error;
        CoopTakeErrorMs = CurrentMs;
        FilesIn.erase(TakeJob.sid + "|" + TakeJob.srcKey);
        TakeJob.active = false;
        if (player && !JoinPending)
            CoopDesyncWarn = true;
    }

    // v76: srcpc = PC der Welt, mh = Manifest-Pruefsumme laut Auftrag, targeted = Auftrag nur fuer mich (Verbinden, Fortsetzen,
    // Hauptmenue) - dann gilt der beim Pausenbeginn/Abbruch gemerkte Held (Variante b), und danach wird die eigene Kopie gespeichert.
    static void StartTakeJob(const std::string& sid, const std::string& src, const std::string& srcpc, const std::string& mh, int slot,
        const std::string& name, bool backupWanted, bool targeted, bool standHero = false) {   // u299 (NB8): standHero - der Held aus dem Stand gilt
        TakeJob = CoopTakeJob();
        CoopTakeError.clear();
        TakeJob.active = true;
        TakeJob.sid = sid;
        TakeJob.src = src;
        TakeJob.srcpc = srcpc;
        TakeJob.srcKey = !srcpc.empty() ? srcpc : src;
        TakeJob.mh = mh;
        TakeJob.targeted = targeted;
        TakeJob.slot = slot;
        TakeJob.name = name;
        TakeJob.step = 0;
        TakeJob.since = CurrentMs;
        TakeJob.run = CoopCurrentRun;   // v93: aus dem Lade-/Speicherauftrag des Partners (CoopSaveSyncReceive)
        TakeJob.backupWanted = backupWanted && CoopBackupBeforeLoad;
        // Held: so, wie er zu dieser Kennung war (eigene Sicherung), sonst der aktuelle
        const std::string own = CoopOwnCopyDir(sid);
        long long diff = -1;
        std::string nearDir;
        if (standHero) {   // u299 (NB8): Spielstart - kein eigener Held, der Held aus dem Stand des Hosts gilt
            SaveSyncLog("Uebernahme %s von %s: Spielstart - der Held aus dem Stand des Hosts gilt", sid.c_str(), src.c_str());
        }
        else if (targeted && DivergedHero.valid) {
            TakeJob.hero = DivergedHero;
            SaveSyncLog("Uebernahme %s von %s: eigener Held vom %s (Stufe %d, %u Gegenstaende)", sid.c_str(), src.c_str(), DivergedWhy.c_str(),
                DivergedHero.level, (unsigned)DivergedHero.items.size());
        }
        else if (!own.empty() && CoopHeroRead(own, TakeJob.hero)) {
            TakeJob.hero.exact = true;   // v89: Lage gehoert zu diesem Stand
            SaveSyncLog("Uebernahme %s von %s: eigener Held aus der eigenen Sicherung", sid.c_str(), src.c_str());
        }
        else if (!player && RemoteLoad.stime > 0 && !(nearDir = CoopNearestOwnHeroDir(RemoteLoad.stime, diff, RemoteLoad.beginn)).empty() &&
            CoopHeroRead(nearDir, TakeJob.hero)) {
            // v55 (Nutzer: "der Held, der von der Zeit am naechsten zu dem geladenen Save ist"): normaler Spielstand des Hosts aus
            // dem Hauptmenue - hier gibt es noch keinen aktuellen Helden.
            SaveSyncLog("Uebernahme %s von %s: kein eigener Held zu dieser Kennung - zeitlich naechster aus %s (%.1f h Abstand zur Speicherzeit)",
                sid.c_str(), src.c_str(), nearDir.c_str(), diff / 3600.0);
        }
        else if (!player) {
            SaveSyncLog("Uebernahme %s von %s: kein eigener Held gefunden - es bleibt der Held aus dem Stand des Hosts", sid.c_str(), src.c_str());
        }
        else {
            TakeJob.hero = CoopHeroCapture();
            TakeJob.heroNow = true;
            SaveSyncLog("Uebernahme %s von %s: eigener Held = aktueller Stand", sid.c_str(), src.c_str());
        }
        if (standHero)   // u299 (NB8)
            ChatLog(CoopTr("Der Start des Hosts wird \xFC" "bernommen.", "Taking over the host's start."));
        else
            ChatLog(string::Combine(CoopTr("\xDC" "bernehme den Stand von %s - eigener Held bleibt erhalten.", "Taking over %s's state - your own hero is kept."), string(src.c_str())));
    }

    static void TakeJobLoad() {
        const std::string from = CoopPartnerCopyDir(TakeJob.sid, TakeJob.srcKey);
        const int slot = (TakeJob.slot >= 1 && TakeJob.slot <= (int)CoopAddr::saveSlotCount) ? TakeJob.slot : CoopNextReservedSlot();
        const std::string own = CoopOwnCopyDir(TakeJob.sid);
        CoopSaveMeta m;
        CoopReadMeta(from, m);
        m.sid = TakeJob.sid;
        m.src = TakeJob.src;
        if (!TakeJob.srcpc.empty())
            m.srcpc = TakeJob.srcpc;
        m.kind = "uebernommen";
        m.slot = slot;
        // u154 (P159): Gildenfortschritt des Hosts, bei dem der eigene Held nie dabei war - Namen aus der COOPHERO.TXT des Hosts, Werte aus der eigenen Welt bzw. vom Stand davor
        CoopHero srcHero;
        std::string guildText;
        if (CoopHeroRead(from, srcHero) && CoopHeroGuildMerge(TakeJob.hero.gstate, srcHero.gstate, TakeJob.heroNow && player, guildText) > 0)
            SaveSyncLog("Uebernahme %s: Gildenfortschritt von %s, bei dem ich nicht dabei war: %s", TakeJob.sid.c_str(), TakeJob.src.c_str(), guildText.c_str());
        // v76 (S4): Slot sicher ersetzen und pruefen; Schnellleiste, Kennung und Held kommen vor dem Tausch dazu
        // u299 (NB6): Ordner der eigenen Sicherung - ohne eigene Kopie zu dieser Kennung der gerade gesicherte Stand
        std::string eigene = own;
        if (eigene.empty() && TakeJob.hero.valid) {
            long long abstand = 0;
            eigene = CoopNearestOwnHeroDir(CoopUnixNow(), abstand);
        }
        int eigeneHeroFiles = 0;   // u299 (NB6)
        std::string why;
        const int n = CoopSlotReplace(slot, from, [&](const std::string& d) {
            if (!own.empty() && CoopFileExists(own + "HOTBARINSTANCES.SAV"))   // eigene Schnellleiste passt zum eigenen Inventar
                CopyFileA((own + "HOTBARINSTANCES.SAV").c_str(), (d + "HOTBARINSTANCES.SAV").c_str(), FALSE);
            if (!eigene.empty()) {   // u299 (NB6): weitere Dateien des eigenen Helden (Schnellleisten der Mod)
                for (const std::string& f : CoopModHeroFiles())
                    if (CoopFileExists(eigene + f)) {
                        CopyFileA((eigene + f).c_str(), (d + f).c_str(), FALSE);
                        eigeneHeroFiles++;
                    }
            }
            CoopWriteMeta(d, m);
            CoopHero stored = TakeJob.hero;
            if (!stored.exact)
                stored.hasPos = false;   // v89: fremde Lage (anderer Stand) nicht mit diesem Stand speichern
            CoopHeroWrite(d, stored);
        }, why);
        if (n <= 0) {
            TakeFail(CoopTr("Der Stand lie\xDF sich nicht in Slot ", "The save could not be copied to slot ") + std::to_string(slot) + CoopTr(" kopieren (", " (") + why + ").", std::string(CoopTr("\xDC" "bernahme fehlgeschlagen (Dateien).", "Takeover failed (files).")));
            return;
        }
        SaveSyncLog("Uebernahme %s: Welt von %s in Slot %d (%d Dateien, geprueft), lade", TakeJob.sid.c_str(), TakeJob.src.c_str(), slot, n);
        if (eigeneHeroFiles > 0)   // u299 (NB6)
            SaveSyncLog("Uebernahme %s: %d Dateien des eigenen Helden (Schnellleisten) aus %s", TakeJob.sid.c_str(), eigeneHeroFiles,
                eigene.c_str());
        PendingHeroApply = true;
        PendingHeroSetMs = GetCurrentMs();
        PendingHero = TakeJob.hero;
        PendingHeroSrc = TakeJob.src;
        TakeJob.active = false;
        TakeLoadTargeted = TakeJob.targeted;   // v76: danach eigene Kopie speichern (CoopSaveSyncWorldLoaded)
        if (TakeJob.targeted) {
            PostTakeSidNext = TakeJob.sid;
            PostTakeSlotNext = slot;
            PostTakeByNext = TakeJob.src;
            PostTakeByPcNext = TakeJob.srcpc;
            PostTakeNameNext = m.name.empty() ? "Coop " + CoopNowText("time") : m.name;
        }
        CoopActiveRemoteSid = m.sid;
        CoopDoLoad(slot);
        if (!CoopMenuLoadDeferred)   // v40: im Hauptmenue laedt CGameManager::Menu erst danach - Kennung bis Game_LoadBegin halten
            CoopActiveRemoteSid.clear();
    }

    // Schritt fuer Schritt: Sicherung des aktuellen Stands -> Dateien beschaffen -> laden.
    static bool TakeJobPulse() {
        if (!TakeJob.active)
            return false;
        if (TakeJob.step == 0) {
            if (TakeJob.backupWanted && !CoopBackupSavePending) {
                std::string why;
                if (CoopCanSaveNow(why)) {
                    const int slot = CoopNextReservedSlot();
                    CoopBackupForeignSlot(slot);
                    CoopBackupSavePending = true;
                    if (CoopDoSave(slot, "Coop Sicherung " + CoopNowText("time")))   // u299 (NB9)
                        SaveSyncLog("vor der Uebernahme den aktuellen Stand gesichert (Slot %d)", slot);
                    else
                        SaveSyncLog("Sicherung vor der Uebernahme nicht moeglich (%s) - uebersprungen", "von der Mod abgelehnt");
                    CoopBackupSavePending = false;
                }
                else
                    SaveSyncLog("Sicherung vor der Uebernahme nicht moeglich (%s) - uebersprungen", why.c_str());
            }
            TakeJob.step = 1;
            return true;
        }
        if (TakeJob.step == 1) {
            const std::string cache = CoopPartnerCopyDir(TakeJob.sid, TakeJob.srcKey);
            if (!TakeJob.requested && CoopDirExists(cache)) {
                // v76 (S2): eine schon vorhandene Kopie nur nehmen, wenn sie vollstaendig ist und zum Auftrag passt
                CoopManifest man;
                std::string why;
                bool ok = CoopManifestEnsure(cache, man) && CoopManifestCheck(cache, man, why);
                if (ok && !TakeJob.mh.empty() && CoopManifestHash(man) != TakeJob.mh) {
                    ok = false;
                    why = "anderer Inhalt als beim Absender";
                }
                if (ok) {
                    TakeJob.step = 2;
                    return true;
                }
                SaveSyncLog("vorhandene Kopie %s unbrauchbar (%s) - hole neu", cache.c_str(), why.empty() ? "nicht lesbar" : why.c_str());
                CoopSetAside(cache, "unbrauchbar");
            }
            if (TakeJob.requested && CoopDirExists(cache)) {   // Empfang fertig und geprueft (ReceiveFileEnd)
                TakeJob.step = 2;
                return true;
            }
            const std::string key = TakeJob.sid + "|" + TakeJob.srcKey;
            if (!TakeJob.requested) {
                // v76: an den Spieler, der diesen PC gerade hat (Rolle kann sich seit dem Speichern geaendert haben)
                std::string to = CoopRoleOfPc(TakeJob.srcpc);
                if (to.empty())
                    to = TakeJob.src;
                if (to.empty() || to == CoopMe()) {
                    TakeFail(std::string(CoopTr("Der PC mit diesem Stand ist nicht verbunden.", "The PC with this save is not connected.")), CoopTr("Stand ", "Save ") + TakeJob.sid + CoopTr(": der PC mit diesem Stand ist nicht verbunden - NICHT " "\xFC" "bernommen.", ": the PC with this save is not connected - NOT taken over."));
                    return false;
                }
                FilesIn.erase(key);   // v71: Zaehler einer frueheren, abgebrochenen Uebertragung derselben Kennung nicht mitzaehlen
                std::string part = cache;
                part.erase(part.size() - 1);
                CoopRemoveTempDir(part + ".part\\");   // v76: Reste einer abgebrochenen Uebertragung
                json j;
                j["to"] = to;
                j["sid"] = TakeJob.sid;
                if (!TakeJob.srcpc.empty())
                    j["srcpc"] = TakeJob.srcpc;   // v76: welcher PC die Welt hat (der Angefragte prueft es)
                if (CoopZipReady())
                    j["z"] = 1;       // v71: gepackt schicken
                SaveSyncSend(j, SYNC_FILE_REQ);
                TakeJob.requested = true;
                TakeJob.since = CurrentMs;
                CoopTakeChatMs = CurrentMs;
                SaveSyncLog("fordere Stand %s bei %s an%s", TakeJob.sid.c_str(), to.c_str(), CoopZipReady() ? " (gepackt)" : "");
            }
            else {
                // v71: abbrechen erst, wenn 120 s lang NICHTS mehr ankommt - vorher 180 s ab der Anforderung, auch mitten in
                // einer langsamen, aber laufenden Uebertragung (8,6 MB brauchten im Test v69 rund 70 s).
                auto it = FilesIn.find(key);
                const long long last = (it != FilesIn.end() && it->second.lastMs > TakeJob.since) ? it->second.lastMs : TakeJob.since;
                if (CurrentMs > last + 120000) {
                    TakeFail(std::string(CoopTr("Vom Host kam 120 s lang nichts mehr an - nicht geladen.", "Nothing arrived from the host for 120 s - not loaded.")),
                        CoopTr("Stand von ", "State from ") + TakeJob.src + CoopTr(" kam nicht an - NICHT " "\xFC" "bernommen, St" "\xE4" "nde weichen ab!", " did not arrive - NOT taken over, states differ!"));
                }
                else if (player && it != FilesIn.end() && it->second.total > 0 && CurrentMs > CoopTakeChatMs + 10000) {
                    CoopTakeChatMs = CurrentMs;   // im Spiel: alle 10 s Fortschritt im Chat
                    ChatLog(string::Combine(CoopTr("Stand von %s: %i %% (%i von %i KB)", "State from %s: %i %% (%i of %i KB)"), string(TakeJob.src.c_str()),
                        (int)(it->second.bytes * 100 / it->second.total), (int)(it->second.bytes / 1024), (int)(it->second.total / 1024)));
                }
            }
            return false;
        }
        if (PendingArchiveSlot >= 0)
            return false;   // erst die Sicherung fertig archivieren
        if (CoopLoadBlockedByMenu("Uebernahme"))
            return false;   // v80: Stand liegt bereit, geladen wird nach dem Menue
        TakeJobLoad();
        return true;
    }

    // --- Empfang ---------------------------------------------------------------------------------

    // --- v39: vor jeder gemeinsamen Sicherung alle fragen -----------------------------------------------------------
    //
    // Nutzer: "wenn das Speichern nicht moeglich ist, weil einer beschaeftigt ist, dann soll keine Sicherung angelegt werden,
    // sondern erst eine Minute spaeter - so oft, bis es klappt". Bisher speicherte der Host (Auto-Sicherung, Abgleich) sofort
    // und archivierte; ein beschaeftigter Client gab nach 60 s auf ("NICHT mitgespeichert Dialog") - die Sicherung des Hosts
    // stand ohne Gegenstueck. Jetzt fragt der Host erst alle Clients (SAVE_CHECK -> SAVE_READY, 5 s Frist); gespeichert und
    // archiviert wird nur, wenn alle (und er selbst) bereit sind, sonst neuer Versuch nach einer Minute, ohne Ende.
    static int CoopCheckKind = 0;                 // 0 keine Frage offen, 1 Auto-Sicherung, 2 Abgleich
    static long long CoopCheckCid = 0, CoopCheckDeadline = 0;
    static int CoopCheckAnswers = 0;
    static std::map<std::string, std::string> CoopCheckBusy;   // Spieler -> Grund
    static long long CoopHostSyncRetryMs = 0;

    static void CoopCheckStart(int kind) {
        CoopCheckKind = kind;
        CoopCheckCid = CurrentMs;
        CoopCheckDeadline = CurrentMs + 5000;
        CoopCheckAnswers = 0;
        CoopCheckBusy.clear();
        json j;
        j["cid"] = std::to_string(CoopCheckCid);
        SaveSyncSend(j, SYNC_SAVE_CHECK);
    }

    static void CoopCheckAnswer(const std::string& id, const json& e) {
        if (!CoopCheckKind || !e.contains("cid") || !e["cid"].is_string() || e["cid"].get<std::string>() != std::to_string(CoopCheckCid))
            return;
        CoopCheckAnswers++;
        const bool ok = e.contains("ok") && e["ok"].is_number() && e["ok"].get<int>() != 0;
        if (!ok)
            CoopCheckBusy[id] = e.contains("why") && e["why"].is_string() ? e["why"].get<std::string>() : std::string("beschaeftigt");
    }

    // 1 alle bereit, 0 noch offen, -1 jemand beschaeftigt oder keine Antwort (why = Grund)
    static int CoopCheckResult(std::string& why) {
        if (!CoopCheckBusy.empty()) {
            why.clear();
            for (auto& b : CoopCheckBusy)
                why += (why.empty() ? "" : ", ") + b.first + ": " + b.second;
            return -1;
        }
        if (CoopCheckAnswers >= CoopPeerCount)
            return 1;
        if (CurrentMs > CoopCheckDeadline) {
            why = "keine Antwort vom Mitspieler";
            return -1;
        }
        return 0;
    }

    // --- u237 (P282): Speicherbereitschaft beider Seiten -----------------------------------------------------------------
    //
    // Nutzer 09.11.: "es war ausserdem wieder so dass der client zb erst gespeichert hat, als der host fertig war also zu sehr
    // versetzt. Loese dieses problem auch endgueltig", "vielleicht sollte es auch nicht moeglich sein zu speichern wenn der Partner
    // aktuell nicht kann". Gemessen an den Dateizeiten der Slots: Auto-Sicherungen und seit P281 auch die Sicherungen der Testlaeufe
    // beginnen auf beiden PCs in derselben Zehntelsekunde. Versetzt blieb, was der Partner nicht sofort kann (CoopCanSaveNow: Dialog,
    // Inventar offen, Laden, Koerperzustand) - er speicherte erst danach (Archolos 09.11. 14:20: Startstand des Hosts, der Client 30 s
    // spaeter, nach seinem Dialog). Jetzt meldet jede Seite ihre Bereitschaft (SAVE_READY mit "st": bei jeder Aenderung, hoechstens
    // alle 250 ms, sonst alle 2 s). Eigene Sicherungen beginnen nur, wenn jeder Mitspieler gerade mitspeichern kann: das Menue (Haken
    // auf CGameManager::Write_Savegame) lehnt sonst ab und nennt den Grund; Testlauf, Startstand und Auto-Sicherung warten darauf.
    // Eine Meldung "kann" gilt 6 s, "kann nicht" 60 s (Laden haelt den Spieltakt an) - danach haelt sie nichts mehr auf (Verbindung
    // weg, aeltere Fassung ohne Meldung). Das Mitspeichern selbst bleibt wie bisher (wartet, bis es geht). Allgemein (G1/G2).
    struct PeerSaveState {
        bool ok = true;
        bool inv = false;   // u281 (P360): kann nur wegen des offenen Inventars nicht - beim Mitspeichern schliesst er es
        std::string why, nick;
        long long ms = 0;
    };
    static std::map<std::string, PeerSaveState> PeerSave;   // Mitspieler (Rolle) -> letzte Meldung
    static int OwnSaveOkSent = -1;
    static int OwnSaveInvSent = -1;   // u281 (P360)
    static std::string OwnSaveWhySent;
    static long long OwnSaveStateMs = 0;

    static bool SaveStatePeers() {
        return ServerThread ? CoopPeerCount > 0 : (ClientThread && CoopClientState == 2);
    }

    // eigene Bereitschaft - wie beim Mitspeichern haelt ein Client im Hauptmenue, in der Pause oder kurz vor der Uebernahme nichts auf
    static bool OwnSaveReady(std::string& why) {
        why.clear();
        if (!player || (!ServerThread && (IsCoopPaused || JoinPending)))
            return true;
        return CoopCanSaveNow(why);
    }

    static void SaveStateSend(bool ok, const std::string& why, bool inv) {   // u281 (P360): Vorgabe inv = false in der Deklaration oben
        OwnSaveOkSent = ok ? 1 : 0;
        OwnSaveInvSent = inv ? 1 : 0;
        OwnSaveWhySent = why;
        OwnSaveStateMs = CurrentMs;
        json j;
        j["st"] = 1;
        j["ok"] = ok ? 1 : 0;
        j["inv"] = inv ? 1 : 0;   // u281 (P360)
        j["why"] = why;
        j["nick"] = std::string(MyNickname.ToChar());
        SaveSyncSend(j, SYNC_SAVE_READY);
    }

    static void SaveStatePulse() {
        if (!SaveStatePeers()) {
            OwnSaveOkSent = -1;
            return;
        }
        std::string why, why2;
        const bool ok = OwnSaveReady(why);
        const bool inv = !ok && player && CoopCanSaveNow(why2, true);   // u281 (P360): nur das eigene Inventar ist offen
        const bool changed = (ok ? 1 : 0) != OwnSaveOkSent || (inv ? 1 : 0) != OwnSaveInvSent || why != OwnSaveWhySent;
        if ((changed && CurrentMs >= OwnSaveStateMs + 250) || CurrentMs >= OwnSaveStateMs + 2000)
            SaveStateSend(ok, why, inv);
    }

    static void SaveStateReceive(const std::string& who, const json& e) {
        PeerSaveState& s = PeerSave[who];
        const bool ok = !e.contains("ok") || !e["ok"].is_number() || e["ok"].get<int>() != 0;
        const std::string why = e.contains("why") && e["why"].is_string() ? e["why"].get<std::string>() : std::string();
        if (e.contains("nick") && e["nick"].is_string())
            s.nick = e["nick"].get<std::string>();
        if (ok != s.ok) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 30))
                SaveSyncLog("%s kann %s mitspeichern%s%s (P282)", who.c_str(), ok ? "wieder" : "gerade nicht", ok ? "" : ": ", ok ? "" : why.c_str());
        }
        s.ok = ok;
        s.inv = !ok && e.contains("inv") && e["inv"].is_number() && e["inv"].get<int>() != 0;   // u281 (P360)
        s.why = why;
        s.ms = CurrentMs;
    }

    // kann ein Mitspieler gerade nicht mitspeichern? why = "Diego: Dialog"
    // u281 (P360): invOk - Menue-Speichern: wer nur das eigene Inventar offen hat, schliesst es beim Mitspeichern und haelt nichts auf
    static bool PeerSaveBusy(std::string& why, bool invOk = false) {
        why.clear();
        if (!SaveStatePeers())
            return false;
        for (auto const& p : PeerSave) {
            const PeerSaveState& s = p.second;
            if (s.ok || (invOk && s.inv) || CurrentMs > s.ms + 60000)
                continue;
            why += std::string(why.empty() ? "" : ", ") + (s.nick.empty() ? p.first : s.nick) + ": " +
                (s.why.empty() ? std::string(CoopTr("besch\xE4" "ftigt", "busy")) : s.why);
        }
        return !why.empty();
    }

    // CoopAutoTest.cpp (Startstand): wie PeerSaveBusy
    bool CoopSaveSyncPartnerBusy(std::string& why) {
        return PeerSaveBusy(why);
    }

    // Menue-Speichern und jedes andere Write_Savegame, das GT nicht selbst ausloest (CoopDoSave): nur, wenn der Mitspieler gerade
    // mitspeichern kann. Sonst nichts speichern, Grund in die Meldungszeile - sobald er kann, geht es wieder.
    void __fastcall CGameManager_Write_Savegame_Coop(CGameManager* _this, void* vtable, int slot);
    CInvoke<void(__thiscall*)(CGameManager*, int)> Ivk_CGameManager_Write_Savegame_Coop(CoopAddr::CGameManager_Write_Savegame,
        &CGameManager_Write_Savegame_Coop, COOP_IVK(Save));
    void __fastcall CGameManager_Write_Savegame_Coop(CGameManager* _this, void* vtable, int slot) {
        std::string why;
        bool refuse = false;
        try {
            refuse = !CoopOwnSaveCall && slot >= 0 && SaveSyncAktiv() && !CoopSyncSuspended() && CoopRuleSaves() && PeerSaveBusy(why, true);   // u281 (P360)
        }
        catch (...) {
            refuse = false;
        }
        // u282 (P363, Nutzer 18.11.: "Das Speichern soll nicht moeglich sein, so lange einer auf dem Boden liegt"): eigener Held liegt bzw. tot -
        // liegt der Mitspieler, meldet er "Held tot/bewusstlos" und PeerSaveBusy lehnt ab
        if (!refuse && !CoopOwnSaveCall && slot >= 0 && player && (ServerThread || ClientThread) && (player->IsUnconscious() || player->IsDead())) {
            ChatLog(string(CoopTr("Nicht gespeichert - du liegst am Boden.", "Not saved - you are down.")), zCOLOR(255, 200, 80, 255));
            SaveSyncLog("Speichern in Slot %d abgelehnt - eigener Held liegt am Boden (P363)", slot);
            return;
        }
        if (refuse) {
            // u293 (P391, Nutzer 19.11.: "Speichern ist nicht immer moeglich"): P282 lehnte sofort ab - im Kampf meldete der Host fast
            // jede Sekunde "kann gerade nicht mitspeichern: Held beschaeftigt (Koerperzustand 26)" (Schlag, Parade, Sprung), das traf fast
            // jeden Versuch. Jetzt Slot und Namen merken und bis zu 20 s warten (HandleMenuSaveWait), dann selbst speichern.
            MenuSaveWaitSlot = slot;
            MenuSaveWaitName.clear();
            oCSavegameInfo* wInfo = ogame && ogame->savegameManager ? ogame->savegameManager->GetSavegame(slot) : NULL;
            if (wInfo)
                MenuSaveWaitName = wInfo->m_Name.ToChar();
            MenuSaveWaitSince = CurrentMs;
            ChatLog(string((std::string(CoopTr("Speichern wartet, bis der Mitspieler mitspeichern kann (", "Saving waits until your partner can save too (")) +
                why + CoopTr(") - h\xF6" "chstens 20 Sekunden.", ") - at most 20 seconds.")).c_str()), zCOLOR(255, 200, 80, 255));
            SaveSyncLog("Speichern in Slot %d wartet - der Mitspieler kann gerade nicht mitspeichern (%s) (P391)", slot, why.c_str());
            return;
        }
        Ivk_CGameManager_Write_Savegame_Coop(_this, slot);
    }

    // u302 (NB29, P428): Mit SaveBoost als eigenem Plugin (Data\Plugins\SaveBoost.vdf) laedt F9 den neuesten Schnellspielstand ohne Rueckfrage,
    // und im Coop gibt der Ladende die Welt fuer beide vor (CoopSaveSyncOnLoadBegin). Ein versehentliches F9 warf also beide zurueck, ein Stand aus dem Einzelspiel brachte
    // beiden eine fremde Welt. Darum laedt die Taste im laufenden Coop nur einen gemeinsamen Stand und erst beim zweiten Druck. Laden im Menue
    // und durch den Coop selbst bleibt, wie es ist
    static int SchnellladeSlot = -1;
    static long long SchnellladeMs = 0;
    static int SchnellladeTestTaste = 0;             // Testschritt: tut so, als waere die Taste gedrueckt
    static unsigned long SchnellladeAbgelehnt = 0;

    static int SchnellladeTaste() {   // Nummer der F-Taste von SaveBoost, wenn sie gerade gedrueckt ist, sonst 0
        if (SchnellladeTestTaste)
            return SchnellladeTestTaste;
        if (!zoptions || CoopSaveBoostEigen || !GetModuleHandleA("SAVEBOOST.DLL") || !zoptions->ReadInt("SAVEBOOST", "keys", 1))   // u309: unseres hat keine Tasten
            return 0;
        const int n = zoptions->ReadInt("SAVEBOOST", "keyLoad", 9);
        if (n < 1 || n > 12)
            return 0;
        // SaveBoost laedt beim Tastenereignis der Engine (gehalten zaehlt dort einmal) - deren Tastenstand gilt noch, wenn die Taste gerade
        // wieder losgelassen ist
        const int dik = n <= 10 ? KEY_F1 + n - 1 : KEY_F11 + n - 11;
        return (GetAsyncKeyState(VK_F1 + n - 1) & 0x8000) || (zinput && zinput->KeyPressed(dik)) ? n : 0;
    }

    static int SchnellladeUrteil(int slot, long long jetzt) {   // 0 = laden, 1 = erst nachfragen, 2 = kein gemeinsamer Stand
        if (!SaveSyncAktiv() || CoopSyncSuspended() || !SaveStatePeers())
            return 0;
        CoopSaveMeta m;
        if (!CoopReadMeta(CoopSlotDir(slot), m) || m.sid.empty() || (!CoopCurrentRun.empty() && CoopSlotRun(slot) != CoopCurrentRun))
            return 2;
        if (slot == SchnellladeSlot && jetzt >= SchnellladeMs + 500 && jetzt <= SchnellladeMs + 10000) {
            SchnellladeSlot = -1;
            return 0;
        }
        if (slot != SchnellladeSlot || jetzt > SchnellladeMs + 10000) {   // sonst zaehlt die Zeit ab dem ersten Druck weiter
            SchnellladeSlot = slot;
            SchnellladeMs = jetzt;
        }
        return 1;
    }

    int CoopSchnellladeProbe(int slot, long long jetzt) {   // Testschritt: nur das Urteil; Slot unter 0 vergisst den ersten Druck
        if (slot < 0) {
            SchnellladeSlot = -1;
            return 0;
        }
        return SchnellladeUrteil(slot, jetzt);
    }

#if ENGINE == Engine_G2A
    void __fastcall CGameManager_Read_Savegame_Coop(CGameManager* _this, void* vtable, int slot);
    CInvoke<void(__thiscall*)(CGameManager*, int)> Ivk_CGameManager_Read_Savegame_Coop(CoopAddr::CGameManager_Read_Savegame,
        &CGameManager_Read_Savegame_Coop, COOP_IVK(Save));
    void __fastcall CGameManager_Read_Savegame_Coop(CGameManager* _this, void* vtable, int slot) {
        int taste = 0, urteil = 0;
        CoopSaveMeta m;
        std::string name;
        if (!CoopOwnLoadCall) {
            try {
                taste = SchnellladeTaste();
                urteil = taste ? SchnellladeUrteil(slot, GetCurrentMs()) : 0;
                if (urteil) {
                    CoopReadMeta(CoopSlotDir(slot), m);
                    name = m.name.empty() ? CoopSlotName(slot) : m.name;
                }
            }
            catch (...) {
                urteil = 0;
            }
        }
        if (!urteil) {
            Ivk_CGameManager_Read_Savegame_Coop(_this, slot);
            return;
        }
        SchnellladeAbgelehnt++;
        if (name.size() > 30)
            name = name.substr(0, 30) + "...";
        const zCOLOR farbe(255, 200, 80, 255);
        if (urteil == 1)
            ChatLog(string((std::string(CoopTr("Schnellladen gilt f\xFCr euch beide: ", "Quick load is for both of you: ")) + name + CoopTr(". Noch einmal F", ". Press F") +
                std::to_string(taste) + CoopTr(" l\xE4" "dt.", " again to load.")).c_str()), farbe);
        else {
            ChatLog(string(CoopTr("Der letzte Schnellspielstand geh\xF6rt nicht zu eurem Coop und wird nicht geladen.",
                "The last quick save is not part of your co-op game and will not be loaded.")), farbe);
            ChatLog(string(CoopTr("Gemeinsame St\xE4nde: Esc > Spielstand w\xE4hlen.", "Shared saves: Esc > Choose save.")), farbe);
        }
        SaveSyncLog("Schnellladen mit F%d: Slot %d (%s, Kennung %s) %s (P428)", taste, slot, name.c_str(), m.sid.empty() ? "KEINE" : m.sid.c_str(),
            urteil == 1 ? "wartet auf den zweiten Druck" : "abgelehnt - kein gemeinsamer Stand");
    }

    // Testschritt: ein Ladeaufruf durch die ganze Hakenkette (SaveBoost liegt davor) wie bei F9. Der erste Druck wird immer abgelehnt, geladen
    // wird also nichts. 1 = abgelehnt, 0 = nicht, -1 = nicht pruefbar
    int CoopSchnellladeEcht(int slot) {
        SchnellladeSlot = -1;
        if (!gameMan || COOP_IVK(Save) == IVK_DISABLED || SchnellladeUrteil(slot, GetCurrentMs()) != 1)
            return -1;
        SchnellladeSlot = -1;
        const unsigned long vorher = SchnellladeAbgelehnt;
        SchnellladeTestTaste = 9;
        gameMan->Read_Savegame(slot);
        SchnellladeTestTaste = 0;
        SchnellladeSlot = -1;
        return SchnellladeAbgelehnt == vorher + 1 ? 1 : 0;
    }
#else
    int CoopSchnellladeEcht(int) { return -1; }
#endif

    bool CoopSaveSyncHandles(int type) {
        return (type >= SYNC_SAVE_REQ && type <= SYNC_STATE_REQ) || type == SYNC_SAVE_CHECK || type == SYNC_SAVE_READY;
    }

    static CoopSaveMeta MetaFromJson(const json& e) {
        CoopSaveMeta m;
        m.sid = e.contains("sid") && e.at("sid").is_string() ? e.at("sid").get<std::string>() : std::string();
        m.kind = e.contains("kind") && e.at("kind").is_string() ? e.at("kind").get<std::string>() : std::string();
        m.name = e.contains("name") && e.at("name").is_string() ? e.at("name").get<std::string>() : std::string();
        m.world = e.contains("world") && e.at("world").is_string() ? e.at("world").get<std::string>() : std::string();
        m.time = e.contains("time") && e.at("time").is_string() ? e.at("time").get<std::string>() : std::string();
        m.src = e.contains("src") && e.at("src").is_string() ? e.at("src").get<std::string>() : std::string();
        m.slot = e.contains("slot") && e.at("slot").is_number() ? e.at("slot").get<int>() : -1;
        m.take = e.contains("take") && e.at("take").is_number() && e.at("take").get<int>() != 0;
        m.list = e.contains("list") && e.at("list").is_number() && e.at("list").get<int>() != 0;
        m.hs = e.contains("hs") && e.at("hs").is_number() && e.at("hs").get<int>() != 0;   // u299 (NB8)
        m.ask = e.contains("ask") && e.at("ask").is_number() ? e.at("ask").get<int>() : 0;   // v90
        m.stime = e.contains("stime") && e.at("stime").is_number() ? e.at("stime").get<long long>() : 0;
        m.srcpc = e.contains("srcpc") && e.at("srcpc").is_string() ? e.at("srcpc").get<std::string>() : std::string();   // v76
        m.srcname = e.contains("srcname") && e.at("srcname").is_string() ? e.at("srcname").get<std::string>() : std::string();
        m.mh = e.contains("mh") && e.at("mh").is_string() ? e.at("mh").get<std::string>() : std::string();
        m.bypc = e.contains("pc") && e.at("pc").is_string() ? e.at("pc").get<std::string>() : std::string();
        m.run = e.contains("run") && e.at("run").is_string() ? e.at("run").get<std::string>() : std::string();   // v93
        if (m.run.find_first_of("\\/:*?\"<>|") != std::string::npos || m.run.find("..") != std::string::npos)
            m.run.clear();   // wird ein Ordnername - nur sichere Zeichen
        m.beginn = e.contains("beginn") && e.at("beginn").is_number() ? e.at("beginn").get<long long>() : 0;   // u307 (P472)
        return m;
    }

    // v76: nur Stuecke des gerade angeforderten Stands annehmen (Kennung und PC bzw. Rolle des Absenders)
    static bool TakeExpects(const json& e, const std::string& sid) {
        if (!TakeJob.active || !TakeJob.requested || sid != TakeJob.sid)
            return false;
        const std::string pc = e.contains("srcpc") && e["srcpc"].is_string() ? e["srcpc"].get<std::string>() : std::string();
        const std::string src = e.contains("src") && e["src"].is_string() ? e["src"].get<std::string>() : std::string();
        if (!pc.empty() && !TakeJob.srcpc.empty())
            return pc == TakeJob.srcpc;
        return src == TakeJob.src || src == CoopRoleOfPc(TakeJob.srcpc);
    }

    // --- u39 (P81): Weltstand-Tausch beim gemeinsamen Speichern in verschiedenen Welten -------------------------------------
    //
    // Nutzer: "wenn der Mitspieler jetzt speichert ... wird sein Save dann bei uns spaeter transferiert, damit wir den 'selben' Save
    // fuer die Welt haben, in der sich der Mitspieler befunden hat". Bis u37 speicherte jeder PC seine eigene Welt; die Weltdatei der
    // Welt, in der der Partner stand (z. B. NEWWORLD.SAV), blieb im eigenen Stand alt (zuletzt selbst dort gewesen). Jetzt holt jede
    // Seite nach einer gemeinsamen Sicherung, bei der beide in verschiedenen Welten waren, die Dateien der Welt des Partners aus
    // dessen Archivkopie dieser Kennung (FILE_REQ mit "only"/"wx": NEWWORLD.SAV, TRIGGERS.NEWWORLD.NEWWORLD.SAV - CRC und Manifest
    // wie sonst geprueft) und legt sie
    //  - als <Kennung>__von_<PC>_welt ins Archiv (F9-Liste zeigt es nicht, Laden aus dem Archiv legt es wieder darueber),
    //  - in den eigenen Slot dieser Kennung (nie die Datei der eigenen Welt) und
    //  - nach Saves\current, wenn das die letzte eigene Sicherung ist und ich seitdem nicht selbst in jener Welt war (Dateizeit) -
    //    wechsle ich spaeter dorthin, laedt Gothic den Stand des Partners.
    // Wer in einer Welt ist, fuehrt also deren Stand (Variante B fuer Spielstaende). Den Helden des Partners in seiner Weltdatei nimmt
    // CoopRemoveStrayHeroes (CoopPlace.cpp) nach dem Laden heraus. Andere Welten (in denen keiner stand) bleiben, wie sie sind.
    // Ausloeser: der Mitspeichernde kennt die Welt des Ausloesers aus SAVE_REQ, der Ausloeser die des anderen aus SAVE_ACK ("w").

    // Dateien einer Welt im Spielstand (gross): "NEWWORLD\NEWWORLD.ZEN" -> NEWWORLD.SAV, TRIGGERS.NEWWORLD.NEWWORLD.SAV
    static std::vector<std::string> CoopWorldSaveFiles(const std::string& world) {
        std::vector<std::string> out;
        std::string w = SaveSyncUpper(world);
        const size_t dot = w.find_last_of('.');
        if (dot != std::string::npos)
            w = w.substr(0, dot);
        std::string base = w;
        const size_t sl = base.find_last_of("\\/");
        if (sl != std::string::npos)
            base = base.substr(sl + 1);
        for (char& c : w)
            if (c == '\\' || c == '/')
                c = '.';
        if (!base.empty())
            out.push_back(base + ".SAV");
        if (!w.empty())
            out.push_back("TRIGGERS." + w + ".SAV");
        return out;
    }

    // u47: Name der Welt ohne Pfad und Endung, gross ("NEWWORLD\NEWWORLD.ZEN" -> "NEWWORLD") - Schluessel und Ordner je Welt
    static std::string WxWorldTag(const std::string& world) {
        std::string w = CoopWcBase(world);
        const size_t dot = w.find_last_of('.');
        return dot == std::string::npos ? w : w.substr(0, dot);
    }

    // u140 (P139): Eintritts-Merker gehoeren zur Weltdatei (CoopDialogSync.cpp DlgWorldEntryVar). Sie kommen mit dem Ende der Uebertragung und liegen
    // neben der Datei im Archiv und im Slot - SAVEDAT des Slots kennt sie nicht, darum beim Laden dieses Slots von dort.
    json CoopWorldEntryVarsGet(const std::string& world);
    int CoopWorldEntryVarsSet(const json& vars, const std::string& world, bool raiseOnly);

    static std::string WxMerkerName(const std::string& world) {
        return "COOPMERKER_" + WxWorldTag(world) + ".TXT";
    }

    static std::string WxKey(const CoopWxJob& j) {
        return j.sid + "|wx|" + j.frompc + "|" + WxWorldTag(j.world);   // u47: je Welt (vor dem Betreten auch eine zweite)
    }

    // "__von_": zaehlt nirgends als eigener Stand; u47 mit der Welt im Namen (WxOverlaySlot liest Welt und PC aus COOPWELT.TXT)
    static std::string WxDirName(const std::string& sid, const std::string& pc, const std::string& world) {
        return sid + "__von_" + pc + "_" + WxWorldTag(world) + "_welt";
    }

    static bool WxExpects(const json& e, const std::string& sid) {
        if (WxQueue.empty() || !WxQueue.front().requested || WxQueue.front().sid != sid)
            return false;
        const std::string pc = e.contains("srcpc") && e["srcpc"].is_string() ? e["srcpc"].get<std::string>() : std::string();
        return pc.empty() || pc == WxQueue.front().frompc;
    }

    static void WxEnqueue(const std::string& sid, const std::string& world, const std::string& from, const std::string& frompc, int slot,
        const std::string& run, long long stime, const char* why) {
        if (sid.empty() || world.empty() || frompc.empty() || frompc == CoopMyPc())
            return;
        for (auto const& q : WxQueue)
            if (q.sid == sid && q.frompc == frompc && WxWorldTag(q.world) == WxWorldTag(world))   // u47: je Welt
                return;
        CoopWxJob j;
        j.sid = sid;
        j.world = world;
        j.from = from;
        j.frompc = frompc;
        j.slot = slot;
        j.run = run;
        j.stime = stime;
        WxQueue.push_back(j);
        SaveSyncLog("Weltstand %s: %s war beim Speichern in %s (%s) - hole dessen Weltdatei", sid.c_str(), from.c_str(), world.c_str(), why);
    }

    // Datei sicher ersetzen: Kopie nach <Ziel>.wx.tmp, CRC pruefen, dann tauschen (ein Abbruch laesst das Ziel stehen)
    static bool WxReplaceFile(const std::string& src, const std::string& dst) {
        const std::string tmp = dst + ".wx.tmp";
        long long s1 = 0, s2 = 0;
        unsigned c1 = 0, c2 = 0;
        const bool ok = CopyFileA(src.c_str(), tmp.c_str(), FALSE) && CoopFileCrc(src, s1, c1) && CoopFileCrc(tmp, s2, c2) && s1 == s2 &&
            c1 == c2 && MoveFileExA(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok)
            DeleteFileA(tmp.c_str());
        return ok;
    }

    // Spieldateien eines Ordners (ohne COOP*.TXT und Reste)
    static std::vector<std::string> WxGameFiles(const std::string& dir) {
        std::vector<std::string> out;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return out;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && CoopIsGameFile(fd.cFileName))
                out.push_back(fd.cFileName);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        return out;
    }

    // Weltdateien eines Partners (Ordner dir, Welt world) in einen eigenen Slot legen - nie ueber die Datei der eigenen Welt dieses Stands
    static int WxIntoSlot(int slot, const std::string& sid, const std::string& world, const std::string& frompc, const std::string& dir,
        std::string& why) {
        CoopSaveMeta sm;
        const std::string sd = slot >= 1 ? CoopSlotDir(slot) : std::string();
        if (sd.empty() || !CoopReadMeta(sd, sm) || sm.sid != sid || !CoopMetaMine(sm)) {
            why = "Slot hat diese Kennung nicht mehr";
            return 0;
        }
        if (sm.world.empty() || CoopWcBase(sm.world) == CoopWcBase(world)) {
            why = "eigene Welt dieses Stands";
            return 0;
        }
        int n = 0;
        for (const std::string& f : WxGameFiles(dir))
            if (WxReplaceFile(dir + f, sd + f))
                n++;
            else
                why = f + " nicht ersetzbar";
        CoopWriteTextAtomic(sd + "COOPWELT.TXT", "v=1\nwelt=" + world + "\nvon=" + frompc + "\nsid=" + sid + "\nzeit=" + CoopNowText("time") +
            "\nend=1\n");
        const std::string merker = WxMerkerName(world);   // u140 (P139)
        if (n > 0 && CoopFileExists(dir + merker))
            WxReplaceFile(dir + merker, sd + merker);
        return n;
    }

    // u140 (P139): Plugin.cpp nach dem Laden eines Spielstands - Merker der fremden Weltdateien dieses Slots
    void CoopSaveSyncEntryVarsAtLoad() {
        const int slot = CoopEntryVarsSlot;
        CoopEntryVarsSlot = -1;
        const std::string sd = slot >= 1 ? CoopSlotDir(slot) : std::string();
        CoopSaveMeta sm;
        if (sd.empty() || !CoopReadMeta(sd, sm))
            return;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((sd + "COOPMERKER_*.TXT").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            std::vector<std::uint8_t> raw;
            if (!CoopReadWholeFile(sd + fd.cFileName, raw) || raw.empty())
                continue;
            try {
                const json m = json::parse(std::string((const char*)&raw[0], raw.size()));
                const std::string world = m.value("welt", std::string());
                if (m.value("sid", std::string()) != sm.sid || world.empty() || world == WxWorldTag(CoopWorldName()) || !m.contains("we"))
                    continue;   // alter Stand in diesem Slot bzw. die eigene Welt: dafuer gilt SAVEDAT
                const int n = CoopWorldEntryVarsSet(m["we"], world, false);
                SaveSyncLog("Slot %d: Weltdatei %s stammt vom Partner - %d Eintritts-Merker aus %s", slot, world.c_str(), n, fd.cFileName);
            }
            catch (std::exception& ex) {
                SaveSyncLog("Slot %d: %s nicht lesbar (%s)", slot, fd.cFileName, ex.what());
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }

    // Laden aus dem Archiv (eigene Kopie in einen Slot): getauschte Weltdateien dieser Kennung wieder darueberlegen
    static void WxOverlaySlot(int slot, const std::string& sid) {
        if (slot < 1 || sid.empty())
            return;
        CoopArchiveScan();
        const std::string pre = CoopUpperName(sid + "__von_");
        for (auto const& a : CoopArchiveIndex) {
            if (a.first.compare(0, pre.size(), pre) != 0 || a.first.size() < 5 || a.first.compare(a.first.size() - 5, 5, "_WELT") != 0)
                continue;
            std::vector<std::uint8_t> raw;
            std::string world, pc;
            if (CoopReadWholeFile(a.second + "COOPWELT.TXT", raw) && !raw.empty()) {
                const std::string t((const char*)&raw[0], raw.size());
                const size_t p = t.find("welt="), q = t.find("von=");
                if (p != std::string::npos)
                    world = t.substr(p + 5, t.find_first_of("\r\n", p) - p - 5);
                if (q != std::string::npos)
                    pc = t.substr(q + 4, t.find_first_of("\r\n", q) - q - 4);
            }
            std::string why;
            const int n = world.empty() ? 0 : WxIntoSlot(slot, sid, world, pc, a.second, why);
            SaveSyncLog("Weltstand %s: %s aus %s in Slot %d %s", sid.c_str(), world.empty() ? "?" : world.c_str(), a.second.c_str(), slot,
                n > 0 ? (std::to_string(n) + " Dateien gelegt").c_str() : ("nicht gelegt (" + (world.empty() ? std::string("COOPWELT.TXT fehlt") : why) + ")").c_str());
        }
    }

    // Empfangene Weltdateien anwenden: Slot und - solange ich nicht selbst dort war - Saves\current
    static void WxApply(const CoopWxJob& j, const std::string& dir, const json& entryVars) {
        CoopWriteTextAtomic(dir + "COOPWELT.TXT", "v=1\nwelt=" + j.world + "\nvon=" + j.frompc + "\nsid=" + j.sid + "\nzeit=" + CoopNowText("time") +
            "\nend=1\n");
        if (entryVars.is_array() && !entryVars.empty()) {   // u140 (P139)
            json m;
            m["sid"] = j.sid;
            m["welt"] = WxWorldTag(j.world);
            m["we"] = entryVars;
            CoopWriteTextAtomic(dir + WxMerkerName(j.world), m.dump());
        }
        std::string why;
        const int inSlot = WxIntoSlot(j.slot, j.sid, j.world, j.frompc, dir, why);
        int inCur = 0;
        std::string curWhy;
        const std::string cur = CoopSavesDir() + "current\\";
        if (player && CoopWcBase(CoopWorldName()) == CoopWcBase(j.world))
            curWhy = "ich bin jetzt selbst dort";
        else if (IsLoadingLevel)
            curWhy = "Ladevorgang";
        else if (j.sid != CoopLastSavedSid)
            curWhy = "seitdem neuer gespeichert";
        else
            for (const std::string& f : WxGameFiles(dir)) {
                const long long t = CoopFileUnixTime(cur + f);
                if (t > 0 && j.stime > 0 && t > j.stime + 5) {
                    curWhy = f + " ist neuer (selbst dort gewesen)";
                    continue;
                }
                if (WxReplaceFile(dir + f, cur + f))
                    inCur++;
            }
        SaveSyncLog("Weltstand %s von %s (%s) uebernommen: Slot %d %s, Saves\\current %s", j.sid.c_str(), j.from.c_str(), j.world.c_str(), j.slot,
            inSlot > 0 ? (std::to_string(inSlot) + " Dateien").c_str() : ("nicht (" + why + ")").c_str(),
            inCur > 0 ? (std::to_string(inCur) + " Dateien").c_str() : ("nicht (" + curWhy + ")").c_str());
        if (inCur > 0)   // u140 (P139): nur wer die Datei nimmt, nimmt auch die Merker
            CoopWorldEntryVarsSet(entryVars, WxWorldTag(j.world), false);
        if (inSlot > 0 || inCur > 0)
            ChatLog(string::Combine(CoopTr("Weltstand von %s (%s) im gemeinsamen Spielstand.", "World state of %s (%s) is now in the shared save."),
                string((CoopPartnerNick.empty() ? j.from : CoopPartnerNick).c_str()), string(CoopWorldShow(j.world).c_str())), zCOLOR(160, 230, 160, 255));
    }

    // je Bild: naechsten Auftrag anfordern bzw. auf Zeitueberschreitung pruefen (120 s ohne neues Stueck)
    static void WxPulse() {
        if (WxQueue.empty())
            return;
        CoopWxJob& j = WxQueue.front();
        if (!j.requested) {
            if (TakeJob.active)
                return;   // erst die Uebernahme
            std::string to = CoopRoleOfPc(j.frompc);
            if (to.empty())
                to = j.from;
            if (to.empty() || to == CoopMe()) {
                SaveSyncLog("Weltstand %s: PC %s nicht verbunden - verworfen", j.sid.c_str(), j.frompc.c_str());
                WxQueue.pop_front();
                return;
            }
            FilesIn.erase(WxKey(j));
            CoopRemoveTempDir(CoopArchivePath(WxDirName(j.sid, j.frompc, j.world) + ".part", j.run));
            json r;
            r["to"] = to;
            r["sid"] = j.sid;
            r["srcpc"] = j.frompc;
            if (CoopZipReady())
                r["z"] = 1;
            r["wx"] = 1;
            json only = json::array();
            for (const std::string& f : CoopWorldSaveFiles(j.world))
                only.push_back(f);
            r["only"] = only;
            r["wt"] = WxWorldTag(j.world);   // u140 (P139)
            SaveSyncSend(r, SYNC_FILE_REQ);
            j.requested = true;
            j.since = CurrentMs;
            SaveSyncLog("Weltstand %s: fordere %s bei %s an", j.sid.c_str(), j.world.c_str(), to.c_str());
            return;
        }
        auto it = FilesIn.find(WxKey(j));
        const long long last = (it != FilesIn.end() && it->second.lastMs > j.since) ? it->second.lastMs : j.since;
        if (CurrentMs > last + 120000) {
            SaveSyncLog("Weltstand %s von %s: 120 s nichts angekommen - aufgegeben", j.sid.c_str(), j.from.c_str());
            if (it != FilesIn.end()) {
                CoopRemoveTempDir(it->second.dir);
                FilesIn.erase(it);
            }
            WxQueue.pop_front();
        }
    }

    static void WxReceiveEnd(json& e) {
        const std::string sid = e.at("sid").get<std::string>();
        if (!WxExpects(e, sid))
            return;
        const CoopWxJob j = WxQueue.front();
        WxQueue.pop_front();
        const std::string key = WxKey(j);
        auto it = FilesIn.find(key);
        if (e.contains("bad") && e["bad"].is_string()) {
            SaveSyncLog("Weltstand %s von %s nicht verfuegbar: %s", sid.c_str(), j.from.c_str(), e["bad"].get<std::string>().c_str());
            if (it != FilesIn.end()) {
                CoopRemoveTempDir(it->second.dir);
                FilesIn.erase(it);
            }
            return;
        }
        const int files = e.contains("files") && e["files"].is_number() ? e["files"].get<int>() : 0;
        if (it == FilesIn.end() || it->second.files != files || files <= 0 || it->second.failed) {
            SaveSyncLog("Weltstand %s von %s unvollstaendig (%d von %d Dateien%s%s) - verworfen", sid.c_str(), j.from.c_str(),
                it == FilesIn.end() ? 0 : it->second.files, files, it != FilesIn.end() && it->second.failed ? ", " : "",
                it != FilesIn.end() ? it->second.why.c_str() : "");
            if (it != FilesIn.end()) {
                CoopRemoveTempDir(it->second.dir);
                FilesIn.erase(it);
            }
            return;
        }
        const CoopFileIn in = it->second;
        FilesIn.erase(it);
        std::string part = in.dir;
        std::string done = CoopArchivePath(WxDirName(j.sid, j.frompc, j.world), j.run);
        if (CoopDirExists(done))
            CoopSetAside(done, "alt");
        part.erase(part.size() - 1);
        const std::string doneDir = done;
        done.erase(done.size() - 1);
        if (!MoveFileA(part.c_str(), done.c_str())) {
            SaveSyncLog("Weltstand %s: Ablage %s nicht umbenennbar (Fehler %lu)", sid.c_str(), done.c_str(), GetLastError());
            return;
        }
        CoopArchiveIndexValid = false;
        const double secs = in.startMs ? (GetCurrentMs() - in.startMs) / 1000.0 : 0.0;
        SaveSyncLog("Weltstand %s von %s empfangen (%d Dateien, %.1f MB, %.1f s)", sid.c_str(), j.from.c_str(), files, in.raw / 1048576.0, secs);
        const json entryVars = e.contains("we") ? e["we"] : json::array();   // u140 (P139)
        WxApply(j, doneDir, entryVars);
    }

    // --- u55: Sicherung beim Partner ----------------------------------------------------------------------------------------
    // Nutzer: "Zuerst sollte der Savegame des Freundes auch lokal beim Host angelegt werden und genauso beim Client vom Host. Sollte
    // einer der beiden seinen eigenen Charakter / Save nicht mehr haben hat jeweils der Mitspieler ein Backup."
    // - Nach jeder gemeinsamen Sicherung (Ausloeser: bei SAVE_ACK des Partners; Mitspeichernder: nach dem eigenen Archiv) holt jeder
    //   PC den Stand des Partners zu dieser Kennung im Hintergrund (FILE_REQ "bk"; der Partner schickt seine eigene Kopie gedrosselt
    //   ueber BkOutQueue; geprueft wie jede Uebertragung: Reihenfolge, Groesse, CRC, Manifest) und legt ihn als <Kennung>__von_<PC>
    //   ab - genau dort sucht auch die Uebernahme (CoopPartnerCopyDir), sie muss ihn dann nicht mehr holen.
    // - Fehlt einem PC beim Laden auf Wunsch des Partners seine eigene Kopie der Kennung (HandleRemoteLoad - bis u54 nahm er dann die
    //   Welt und, ohne aktuellen Helden, sogar den Helden des Ladenden), holt er sie erst von dort zurueck (FILE_REQ "bk" + "back"): der
    //   Partner schickt <Kennung>__von_<mein PC>, nach einer neuen PC-Kennung (Saves samt coop_archiv weg) die Kopie mit meinem
    //   Spielernamen. Sie wird wieder meine eigene Kopie <Kennung> (COOPSYNC.TXT mit meiner PC-Kennung); danach laeuft das Laden wie
    //   gewohnt (eigene Welt nach P71 bzw. Uebernahme mit dem eigenen Helden daraus).
    // Allgemein G1/G2.
    static std::string BkKey(const CoopBkJob& j) {
        return j.sid + "|bk|" + j.frompc + (j.back ? "|back" : "");
    }

    // Empfangsordner - eigener Name, damit eine gleichzeitige Uebernahme derselben Kennung (<Kennung>__von_<PC>.part) nicht kollidiert
    static std::string BkPartName(const CoopBkJob& j) {
        return j.back ? j.sid + "__zurueck.part" : j.sid + "__von_" + j.frompc + "__bk.part";
    }

    static bool BkExpects(const json& e, const std::string& sid) {
        if (BkQueue.empty() || !BkQueue.front().requested || BkQueue.front().sid != sid || !e.contains("bk"))
            return false;
        if (e.contains("back") != BkQueue.front().back)
            return false;
        const std::string pc = e.contains("srcpc") && e["srcpc"].is_string() ? e["srcpc"].get<std::string>() : std::string();
        return pc.empty() || pc == BkQueue.front().frompc;
    }

    static void BkEnqueue(const std::string& sid, const std::string& from, const std::string& frompc, const std::string& run, bool back,
        const char* why) {
        if (sid.empty() || frompc.empty() || frompc == CoopMyPc())
            return;
        for (auto const& q : BkQueue)
            if (q.sid == sid && q.frompc == frompc && q.back == back)
                return;
        if (!back && !CoopArchiveFind(sid + "__von_" + frompc).empty())
            return;   // schon da (z. B. von einer Uebernahme)
        if (!back && BkQueue.size() >= 16) {
            SaveSyncLog("Sicherung beim Partner %s: Warteschlange voll (16) - ausgelassen", sid.c_str());
            return;
        }
        CoopBkJob j;
        j.sid = sid;
        j.from = from;
        j.frompc = frompc;
        j.run = run;
        j.back = back;
        if (back)   // Zurueckholen hat Vorrang (eine Uebernahme wartet darauf) - hinter einen schon angeforderten Auftrag
            BkQueue.insert(BkQueue.empty() || !BkQueue.front().requested ? BkQueue.begin() : BkQueue.begin() + 1, j);
        else
            BkQueue.push_back(j);
        SaveSyncLog(back ? "Sicherung %s: %s - hole meine Kopie von %s zurueck" : "Sicherung %s: %s - hole den Stand von %s zur Sicherung",
            sid.c_str(), why, from.c_str());
    }

    // Partner: welche Kopie gehoert dem Anfragenden (PC-Kennung, sonst Spielername - neue PC-Kennung nach verlorenem coop_archiv)
    static std::string BkFindCopyFor(const std::string& sid, const std::string& pc, const std::string& name, std::string& how) {
        const std::string d = CoopArchiveFind(sid + "__von_" + pc);
        if (!d.empty()) {
            how = "PC " + pc;
            return d;
        }
        if (name.empty())
            return std::string();
        CoopArchiveScan();
        const std::string pre = CoopUpperName(sid + "__von_");
        for (auto const& a : CoopArchiveIndex) {
            const std::string& k = a.first;
            if (k.compare(0, pre.size(), pre) != 0 || k.find(".PART") != std::string::npos ||
                (k.size() >= 5 && k.compare(k.size() - 5, 5, "_WELT") == 0))
                continue;
            CoopSaveMeta m;
            if (CoopReadMeta(a.second, m) && m.srcname == name && m.srcpc != CoopMyPc() && CoopDirExists(a.second)) {
                how = "Spielername " + name + " (fr" "\xFC" "her PC " + m.srcpc + ")";
                return a.second;
            }
        }
        return std::string();
    }

    // Zurueckholen beendet - der wartende Ladeauftrag (HandleRemoteLoad) geht weiter: mit der eigenen Kopie (eigene Welt bzw. eigener
    // Held bei der Uebernahme) oder wie bisher ohne
    static void BkRestoreDone(const CoopBkJob& j, bool ok, const std::string& dir) {
        CoopHero h;
        if (ok && CoopHeroRead(dir, h)) {
            CoopLastRestoredSid = j.sid;
            SaveSyncLog("Sicherung %s: eigene Kopie samt Held zurueck von %s (Stufe %d, %u Gegenstaende)", j.sid.c_str(), j.from.c_str(), h.level,
                (unsigned)h.items.size());
            ChatLog(string::Combine(CoopTr("Eigener Stand aus der Sicherung bei %s wiederhergestellt.", "Own save restored from the backup at %s."),
                string((CoopPartnerNick.empty() ? j.from : CoopPartnerNick).c_str())), zCOLOR(160, 230, 160, 255));
        }
        else
            SaveSyncLog("Sicherung %s: eigene Kopie beim Partner nicht zu bekommen - weiter wie bisher ohne", j.sid.c_str());
    }

    static bool BkPendingBack(const std::string& sid) {
        for (auto const& q : BkQueue)
            if (q.back && q.sid == sid)
                return true;
        return false;
    }

    // je Bild: naechsten Auftrag anfordern bzw. auf Zeitueberschreitung pruefen (120 s ohne neues Stueck)
    static void BkPulse() {
        if (BkQueue.empty())
            return;
        CoopBkJob& j = BkQueue.front();
        if (!j.requested) {
            if (!j.back && (TakeJob.active || IsLoadingLevel || (!WxQueue.empty() && WxQueue.front().requested)))
                return;   // erst Uebernahme bzw. Weltstand
            std::string to = CoopRoleOfPc(j.frompc);
            if (to.empty())
                to = j.from;
            if (to.empty() || to == CoopMe()) {
                SaveSyncLog("Sicherung %s: PC %s nicht verbunden - verworfen", j.sid.c_str(), j.frompc.c_str());
                const CoopBkJob gone = j;
                BkQueue.pop_front();
                if (gone.back)
                    BkRestoreDone(gone, false, std::string());
                return;
            }
            FilesIn.erase(BkKey(j));
            CoopRemoveTempDir(CoopArchivePath(BkPartName(j), j.run));
            json r;
            r["to"] = to;
            r["sid"] = j.sid;
            r["srcpc"] = j.back ? CoopMyPc() : j.frompc;   // zurueck: die Kopie meines PCs beim Partner
            r["bk"] = 1;
            if (j.back) {
                r["back"] = 1;
                r["name"] = MyNickname.ToChar();
            }
            if (CoopZipReady())
                r["z"] = 1;
            SaveSyncSend(r, SYNC_FILE_REQ);
            j.requested = true;
            j.since = CurrentMs;
            SaveSyncLog("Sicherung %s: fordere %s bei %s an", j.sid.c_str(), j.back ? "meine Kopie" : "seinen Stand", to.c_str());
            return;
        }
        auto it = FilesIn.find(BkKey(j));
        const long long last = (it != FilesIn.end() && it->second.lastMs > j.since) ? it->second.lastMs : j.since;
        if (CurrentMs > last + 120000) {
            SaveSyncLog("Sicherung %s von %s: 120 s nichts angekommen - aufgegeben", j.sid.c_str(), j.from.c_str());
            if (it != FilesIn.end()) {
                CoopRemoveTempDir(it->second.dir);
                FilesIn.erase(it);
            }
            const CoopBkJob gone = j;
            BkQueue.pop_front();
            if (gone.back)
                BkRestoreDone(gone, false, std::string());
        }
    }

    static void BkReceiveEnd(json& e) {
        const std::string sid = e.at("sid").get<std::string>();
        if (!BkExpects(e, sid))
            return;
        const CoopBkJob j = BkQueue.front();
        BkQueue.pop_front();
        auto it = FilesIn.find(BkKey(j));
        std::string why;
        if (e.contains("bad") && e["bad"].is_string())
            why = "beim Partner nicht vorhanden: " + e["bad"].get<std::string>();
        const int files = e.contains("files") && e["files"].is_number() ? e["files"].get<int>() : 0;
        if (why.empty() && (it == FilesIn.end() || it->second.files != files || files <= 0 || it->second.failed))
            why = "unvollstaendig (" + std::to_string(it == FilesIn.end() ? 0 : it->second.files) + " von " + std::to_string(files) + " Dateien" +
                (it != FilesIn.end() && it->second.failed ? ", " + it->second.why : std::string()) + ")";
        CoopFileIn in;
        if (it != FilesIn.end()) {
            in = it->second;
            FilesIn.erase(it);
        }
        if (why.empty()) {   // Manifest der empfangenen Spieldateien bilden und mit dem Absender vergleichen
            CoopManifest man;
            if (!CoopManifestBuild(in.dir, man))
                why = "empfangene Dateien nicht lesbar";
            else if (e.contains("mh") && e["mh"].is_string() && CoopManifestHash(man) != e["mh"].get<std::string>())
                why = "Pruefsumme passt nicht zum Absender";
            else if (!CoopManifestWrite(in.dir, man))
                why = "Manifest nicht schreibbar";
        }
        // inzwischen schon da (Uebernahme derselben Kennung bzw. eigene Kopie)
        const std::string exist = j.back ? CoopOwnCopyDir(j.sid) : CoopArchiveFind(j.sid + "__von_" + j.frompc);
        if (why.empty() && !exist.empty()) {
            SaveSyncLog("Sicherung %s von %s: liegt inzwischen schon vor (%s) - Empfangenes verworfen", sid.c_str(), j.from.c_str(), exist.c_str());
            if (!in.dir.empty())
                CoopRemoveTempDir(in.dir);
            if (j.back)
                BkRestoreDone(j, true, exist);
            return;
        }
        std::string doneDir = CoopArchivePath(j.back ? j.sid : j.sid + "__von_" + j.frompc, j.run);
        if (why.empty()) {
            if (!j.run.empty())
                CoopRunFolderEnsure(j.run);
            std::string part = in.dir, done = doneDir;
            part.erase(part.size() - 1);
            done.erase(done.size() - 1);
            if (!MoveFileA(part.c_str(), done.c_str()))
                why = "nicht umbenennbar (Fehler " + std::to_string(GetLastError()) + ")";
        }
        if (!why.empty()) {
            SaveSyncLog("Sicherung %s von %s %s: %s", sid.c_str(), j.from.c_str(), j.back ? "(meine Kopie)" : "", why.c_str());
            if (!in.dir.empty())
                CoopRemoveTempDir(in.dir);
            if (j.back)
                BkRestoreDone(j, false, std::string());
            return;
        }
        CoopArchiveIndexValid = false;
        if (j.back) {   // wieder meine eigene Kopie: PC-Kennung von jetzt (nach verlorenem coop_archiv ist sie neu)
            CoopSaveMeta m;
            if (CoopReadMeta(doneDir, m)) {
                m.src = CoopMe();
                m.srcpc = CoopMyPc();
                CoopWriteMeta(doneDir, m);
            }
        }
        const double secs = in.startMs ? (GetCurrentMs() - in.startMs) / 1000.0 : 0.0;
        SaveSyncLog("Sicherung %s von %s empfangen und geprueft: %s (%d Dateien, %.1f MB, %.1f s)", sid.c_str(), j.from.c_str(),
            j.back ? "meine eigene Kopie wieder da" : "Stand des Partners", files, in.raw / 1048576.0, secs);
        if (j.back)
            BkRestoreDone(j, true, doneDir);
    }

    static void ReceiveFilePart(json& e) {
        const std::string sid = e.at("sid").get<std::string>();
        const std::string src = e.at("src").get<std::string>();
        const std::string fname = e.at("f").get<std::string>();
        const int i = e.at("i").get<int>();
        const int n = e.contains("n") && e["n"].is_number() ? e["n"].get<int>() : 1;
        if (fname.find_first_of("\\/:") != std::string::npos || fname.find("..") != std::string::npos)
            return;   // nur flache Dateinamen
        const bool wx = e.contains("wx") && WxExpects(e, sid);   // u39: Weltstand-Tausch
        const bool bk = !wx && e.contains("bk") && BkExpects(e, sid);   // u55: Sicherung beim Partner
        if (!wx && !bk && !TakeExpects(e, sid)) {
            static CoopDiagBudget budget = { 0, 0 };
            if (CoopDiagAllow(budget, 5))
                SaveSyncLog("Dateistueck %s von %s (%s) nicht angefordert - verworfen", fname.c_str(), src.c_str(), sid.c_str());
            return;
        }
        const std::string key = wx ? WxKey(WxQueue.front()) : bk ? BkKey(BkQueue.front()) : sid + "|" + TakeJob.srcKey;
        CoopFileIn& in = FilesIn[key];
        const long long now = GetCurrentMs();
        if (in.dir.empty()) {
            // v93: im Ordner des Durchlaufs (fertig benannt wird im selben Ordner, CoopPartnerCopyDir mit TakeJob.run)
            const std::string run = wx ? WxQueue.front().run : bk ? BkQueue.front().run : TakeJob.run;
            in.dir = wx ? CoopArchivePath(WxDirName(sid, WxQueue.front().frompc, WxQueue.front().world) + ".part", run)
                : bk ? CoopArchivePath(BkPartName(BkQueue.front()), run)
                : CoopArchivePath(sid + "__von_" + TakeJob.srcKey + ".part", run);
            if (!run.empty())
                CoopRunFolderEnsure(run);
            CreateDirectoryA(in.dir.c_str(), NULL);
        }
        if (!in.startMs)
            in.startMs = in.logMs = now;
        in.lastMs = now;
        if (in.failed)
            return;   // v76: nach einem Fehler nichts mehr schreiben (FILE_END bricht ab)
        if (e.contains("tb") && e["tb"].is_number())
            in.total = e["tb"].get<long long>();
        if (e.contains("tf") && e["tf"].is_number())
            in.filesTotal = e["tf"].get<int>();
        // v76 (S2): Stuecke einer Datei lueckenlos der Reihe nach - sonst ist die Datei kaputt
        if (i == 0) {
            in.curFile = fname;
            in.nextIdx = 0;
            in.hasCrc = e.contains("crc") && e["crc"].is_number();
            in.crc = in.hasCrc ? e["crc"].get<unsigned>() : 0;
            in.fileSize = e.contains("fs") && e["fs"].is_number() ? e["fs"].get<long long>() : -1;
        }
        if (fname != in.curFile || i != in.nextIdx) {
            in.failed = true;
            in.why = fname + ": Stueck " + std::to_string(i) + " ausser der Reihe (erwartet " + in.curFile + " " + std::to_string(in.nextIdx) + ")";
            SaveSyncLog("Stand %s von %s: %s", sid.c_str(), src.c_str(), in.why.c_str());
            return;
        }
        in.nextIdx++;
        const bool packed = e.contains("z");   // v71: gepackt - erst nach dem letzten Stueck entpacken
        const std::string target = in.dir + fname + (packed ? ".cz" : "");
        FILE* f = fopen(target.c_str(), i == 0 ? "wb" : "ab");
        if (!f) {
            in.failed = true;
            in.why = fname + " nicht schreibbar";
            return;
        }
        const auto& bin = e.at("b").get_binary();
        const bool written = bin.empty() || fwrite(&bin[0], 1, bin.size(), f) == bin.size();
        if (fclose(f) != 0 || !written) {   // v76: Platte voll o. ae.
            in.failed = true;
            in.why = fname + ": Schreiben fehlgeschlagen (Platte voll?)";
            SaveSyncLog("Stand %s von %s: %s", sid.c_str(), src.c_str(), in.why.c_str());
            return;
        }
        in.bytes += (long long)bin.size();
        if (i >= n - 1) {   // Datei vollstaendig (Stuecke kommen der Reihe nach, ENet zuverlaessig)
            if (packed) {
                const size_t raw = e.contains("raw") && e["raw"].is_number() ? (size_t)e["raw"].get<long long>() : 0;
                std::vector<std::uint8_t> z, out;
                bool ok = CoopReadWholeFile(target, z) && CoopZipUnpack(z, raw, out);
                if (ok) {
                    FILE* o = fopen((in.dir + fname).c_str(), "wb");
                    ok = o && (out.empty() || fwrite(&out[0], 1, out.size(), o) == out.size());
                    if (o && fclose(o) != 0)
                        ok = false;
                }
                DeleteFileA(target.c_str());
                if (!ok) {
                    in.failed = true;
                    in.why = fname + " liess sich nicht entpacken";
                    SaveSyncLog("Stand %s von %s: %s", sid.c_str(), src.c_str(), in.why.c_str());
                }
                in.raw += (long long)raw;
            }
            else
                in.raw += e.contains("size") && e["size"].is_number() ? e["size"].get<long long>() : 0;
            // v76: Groesse und CRC32 der fertigen Datei pruefen
            if (!in.failed && (in.hasCrc || in.fileSize >= 0)) {
                long long size = 0;
                unsigned crc = 0;
                if (!CoopFileCrc(in.dir + fname, size, crc) || (in.fileSize >= 0 && size != in.fileSize) || (in.hasCrc && crc != in.crc)) {
                    in.failed = true;
                    in.why = fname + ": Groesse/Pruefsumme falsch";
                    SaveSyncLog("Stand %s von %s: %s (%lld Bytes, CRC %08X, erwartet %lld, %08X)", sid.c_str(), src.c_str(), in.why.c_str(),
                        size, crc, in.fileSize, in.crc);
                }
            }
            in.files++;
        }
        if (now >= in.logMs + 5000 && in.total > 0) {   // v71: Fortschritt alle 5 s ins Log
            in.logMs = now;
            const double secs = (now - in.startMs) / 1000.0;
            SaveSyncLog("Empfang %s von %s: %.1f von %.1f MB (%d %%), %d von %d Dateien, %.0f KB/s, Ping %d ms", sid.c_str(), src.c_str(),
                in.bytes / 1048576.0, in.total / 1048576.0, (int)(in.bytes * 100 / in.total), in.files, in.filesTotal,
                secs > 0.1 ? in.bytes / 1024.0 / secs : 0.0, (int)CurrentPing);
        }
    }

    static void ReceiveFileEnd(json& e) {
        if (e.contains("wx")) {   // u39: Weltstand-Tausch
            WxReceiveEnd(e);
            return;
        }
        if (e.contains("bk")) {   // u55: Sicherung beim Partner
            BkReceiveEnd(e);
            return;
        }
        const std::string sid = e.at("sid").get<std::string>();
        const std::string src = e.at("src").get<std::string>();
        if (!TakeExpects(e, sid))
            return;
        if (e.contains("bad") && e["bad"].is_string()) {   // v76: der Angefragte hat den Stand nicht (oder nur beschaedigt)
            const std::string bad = e["bad"].get<std::string>();
            TakeFail(CoopTr("Stand beim Absender nicht verf" "\xFC" "gbar: ", "State not available at the sender: ") + bad, CoopTr("Stand von ", "State from ") + src + CoopTr(" nicht verf" "\xFC" "gbar (", " not available (") + bad + CoopTr(") - NICHT " "\xFC" "bernommen.", ") - NOT taken over."));
            return;
        }
        const int files = e.contains("files") && e["files"].is_number() ? e["files"].get<int>() : 0;
        const std::string key = sid + "|" + TakeJob.srcKey;
        auto it = FilesIn.find(key);
        if (it == FilesIn.end() || it->second.files != files || files <= 0 || it->second.failed) {
            char b[300];
            _snprintf(b, sizeof(b), CoopTr("Stand unvollst" "\xE4" "ndig (%d von %d Dateien%s%s)", "State incomplete (%d of %d files%s%s)"), it == FilesIn.end() ? 0 : it->second.files, files,
                it != FilesIn.end() && it->second.failed ? ", " : "", it != FilesIn.end() ? it->second.why.c_str() : "");
            b[sizeof(b) - 1] = 0;
            TakeFail(b, CoopTr("Stand von ", "State from ") + src + CoopTr(" kam unvollst" "\xE4" "ndig an - NICHT " "\xFC" "bernommen.", " arrived incomplete - NOT taken over."));
            return;
        }
        const CoopFileIn in = it->second;
        FilesIn.erase(it);
        // v76: Manifest der empfangenen Spieldateien bilden und mit dem Absender vergleichen
        CoopManifest man;
        std::string why;
        if (!CoopManifestBuild(in.dir, man))
            why = "empfangene Dateien nicht lesbar";
        else if (e.contains("mh") && e["mh"].is_string() && CoopManifestHash(man) != e["mh"].get<std::string>())
            why = "Pruefsumme des Stands passt nicht zum Absender";
        else if (!CoopManifestWrite(in.dir, man))
            why = "Manifest nicht schreibbar";
        if (!why.empty()) {
            TakeFail(why, CoopTr("Stand von ", "State from ") + src + CoopTr(" besch" "\xE4" "digt angekommen - NICHT " "\xFC" "bernommen.", " arrived damaged - NOT taken over."));
            return;
        }
        std::string part = in.dir;
        std::string done = CoopPartnerCopyDir(sid, TakeJob.srcKey, TakeJob.run);   // v93: neu im Ordner des Durchlaufs
        if (CoopDirExists(done))
            CoopSetAside(done, "alt");
        CoopArchiveIndexValid = false;
        part.erase(part.size() - 1);
        done.erase(done.size() - 1);
        if (!MoveFileA(part.c_str(), done.c_str())) {
            TakeFail("empfangener Stand nicht umbenennbar (Fehler " + std::to_string(GetLastError()) + ")", CoopTr("Stand von ", "State from ") + src + CoopTr(" konnte nicht abgelegt werden.", " could not be stored."));
            return;
        }
        const double secs = in.startMs ? (GetCurrentMs() - in.startMs) / 1000.0 : 0.0;
        SaveSyncLog("Stand %s von %s empfangen und geprueft (%d Dateien, %.1f MB, uebertragen %.1f MB in %.1f s = %.0f KB/s)", sid.c_str(), src.c_str(), files,
            in.raw / 1048576.0, in.bytes / 1048576.0, secs, secs > 0.1 ? in.bytes / 1024.0 / secs : 0.0);
    }

    static void JoinStart(const char* why, bool retry);   // weiter unten (v76)
    static void JoinEnd(const char* why);
    static void PauseActivate(const char* how);

    // --- v90: Client laedt im Spiel - erst den Host fragen ---------------------------------------------------------------
    // Test v89: "es hat irgendwie zweimal geladen beim Client". Laedt ein Client selbst einen gemeinsamen Stand, laedt er ihn
    // sofort; der Host laedt dann seine eigene Kopie dieser Kennung (v29 "Host-Kopie gilt") und schickt einen Ladeauftrag - der
    // Client laedt ein zweites Mal (Log: Slot 5 und Slot 2, beim zweiten Mal mitten im Dialog). Jetzt schickt der Client im Spiel
    // aus dem Ladefenster nur einen Ladewunsch (LOAD_REQ mit ask 1, CoopMenuLobby.cpp schliesst die Menues ohne zu laden):
    //  - Host hat eine eigene Kopie der Kennung: er laedt sie wie selbst gewaehlt, sein Ladeauftrag laesst den Client EINMAL laden.
    //  - sonst Antwort ask 2: der Client laedt selbst wie bisher (der Host uebernimmt seine Welt). Ohne Antwort nach 8 s ebenso.
    // Allgemein (GT-Speicher-Abgleich).
    static int AskLoadSlot = -1;           // Client: eigener Ladewunsch offen
    static std::string AskLoadSid;
    static long long AskLoadSince = 0;
    static bool AskLoadSelf = false;       // Client: Host hat keine Kopie - selbst laden
    static int HostAskSlot = -1;           // Host: Ladewunsch eines Clients, laedt im naechsten freien Takt
    static std::string HostAskSid, HostAskBy;

    static void HostLoadAsk(const std::string& from, const CoopSaveMeta& q) {
        std::string why;
        const std::string own = q.sid.empty() ? std::string() : CoopOwnCopyDir(q.sid);
        int slot = -1;
        if (own.empty())
            why = CoopTr("keine eigene Kopie dieser Kennung", "no own copy of this id");
        else if (HostAskSlot >= 0 || TakeJob.active || RemoteLoadPending || IsLoadingLevel)
            why = CoopTr("Host l\xE4" "dt gerade", "host is loading");
        else   // v93: liegt sie schon in einem eigenen Slot, diesen; sonst aus dem Archiv in einen Coop-Slot (nicht den Slot des Clients)
            slot = CoopSaveSyncPrepareSlot(q.sid, why);
        if (slot < 0) {
            CoopSaveMeta n = q;
            n.ask = 2;
            SendMetaReq(SYNC_LOAD_REQ, n, from);
            SaveSyncLog("Ladewunsch von %s (%s): %s - er l\xE4" "dt selbst, der Host \xFC" "bernimmt", from.c_str(), q.sid.c_str(), why.c_str());
            return;
        }
        HostAskSlot = slot;
        HostAskSid = q.sid;
        HostAskBy = from;
        SaveSyncLog("Ladewunsch von %s: %s - der Host l\xE4" "dt seine Kopie (Slot %d), %s l\xE4" "dt einmal mit", from.c_str(), q.sid.c_str(), slot, from.c_str());
        ChatLog(string::Combine(CoopTr("%s m\xF6" "chte einen Stand laden - lade ihn f\xFC" "r beide.", "%s wants to load a save - loading it for both."), string(from.c_str())));
    }

    // true = geladen (in diesem Bild danach nichts mehr)
    static bool HandleHostAsk() {
        if (HostAskSlot < 0)
            return false;
        if (!ServerThread) {
            HostAskSlot = -1;
            return false;
        }
        if (CoopLoadBlockedByMenu("Ladewunsch"))
            return false;
        const int slot = HostAskSlot;
        HostAskSlot = -1;
        SaveSyncLog("Ladewunsch von %s: lade Slot %d (%s)", HostAskBy.c_str(), slot, HostAskSid.c_str());
        CoopDoLoad(slot);   // eigener Ladevorgang: CoopSaveSyncOnLoadBegin schickt den Ladeauftrag an alle
        return true;
    }

    // v91: Spielstand-Liste im Esc-Menue (CoopMenuLobby.cpp, LobbyIngameRow) - Host bzw. ohne Coop: laden, sobald die Menues zu sind
    // (und kein Dialog laeuft); der Host meldet es wie jedes eigene Laden dem Mitspieler (CoopSaveSyncOnLoadBegin)
    static int OwnListLoadSlot = -1;

    void CoopSaveSyncLoadSoon(int slot) {
        OwnListLoadSlot = slot;
        SaveSyncLog("Liste im Esc-Men\xFC: Slot %d gew\xE4hlt - lade, sobald die Men\xFC" "s zu sind", slot);
    }

    static bool HandleOwnListLoad() {
        if (OwnListLoadSlot < 0 || !player || IsLoadingLevel)
            return false;
        if (CoopLoadBlockedByMenu("Liste im Esc-Men\xFC"))
            return false;
        const int slot = OwnListLoadSlot;
        OwnListLoadSlot = -1;
        SaveSyncLog("Liste im Esc-Men\xFC: lade Slot %d%s", slot, ServerThread ? " - der Mitspieler l\xE4" "dt mit" : "");
        CoopDoLoad(slot);
        return true;
    }

    // CoopMenuLobby.cpp: Client waehlt im Spiel im Ladefenster einen Stand. true = Wunsch an den Host geschickt (nicht laden).
    bool CoopSaveSyncAskLoad(int slot) {
        if (!player || !ClientThread || ServerThread || CoopClientState != 2 || !SaveSyncAktiv() || CoopSyncSuspended() || slot < 1)
            return false;
        CoopSaveMeta m;
        if (!CoopReadMeta(CoopSlotDir(slot), m) || m.sid.empty())
            return false;   // ohne Coop-Kennung: wie bisher selbst laden (der Host bekommt dann den Hinweis)
        m.slot = slot;
        if (m.name.empty())
            m.name = CoopSlotName(slot);
        if (m.src.empty())
            m.src = CoopMe();
        m.ask = 1;
        SendMetaReq(SYNC_LOAD_REQ, m);
        AskLoadSlot = slot;
        AskLoadSid = m.sid;
        AskLoadSince = CurrentMs;
        AskLoadSelf = false;
        SaveSyncLog("Ladewunsch an den Host: Slot %d (%s, Welt von %s) - erst der Host, dann einmal hier", slot, m.sid.c_str(), m.src.c_str());
        ChatLog(CoopTr("Ladewunsch an den Host geschickt - es wird gleich einmal f\xFC" "r beide geladen.", "Load request sent to the host - it will load once for both."));
        return true;
    }

    // v93: Liste "Spielstand waehlen" im Spiel - Mitspieler waehlt einen gemeinsamen Stand ueber die Kennung (er muss in keinem Slot
    // liegen). AskLoadSlot 0 = erst beim Selbstladen aus dem Archiv in einen Slot legen.
    bool CoopSaveSyncAskLoadSid(const std::string& sid) {
        if (!player || !ClientThread || ServerThread || CoopClientState != 2 || !SaveSyncAktiv() || CoopSyncSuspended() || sid.empty())
            return false;
        const std::string own = CoopOwnCopyDir(sid);
        CoopSaveMeta m;
        if (own.empty() || !CoopReadMeta(own, m) || m.sid != sid)
            return false;
        m.slot = 0;   // der Host waehlt seinen Slot selbst
        if (m.src.empty())
            m.src = CoopMe();
        m.ask = 1;
        SendMetaReq(SYNC_LOAD_REQ, m);
        AskLoadSlot = 0;
        AskLoadSid = sid;
        AskLoadSince = CurrentMs;
        AskLoadSelf = false;
        SaveSyncLog("Ladewunsch an den Host: %s (Liste, Durchlauf %s) - erst der Host, dann einmal hier", sid.c_str(), m.run.empty() ? "-" : m.run.c_str());
        ChatLog(CoopTr("Ladewunsch an den Host geschickt - es wird gleich einmal f\xFC" "r beide geladen.", "Load request sent to the host - it will load once for both."));
        return true;
    }

    static void ClientAskAnswered(const CoopSaveMeta& q) {
        if (AskLoadSlot < 0 || q.sid != AskLoadSid)
            return;
        AskLoadSelf = true;
        SaveSyncLog("Ladewunsch %s: der Host hat keine Kopie - lade selbst (der Host \xFC" "bernimmt)", q.sid.c_str());
    }

    static bool HandleClientAsk() {
        if (AskLoadSlot < 0)
            return false;
        if (ServerThread || !ClientThread) {
            AskLoadSlot = -1;
            return false;
        }
        if (!AskLoadSelf && CurrentMs < AskLoadSince + 8000)
            return false;   // Ladeauftrag des Hosts abwarten
        if (CoopLoadBlockedByMenu("eigener Ladewunsch"))
            return false;
        int slot = AskLoadSlot;
        AskLoadSlot = -1;
        if (!AskLoadSelf)
            SaveSyncLog("Ladewunsch %s: keine Antwort des Hosts in 8 s - lade selbst", AskLoadSid.c_str());
        AskLoadSelf = false;
        if (slot <= 0) {   // v93: aus der Liste (Kennung) - jetzt in einen Slot legen
            std::string why;
            slot = CoopSaveSyncPrepareSlot(AskLoadSid, why);
            if (slot < 0) {
                SaveSyncLog("Ladewunsch %s: nicht ladbar (%s)", AskLoadSid.c_str(), why.c_str());
                ChatLog(string::Combine(CoopTr("Stand nicht ladbar (%s).", "Cannot load save (%s)."), string(why.c_str())), zCOLOR(255, 80, 80, 255));
                return false;
            }
        }
        CoopDoLoad(slot);   // wie bisher: CoopSaveSyncOnLoadBegin meldet es dem Host
        return true;
    }

    // Antwort des Partners auf ein Mitspeichern (SYNC_SAVE_ACK) - u227 (P270) als eigene Funktion: wartet die Antwort auf das eigene
    // Archiv (gleichzeitiges Speichern), ruft FinishPendingArchive sie danach auf
    static void SaveAckApply(const json& e, const std::string& by) {
        const bool ok = e.contains("ok") && e["ok"].is_number() && e["ok"].get<int>() != 0;
        const std::string msg = e.contains("msg") && e["msg"].is_string() ? e["msg"].get<std::string>() : std::string();
        ChatLog(string::Combine(ok ? CoopTr("%s hat mitgespeichert.", "%s saved along.") : CoopTr("%s konnte NICHT mitspeichern: %s", "%s could NOT save along: %s"), string(by.c_str()), string(msg.c_str())),
            ok ? zCOLOR(255, 255, 255, 255) : zCOLOR(255, 80, 80, 255));
        SaveSyncLog("%s: %s %s", by.c_str(), ok ? "mitgespeichert" : "NICHT mitgespeichert", msg.c_str());
        // u39 (P81): war er beim Speichern in einer anderen Welt, seinen Weltstand dieser Kennung holen
        const std::string w = e.contains("w") && e["w"].is_string() ? e["w"].get<std::string>() : std::string();
        const std::string pc = e.contains("pc") && e["pc"].is_string() ? e["pc"].get<std::string>() : std::string();
        const std::string sid = e.contains("sid") && e["sid"].is_string() ? e["sid"].get<std::string>() : std::string();
        CoopSaveMeta mine;
        const std::string own = sid.empty() ? std::string() : CoopOwnCopyDir(sid);
        const bool haveMine = !own.empty() && CoopReadMeta(own, mine);
        if (ok && !w.empty() && haveMine && !mine.world.empty() && CoopWcBase(mine.world) != CoopWcBase(w))
            WxEnqueue(sid, w, by, pc, mine.slot, mine.run, mine.stime, "hat mitgespeichert");
        if (ok && haveMine)   // u55: seinen Stand dieser Kennung als Sicherung holen
            BkEnqueue(sid, by, pc, mine.run, false, "hat mitgespeichert");
        // u47 (P88): Sicherung vor dem Betreten einer Welt - war er dort zuletzt (jetzt woanders), deren Datei dazu holen
        if (EnterJob.on && !EnterJob.sid.empty() && sid == EnterJob.sid && by == EnterJob.from) {
            EnterJob.acked = true;
            EnterJob.ackOk = ok;
            if (ok && haveMine && CoopWcBase(w) != CoopWcBase(EnterJob.world))
                WxEnqueue(sid, EnterJob.world, by, pc, mine.slot, mine.run, mine.stime, "Betreten - war zuletzt dort");
        }
    }

    void CoopSaveSyncReceive(json& e, const std::string& id) {
        const int type = e["type"].get<int>();
        try {
            if (!SaveSyncAktiv())
                return;
            // v76: PC-Kennung des Absenders merken (weitergeleitete Pakete: der Urheber steht in "by")
            {
                const std::string pc = e.contains("pc") && e["pc"].is_string() ? e["pc"].get<std::string>() : std::string();
                const std::string who = e.contains("by") && e["by"].is_string() ? e["by"].get<std::string>() : id;
                CoopNotePc(pc, who);
            }
            // v76: Speicher-Pakete kommen auch in der Pause an (PacketProcessor.cpp) - in der Pause macht der Client nur, was zu
            // seiner eigenen Pause/Fortsetzung gehoert; alles andere uebergeht er.
            const bool paused = !ServerThread && IsCoopPaused;
            // Dateien und Abgleichsanfragen sind gezielt ("to"), sie werden nicht verteilt.
            if (type == SYNC_FILE_REQ || type == SYNC_FILE_PART || type == SYNC_FILE_END) {
                const std::string to = e.contains("to") && e["to"].is_string() ? e["to"].get<std::string>() : std::string();
                if (to != CoopMe())
                    return;
                if (type == SYNC_FILE_PART)
                    ReceiveFilePart(e);
                else if (type == SYNC_FILE_END)
                    ReceiveFileEnd(e);
                else {
                    const std::string sid = e.at("sid").get<std::string>();
                    const std::string want = e.contains("srcpc") && e["srcpc"].is_string() ? e["srcpc"].get<std::string>() : std::string();
                    const bool mine = want.empty() || want == CoopMyPc();
                    // u55: Sicherung beim Partner ("bk"); "back" = der Anfragende holt seine eigene Kopie aus meiner Sicherung zurueck
                    const bool bk = e.contains("bk");
                    const bool back = bk && e.contains("back") && !mine;
                    const std::string reqName = e.contains("name") && e["name"].is_string() ? e["name"].get<std::string>() : std::string();
                    std::string how;
                    const std::string dir = mine ? CoopOwnCopyDir(sid) : back ? BkFindCopyFor(sid, want, reqName, how) : std::string();
                    json tag;
                    if (bk) {
                        tag["bk"] = 1;
                        if (back)
                            tag["back"] = 1;
                    }
                    if (back && !dir.empty())
                        SaveSyncLog("%s holt seine Kopie %s aus der Sicherung hier zurueck (gefunden nach %s)", id.c_str(), sid.c_str(), how.c_str());
                    const bool zip = e.contains("z") && e["z"].is_number() && e["z"].get<int>() != 0;
                    // u39: Weltstand-Tausch - nur die genannten Dateien (aus der Archivkopie: eigene Welt beim Speichern)
                    const bool wx = e.contains("wx");
                    std::set<std::string> only;
                    if (wx && e.contains("only") && e["only"].is_array())
                        for (auto& f : e["only"])
                            if (f.is_string())
                                only.insert(SaveSyncUpper(f.get<std::string>()));
                    std::string bad;
                    if (dir.empty())
                        bad = mine ? "hier nicht vorhanden" : back ? "keine Sicherung dieses PCs hier" : "gehoert einem anderen PC";
                    else if (wx && only.empty())
                        bad = "keine Dateien genannt";
                    else {
                        json endExtra;   // u140 (P139): meine Eintritts-Merker dieser Welt
                        if (wx && e.contains("wt") && e["wt"].is_string())
                            endExtra["we"] = CoopWorldEntryVarsGet(e["wt"].get<std::string>());
                        CoopQueueSaveFiles(dir, sid, id, zip, bad, wx ? &only : NULL, bk ? &tag : NULL, endExtra.is_null() ? NULL : &endExtra);
                    }
                    if (!bad.empty()) {   // v76: Absage, damit der Anfordernde nicht 120 s wartet
                        SaveSyncLog("%s fordert %s %s an - %s", id.c_str(), wx ? "Weltstand zu" : bk ? (back ? "seine Kopie" : "Sicherung") : "Stand",
                            sid.c_str(), bad.c_str());
                        json j;
                        j["to"] = id;
                        j["sid"] = sid;
                        j["src"] = CoopMe();
                        j["srcpc"] = CoopMyPc();
                        j["files"] = 0;
                        j["bad"] = bad;
                        if (wx)
                            j["wx"] = 1;
                        for (auto it = tag.begin(); it != tag.end(); ++it)   // u55
                            j[it.key()] = it.value();
                        j["type"] = SYNC_FILE_END;
                        FileOutQueue.push_back(j);
                    }
                }
                return;
            }
            if (type == SYNC_STATE_REQ) {
                if (ServerThread) {
                    const std::string why = e.contains("why") && e["why"].is_string() ? e["why"].get<std::string>() : std::string();
                    if (why == "pause") {   // v76: Client will pausieren - sofort gemeinsame Sicherung, ohne Vorab-Frage
                        HostPauseSavePending = true;
                        HostPauseSaveUntil = CurrentMs + 20000;
                        HostPauseSaveFor = id;
                        SaveSyncLog("%s pausiert - gemeinsame Sicherung jetzt", id.c_str());
                        return;
                    }
                    const bool join = why == "connect" || why == "resume";
                    std::string gameWhy;   // u198 (P209): Client mit anderem Spiel (Engine/Mod) bekommt keinen Stand - er trennt selbst
                    if (CoopGameMismatch(e, gameWhy)) {
                        SaveSyncLog("%s fordert den Host-Stand an - abgelehnt (P209): %s", id.c_str(), gameWhy.c_str());
                        json j;
                        j["to"] = id;
                        j["nojoin"] = 1;
                        j["sid"] = "";
                        SaveSyncSend(j, SYNC_LOAD_REQ);
                        return;
                    }
                    // v75: "Beim Verbinden: eigenen Stand behalten" - die Anfrage nach dem Verbinden gilt dann nicht (F6 schon)
                    if (join && !CoopRuleTakeOnConnect()) {
                        SaveSyncLog("%s %s - Host-Stand wird nicht uebernommen (Einstellung: eigenen Stand behalten)", id.c_str(),
                            why == "resume" ? "setzt fort" : "ist verbunden");
                        json j;   // v76: Absage, damit der Client nicht wartet
                        j["to"] = id;
                        j["nojoin"] = 1;
                        j["sid"] = "";
                        SaveSyncSend(j, SYNC_LOAD_REQ);
                        return;
                    }
                    if (join) {   // v76: nur er uebernimmt (gezielter Ladeauftrag nach der gemeinsamen Sicherung)
                        TakePeers.insert(id);
                        if (!CoopHostSyncPending) {
                            CoopHostSyncPending = true;
                            CoopHostSyncSince = CurrentMs;
                            CoopHostSyncMenuOnly = true;
                        }
                        CoopHostSyncRetryMs = 0;
                        SaveSyncLog("%s %s - gemeinsame Sicherung, danach uebernimmt er den Host-Stand", id.c_str(),
                            why == "resume" ? "setzt fort" : "ist verbunden");
                        return;
                    }
                    CoopHostSyncPending = true;
                    CoopHostSyncSince = CurrentMs;
                    CoopHostSyncMenuOnly = false;   // v71: F6 beim Client - alle uebernehmen
                    SaveSyncLog("%s moechte den Host-Stand uebernehmen - gemeinsame Sicherung folgt", id.c_str());
                }
                return;
            }
            if (type == SYNC_SAVE_CHECK) {   // v39: Host fragt vor einer gemeinsamen Sicherung, ob gerade gespeichert werden kann
                if (!ServerThread) {
                    std::string why;
                    bool ok = CoopCanSaveNow(why);
                    if (!player) {   // v71: im Hauptmenue speichert der Client nicht mit - kein Grund, die Sicherung aufzuhalten
                        ok = true;   // (bis v70: "kein Held" -> der Host verschob jede Sicherung, solange er verbunden war)
                        why = "Hauptmenue";
                    }
                    else if (paused || JoinPending) {   // v76: speichert nicht mit - den Host nicht aufhalten
                        ok = true;
                        why = paused ? "Pause" : "uebernimmt gleich den Host-Stand";
                    }
                    else if (ok && (RemoteLoadPending || PendingHeroApply)) {
                        ok = false;
                        why = "Laden laeuft";
                    }
                    json j;
                    j["cid"] = e.contains("cid") ? e["cid"] : json(0);
                    j["ok"] = ok ? 1 : 0;
                    j["why"] = why;
                    SaveSyncSend(j, SYNC_SAVE_READY);
                }
                return;
            }
            if (type == SYNC_SAVE_READY) {
                if (e.contains("st")) {   // u237 (P282): Bereitschaftsmeldung eines Mitspielers (Clients bekommen die anderer Clients ueber den Host)
                    const std::string who = e.contains("by") && e["by"].is_string() ? e["by"].get<std::string>() : id;
                    if (who != MyselfId.ToChar())
                        SaveStateReceive(who, e);
                    return;
                }
                if (ServerThread && !e.contains("by"))
                    CoopCheckAnswer(id, e);
                return;
            }

            // Client-Pakete kommen ohne "by"; der Host handelt und verteilt mit "by". Die automatisch
            // weitergeleitete Client-Fassung (ohne "by") ignorieren die anderen Clients.
            const bool relay = e.contains("by") && e["by"].is_string();
            const std::string by = relay ? e["by"].get<std::string>() : id;
            if (!ServerThread && !relay)
                return;
            if (by == MyselfId.ToChar())
                return;
            if (type == SYNC_LOAD_REQ && e.contains("to") && e["to"].is_string() && e["to"].get<std::string>() != CoopMe())
                return;   // v71: Ladeauftrag des Hosts fuer einen Client im Hauptmenue
            if (type == SYNC_LOAD_REQ && e.contains("ask")) {   // v90: Ladewunsch bzw. Antwort - nicht weiterleiten, hier nicht laden
                const CoopSaveMeta q = MetaFromJson(e);
                if (q.ask == 1 && ServerThread && !relay)
                    HostLoadAsk(id, q);
                else if (q.ask == 2 && !ServerThread)
                    ClientAskAnswered(q);
                return;
            }
            // v29 (Nutzer: "Eintrag verschwindet auch beim Host"): Laedt ein Client einen gemeinsamen Stand, gilt die
            // Host-Kopie dieser Kennung - der Host laedt sie und schickt dann selbst die Aufforderung (Welt von HOST).
            // Die Client-Fassung wird dann nicht weiterverteilt. Ohne eigene Kopie beim Host: wie bisher.
            bool hostWins = false;
            if (ServerThread && !relay && type == SYNC_LOAD_REQ) {
                const CoopSaveMeta q = MetaFromJson(e);
                // Ausnahme: bewusst aus der F9-Liste gewaehlt (Notfallweg F2: Client stellt mit seiner Sicherung wieder her)
                // v76: "fremde Welt" nach PC-Kennung (CoopMetaMine), alte Pakete ohne srcpc wie bisher nach Rolle
                hostWins = !q.list && !q.sid.empty() && !q.src.empty() && !CoopMetaMine(q) && !CoopOwnCopyDir(q.sid).empty();
            }
            if (ServerThread && !relay && type != SYNC_SAVE_ACK && !hostWins) {
                json j = e;
                j["by"] = id;
                j["id"] = MyselfId.ToChar();
                CoopTraceCount(TRACE_SENT, type);
                ReadyToSendJsons.enqueue(j);
            }

            switch (type) {
            case SYNC_SAVE_REQ:
            {
                if (!player) {   // v71: im Hauptmenue gibt es nichts mitzuspeichern (sonst speicherte er nach dem Laden nach)
                    SaveSyncLog("%s hat gespeichert (%s) - im Hauptmenue, nicht mitgespeichert", by.c_str(), MetaFromJson(e).sid.c_str());
                    break;
                }
                CoopSaveMeta r = MetaFromJson(e);
                r.by = by;
                if (r.sid.empty() || r.slot < 0)
                    break;
                if (!r.srcname.empty())
                    CoopPartnerNick = r.srcname;   // v93: Name fuer die Durchlauf-Kennung
                if (paused || JoinPending) {   // v76: Pause bzw. gleich Uebernahme - der eigene Stand gehoert nicht zu dieser Kennung
                    SaveSyncLog("%s hat gespeichert (%s) - %s, nicht mitgespeichert", by.c_str(), r.sid.c_str(),
                        paused ? "Pause" : "uebernehme gleich den Host-Stand");
                    break;
                }
                bool dup = false;   // v76 (S8): Warteschlange, jede Kennung einmal
                for (auto const& q : RemoteSaveQueue)
                    if (q.sid == r.sid)
                        dup = true;
                if (dup)
                    break;
                if (RemoteSaveQueue.empty())
                    RemoteSaveSince = CurrentMs;
                RemoteSaveQueue.push_back(r);
                SaveSyncLog("%s hat gespeichert (Slot %d, %s, %s) - speichere mit%s%s", by.c_str(), r.slot, r.kind.c_str(), r.sid.c_str(),
                    r.take ? ", danach Welt uebernehmen" : "",
                    RemoteSaveQueue.size() > 1 ? (", " + std::to_string(RemoteSaveQueue.size()) + ". in der Warteschlange").c_str() : "");
                break;
            }
            case SYNC_LOAD_REQ:
            {
                const bool targeted = e.contains("to");   // v71/v76: nur fuer mich (Hauptmenue, Verbinden, Fortsetzen)
                if (e.contains("nojoin")) {   // v76: Host uebernimmt nicht (Einstellung "eigenen Stand behalten")
                    JoinEnd("der Host gibt seinen Stand nicht vor (Einstellung: eigenen Stand behalten)");
                    break;
                }
                if (paused && !(targeted && JoinPending)) {
                    SaveSyncLog("%s laedt (%s) - Pause, nicht mitgeladen", by.c_str(), MetaFromJson(e).sid.c_str());
                    break;
                }
                RemoteLoad = MetaFromJson(e);
                RemoteLoad.by = by;
                CoopRunSet(RemoteLoad.run, "Ladeauftrag des Partners");   // v93: geladen wird der Durchlauf dieses Stands
                CoopSpielBeginn = RemoteLoad.beginn;   // u307 (P472)
                if (!RemoteLoad.srcname.empty() && RemoteLoad.srcpc != CoopMyPc())
                    CoopPartnerNick = RemoteLoad.srcname;
                if (RemoteLoad.src.empty())
                    RemoteLoad.src = CoopMe();   // v20: Partner mit v17/v18 (kein src, keine Dateiuebertragung) -> eigene Kopie laden
                if (!RemoteLoad.srcpc.empty()) {   // v76: Rolle, die dieser PC jetzt hat
                    const std::string role = CoopRoleOfPc(RemoteLoad.srcpc);
                    if (!role.empty())
                        RemoteLoad.src = role;
                }
                RemoteLoadHostWins = hostWins;
                if (hostWins) {
                    RemoteLoad.src = CoopMe();
                    RemoteLoad.srcpc = CoopMyPc();
                }
                RemoteLoadTargeted = targeted;
                RemoteLoadPending = true;
                RemoteSaveQueue.clear();
                if (AskLoadSlot >= 0) {   // v90: der Host laedt (auf meinen Wunsch oder selbst) - eigener Wunsch erledigt
                    SaveSyncLog("Ladewunsch %s: der Host l\xE4" "dt %s - lade nur einmal mit", AskLoadSid.c_str(), RemoteLoad.sid.c_str());
                    AskLoadSlot = -1;
                    AskLoadSelf = false;
                }
                SaveSyncLog("%s laedt Slot %d (%s, Welt von %s)%s%s", by.c_str(), RemoteLoad.slot,
                    RemoteLoad.sid.empty() ? "ohne Kennung" : RemoteLoad.sid.c_str(), RemoteLoad.src.c_str(),
                    hostWins ? " - Host-Kopie gilt, der Client uebernimmt sie danach" : "", targeted ? " - Auftrag nur fuer mich" : "");
                break;
            }
            case SYNC_SAVE_ACK:
            {
                // u227 (P270): Antwort auf ein gleichzeitiges Mitspeichern, bevor das eigene Speichern bzw. Archiv fertig ist - warten
                const std::string sid = e.contains("sid") && e["sid"].is_string() ? e["sid"].get<std::string>() : std::string();
                if (!sid.empty() && ((PendingArchiveSlot >= 0 && sid == PendingArchiveSid) || sid == EarlySid)) {
                    if (DeferredAcks.size() >= 8)
                        DeferredAcks.erase(DeferredAcks.begin());
                    DeferredAcks.push_back(std::make_pair(json(e), by));
                    SaveSyncLog("%s: Antwort zu %s vor dem eigenen Archiv - wartet darauf (P270)", by.c_str(), sid.c_str());
                    break;
                }
                SaveAckApply(e, by);
                break;
            }
            }
        }
        catch (std::exception& ex) {
            CoopErrorLog("Speicher-Sync", ex.what(), CoopUpdateTypeName(type));
        }
    }

    // --- Ablauf je Frame -------------------------------------------------------------------------

    // u299 (NB19): SaveBoost haelt das Spiel beim Speichern nur kurz an und schreibt den Stand danach im Hintergrund fertig (2. Lauf
    // zu zweit: 0,15 s angehalten, fertig nach 0,25 bis 0,6 s). Der Coop archivierte schon im naechsten Bild - mitten hinein: etwa jede vierte
    // Sicherung schlug fehl ("weicht ab"), damit fehlte der Stand des Partners beim Betreten seiner Welt, und COOPINFO.TXT konnte verloren
    // gehen. SaveBoost hat selbst eine Wartestelle, die seine Haken auf Laden, Speichern und Beenden rufen: void __cdecl (const char* wofuer).
    // Gesucht ueber ihren Protokolltext statt ueber eine feste Adresse, damit auch eine neuere Fassung der DLL passt.
    typedef void(__cdecl* CoopSbWarteFn)(const char*);

    static const BYTE* CoopSbSuche(const BYTE* von, const BYTE* bis, const BYTE* was, size_t n) {
        for (; von + n <= bis; von++)
            if (*von == *was && !memcmp(von, was, n))
                return von;
        return NULL;
    }

    static CoopSbWarteFn CoopSbWarteStelle(HMODULE modul) {
        static const char text[] = "barrier %s: waited %.1f ms for background saving";
        const BYTE* b = (const BYTE*)modul;
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
        const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
        const BYTE *code = NULL, *codeEnde = NULL, *t = NULL;
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
            const BYTE* v = b + s[i].VirtualAddress;
            const BYTE* e = v + s[i].Misc.VirtualSize;
            if (s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) {
                if (!code) {
                    code = v;
                    codeEnde = e;
                }
            }
            else if (!t)
                t = CoopSbSuche(v, e, (const BYTE*)text, sizeof(text));
        }
        if (!code || !t)
            return NULL;
        BYTE push[5] = { 0x68 };
        memcpy(push + 1, &t, 4);
        const BYTE* stelle = CoopSbSuche(code, codeEnde, push, 5);
        static const BYTE anfang[] = { 0xCC, 0x55, 0x8B, 0xEC };   // Fuellbyte, dann push ebp / mov ebp,esp
        for (const BYTE* p = stelle; p && p > code && stelle - p < 0x800; p--)
            if (!memcmp(p - 1, anfang, sizeof(anfang)))
                return (CoopSbWarteFn)p;
        return NULL;
    }

    // Stand eines Ordners (Zahl, Groessen, Zeiten) - Rueckfall ohne Wartestelle: warten, bis sich nichts mehr tut
    static unsigned long long CoopSlotAbdruck(const std::string& dir) {
        unsigned long long a = 0;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return a;
        do
            a = a * 31 + fd.nFileSizeLow + fd.ftLastWriteTime.dwLowDateTime;
        while (FindNextFileA(h, &fd));
        FindClose(h);
        return a;
    }

    static void CoopSaveBoostWarten(const std::string& dir) {
        static HMODULE modul = NULL;
        static CoopSbWarteFn stelle = NULL;
        HMODULE jetzt = GetModuleHandleA("SAVEBOOST.DLL");
        if (!jetzt)
            return;
        if (jetzt != modul) {
            modul = jetzt;
            try {
                stelle = CoopSbWarteStelle(jetzt);
            }
            catch (...) {
                stelle = NULL;
            }
            if (stelle)
                SaveSyncLog("SaveBoost erkannt: vor dem Sichern wartet der Coop, bis es im Hintergrund fertig ist (SAVEBOOST.DLL+%X, NB19)",
                    (unsigned)((const BYTE*)stelle - (const BYTE*)jetzt));
            else
                SaveSyncLog("SaveBoost erkannt, seine Wartestelle nicht gefunden - der Coop wartet, bis sich im Slot nichts mehr tut (NB19)");
        }
        const DWORD von = GetTickCount();
        if (stelle) {
            try {
                stelle("GothicCoop");
            }
            catch (...) {
                stelle = NULL;
                SaveSyncLog("SaveBoost: Fehler in seiner Wartestelle abgefangen - ab jetzt ohne sie (NB19)");
            }
        }
        if (!stelle) {
            unsigned long long alt = CoopSlotAbdruck(dir);
            for (int ruhig = 0; ruhig < 6 && GetTickCount() - von < 5000;) {
                Sleep(100);
                const unsigned long long neu = CoopSlotAbdruck(dir);
                ruhig = neu == alt ? ruhig + 1 : 0;
                alt = neu;
            }
        }
        static CoopDiagBudget budget = { 0, 0 };
        if (CoopDiagAllow(budget, 20))
            SaveSyncLog("SaveBoost: %u ms auf den fertigen Spielstand gewartet (NB19)", (unsigned)(GetTickCount() - von));
    }

    static void FinishPendingArchive() {
        if (PendingArchiveSlot < 0 || CurrentMs <= PendingArchiveMs)
            return;
        const int slot = PendingArchiveSlot;
        PendingArchiveSlot = -999;
        const std::string dir = CoopSlotDir(slot);
        CoopSaveBoostWarten(dir);   // u299 (NB19)
        CoopSaveMeta m;
        m.sid = PendingArchiveSid;
        m.kind = PendingArchiveKind;
        m.name = CoopSlotName(slot);
        m.by = PendingArchiveBy;
        m.bypc = PendingArchiveByPc;
        m.src = CoopMe();   // gespeichert wird immer die eigene Welt
        m.srcpc = CoopMyPc();   // v76
        m.srcname = MyNickname.ToChar();
        m.world = ogame->GetGameWorld() ? std::string(ogame->GetGameWorld()->GetWorldFilename().ToChar()) : std::string();
        m.time = CoopNowText("time");
        m.stime = CoopUnixNow();   // v76 (S9): Speicherzeit selbst merken - Dateidaten aendern sich beim Kopieren/Empfangen
        m.slot = slot;
        m.run = PendingArchiveRun;   // v93: Archiv im Ordner des Durchlaufs, reist mit SAVE_REQ zum Partner
        m.beginn = CoopSpielBeginn;   // u307 (P472)
        CoopWriteMeta(dir, m);
        CoopHeroWrite(dir, CoopHeroCapture());   // v19: eigener Held zu dieser Kennung
        CoopWriteTextAtomic(dir + "COOPLOG.TXT", CoopLogZeilen());   // u307 (P480): reist mit dem Stand zum Partner
        CoopInfoWrite(dir, slot);                 // v76: Beschreibung fuer die Vorschau-Liste
        // v76 (S2): Archiv pruefen; schlaegt es fehl, gibt es keinen Ladeauftrag/keine Uebernahme auf diesen Stand
        const int n = CoopArchiveDir(dir, m.sid, NULL, &m.mh);
        SaveSyncLog("Slot %d gespeichert und archiviert: %s (%s, %d Dateien%s)", slot, m.sid.c_str(), m.kind.c_str(), n, n < 0 ? ", ARCHIV FEHLGESCHLAGEN" : ", geprueft");
        if (n < 0)
            ChatLog(CoopTr("Sicherung konnte nicht archiviert werden - siehe Coop-Log (Platte voll?).", "Backup could not be archived - see coop log (disk full?)."), zCOLOR(255, 80, 80, 255));
        if (m.kind == "sicherung")
            return;   // Sicherung vor einer Uebernahme: nur lokal
        if (n > 0) {
            CoopLastSavedSid = m.sid;   // u39: Weltstand-Tausch schreibt nur fuer die letzte Sicherung nach Saves\current
            CoopAufraeumNeu++;   // u307 (P479)
        }
        if (EnterJob.on && m.kind == "weltwechsel" && slot == EnterJob.slot) {   // u47: Kennung der Sicherung vor dem Betreten
            EnterJob.sid = n > 0 ? m.sid : std::string();
            if (n <= 0)
                EnterJob.on = false;
        }
        if (PendingArchiveRemote) {
            if (m.kind == "pause" && PausePending)   // v76: Pausen-Sicherung des Hosts mitgespeichert - jetzt pausieren
                PauseActivate("nach gemeinsamer Sicherung");
            if (m.kind != "uebernommen")   // eigene Kopie nach einer Uebernahme (HandlePostTakeSave) braucht keine Antwort
                SendAck(m.sid, n > 0, n > 0 ? std::string("Slot ") + std::to_string(slot) : std::string("Archiv fehlgeschlagen"), m.world);
            // u39 (P81): Ausloeser war in einer anderen Welt - seinen Weltstand dieser Kennung holen (nicht vor einer Uebernahme)
            if (n > 0 && m.kind != "uebernommen" && !PendingArchiveTake && !PendingArchiveOtherWorld.empty() && !m.world.empty() &&
                CoopWcBase(PendingArchiveOtherWorld) != CoopWcBase(m.world))
                WxEnqueue(m.sid, PendingArchiveOtherWorld, PendingArchiveBy, PendingArchiveByPc, slot, m.run, m.stime, "mitgespeichert");
            if (PendingArchiveTake && !PendingArchiveTakeSrc.empty())
                StartTakeJob(m.sid, PendingArchiveTakeSrc, PendingArchiveTakeSrcPc, PendingArchiveTakeMh, slot, m.name, false, false);   // gerade gespeichert = gesichert
            else if (n > 0)   // u55: Stand des Ausloesers dieser Kennung als Sicherung holen (bei einer Uebernahme kommt er ohnehin)
                BkEnqueue(m.sid, PendingArchiveBy, PendingArchiveByPc, m.run, false, "mitgespeichert");
        }
        else {
            // v71: nur fuer Clients im Hauptmenue ausgeloest - die Spielenden speichern mit, laden aber nicht neu
            // v76: ebenso fuer Clients, die verbinden oder fortsetzen (TakePeers)
            m.take = m.kind == "abgleich" && !CoopSyncSaveMenuOnly && n > 0;
            if (PendingArchiveEarly)   // u227 (P270): ging schon beim Speicherbeginn raus - der Partner speichert gleichzeitig mit
                SaveSyncLog("Slot %d: Mitspeicher-Auftrag %s ging schon beim Speicherbeginn raus (P270)", slot, m.sid.c_str());
            else
                SendMetaReq(SYNC_SAVE_REQ, m);
            if (m.kind == "abgleich" && ServerThread && !TakePeers.empty()) {
                if (n > 0) {
                    CoopSaveMeta l = m;
                    l.take = false;   // stime: Speicherzeit (fuer den zeitlich naechsten eigenen Helden beim Client im Hauptmenue)
                    l.hs = TakePeersStandHero;   // u299 (NB8): Spielstart - der Held aus dem Stand gilt
                    for (const std::string& p : TakePeers) {
                        SendMetaReq(SYNC_LOAD_REQ, l, p);
                        SaveSyncLog("%s: Ladeauftrag fuer %s (Slot %d) geschickt", p.c_str(), m.sid.c_str(), slot);
                    }
                    TakePeers.clear();
                    TakePeersStandHero = false;   // u299 (NB8)
                }
                else {   // Archiv fehlgeschlagen - in einer Minute noch einmal, die Clients warten weiter
                    CoopHostSyncPending = true;
                    CoopHostSyncMenuOnly = true;
                    CoopHostSyncRetryMs = CurrentMs + 60000;
                    SaveSyncLog("Ladeauftrag fuer %u Clients verschoben - Archiv fehlgeschlagen", (unsigned)TakePeers.size());
                }
            }
            CoopSyncSaveMenuOnly = false;
            if (m.kind == "auto" || m.kind == "abgleich")
                ChatLog(string::Combine(CoopTr("Gemeinsame Sicherung (Slot %i) erstellt.", "Shared backup created (slot %i)."), slot));
            else if (m.kind == "pause")
                ChatLog(string::Combine(CoopTr("%s pausiert - gemeinsame Sicherung (Slot %i) erstellt.", "%s paused - shared backup created (slot %i)."), string(HostPauseSaveFor.c_str()), slot));
            else if (m.kind == "abbruch")
                ChatLog(string::Combine(CoopTr("Verbindung zu %s weg - Sicherung (Slot %i) erstellt.", "Connection to %s lost - backup created (slot %i)."), string(HostAbortSaveFor.c_str()), slot));
        }
        // u227 (P270): Antworten, die auf dieses Archiv gewartet haben (der Partner war beim gleichzeitigen Speichern schneller)
        for (size_t k = 0; k < DeferredAcks.size();) {
            const json& a = DeferredAcks[k].first;
            if (a.contains("sid") && a["sid"].is_string() && a["sid"].get<std::string>() == m.sid) {
                const json e2 = a;
                const std::string by2 = DeferredAcks[k].second;
                DeferredAcks.erase(DeferredAcks.begin() + k);
                SaveAckApply(e2, by2);
            }
            else
                k++;
        }
    }

    // u31 (P71): Ladeauftrag eines fremden Stands, bei dem ich in einer anderen Welt war als der Ladende - HandleRemoteLoad laedt dann
    // sofort meine eigene Kopie
    static bool RemoteLoadOwnWorld(const CoopSaveMeta& r, bool targeted, CoopSaveMeta& mine) {
        const std::string ownDir = CoopOwnCopyDir(r.sid);
        return !targeted && !r.list && !ownDir.empty() && CoopReadMeta(ownDir, mine) && !mine.world.empty() && !r.world.empty() &&
            SaveSyncUpper(mine.world) != SaveSyncUpper(r.world);
    }

    // u155 (P160): ... und wartet darum wie ein eigener Stand auf Menue und Dialog (CoopLoadBlockedByMenu). Bis u154 wartete nur ein
    // Stand mit meiner Welt (CoopMetaMine, CoopSaveSyncPulse): der Client lud mitten im Gespraech mit Andre, danach der Absturz
    // (CoopDialogWatch.cpp). Entschieden wird je Auftrag einmal, wenn die eigene Kopie da ist (u55 holt sie vorher zurueck).
    static std::string RemoteLoadOwnSid;
    static bool RemoteLoadOwnTargeted = false, RemoteLoadOwn = false;

    static void HandleRemoteLoad() {
        // u55: eigene Kopie dieser Kennung fehlt (Saves verloren) - erst aus der Sicherung beim Ladenden zurueckholen (bis 150 s, der
        // Auftrag bleibt so lange offen), dann wie gewohnt: eigene Welt (P71) bzw. Uebernahme mit dem eigenen Helden daraus. Nicht bei
        // einem beim Pausenbeginn/Abbruch gemerkten Helden (der ist neuer) und nicht fuer eigene Staende.
        {
            const CoopSaveMeta& q = RemoteLoad;
            const std::string pc = !q.srcpc.empty() ? q.srcpc : q.bypc;
            if (!q.sid.empty() && !CoopMetaMine(q) && !pc.empty() && pc != CoopMyPc() && !q.hs &&   // u299 (NB8): Spielstart - der Stand des Hosts gilt
                !(RemoteLoadTargeted && DivergedHero.valid) && CoopOwnCopyDir(q.sid).empty()) {
                if (RemoteLoadRestoreSid != q.sid) {
                    RemoteLoadRestoreSid = q.sid;
                    RemoteLoadRestoreUntil = CurrentMs + 150000;
                    // auch bei Staenden, die ich nie mitgespeichert habe (z. B. aelterer Stand des Hosts) - dann sagt der Partner gleich
                    // ab; Chat erst, wenn wirklich etwas zurueckkam (BkRestoreDone)
                    BkEnqueue(q.sid, !q.src.empty() ? q.src : q.by, pc, q.run, true, "eigene Kopie fehlt - Ladeauftrag wartet");
                }
                if (BkPendingBack(q.sid) && CurrentMs < RemoteLoadRestoreUntil)
                    return;   // RemoteLoadPending bleibt - naechstes Bild wieder
            }
        }
        if (RemoteLoadOwnSid != RemoteLoad.sid || RemoteLoadOwnTargeted != RemoteLoadTargeted) {   // u155 (P160)
            CoopSaveMeta mine;
            RemoteLoadOwnSid = RemoteLoad.sid;
            RemoteLoadOwnTargeted = RemoteLoadTargeted;
            RemoteLoadOwn = !RemoteLoad.sid.empty() && !CoopMetaMine(RemoteLoad) && RemoteLoadOwnWorld(RemoteLoad, RemoteLoadTargeted, mine);
        }
        if (RemoteLoadOwn && CoopLoadBlockedByMenu("Ladeauftrag"))
            return;   // RemoteLoadPending bleibt - naechstes Bild wieder
        RemoteLoadOwnSid.clear();
        RemoteLoadPending = false;
        const CoopSaveMeta r = RemoteLoad;
        const bool targeted = RemoteLoadTargeted;
        RemoteLoadTargeted = false;
        if (r.sid.empty()) {
            ChatLog(string::Combine(CoopTr("%s l" "\xE4" "dt einen Stand ohne Coop-Kennung (Slot %i) - bitte denselben Stand laden!", "%s loads a save without coop id (slot %i) - please load the same save!"), string(r.by.c_str()), r.slot), zCOLOR(255, 80, 80, 255));
            CoopTakeError = CoopTr("Der Host l\xE4" "dt einen Stand ohne Coop-Kennung (Slot ", "The host loads a save without coop id (slot ") + std::to_string(r.slot) + ").";
            CoopTakeErrorMs = CurrentMs;
            return;
        }
        // u31 (P71; Nutzer: "wenn der Client im Minental speichert, soll er doch da auch wieder sein"): war ich beim Speichern in
        // einer anderen Welt als der Ladende, lade ich meine eigene Kopie dieser Kennung - eigene Welt, eigene Lage, eigener Held (es
        // ist mein eigener Stand) - statt seine ganze Welt zu uebernehmen (bis u30: danach stand man neben ihm in seiner Welt, der
        // eigene Weltstand ging verloren). Nicht bei gezielten Auftraegen (Verbinden, Fortsetzen, Hauptmenue: der Host-Stand gilt)
        // und nicht aus der F9-Liste (Notfallweg: gewaehlter Stand gilt). Die Weltdateien tauscht GT dabei nicht: die Datei der
        // aktuellen Welt des anderen enthaelt dessen Helden (oCGame::ChangeLevel meldet dann "Two Players found" und setzt trotzdem
        // ein - ein zweiter Held in der Welt).
        bool ownWorld = false;
        if (!CoopMetaMine(r)) {   // v76: nach PC-Kennung
            CoopSaveMeta mine;
            if (RemoteLoadOwnWorld(r, targeted, mine)) {
                ownWorld = true;
                SaveSyncLog("Laden %s: beim Speichern war ich in %s, %s in %s - lade meine eigene Kopie (eigene Welt und Lage), keine Uebernahme",
                    r.sid.c_str(), mine.world.c_str(), r.by.c_str(), r.world.c_str());
            }
            else {
                // v19: Welt des Ladenden uebernehmen, eigenen Helden behalten (v40: im Hauptmenue gibt es nichts zu sichern)
                StartTakeJob(r.sid, r.src, r.srcpc, r.mh, r.slot, r.name, player != NULL && !r.hs, targeted, r.hs);   // u299 (NB8)
                return;
            }
        }
        // Der Partner laedt einen Stand mit MEINER Welt (z. B. meine Sicherung): eigenen Stand laden.
        int slot = -1;
        CoopSaveMeta here;
        if (ownWorld && RemoteLoadHostWins) {
            // u31: der Client hat seine eigene Kopie schon selbst geladen (in seiner Welt) - der Host laedt seine und schickt keinen
            // zweiten Ladeauftrag (der Client luede sonst noch einmal)
            RemoteLoadHostWins = false;
            SaveSyncLog("Laden %s: der Client ist in einer anderen Welt - kein zweiter Ladeauftrag an ihn", r.sid.c_str());
        }
        if (r.slot >= 1 && CoopReadMeta(CoopSlotDir(r.slot), here) && here.sid == r.sid && CoopMetaMine(here))
            slot = r.slot;
        else {
            const std::string own = CoopOwnCopyDir(r.sid);
            if (own.empty()) {
                ChatLog(string::Combine(CoopTr("Passender Stand %s fehlt hier - nicht geladen!", "Matching save %s is missing here - not loaded!"), string(r.sid.c_str())), zCOLOR(255, 80, 80, 255));
                SaveSyncLog("Laden %s: eigene Welt zu dieser Kennung fehlt", r.sid.c_str());
                CoopTakeError = CoopTr("Der passende Stand ", "The matching save ") + r.sid + CoopTr(" fehlt hier - nicht geladen.", " is missing here - not loaded.");
                CoopTakeErrorMs = CurrentMs;
                if (player)
                    CoopDesyncWarn = true;
                return;
            }
            slot = (r.slot >= 1 && r.slot <= (int)CoopAddr::saveSlotCount) ? r.slot : CoopNextReservedSlot();
            std::string why;
            const int n = CoopSlotReplace(slot, own, nullptr, why);   // v76 (S4)
            if (n <= 0) {
                ChatLog(string::Combine(CoopTr("Stand %s lie" "\xDF" " sich nicht in Slot %i kopieren - nicht geladen!", "Save %s could not be copied to slot %i - not loaded!"), string(r.sid.c_str()), slot), zCOLOR(255, 80, 80, 255));
                SaveSyncLog("Laden %s: eigene Welt nicht in Slot %d (%s)", r.sid.c_str(), slot, why.c_str());
                CoopTakeError = CoopTr("Der Stand ", "The save ") + r.sid + CoopTr(" lie\xDF sich nicht in Slot ", " could not be copied to slot ") + std::to_string(slot) + CoopTr(" kopieren.", ".");
                CoopTakeErrorMs = CurrentMs;
                if (player)
                    CoopDesyncWarn = true;
                return;
            }
            SaveSyncLog("Laden %s: eigene Welt in Slot %d kopiert (%d Dateien, geprueft)", r.sid.c_str(), slot, n);
            WxOverlaySlot(slot, r.sid);   // u39 (P81): getauschte Weltstaende dieser Kennung wieder darueber
        }
        if (RemoteLoadHostWins) {   // v29: Clients sollen die Host-Kopie uebernehmen (eigener Held bleibt)
            RemoteLoadHostWins = false;
            CoopSaveMeta m = r;
            m.src = CoopMe();
            m.srcpc = CoopMyPc();
            m.by = CoopMe();
            m.slot = slot;
            const std::string own = CoopOwnCopyDir(r.sid);
            CoopManifest man;
            m.mh = (!own.empty() && CoopManifestEnsure(own, man)) ? CoopManifestHash(man) : std::string();
            SendMetaReq(SYNC_LOAD_REQ, m);
            SaveSyncLog("Laden %s: Host-Kopie geladen, Partner uebernimmt sie", r.sid.c_str());
        }
        CoopActiveRemoteSid = r.sid;
        CoopDoLoad(slot);
        if (!CoopMenuLoadDeferred)   // v40: siehe TakeJobLoad
            CoopActiveRemoteSid.clear();
    }

    // v76 (S8): Warteschlange - je Bild hoechstens ein Mitspeichern, erst nach dem Archiv des vorigen
    static void HandleRemoteSave() {
        if (RemoteSaveQueue.empty() || PendingArchiveSlot >= 0)
            return;
        if (IsCoopPaused && !ServerThread) {   // in der Pause speichert der Client nicht mit
            RemoteSaveQueue.clear();
            return;
        }
        const CoopSaveMeta& next = RemoteSaveQueue.front();
        // u281 (P360, Test Othello u278 17.11.: "Wieso geht das Speichern nicht, wenn das Inventar offen ist?" - Log Host 2634 s: "Speichern in
        // Slot 11 abgelehnt - der Mitspieler kann gerade nicht mitspeichern (Spieler: Inventar offen)"): wer mitspeichert, schliesst ein offenes
        // eigenes Inventar (keine Truhe der Welt, kein Gespraech) und speichert, sobald es zu ist - wie Gothic vor dem eigenen Speichern
        if (player && player->inventory2.IsOpen() && !player->GetInteractMob() && !IsPlayerTalkingWithAnybody()) {
            player->CloseInventory();
            const std::string wer = CoopPartnerNick.empty() ? next.by : CoopPartnerNick;
            ChatLog(string::Combine(CoopTr("%s speichert - dein Inventar wurde geschlossen.", "%s is saving - your inventory was closed."),
                string(wer.c_str())), zCOLOR(255, 220, 120, 255));
            SaveSyncLog("Mitspeichern %s: eigenes Inventar offen - geschlossen (P360)", next.sid.c_str());
        }
        std::string why;
        if (!CoopCanSaveNow(why)) {
            // v39: nicht mehr nach 60 s aufgeben ("Staende weichen ab") - jede Minute melden und weiter versuchen, bis es klappt
            if (CurrentMs > RemoteSaveSince + 60000) {
                RemoteSaveSince = CurrentMs;
                ChatLog(string::Combine(CoopTr("Mitspeichern wartet (%s) - neuer Versuch, sobald es geht.", "Saving along waits (%s) - retrying when possible."), string(why.c_str())), zCOLOR(255, 200, 80, 255));
                SaveSyncLog("Mitspeichern %s wartet: %s", next.sid.c_str(), why.c_str());
            }
            return;
        }
        RemoteSave = next;
        RemoteSaveQueue.pop_front();
        RemoteSaveSince = CurrentMs;
        CoopBackupForeignSlot(RemoteSave.slot);
        CoopActiveRemoteSid = RemoteSave.sid;
        CoopActiveRemoteKind = RemoteSave.kind;
        CoopActiveRemoteBy = RemoteSave.by;
        CoopActiveRemoteByPc = RemoteSave.bypc;
        CoopActiveRemoteRun = RemoteSave.run;   // v93: Mitspeichern gehoert zum Durchlauf des Ausloesers
        if (!RemoteSave.run.empty())
            CoopRunSet(RemoteSave.run, "Mitspeichern");
        if (RemoteSave.beginn > 0)   // u307 (P472)
            CoopSpielBeginn = RemoteSave.beginn;
        const bool gespeichert = CoopDoSave(RemoteSave.slot, RemoteSave.name.empty() ? "Coop " + RemoteSave.time : RemoteSave.name);
        CoopActiveRemoteSid.clear();
        if (!gespeichert)   // u299 (NB9): die Mod lehnt ab - der Auftrag bleibt der naechste
            RemoteSaveQueue.push_front(RemoteSave);
    }

    // --- v76: Pause, Fortsetzen, Stoerung, Abbruch (Variante b) ------------------------------------------------------------

    // Client: Pause beginnt - nach der gemeinsamen Sicherung (oder ohne, wenn der Host nicht rechtzeitig antwortet). Der Held von
    // jetzt gilt beim Fortsetzen (er uebernimmt dann die aktuelle Host-Welt), was in der Pause geschieht, bleibt beim Client.
    static void PauseActivate(const char* how) {
        PausePending = false;
        if (IsCoopPaused)
            return;
        IsCoopPaused = true;
        rtnMan->RestartRoutines();   // wie beim Umschalten in Plugin.cpp
        RemoteSaveQueue.clear();
        if (player) {
            DivergedHero = CoopHeroCapture();
            DivergedWhy = "Pausenbeginn";
        }
        ChatLog(CoopTr("Weltabgleich angehalten.", "Stop world synchronization."));
        ChatLog(string((std::string(CoopTr("Pause (", "Pause (")) + how + CoopTr("): Speichern und Laden gelten jetzt nur f" "\xFC" "r dich. ", "): saving and loading now only affect you. ") +
            CoopKeyText(CK_JOIN) + CoopTr(" setzt fort.", " resumes.")).c_str()));   // u226 (P268): eingestellte Taste
        SaveSyncLog("Pause beginnt (%s) - eigener Held gemerkt (Stufe %d, %u Gegenstaende)", how, DivergedHero.level, (unsigned)DivergedHero.items.size());
    }

    // Client: Host-Stand uebernehmen (why = "connect" oder "resume") - der Host sichert und schickt einen Ladeauftrag nur an mich
    static void JoinStart(const char* why, bool retry) {
        JoinPending = true;
        JoinWhy = why;
        JoinSince = CurrentMs;
        if (!retry)
            JoinTries = 0;
        json j;
        j["why"] = why;
        SaveSyncSend(j, SYNC_STATE_REQ);
        SaveSyncLog("%s - fordere den Host-Stand an%s%s", !strcmp(why, "resume") ? "Fortsetzen" : "verbunden",
            DivergedHero.valid ? (", eigener Held vom " + DivergedWhy).c_str() : ", eigener Held = aktueller Stand",
            retry ? (" (Versuch " + std::to_string(JoinTries + 1) + ")").c_str() : "");
    }

    // Client: keine Uebernahme (Host gibt nicht vor) - Pause wie bisher beenden, gemerkten Helden verwerfen
    static void JoinEnd(const char* why) {
        const bool resume = JoinPending && JoinWhy == "resume";
        JoinPending = false;
        DivergedHero.valid = false;
        SaveSyncLog("keine Uebernahme: %s", why);
        if (resume && IsCoopPaused) {
            IsCoopPaused = false;
            rtnMan->RestartRoutines();
            ChatLog(CoopTr("Weltabgleich l\xE4" "uft wieder.", "Restoring world synchronization."));
            CoopResyncRequest("Fortsetzen ohne Uebernahme");
            CoopWorldSyncRequestAgain();
        }
    }

    static void HandlePausePending() {
        if (PausePending && CurrentMs > PauseSince + 20000)
            PauseActivate("ohne gemeinsame Sicherung - der Host hat nicht rechtzeitig gespeichert");
    }

    // Client: Uebernahme beim Verbinden/Fortsetzen gescheitert oder zu lange ohne Ladeauftrag - bis zu 3 neue Versuche (S5)
    static void HandleJoin() {
        if (!JoinPending || TakeJob.active || RemoteLoadPending || IsLoadingLevel)
            return;
        const bool failed = CoopTakeErrorMs > JoinSince;
        const bool timeout = CurrentMs > JoinSince + 150000;
        if (!failed && !timeout)
            return;
        if (JoinTries < 3) {
            JoinTries++;
            ChatLog(string::Combine(CoopTr("\xDC" "bernahme des Host-Stands fehlgeschlagen (%s) - neuer Versuch %i von 3.", "Taking over the host's state failed (%s) - retry %i of 3."),
                string(failed ? CoopTakeError.c_str() : CoopTr("keine Antwort", "no answer")), JoinTries), zCOLOR(255, 200, 80, 255));
            JoinStart(JoinWhy.c_str(), true);
            return;
        }
        JoinPending = false;
        if (JoinWhy == "resume")
            ChatLog(string((std::string(CoopTr("Fortsetzen fehlgeschlagen - die Synchronisation bleibt angehalten. ", "Resume failed - synchronization stays paused. ")) +
                CoopKeyText(CK_JOIN) + CoopTr(" versucht es erneut.", " tries again.")).c_str()), zCOLOR(255, 80, 80, 255));
        else {
            CoopDesyncWarn = true;
            ChatLog(CoopTr("Stand des Hosts NICHT " "\xFC" "bernommen - die St" "\xE4" "nde weichen ab! F6 gleicht ab.", "Host's state NOT taken over - states differ! F6 syncs."), zCOLOR(255, 80, 80, 255));
        }
        SaveSyncLog("Uebernahme nach %s endgueltig fehlgeschlagen", JoinWhy == "resume" ? "dem Fortsetzen" : "dem Verbinden");
    }

    // Client: Verbindungsstoerung - 5 s nichts vom Host (auch keine ENet-Pings, die laufen alle 0,5 s auch waehrend Ladebildschirmen)
    static void HandleDisturbance() {
        if (!ClientThread || ServerThread || CoopClientState != 2) {
            Disturbed = false;
            return;
        }
        const LONG silence = CoopNetSilenceMs;
        if (!Disturbed && silence > 5000) {
            Disturbed = true;
            DisturbSince = CurrentMs;
            DisturbHero = player && !IsCoopPaused ? CoopHeroCapture() : CoopHero();
            ChatLog(CoopTr("Verbindung gest" "\xF6" "rt (keine Antwort vom Host) - Speichern und Laden gelten jetzt nur f" "\xFC" "r dich.", "Connection disturbed (no answer from host) - saving and loading now only affect you."), zCOLOR(255, 200, 80, 255));
            SaveSyncLog("Verbindung gestoert: %ld ms ohne Antwort vom Host - Speichern/Laden nur lokal, eigener Held gemerkt", (long)silence);
        }
        else if (Disturbed && silence < 1000) {
            Disturbed = false;
            DisturbHero.valid = false;
            ChatLog(CoopTr("Verbindung wieder da - alles wird neu synchronisiert.", "Connection back - full sync."));
            SaveSyncLog("Verbindung wieder da nach %lld s", (CurrentMs - DisturbSince) / 1000);
            if (!IsCoopPaused) {
                CoopResyncRequest("Verbindungsstoerung vorbei");
                CoopWorldSyncRequestAgain();
            }
        }
    }

    // Client: nach einer gezielten Uebernahme die eigene Kopie dieser Kennung speichern (Host-Welt + eigener Held) - dann gibt es
    // zu jeder Kennung, die der Client uebernommen hat, auch seinen Helden (Liste im Hauptmenue, spaeteres Laden durch den Host)
    static void HandlePostTakeSave() {
        if (PostTakeSid.empty() || IsCoopPaused || PendingHeroApply || PendingArchiveSlot >= 0 || CurrentMs < PostTakeAt)
            return;
        std::string why;
        if (!CoopCanSaveNow(why)) {
            if (CurrentMs > PostTakeAt + 300000) {
                SaveSyncLog("eigene Kopie von %s nicht angelegt (%s)", PostTakeSid.c_str(), why.c_str());
                PostTakeSid.clear();
            }
            return;
        }
        const std::string sid = PostTakeSid;
        PostTakeSid.clear();
        if (!CoopArchiveFind(sid).empty())
            return;   // gibt es schon (v93: auch im Durchlauf-Ordner)
        CoopActiveRemoteSid = sid;
        CoopActiveRemoteKind = "uebernommen";
        CoopActiveRemoteBy = PostTakeBy;
        CoopActiveRemoteByPc = PostTakeByPc;
        CoopActiveRemoteRun = CoopCurrentRun;   // v93: Durchlauf des uebernommenen Stands (aus dem Ladeauftrag)
        if (!CoopDoSave(PostTakeSlot, PostTakeName)) {   // u299 (NB9): die Mod lehnt ab - spaeter erneut
            CoopActiveRemoteSid.clear();
            PostTakeSid = sid;
            return;
        }
        CoopActiveRemoteSid.clear();
        SaveSyncLog("nach der Uebernahme gespeichert: eigene Kopie von %s in Slot %d (Host-Welt, eigener Held)", sid.c_str(), PostTakeSlot);
    }

    // Host: Sicherung fuer die Pause eines Clients bzw. nach einem Verbindungsabbruch - sofort, ohne Vorab-Frage
    static void HandleHostQuickSave(bool& pending, long long until, const char* kind, const std::string& who) {
        if (!ServerThread || !pending || PendingArchiveSlot >= 0)
            return;
        std::string why;
        if (!CoopCanSaveNow(why)) {
            if (CurrentMs > until) {
                pending = false;
                SaveSyncLog("Sicherung (%s, %s) nicht moeglich: %s", kind, who.c_str(), why.c_str());
            }
            return;
        }
        pending = false;
        const int slot = CoopNextReservedSlot();
        CoopBackupForeignSlot(slot);
        CoopSavingKind = kind;
        if (!CoopDoSave(slot, std::string(!strcmp(kind, "pause") ? "Coop Pause " : "Coop Abbruch ") + CoopNowText("time"))) {   // u299 (NB9)
            CoopSavingKind.clear();
            pending = true;
            return;
        }
        CoopSavingKind.clear();
    }

    // Im Bild, solange eine Uebernahme gescheitert ist (S5)
    static void DrawDesyncWarn() {
        if (!CoopDesyncWarn || !player || !screen)
            return;
        auto font = screen->GetFontName();
        auto color = screen->fontColor;
        screen->SetFont(zSTRING("Font_Old_10_White_Hi.TGA"));
        screen->SetFontColor(GFX_RED);
        screen->Print(50, 250, zSTRING(CoopTr("Coop: St" "\xE4" "nde weichen ab - F6 gleicht mit dem Host ab", "Coop: states differ - F6 syncs with the host")));
        screen->SetFont(font);
        screen->SetColor(color);
    }

    // v71: wartende Clients im Hauptmenue erfahren, warum es dauert (Anzeige im COOP-Menue)
    static void CoopNotifyMenuPeersWait(const std::string& why) {
        if (TakePeers.empty())
            return;
        json j;
        j["type"] = SYNC_LOBBY;
        j["id"] = MyselfId.ToChar();
        j["op"] = "wait";
        j["why"] = why;
        CoopTraceCount(TRACE_SENT, SYNC_LOBBY);
        ReadyToSendJsons.enqueue(j);
    }

    // Host: gemeinsame Sicherung, nach der die Clients die Host-Welt uebernehmen
    static void HandleHostSync() {
        if (!ServerThread || !CoopHostSyncPending) {
            if (CoopCheckKind == 2)
                CoopCheckKind = 0;
            return;
        }
        if (PendingArchiveSlot >= 0)
            return;
        std::string why;
        // v76: nur fuer bestimmte Clients (Hauptmenue, Verbinden, Fortsetzen) - ohne Vorab-Frage, die anderen speichern mit, wenn
        // sie koennen; ist der Host beschaeftigt, neuer Versuch nach 5 s (der Wartende soll nicht minutenlang stehen)
        if (CoopHostSyncMenuOnly && CoopCheckKind != 2) {
            if (CurrentMs < CoopHostSyncRetryMs)
                return;
            if (CoopNewGameStartPending(why) || !CoopCanSaveNow(why)) {   // u299 (NB8): das Startgespraech der Mod laeuft noch
                CoopHostSyncRetryMs = CurrentMs + 5000;
                static CoopDiagBudget budget = { 0, 0 };
                if (CoopDiagAllow(budget, 6))
                    SaveSyncLog("Sicherung fuer %u wartende Clients verschoben: Host beschaeftigt (%s) - neuer Versuch in 5 s", (unsigned)TakePeers.size(), why.c_str());
                CoopNotifyMenuPeersWait("Host: " + why);
                return;
            }
            CoopHostSyncPending = false;
            CoopSyncSaveMenuOnly = true;
            CoopHostSyncMenuOnly = false;
            const int slot = CoopNextReservedSlot();
            CoopBackupForeignSlot(slot);
            CoopSavingKind = "abgleich";
            if (!CoopDoSave(slot, "Coop Abgleich " + CoopNowText("time"))) {   // u299 (NB9): die Mod lehnt ab
                CoopSavingKind.clear();
                CoopHostSyncPending = true;
                CoopHostSyncMenuOnly = true;
                CoopSyncSaveMenuOnly = false;
                CoopHostSyncRetryMs = CurrentMs + 5000;
                return;
            }
            CoopSavingKind.clear();
            return;
        }
        if (CoopCheckKind == 2) {   // v39: Antworten der Clients abwarten
            const int r = CoopCheckResult(why);
            if (r == 0)
                return;
            CoopCheckKind = 0;
            if (r < 0 || !CoopCanSaveNow(why)) {   // jemand beschaeftigt (oder der Host inzwischen selbst)
                CoopHostSyncRetryMs = CurrentMs + 60000;
                ChatLog(string::Combine(CoopTr("Synchronisierung verschoben (%s) - neuer Versuch in 1 Minute.", "Sync postponed (%s) - retrying in 1 minute."), string(why.c_str())), zCOLOR(255, 200, 80, 255));
                SaveSyncLog("Abgleich verschoben: %s - neuer Versuch in 1 Minute", why.c_str());
                CoopNotifyMenuPeersWait(why);
                return;
            }
        }
        else {
            if (CurrentMs < CoopHostSyncRetryMs)
                return;
            if (!CoopCanSaveNow(why)) {   // v39: nicht mehr nach 60 s aufgeben - jede Minute neu
                CoopHostSyncRetryMs = CurrentMs + 60000;
                ChatLog(string::Combine(CoopTr("Synchronisierung verschoben: Host besch" "\xE4" "ftigt (%s) - neuer Versuch in 1 Minute.", "Sync postponed: host busy (%s) - retrying in 1 minute."), string(why.c_str())), zCOLOR(255, 200, 80, 255));
                SaveSyncLog("Abgleich verschoben: Host beschaeftigt (%s)", why.c_str());
                CoopNotifyMenuPeersWait("Host: " + why);
                return;
            }
            if (CoopPeerCount > 0) {
                CoopCheckStart(2);
                return;
            }
        }
        CoopHostSyncPending = false;
        CoopSyncSaveMenuOnly = CoopHostSyncMenuOnly;   // v71
        CoopHostSyncMenuOnly = false;
        const int slot = CoopNextReservedSlot();
        CoopBackupForeignSlot(slot);
        CoopSavingKind = "abgleich";
        if (!CoopDoSave(slot, "Coop Abgleich " + CoopNowText("time"))) {   // u299 (NB9): die Mod lehnt ab
            CoopSavingKind.clear();
            CoopHostSyncPending = true;
            CoopHostSyncMenuOnly = CoopSyncSaveMenuOnly;
            CoopSyncSaveMenuOnly = false;
            CoopHostSyncRetryMs = CurrentMs + 5000;
            return;
        }
        CoopSavingKind.clear();
    }

    // v71 (Test v69: "der Client konnte nicht joinen, weil er den Save nicht hatte - ich dachte, wir geben ihm ja sowieso den
    // Save"): ein Client meldet sich aus dem Hauptmenue, waehrend der Host spielt. Bis v70 hiess es nur "Host spielt schon" -
    // er musste trennen, irgendeinen Stand laden und im Spiel neu verbinden. Jetzt legt der Host eine gemeinsame Sicherung an
    // und schickt ihm danach den Ladeauftrag (FinishPendingArchive); der Client holt die Dateien und laedt aus dem Menue mit
    // seinem zuletzt gespeicherten eigenen Helden (wie beim gemeinsamen Laden aus dem Menue, v55).
    void CoopSaveSyncMenuPeerWantsState(const std::string& id) {
        if (!ServerThread || !player || !SaveSyncAktiv())
            return;
        TakePeers.insert(id);
        if (!CoopHostSyncPending) {
            CoopHostSyncPending = true;
            CoopHostSyncSince = CurrentMs;
            CoopHostSyncMenuOnly = true;
        }
        CoopHostSyncRetryMs = 0;   // gleich versuchen (Rueckzug nur, wenn jemand beschaeftigt ist)
        SaveSyncLog("%s meldet sich aus dem Hauptmenue - gemeinsame Sicherung, danach laedt er sie", id.c_str());
        ChatLog(string::Combine(CoopTr("%s verbindet sich aus dem Hauptmen" "\xFC" " - gemeinsame Sicherung, danach l" "\xE4" "dt er den Stand.", "%s connects from the main menu - shared backup, then they load it."), string(id.c_str())));
    }

    // u299 (NB8): gemeinsames neues Spiel in New Balance - das Startgespraech ist fertig, der Host sichert und die wartenden
    // Mitspieler laden diesen Stand und behalten den Helden daraus. Rueckgabe: Zahl der Mitspieler, die den Stand bekommen.
    int CoopSaveSyncStartStand() {
        if (!ServerThread || !player || !SaveSyncAktiv() || CoopPeerCount <= 0)
            return 0;
        std::set<std::string> peers;
        for (auto const& p : SyncNpcs) {
            if (p.second == NULL || !IsCoopPlayer(p.first) || p.first == "HOST")
                continue;
            peers.insert(std::string(p.second->name.ToChar()));   // Kennung des Mitspielers
        }
        if (peers.empty())
            return 0;
        TakePeersStandHero = true;
        for (const std::string& p : peers)
            TakePeers.insert(p);
        if (!CoopHostSyncPending) {
            CoopHostSyncPending = true;
            CoopHostSyncSince = CurrentMs;
            CoopHostSyncMenuOnly = true;
        }
        CoopHostSyncRetryMs = 0;   // gleich versuchen
        SaveSyncLog("Startgespraech fertig - gemeinsame Sicherung, danach laden %u Mitspieler sie mit dem Helden des Hosts", (unsigned)peers.size());
        ChatLog(CoopTr("Der Start ist fertig - gleich beginnt ihr gemeinsam.", "The start is done - you will begin together in a moment."));
        return (int)peers.size();
    }

    // v71: Client-Verbindung beendet (Plugin.cpp, CoopClientEnded) - offene Auftraege dieser Verbindung verwerfen
    // v76: alle Merker leeren (S10); bei Verbindungsabbruch den eigenen Helden merken - vom Beginn der Pause bzw. Stoerung, sonst
    // von jetzt. Beim Wiederverbinden uebernimmt der Client die aktuelle Host-Welt mit diesem Helden (Variante b).
    // v76: Client hat die Verbindung verloren (Plugin.cpp, CoopNetPulse - Zustand 4, nicht beim gewollten Trennen)
    void CoopSaveSyncConnectionLost() {
        if (!player || MyselfId == "_player_" || !CoopRuleSaves() || !CoopRuleTakeOnConnect())
            return;
        if (!(IsCoopPaused && DivergedHero.valid)) {
            DivergedHero = (Disturbed && DisturbHero.valid) ? DisturbHero : CoopHeroCapture();
            DivergedWhy = Disturbed ? "Beginn der Verbindungsstoerung" : "Verbindungsabbruch";
        }
        SaveSyncLog("Verbindung verloren - eigener Held vom %s gemerkt (Stufe %d) - beim Wiederverbinden gilt er", DivergedWhy.c_str(), DivergedHero.level);
    }

    void CoopSaveSyncConnectionEnded() {
        if (TakeJob.active)
            SaveSyncLog("Verbindung beendet - Uebernahme %s abgebrochen", TakeJob.sid.c_str());
        TakeJob.active = false;
        RemoteLoadPending = false;
        RemoteLoadTargeted = false;
        RemoteSaveQueue.clear();
        FilesIn.clear();
        BkQueue.clear();      // u55
        BkOutQueue.clear();
        CoopActiveRemoteSid.clear();
        CoopActiveRemoteKind.clear();
        if (PendingHeroApply && CoopLoadEndMs < PendingHeroSetMs)   // Ladevorgang kam nicht mehr zustande
            PendingHeroApply = false;
        PausePending = false;
        JoinPending = false;
        Disturbed = false;
        DisturbHero.valid = false;
        PostTakeSidNext.clear();
        CoopPcRole.clear();
        // v76: beim naechsten Verbinden wieder den Host-Stand uebernehmen - bis v75 blieb der Merker nach dem ersten Verbinden
        // gesetzt, ein Wiederverbinden im selben Spiel (Shift+F2) holte den Host-Stand nicht mehr
        CoopConnectTakeSent = false;
        CoopFirstActiveMs = 0;
    }

    // v91 CoopSaveSyncPlaceBesideStart: u10 als CoopPlaceBesideStart nach CoopPlace.cpp (Neues Spiel braucht es auch ohne dieses Modul)

    // u10: CoopPlace.cpp - Bewegung erst zuruecksetzen, wenn der eigene Held wiederhergestellt ist
    bool CoopSaveSyncHeroApplyPending() {
        return PendingHeroApply;
    }

    // v76: Neues Spiel - nichts Offenes aus dem Coop gilt dafuer (Plugin: Game_LoadBegin_NewGame)
    void CoopSaveSyncOnNewGame() {
        CoopActiveRemoteSid.clear();
        CoopActiveRemoteKind.clear();
        PendingHeroApply = false;
        PendingHeroLocalOk = false;
        TakeJob.active = false;
        RemoteLoadPending = false;
        RemoteSaveQueue.clear();
        PostTakeSid.clear();
        PostTakeSidNext.clear();
        DivergedHero.valid = false;
        JoinPending = false;
        CoopRunSet(std::string(), "neues Spiel");   // v93: beim gemeinsamen Start setzt CoopNewGame.cpp den neuen Durchlauf
        CoopSpielBeginn = CoopUnixNow();   // u307 (P472)
        SaveSyncLog("Neues Spiel - offene Auftraege und gemerkter Held verworfen");
    }

    // v76: Host gestartet (Plugin.cpp) - der gemerkte Held eines Clients gilt nicht mehr
    void CoopSaveSyncRoleStart(bool host) {
        if (!host)
            return;
        DivergedHero.valid = false;
        JoinPending = false;
        PausePending = false;
        Disturbed = false;
    }

    static void HandleAutoSave() {
        const int autoMin = CoopRuleAutoSaveMinutes();   // v75: aus dem Menue (Abgleich -> Auto-Sicherung)
        if (!ServerThread || CoopPeerCount <= 0 || autoMin <= 0 || !RemoteSaveQueue.empty() || CoopHostSyncPending ||
            HostPauseSavePending || HostAbortSavePending || PendingArchiveSlot >= 0) {
            if (CoopCheckKind == 1)
                CoopCheckKind = 0;
            return;
        }
        std::string why;
        if (CoopCheckKind == 1) {   // v39: Antworten der Clients abwarten
            const int r = CoopCheckResult(why);
            if (r == 0)
                return;
            CoopCheckKind = 0;
            if (r < 0 || !CoopCanSaveNow(why)) {
                CoopNextAutoTryMs = CurrentMs + 60000;
                ChatLog(string::Combine(CoopTr("Gemeinsame Sicherung verschoben (%s) - neuer Versuch in 1 Minute.", "Shared backup postponed (%s) - retrying in 1 minute."), string(why.c_str())), zCOLOR(255, 200, 80, 255));
                SaveSyncLog("Auto-Sicherung verschoben: %s - neuer Versuch in 1 Minute", why.c_str());
                return;
            }
        }
        else {
            if (CurrentMs < CoopLastSaveMs + (long long)autoMin * 60000 || CurrentMs < CoopNextAutoTryMs)
                return;
            if (!CoopCanSaveNow(why)) {   // v39: eine Minute statt 2 s
                CoopNextAutoTryMs = CurrentMs + 60000;
                SaveSyncLog("Auto-Sicherung verschoben: Host beschaeftigt (%s) - neuer Versuch in 1 Minute", why.c_str());
                return;
            }
            if (PeerSaveBusy(why)) {   // u237 (P282): der Mitspieler meldet laufend, ob er kann - in 10 s wieder schauen statt in 1 min
                CoopNextAutoTryMs = CurrentMs + 10000;
                static long long gemeldet = 0;
                if (CurrentMs > gemeldet + 60000) {
                    gemeldet = CurrentMs;
                    SaveSyncLog("Auto-Sicherung wartet - der Mitspieler kann gerade nicht mitspeichern (%s) (P282)", why.c_str());
                }
                return;
            }
            CoopAutoSaveFaelligMs = CurrentMs;   // u105 (Testlauf)
            CoopCheckStart(1);   // erst alle Clients fragen
            return;
        }
        const int slot = CoopNextReservedSlot();
        CoopBackupForeignSlot(slot);
        CoopSavingForAuto = true;
        if (!CoopDoSave(slot, "Coop " + CoopNowText("time"))) {   // u299 (NB9): die Mod lehnt ab
            CoopSavingForAuto = false;
            CoopNextAutoTryMs = CurrentMs + 60000;
            SaveSyncLog("Auto-Sicherung verschoben: %s - neuer Versuch in 1 Minute", "von der Mod abgelehnt");
            return;
        }
        CoopSavingForAuto = false;
        CoopAutoSaveZahl++;
        CoopAutoSaveSlot = slot;
        SaveSyncLog("Auto-Sicherung (alle %d min) in Slot %d - %lld ms nach der Faelligkeit", autoMin, slot, CurrentMs - CoopAutoSaveFaelligMs);
    }

    // u293 (P391): wartendes Menue-Speichern - sobald beide koennen, mit dem eingegebenen Namen in denselben Slot speichern; nach 20 s aufgeben
    static void HandleMenuSaveWait() {
        if (MenuSaveWaitSlot < 0)
            return;
        std::string why, eigen;
        const bool peer = PeerSaveBusy(why, true);
        const bool own = !CoopCanSaveNow(eigen, true);
        if (peer || own) {
            if (CurrentMs - MenuSaveWaitSince > 20000) {
                const std::string grund = peer ? why : eigen;
                ChatLog(string((std::string(CoopTr("Nicht gespeichert - nach 20 Sekunden ging es noch nicht (", "Not saved - still not possible after 20 seconds (")) +
                    grund + ").").c_str()), zCOLOR(255, 200, 80, 255));
                SaveSyncLog("Speichern in Slot %d verworfen - nach 20 s ging es noch nicht (%s) (P391)", MenuSaveWaitSlot, grund.c_str());
                MenuSaveWaitSlot = -1;
            }
            return;
        }
        const int slot = MenuSaveWaitSlot;
        const std::string name = MenuSaveWaitName;
        const long long gewartet = CurrentMs - MenuSaveWaitSince;
        MenuSaveWaitSlot = -1;
        if (player && player->inventory2.IsOpen())
            player->CloseInventory();
        if (!CoopDoSave(slot, name)) {   // Art "manuell": CoopSavingKind und CoopSavingForAuto bleiben leer
            MenuSaveWaitSlot = slot;   // u299 (NB9): die Mod lehnt ab - MenuSaveWaitSince bleibt, nach 20 s gibt die Abfrage auf
            return;
        }
        char zeile[160];
        _snprintf(zeile, sizeof(zeile), CoopTr("Gespeichert (Slot %d).", "Saved (slot %d)."), slot);
        zeile[sizeof(zeile) - 1] = 0;
        ChatLog(string(zeile), zCOLOR(255, 200, 80, 255));
        SaveSyncLog("Speichern in Slot %d nach %lld ms Warten ausgefuehrt (P391)", slot, gewartet);
    }

    // u30: Testsicherung des Coop-Testlaufs (CoopSaveSyncTestSave) - wie jede Sicherung am Ende des Bilds; ist der Held gerade
    // beschaeftigt, im naechsten Bild (der Testlauf fragt bis 20 s nach)
    static void HandleTestSave() {
        if (TestSaveSlot < 0 || PendingArchiveSlot >= 0)
            return;
        std::string why;
        if (!CoopCanSaveNow(why))
            return;
        // u237 (P282): erst speichern, wenn der Mitspieler mitspeichern kann (nicht beim Weltwechsel - der wartet nicht auf ihn); nach
        // 20 s verwerfen (der Aufrufer fragt ohnehin bis 20 s nach und versucht es dann neu)
        if (TestSaveKind == "test" && PeerSaveBusy(why)) {
            if (CurrentMs > TestSaveSetMs + 20000) {
                SaveSyncLog("Coop-Testlauf: Sicherung in Slot %d verworfen - der Mitspieler konnte 20 s nicht mitspeichern (%s) (P282)", TestSaveSlot, why.c_str());
                TestSaveSlot = -1;
                TestSaveAllowCam.clear();   // u247 (P297)
            }
            return;
        }
        const int slot = TestSaveSlot;
        TestSaveSlot = -1;
        CoopBackupForeignSlot(slot);
        CoopSavingKind = TestSaveKind;
        if (!CoopDoSave(slot, TestSaveName + CoopNowText("time"))) {   // u299 (NB9): die Mod lehnt ab
            CoopSavingKind.clear();
            if (CurrentMs <= TestSaveSetMs + 20000)
                TestSaveSlot = slot;
            return;
        }
        CoopSavingKind.clear();
        if (!TestSaveAllowCam.empty()) {   // u247 (P297)
            SaveSyncLog("Coop-Testlauf: Sicherung in Slot %d trotz Kamerafahrt %s (P136-Probe, nur diese Testsicherung - sonst wartet sie, P290)",
                slot, TestSaveAllowCam.c_str());
            TestSaveAllowCam.clear();
        }
        SaveSyncLog("%s: gemeinsame Sicherung in Slot %d - der Partner speichert mit", TestSaveKind == "test" ? "Coop-Testlauf" :
            ("vor dem Betreten von " + EnterJob.world).c_str(), slot);
        TestSaveKind = "test";
        TestSaveName = "Coop-Test ";
    }

    // v25 HandleMoveReset: u10 als CoopMoveResetPulse nach CoopPlace.cpp

    static void HandleHeroApply() {
        if (!PendingHeroApply || !player || IsLoadingLevel)
            return;
        if (CoopLoadEndMs < PendingHeroSetMs) {
            if (GetCurrentMs() > PendingHeroSetMs + 30000) {   // es wurde nie geladen
                PendingHeroApply = false;
                SaveSyncLog("Held nicht wiederhergestellt: kein Ladevorgang nach der Uebernahme");
            }
            return;
        }
        if (GetCurrentMs() < CoopLoadEndMs + 500)
            return;
        PendingHeroApply = false;
        CoopHeroApply(PendingHero);
        ChatLog(string::Combine(CoopTr("Stand von %s " "\xFC" "bernommen - eigener Held wiederhergestellt.", "Took over %s's state - own hero restored."), string(PendingHeroSrc.c_str())));
    }

    static void HandleSyncTriggers() {
        // Beim Verbinden: Client uebernimmt einmal die Host-Welt
        if (!CoopFirstActiveMs)
            CoopFirstActiveMs = CurrentMs;
        // v21: direkt nach dem Verbinden und mit Ansage - im Test v19 lief der Abgleich 5 s spaeter,
        // genau nach einem eigenen Speichern, und sah wie "laedt direkt nach dem Speichern" aus.
        // v75: ob uebernommen wird, gibt der Host vor (Abgleich -> Beim Verbinden; er prueft die Anfrage auch selbst)
        // v76: der Client speichert dabei nicht mehr mit (sein Stand von vor dem Verbinden gehoert nicht zur gemeinsamen Kennung) -
        // er uebernimmt die Host-Sicherung ueber einen Ladeauftrag nur fuer ihn und speichert danach seine eigene Kopie
        if (ClientThread && !ServerThread && CoopRuleTakeOnConnect() && !CoopConnectTakeSent && CurrentMs > CoopFirstActiveMs + 1500) {
            CoopConnectTakeSent = true;
            JoinStart("connect", false);
            ChatLog(DivergedHero.valid ? CoopTr("Verbunden - der Stand des Hosts wird " "\xFC" "bernommen, eigener Held vom Verbindungsabbruch.", "Connected - taking over the host's state, own hero from the disconnect.")
                                       : CoopTr("Verbunden - der Stand des Hosts wird " "\xFC" "bernommen (eigener Held bleibt).", "Connected - taking over the host's state (own hero kept)."));
        }
        // Taste: Client fordert an, Host loest fuer alle aus
        if (!IsPlayerTalkingWithAnybody() && CoopKeyHit(CK_SYNC)) {   // u226 (P264): Taste aus Coop-Tasten (Vorgabe F6)
            if (!ServerThread && (IsCoopPaused || JoinPending || PausePending)) {   // v76
                ChatLog(IsCoopPaused ? string((std::string(CoopTr("Erst die Pause beenden (", "End the pause first (")) + CoopKeyText(CK_JOIN) + ").").c_str())
                    : string(CoopTr("Synchronisierung l" "\xE4" "uft schon - bitte warten.", "Sync already running - please wait.")), zCOLOR(255, 200, 80, 255));
            }
            else if (ServerThread) {
                CoopHostSyncPending = true;
                CoopHostSyncSince = CurrentMs;
                CoopHostSyncMenuOnly = false;   // v71
                ChatLog(CoopTr("Synchronisierung: gemeinsame Sicherung, danach " "\xFC" "bernehmen alle die Host-Welt.", "Sync: shared backup, then everyone takes over the host's world."));
            }
            else {
                json j;
                SaveSyncSend(j, SYNC_STATE_REQ);
                ChatLog(CoopTr("Synchronisierung beim Host angefordert.", "Sync requested from the host."));
            }
        }
    }

    // u237: die Liste der Coop-Sicherungen im Spiel (F9, F8 aelter, zweimal Enter laedt; v17-u226) ist entfernt - Nutzer 09.11.:
    // "das coop sicherungen fenster ist auch schon veraltet, es ist bereits in den Menues intgriert" (Esc > Spielstand waehlen,
    // MENU_COOP_LOAD mit Archiv-Schalter COOP_LIST_LOCAL)

    void CoopSaveSyncInit() {
        CoopSaveSlots.clear();
        if (CoopConfig.contains("coopSaveSlots") && CoopConfig["coopSaveSlots"].is_array()) {
            for (auto const& v : CoopConfig["coopSaveSlots"])
                if (v.is_number() && v.get<int>() >= 1 && v.get<int>() <= (int)CoopAddr::saveSlotCount)
                    CoopSaveSlots.push_back(v.get<int>());
        }
        if (CoopSaveSlots.empty())
            CoopSaveSlots = { 6, 7, 8, 9 };
        if (CoopConfig.contains("coopAutoSaveMinutes") && CoopConfig["coopAutoSaveMinutes"].is_number())
            CoopAutoSaveMinutes = CoopConfig["coopAutoSaveMinutes"].get<int>();
        if (CoopConfig.contains("coopTakeHostStateOnConnect") && CoopConfig["coopTakeHostStateOnConnect"].is_boolean())
            CoopTakeOnConnect = CoopConfig["coopTakeHostStateOnConnect"].get<bool>();
        if (CoopConfig.contains("coopBackupBeforeLoad") && CoopConfig["coopBackupBeforeLoad"].is_boolean())
            CoopBackupBeforeLoad = CoopConfig["coopBackupBeforeLoad"].get<bool>();
    }

    // u307 (P479, Nutzer 29.12.: "die hundert neusten Saves/Logs behalten, von den aelteren soll jeder zweite geloescht werden, maximal 200"): Coop-Archiv und Logs ausduennen
    // (CoopAufraeumen.h). Einmal 60 s nach dem ersten Spielbild, danach nach je 10 neuen Sicherungen. Beim allerersten Mal nur ankuendigen - geloescht wird ab dem naechsten Spielstart
    static CoopAufraeumer& Aufraeumer = *new CoopAufraeumer();   // nie freigeben: beim Beenden darf sein Faden noch laufen

    static int CoopAufraeumZahl(const char* key, int def) {   // 0 = alle behalten, 1-4 wie im Menue, sonst die Zahl selbst
        static const int zahlen[] = { 0, 50, 100, 200, 500 };
        const int i = IniInt(key, def);
        return i <= 0 ? 0 : i < 5 ? zahlen[i] : i < 20 ? 20 : i;
    }

    static void CoopAufraeumPulse() {
        if (CoopWpIsWorld())
            return;
        static long long erstes = 0, letzter = 0;
        static bool lief = false;
        const long long jetzt = GetCurrentMs();
        const bool luecke = letzter != 0 && jetzt > letzter + 5000;   // Hauptmenue oder Laden dazwischen: die Liste gilt nicht mehr
        letzter = jetzt;
        if (!erstes)
            erstes = jetzt;
        const bool laden = IsLoadingLevel || RemoteLoadPending || TakeJob.active;
        const bool frei = !laden && PendingArchiveSlot < 0 && EarlySlot < 0 && MenuSaveWaitSlot < 0 && RemoteSaveQueue.empty() && WxQueue.empty() && BkQueue.empty()
            && BkOutQueue.empty() && FilesIn.empty() && FileOutQueue.empty() && !zCMenu::GetActive();
        char text[320];
        if (Aufraeumer.Laeuft()) {
            if (laden || luecke)
                Aufraeumer.Abbruch();
            else if (Aufraeumer.Bereit() && Aufraeumer.staendeFallen > 0 && !IniInt("coopArchivHinweis", 0)) {
                Aufraeumer.Abbruch();
                IniSetInt("coopArchivHinweis", 1);
                // Gothic schreibt die ini erst beim Beenden. Nach einem Absturz waere der Merker weg, und es wuerde jedes Mal nur angekuendigt
                WritePrivateProfileStringA("GOTHICCOOP", "coopArchivHinweis", "1", (CoopGameRoot() + "\\System\\Gothic.ini").c_str());
                _snprintf(text, sizeof(text), CoopTr("Coop-Archiv: %d Sicherungen. Ab dem n\xE4" "chsten Spielstart bleiben die %d neuesten, von den \xE4lteren wird etwa jede zweite gel\xF6scht. Einstellungen > COOP.",
                    "Coop archive: %d backups. From the next start on the newest %d stay, about every other older one is deleted. Settings > COOP."), Aufraeumer.staende, Aufraeumer.archivMax / 2);
                text[sizeof(text) - 1] = 0;
                ChatLog(text);
            }
            if (Aufraeumer.Takt(frei))
                CoopArchiveIndexValid = false;
            if (Aufraeumer.Fertig()) {
                SaveSyncLog("Aufgeraeumt (P479): %d von %d Staenden und %d von %d Logs geloescht, %lld MB, Stufe %d, %d nicht verschiebbar%s%s", Aufraeumer.staendeWeg, Aufraeumer.staende,
                    Aufraeumer.logsWeg, Aufraeumer.logZahl, Aufraeumer.bytes / 1048576, Aufraeumer.stufe, Aufraeumer.gescheitert, Aufraeumer.fehler.empty() ? "" : ", ", Aufraeumer.fehler.c_str());
                if (Aufraeumer.staendeWeg > 0 && Aufraeumer.bytes >= 500LL * 1048576) {
                    _snprintf(text, sizeof(text), CoopTr("Coop-Archiv aufger\xE4umt: %d alte Sicherungen gel\xF6scht, %.1f GB frei geworden.", "Coop archive cleaned up: %d old backups deleted, %.1f GB freed."),
                        Aufraeumer.staendeWeg, Aufraeumer.bytes / 1073741824.0);
                    text[sizeof(text) - 1] = 0;
                    ChatLog(text);
                }
            }
            return;
        }
        if (!frei || jetzt < erstes + 60000 || (lief && CoopAufraeumNeu < 10))
            return;
        lief = true;
        CoopAufraeumNeu = 0;
        Aufraeumer.saves = CoopSavesDir();
        Aufraeumer.archiv = CoopArchiveRoot();
        Aufraeumer.logs = CoopGameRoot() + "\\CoopLogs\\";
        Aufraeumer.archivMax = CoopAufraeumZahl("coopArchivBehalten", 3);
        Aufraeumer.logMax = CoopAufraeumZahl("coopLogBehalten", IniInt("coopArchivBehalten", 3));
        Aufraeumer.schutz = { CoopLastSavedSid, CoopLastLoadSid, CoopLastRestoredSid, EnterJob.sid, PendingArchiveSid, PostTakeSid, PostTakeSidNext, TakeJob.sid };
        if (Aufraeumer.archivMax > 0 || Aufraeumer.logMax > 0)
            Aufraeumer.Start();
    }

    // Am Ende von Game_Loop: kann einen Ladevorgang ausloesen, danach laeuft in diesem Frame nichts mehr.
    void CoopSaveSyncPulse() {
        HandleHeroApply();   // v76: auch ohne Verbindung zu Ende bringen - der Auftrag kam aus einem Coop-Ladevorgang
        CoopMoveResetPulse();   // u10: CoopPlace.cpp (bis u9 HandleMoveReset)
        CoopAufraeumPulse();   // u307 (P479)
        if (HandleOwnListLoad())   // v91: auch ohne Coop (Liste im Esc-Menue)
            return;
        if (MenuSaveWaitSlot >= 0 && (IsLoadingLevel || !SaveSyncAktiv())) {   // u293 (P391)
            SaveSyncLog("Wartendes Speichern in Slot %d verworfen (%s) (P391)", MenuSaveWaitSlot, IsLoadingLevel ? "Laden" : "keine Verbindung");
            ChatLog(string(CoopTr("Nicht gespeichert.", "Not saved.")), zCOLOR(255, 200, 80, 255));
            MenuSaveWaitSlot = -1;
        }
        if (!SaveSyncAktiv() || IsLoadingLevel)
            return;
        CoopModSpeicherPuls();   // u299 (NB19)
        SaveStatePulse();   // u237 (P282): eigene Speicherbereitschaft an die Mitspieler
        CoopPumpFileOut();
        FinishPendingArchive();
        WxPulse();   // u39 (P81): Weltstand des Partners zu einer gemeinsamen Sicherung holen
        BkPulse();   // u55: Sicherung beim Partner
        HandleDisturbance();
        HandlePausePending();
        if (RemoteLoadPending) {
            // v80: eigene Welt wird sofort geladen - bei offenem Menue warten; fremde Welt startet nur die Uebernahme
            // (Dateien kommen auch bei offenem Menue, geladen wird in TakeJobPulse)
            // u155 (P160): ein fremder Stand, zu dem ich meine eigene Kopie in meiner Welt lade (u31, P71), wartet in HandleRemoteLoad
            if (!RemoteLoad.sid.empty() && CoopMetaMine(RemoteLoad) && CoopLoadBlockedByMenu("Ladeauftrag"))
                return;
            HandleRemoteLoad();
            return;
        }
        if (TakeJobPulse())
            return;
        if (HandleHostAsk())     // v90: Ladewunsch eines Clients (Host laedt seine Kopie)
            return;
        if (HandleClientAsk())   // v90: eigener Ladewunsch - Host hat keine Kopie bzw. keine Antwort
            return;
        HandleJoin();
        HandlePostTakeSave();
        HandleRemoteSave();
        HandleHostQuickSave(HostPauseSavePending, HostPauseSaveUntil, "pause", HostPauseSaveFor);
        HandleHostQuickSave(HostAbortSavePending, HostAbortSaveUntil, "abbruch", HostAbortSaveFor);
        HandleHostSync();
        HandleAutoSave();
        HandleTestSave();   // u30
        HandleMenuSaveWait();   // u293 (P391)
        HandleSyncTriggers();
        DrawDesyncWarn();
    }

    // v76: Shift+F2 beim verbundenen Client (Plugin.cpp, CoopKeyClient). Nutzer: "sobald Stop world synchronization gemacht wird,
    // speichert der Host direkt". Pause: erst die gemeinsame Sicherung, dann pausieren. Fortsetzen: Host-Stand uebernehmen, eigener
    // Held vom Pausenbeginn (Variante b). Rueckgabe true = hier erledigt; false = wie bisher umschalten (Spielstaende getrennt,
    // Fortsetzen ohne Uebernahme).
    bool CoopSaveSyncPauseKey() {
        if (!ClientThread || ServerThread || !SaveSyncAktiv() || !player)
            return false;
        if (PausePending) {
            ChatLog(CoopTr("Pause: warte noch auf die gemeinsame Sicherung ...", "Pause: waiting for the shared backup ..."));
            return true;
        }
        if (JoinPending || TakeJob.active || RemoteLoadPending || IsLoadingLevel) {
            ChatLog(IsCoopPaused ? CoopTr("Fortsetzen l" "\xE4" "uft schon - bitte warten.", "Resume already running - please wait.") : CoopTr("Synchronisierung l" "\xE4" "uft - Pause erst danach.", "Sync running - pause afterwards."), zCOLOR(255, 200, 80, 255));
            return true;
        }
        if (!IsCoopPaused) {
            PausePending = true;
            PauseSince = CurrentMs;
            json j;
            j["why"] = "pause";
            SaveSyncSend(j, SYNC_STATE_REQ);
            ChatLog(CoopTr("Pause: gemeinsame Sicherung, danach wird die Synchronisation angehalten.", "Pause: shared backup, then synchronization is paused."));
            SaveSyncLog("Pause gewuenscht - der Host legt eine gemeinsame Sicherung an");
            return true;
        }
        if (!CoopRuleTakeOnConnect()) {   // Einstellung des Hosts "eigenen Stand behalten": wie bisher fortsetzen
            DivergedHero.valid = false;
            return false;
        }
        JoinStart("resume", false);
        ChatLog(CoopTr("Fortsetzen: der Stand des Hosts wird " "\xFC" "bernommen, eigener Held wie bei Pausenbeginn.", "Resume: taking over the host's state, own hero as at pause start."));
        return true;
    }

    // v76: PC-Kennung fuer das Hauptmenue (hello) und Zuordnung PC -> Rolle aus dem hello des Partners
    std::string CoopSaveSyncPcId() {
        return CoopMyPc();
    }

    void CoopSaveSyncNotePc(const std::string& pc, const std::string& role) {
        CoopNotePc(pc, role);
    }

    // --- v40: Mehrspieler im Hauptmenue (CoopMenuLobby.cpp) ----------------------------------------------------------------

    void CoopSaveSyncSetMenu(bool on) {
        if (CoopSaveSyncInMenu != on)
            SaveSyncLog(on ? "Wartephase im Hauptmenue - Ladeauftrag und Dateien schon ohne Spielsitzung" : "Wartephase beendet");
        CoopSaveSyncInMenu = on;
    }

    // Im Hauptmenue: nur der Ladeauftrag des Hosts (Uebernahme, Dateien holen) - der Rest braucht eine Welt.
    void CoopSaveSyncMenuPulse() {
        if (!SaveSyncAktiv())
            return;
        CoopPumpFileOut();
        BkPulse();   // u55: eigene Kopie fuer eine Uebernahme aus dem Hauptmenue zurueckholen
        if (RemoteLoadPending) {
            HandleRemoteLoad();
            return;
        }
        TakeJobPulse();
    }

    // Nach dem gemeinsamen Laden aus dem Menue haben beide denselben Stand: kein "Stand des Hosts uebernehmen" beim Verbinden.
    void CoopSaveSyncSkipConnectTake() {
        CoopConnectTakeSent = true;
        SaveSyncLog("gemeinsam aus dem Hauptmenue geladen - keine Uebernahme des Host-Stands nach dem Verbinden");
    }

    // Host beendet: ENet trennt alle Peers ohne DISCONNECT-Ereignis an den Hauptfaden (im Menue auch mit Mitspieler moeglich).
    void CoopSaveSyncPeersReset() {
        CoopPeerCount = 0;
    }

    std::string CoopSaveSyncSlotSid(int slot) {
        CoopSaveMeta m;
        return CoopReadMeta(CoopSlotDir(slot), m) ? m.sid : std::string();
    }

    // u105 (Testlauf P127): letzte Sicherung vor ms - die Auto-Sicherung vergleicht ab dem naechsten Bild mit ihrem Intervall
    void CoopSaveSyncTestAutoAgo(int ms) {
        CoopLastSaveMs = CurrentMs - ms;
        CoopNextAutoTryMs = 0;
    }

    // Auto-Sicherungen bisher, Slot der letzten, wann sie faellig wurde (CurrentMs); frei: keine Sicherung bzw. Uebernahme offen
    void CoopSaveSyncTestAutoInfo(int& zahl, int& slot, long long& faelligMs, bool& frei) {
        zahl = CoopAutoSaveZahl;
        slot = CoopAutoSaveSlot;
        faelligMs = CoopAutoSaveFaelligMs;
        frei = PendingArchiveSlot < 0 && RemoteSaveQueue.empty() && !CoopHostSyncPending && !TakeJob.active && CoopCheckKind == 0;
    }

    // u39 (Coop-Testlauf, Weltstand-Tausch): CRC32 und Groesse der Weltdatei einer Welt (NEWWORLD.SAV) in einem Slot bzw. (slot < 0)
    // in Saves\current; false = Datei fehlt
    bool CoopSaveSyncWorldFileCrc(int slot, const std::string& world, unsigned& crc, long long& size) {
        crc = 0;
        size = 0;
        const std::vector<std::string> f = CoopWorldSaveFiles(world);
        if (f.empty())
            return false;
        const std::string dir = slot >= 1 ? CoopSlotDir(slot) : CoopSavesDir() + "current\\";
        return CoopFileExists(dir + f[0]) && CoopFileCrc(dir + f[0], size, crc);
    }

    // u39: offene bzw. laufende Weltstand-Abholungen
    int CoopSaveSyncWxPending() {
        return (int)WxQueue.size();
    }

    // u57 (Dauertest: Testinstanz tot ohne eigene Test-Sicherung): neuester Slot mit einer gemeinsamen Sicherung (Coop-Kennung), -1 = keiner
    int CoopSaveSyncNewestSlot() {
        int best = -1;
        long long bestT = 0;
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {
            CoopSaveMeta m;
            if (!CoopReadMeta(CoopSlotDir(s), m) || m.sid.empty())
                continue;
            const long long t = CoopFileUnixTime(CoopSlotDir(s) + "SAVEINFO.SAV");
            if (t > bestT) {
                bestT = t;
                best = s;
            }
        }
        return best;
    }

    // u55 (Coop-Testlauf, Sicherung beim Partner): eigene PC-Kennung; liegt hier der Stand dieses PCs zu der Kennung?
    std::string CoopSaveSyncMyPc() {
        return CoopMyPc();
    }

    bool CoopSaveSyncHasBackupOf(const std::string& sid, const std::string& pc) {
        return !sid.empty() && !pc.empty() && !CoopArchiveFind(sid + "__von_" + pc).empty();
    }

    std::string CoopSaveSyncLastRestoredSid() {
        return CoopLastRestoredSid;
    }

    // u55 (Coop-Testlauf): verlorene Saves nachstellen - nur am Client (Testordner), nur die eben gespeicherte Testsicherung. Der
    // Archivordner wird beiseitegelegt (CoopSetAside, Daten bleiben), im Slot COOPSYNC.TXT umbenannt (der Slot zaehlt dann nicht mehr
    // als eigene Kopie; die Uebernahme ersetzt ihn und archiviert ihn vorher). Rueckgabe: eigene Kopie jetzt weg.
    bool CoopSaveSyncTestHideOwnCopy(const std::string& sid, std::string& what) {
        if (sid.empty() || !ClientThread || ServerThread) {
            what = "nur am Client";
            return false;
        }
        for (int k = 0; k < 4; k++) {
            const std::string d = CoopOwnCopyDir(sid);
            if (d.empty())
                break;
            bool slot = false;
            for (int s = 1; s <= (int)CoopAddr::saveSlotCount && !slot; s++)
                slot = _stricmp(CoopSlotDir(s).c_str(), d.c_str()) == 0;
            if (slot)
                MoveFileExA((d + "COOPSYNC.TXT").c_str(), (d + "COOPSYNC.TXT.testversteckt").c_str(), MOVEFILE_REPLACE_EXISTING);
            else
                CoopSetAside(d, "testversteckt");
            CoopArchiveIndexValid = false;
            what += (what.empty() ? "" : ", ") + std::string(slot ? "Slot " : "Archiv ") + d;
        }
        if (!what.empty())
            SaveSyncLog("Testlauf: eigene Kopie %s beiseitegelegt (%s) - die Uebernahme muss sie vom Partner zurueckholen", sid.c_str(), what.c_str());
        return CoopOwnCopyDir(sid).empty();
    }

    // u30 (Coop-Testlauf, Bereich "Speichern und Laden"): gemeinsame Sicherung in den naechsten reservierten Slot (coopSaveSlots,
    // wie die Auto-Sicherung - ein fremder Stand darin wird vorher archiviert), gespeichert am Ende des Bilds (HandleTestSave). Der
    // Partner speichert mit, sobald er kann (SAVE_REQ). Rueckgabe Slot, -1 = jetzt nicht (why).
    bool CoopSaveSyncBeschaeftigt() {   // u299 (NB20): laeuft gerade eine Sicherung bzw. Uebernahme? Auch fuer den Weltwechsel (CoopWorlds.cpp)
        return PendingArchiveSlot >= 0 || !RemoteSaveQueue.empty() || CoopHostSyncPending || TakeJob.active;
    }

    static int TestSaveReserve(std::string& why, bool peer) {
        if (!SaveSyncAktiv() || CoopSyncSuspended()) {
            why = "kein gemeinsamer Abgleich (Pause oder Verbindung gestoert)";
            return -1;
        }
        if (!CoopRuleSaves()) {
            why = "Spielstaende getrennt (Einstellungen > COOP > Abgleich)";
            return -1;
        }
        if (CoopSaveSyncBeschaeftigt()) {
            why = "eine Sicherung bzw. Uebernahme laeuft gerade";
            return -1;
        }
        if (!CoopCanSaveNow(why))
            return -1;
        std::string busy;
        if (peer && PeerSaveBusy(busy)) {   // u237 (P282): beide speichern gleichzeitig - nur, wenn der Mitspieler gerade kann
            why = "der Mitspieler kann gerade nicht mitspeichern (" + busy + ")";
            return -1;
        }
        TestSaveSlot = CoopNextReservedSlot();
        TestSaveSetMs = CurrentMs;
        return TestSaveSlot;
    }

    int CoopSaveSyncTestSave(std::string& why) {
        return TestSaveReserve(why, true);
    }

    void CoopSaveSyncTestAllowCam(const std::string& cam) {   // u247 (P297)
        TestSaveAllowCam = cam;
    }

    bool CoopSaveSyncSceneBlocks(std::string& why) {   // u247 (P297): Coop-Testlauf - wuerde eine Sicherung jetzt warten (P290)?
        return CoopSzeneSperrt(why);
    }

    // u47 (P88): gemeinsame Sicherung vor dem Betreten einer Welt (wie die Testsicherung, Art "weltwechsel", Name "Coop-Weltwechsel").
    // Danach holt der Weltstand-Tausch (P81) die Datei dieser Welt von "from": ist er dort, ohnehin (seine Welt beim Speichern), war er
    // zuletzt dort, als zweite Abholung (SAVE_ACK). Rueckgabe Slot, -1 = jetzt nicht (why).
    int CoopSaveSyncEnterSave(const std::string& world, const std::string& from, std::string& why) {
        if (EnterJob.on) {
            why = "laeuft schon";
            return -1;
        }
        const int slot = TestSaveReserve(why, false);   // u237 (P282): der Weltwechsel wartet nicht auf den Mitspieler
        if (slot < 0)
            return -1;
        TestSaveKind = "weltwechsel";
        TestSaveName = "Coop-Weltwechsel ";
        EnterJob = CoopEnterJob();
        EnterJob.on = true;
        EnterJob.world = world;
        EnterJob.from = from;
        EnterJob.slot = slot;
        EnterJob.since = CurrentMs;
        return slot;
    }

    // u47: 1 = fertig (Weltdatei geholt bzw. nichts zu holen), 0 = laeuft (note), -1 = gescheitert/Zeit um (note)
    int CoopSaveSyncEnterState(std::string& note) {
        if (!EnterJob.on) {
            note = EnterJob.sid.empty() ? "Sicherung nicht archiviert" : "fertig";
            return EnterJob.sid.empty() ? -1 : 1;
        }
        const long long age = CurrentMs - EnterJob.since;
        if (EnterJob.sid.empty()) {
            note = CoopTr("speichere", "saving");
            if (age > 30000) {
                EnterJob.on = false;
                note = "eigene Sicherung nach 30 s nicht fertig";
                return -1;
            }
            return 0;
        }
        if (!EnterJob.acked) {
            note = CoopTr("Mitspieler speichert mit", "partner is saving along");
            if (age > 60000) {
                EnterJob.on = false;
                note = "Mitspieler hat nach 60 s nicht mitgespeichert";
                return -1;
            }
            return 0;
        }
        for (auto const& q : WxQueue)
            if (q.sid == EnterJob.sid) {
                note = CoopTr("hole die Weltdatei", "fetching the world file");
                if (age > 120000) {
                    EnterJob.on = false;
                    note = "Weltdatei nach 120 s nicht da";
                    return -1;
                }
                return 0;
            }
        EnterJob.on = false;
        note = EnterJob.ackOk ? "fertig" : "Mitspieler konnte nicht mitspeichern";
        return EnterJob.ackOk ? 1 : -1;
    }

    // u30: Testlauf - diesen Slot gemeinsam laden. Host wie aus der Liste im Esc-Menue (am Ende des Bilds, nach Menues/Dialog),
    // Client als Ladewunsch an den Host (der Host laedt seine Kopie, der Client uebernimmt sie mit seinem Helden).
    bool CoopSaveSyncTestLoad(int slot, std::string& why) {
        if (ServerThread) {
            CoopSaveSyncLoadSoon(slot);
            return true;
        }
        if (CoopSaveSyncAskLoad(slot))
            return true;
        why = "Ladewunsch nicht moeglich (Verbindung, Pause oder Slot ohne Coop-Kennung)";
        return false;
    }

    std::string CoopSaveSyncLastLoadSid() {
        return CoopLastLoadSid;
    }

    // u155 (P160): Testlauf - der naechste Ladevorgang wartet nicht auf den Dialog; Zahl der Ladevorgaenge, die darauf gewartet haben
    void CoopSaveSyncTestLoadInDialog() {
        CoopLoadDialogNoWait = true;
    }

    int CoopSaveSyncDialogWaits() {
        return CoopLoadDialogWaits;
    }

    // u159 (P165): Testlauf - Slot, in dem eine Uebernahme die Welt des Partners zu dieser Kennung hinterlassen hat; -1 = keiner
    int CoopSaveSyncTestTakeSlot(const std::string& sid) {
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount && !sid.empty(); s++) {
            CoopSaveMeta m;
            if (CoopReadMeta(CoopSlotDir(s), m) && m.sid == sid && m.kind == "uebernommen" && !m.src.empty() && !CoopMetaMine(m))
                return s;
        }
        return -1;
    }

    // u159 (P165): Testlauf - die COOPHERO.TXT dieses Slots bekommt eine Marke (EP + mark), dann laedt der Slot nur hier (der Partner
    // nicht). expWant = EP mit Marke - die muss danach der eigene Held haben.
    bool CoopSaveSyncTestOwnLoad(int slot, int mark, int& expWant, std::string& why) {
        if (!player || IsLoadingLevel || TakeJob.active || RemoteLoadPending || OwnListLoadSlot >= 0) {
            why = "Laden oder Uebernahme laeuft";
            return false;
        }
        CoopHero h;
        if (slot < 1 || !CoopHeroRead(CoopSlotDir(slot), h)) {
            why = "keine COOPHERO.TXT im Slot";
            return false;
        }
        h.exp += mark;
        CoopHeroWrite(CoopSlotDir(slot), h);
        expWant = (int)h.exp;
        TestLoadAlone = true;
        CoopSaveSyncLoadSoon(slot);
        return true;
    }

    // u159: Marke zurueck; ein nicht begonnener Ladevorgang verfaellt
    void CoopSaveSyncTestOwnLoadEnd(int slot, int mark) {
        TestLoadAlone = false;
        if (OwnListLoadSlot == slot)
            OwnListLoadSlot = -1;
        CoopHero h;
        if (slot >= 1 && CoopHeroRead(CoopSlotDir(slot), h)) {
            h.exp -= mark;
            CoopHeroWrite(CoopSlotDir(slot), h);
        }
    }

    // v55: Kennung, Name und Zeit eines Slots (Spielstand-Liste im COOP-Menue). Zeit als "TT.MM.JJJJ hh:mm".
    bool CoopSaveSyncSlotInfo(int slot, std::string& sid, std::string& name, std::string& time) {
        CoopSaveMeta m;
        if (!CoopReadMeta(CoopSlotDir(slot), m))
            return false;
        sid = m.sid;
        name = m.name;
        time = m.time;
        return true;
    }

    // Gemeinsamer Stand fuer diesen PC: eigene Kopie der Kennung mit eigenem Helden (COOPHERO.TXT).
    bool CoopSaveSyncHasOwnHero(const std::string& sid) {
        const std::string own = CoopOwnCopyDir(sid);
        return !own.empty() && CoopFileExists(own + "COOPHERO.TXT");
    }

    // --- v93: Liste "Spielstand waehlen" aus dem Coop-Archiv (CoopMenuLobby.cpp) ------------------------------------------------

    std::string CoopSaveSyncCurrentRun() {
        return CoopCurrentRun;
    }

    void CoopSaveSyncSetRun(const std::string& run, const char* why) {
        CoopRunSet(run, why);
    }

    // Host beim gemeinsamen neuen Spiel: neuer Durchlauf "JJJJ-MM-TT_hh-mm-ss_<ich>_<Mitspieler>"
    std::string CoopSaveSyncNewRun(const std::string& partnerName) {
        if (!partnerName.empty())
            CoopPartnerNick = partnerName;
        return CoopRunNew(MyNickname.ToChar(), CoopPartnerNick.empty() ? std::string("Mitspieler") : CoopPartnerNick);
    }

    void CoopSaveSyncNotePartnerNick(const std::string& nick) {
        if (!nick.empty())
            CoopPartnerNick = nick;
    }

    // Durchlaeufe, die dieser PC kennt (Archiv-Ordner, Staende in Slots) - der Partner zeigt damit "lokale Staende" nur aus
    // gemeinsamen Durchlaeufen
    void CoopSaveSyncKnownRuns(std::set<std::string>& out) {
        out.clear();
        CoopArchiveScan();
        for (auto const& d : CoopArchiveRunDirs) {
            std::string n = d.substr(0, d.size() - 1);
            n = n.substr(n.find_last_of('\\') + 1);
            out.insert(n);
        }
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {   // u15: G1 15, G2 20 Slots
            const std::string r = CoopSlotRun(s);
            if (!r.empty())
                out.insert(r);
        }
        if (!CoopCurrentRun.empty())
            out.insert(CoopCurrentRun);
    }

    static bool CoopListTechnical(const CoopSaveMeta& m) {
        return !m.sid.compare(0, 14, "vorUebernahme_") || !m.sid.compare(0, 7, "vorher_") || !m.sid.compare(0, 5, "rest_") ||
            m.kind == "sicherung" || m.kind == "vorher";
    }

    // Sortierschluessel: Speicherzeit (Unix), sonst aus "TT.MM.JJJJ hh:mm"
    static std::string CoopListKey(long long stime, const std::string& time) {
        long long t = stime;
        if (t <= 0 && time.size() >= 16) {
            struct tm tmv = {};
            tmv.tm_mday = atoi(time.substr(0, 2).c_str());
            tmv.tm_mon = atoi(time.substr(3, 2).c_str()) - 1;
            tmv.tm_year = atoi(time.substr(6, 4).c_str()) - 1900;
            tmv.tm_hour = atoi(time.substr(11, 2).c_str());
            tmv.tm_min = atoi(time.substr(14, 2).c_str());
            tmv.tm_isdst = -1;
            t = (long long)mktime(&tmv);
        }
        char b[32];
        _snprintf(b, sizeof(b), "%015lld", t > 0 ? t : 0);
        b[sizeof(b) - 1] = 0;
        return b;
    }

    // Eigene Staende, je Kennung einmal, neueste zuerst: gemeinsame Staende (eigene Kopie in einem Slot oder im Archiv, Hauptordner
    // und Durchlauf-Ordner) und lokale Staende eines Durchlaufs (Slots mit COOPRUN.TXT, ohne Kennung). Technische Sicherungen nicht.
    void CoopSaveSyncListJoint(std::vector<CoopListEntry>& out) {
        out.clear();
        std::set<std::string> seen;
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {   // u15: G1 15, G2 20 Slots
            const std::string d = CoopSlotDir(s);
            if (!CoopFileExists(d + "SAVEINFO.SAV"))
                continue;
            CoopSaveMeta m;
            if (CoopReadMeta(d, m)) {
                if (!CoopMetaMine(m) || CoopListTechnical(m) || seen.count(m.sid))
                    continue;
                seen.insert(m.sid);
                CoopListEntry e;
                e.sid = m.sid;
                e.run = m.run;
                e.name = m.name;
                e.time = m.time;
                e.kind = m.kind;
                e.dir = d;
                e.slot = s;
                e.key = CoopListKey(m.stime, m.time);
                out.push_back(e);
                continue;
            }
            bool local = false;
            const std::string run = CoopSlotRun(s, &local);
            if (!local)
                continue;
            CoopListEntry e;   // lokaler Stand eines Durchlaufs (eigene Gothic-Speicherung ohne Kennung)
            e.run = run;
            e.name = CoopSlotName(s);
            e.kind = "lokal";
            e.dir = d;
            e.slot = s;
            std::vector<std::uint8_t> raw;
            long long st = 0;
            if (CoopReadWholeFile(d + "COOPRUN.TXT", raw) && !raw.empty()) {
                const std::string t((const char*)&raw[0], raw.size());
                const size_t p = t.find("stime="), q = t.find("time=");
                if (p != std::string::npos)
                    st = _atoi64(t.c_str() + p + 6);
                if (q != std::string::npos && (p == std::string::npos || q < p))
                    e.time = t.substr(q + 5, t.find_first_of("\r\n", q) - q - 5);
            }
            e.key = CoopListKey(st > 0 ? st : CoopFileUnixTime(d + "SAVEINFO.SAV"), e.time);
            out.push_back(e);
        }
        CoopArchiveScan();
        for (auto const& a : CoopArchiveIndex) {
            if (a.first.find("__VON_") != std::string::npos || a.first.find(".PART") != std::string::npos)
                continue;
            CoopSaveMeta m;
            if (!CoopReadMeta(a.second, m) || CoopUpperName(m.sid) != a.first || CoopListTechnical(m) || seen.count(m.sid))
                continue;
            seen.insert(m.sid);
            CoopListEntry e;
            e.sid = m.sid;
            e.run = m.run;
            e.name = m.name;
            e.time = m.time;
            e.kind = m.kind;
            e.dir = a.second;
            e.key = CoopListKey(m.stime, m.time);
            out.push_back(e);
        }
        std::sort(out.begin(), out.end(), [](const CoopListEntry& x, const CoopListEntry& y) { return x.key > y.key; });
    }

    // u282 (P364): alle Coop-Spieler besiegt - der Host laedt den neuesten gemeinsamen Stand dieses Durchlaufs (ohne Treffer im Durchlauf den
    // neuesten ueberhaupt) wie aus der Liste im Esc-Menue (CoopSaveSyncLoadSoon); der Mitspieler laedt mit. was = Name des Stands bzw. Grund
    bool CoopSaveSyncLoadNewestJoint(std::string& was) {
        std::vector<CoopListEntry> own;
        CoopSaveSyncListJoint(own);
        const CoopListEntry* best = NULL;
        for (auto const& e : own)
            if (!e.sid.empty() && (CoopCurrentRun.empty() || e.run == CoopCurrentRun)) {
                best = &e;
                break;
            }
        if (!best)
            for (auto const& e : own)
                if (!e.sid.empty()) {
                    best = &e;
                    break;
                }
        if (!best) {
            was = CoopTr("kein gemeinsamer Stand", "no shared save");
            return false;
        }
        std::string why;
        const int slot = CoopSaveSyncPrepareSlot(best->sid, why);
        if (slot < 1) {
            was = why;
            return false;
        }
        was = best->name.empty() ? best->sid : best->name;
        CoopSaveSyncLoadSoon(slot);
        return true;
    }

    // u280 (P357, Test Othello u273 16.11.: "Wenn der Mitspieler den Save eines Standes hat, der auch den kompletten Fortschritt unseres
    // NPCs beinhaltet samt Ausruestung und Inventar, dann soll dieser uns auch angezeigt werden ... Das soll natuerlich auch in die andere
    // Richtung gelten"): Staende, deren Kopie des PCs pc hier als Sicherung beim Partner liegt (<Kennung>__von_<pc> mit Held, u55),
    // neueste zuerst. Fehlt ihm die eigene Kopie, zeigt er sie als Zeile "beim Partner" (CoopMenuLobby.cpp, LobbyAnswerSlots)
    void CoopSaveSyncBackupsOf(const std::string& pc, std::vector<CoopListEntry>& out) {
        out.clear();
        if (pc.empty())
            return;
        CoopArchiveScan();
        const std::string suf = CoopUpperName("__von_" + pc);
        for (auto const& a : CoopArchiveIndex) {
            const std::string& k = a.first;
            if (k.size() <= suf.size() || k.compare(k.size() - suf.size(), suf.size(), suf) != 0)
                continue;
            CoopSaveMeta m;
            if (!CoopReadMeta(a.second, m) || m.sid.empty() || CoopUpperName(m.sid) + suf != k || CoopListTechnical(m) ||
                !CoopFileExists(a.second + "COOPHERO.TXT"))
                continue;
            CoopListEntry e;
            e.sid = m.sid;
            e.run = m.run;
            e.name = m.name;
            e.time = m.time;
            e.kind = "bk";
            e.key = CoopListKey(m.stime, m.time);
            out.push_back(e);
        }
        std::sort(out.begin(), out.end(), [](const CoopListEntry& x, const CoopListEntry& y) { return x.key > y.key; });
    }

    // u280 (P357): Zeile "beim Partner" gewaehlt - meine eigene Kopie aus der Sicherung beim Partner zurueckholen (wie beim Laden ohne
    // eigene Kopie, u55: BkPulse; im Hauptmenue beim Host CoopSaveSyncMenuHostPulse). Danach ist es wieder ein eigener gemeinsamer Stand.
    // false = nicht noetig bzw. nicht moeglich (why)
    bool CoopSaveSyncFetchBackup(const CoopListEntry& e, std::string& why) {
        if (e.sid.empty() || e.pc.empty()) {
            why = CoopTr("ohne Kennung", "no id");
            return false;
        }
        if (!SaveSyncAktiv()) {
            why = CoopTr("nicht verbunden", "not connected");
            return false;
        }
        if (!CoopOwnCopyDir(e.sid).empty()) {
            why = CoopTr("eigene Kopie ist schon da", "own copy is already here");
            return false;
        }
        if (BkPendingBack(e.sid)) {
            why = CoopTr("wird schon geholt", "already being fetched");
            return false;
        }
        BkEnqueue(e.sid, e.from, e.pc, e.run, true, "aus der Liste (Zeile beim Partner, P357)");
        if (!BkPendingBack(e.sid)) {
            why = CoopTr("Partner unbekannt", "partner unknown");
            return false;
        }
        return true;
    }

    // u280 (P357): laeuft das Zurueckholen dieser Kennung noch (CoopMenuLobby.cpp, LobbyBackupPulse)?
    bool CoopSaveSyncFetchingBackup(const std::string& sid) {
        return BkPendingBack(sid);
    }

    // u280 (P357): Host im Hauptmenue - Dateien senden und Sicherung beim Partner (Zurueckholen aus der Liste). Bis u279 lief beides im
    // Hauptmenue nur beim Client (CoopSaveSyncMenuPulse); Ladeauftrag und Uebernahme bleiben dort
    void CoopSaveSyncMenuHostPulse() {
        if (!ServerThread || !SaveSyncAktiv())
            return;
        CoopPumpFileOut();
        BkPulse();
    }

    // Stand einer Kennung ladebereit machen: liegt die eigene Kopie in einem Slot, dieser; sonst aus dem Archiv in den naechsten
    // Coop-Slot (CoopNextReservedSlot, sicher ersetzt wie F9-Liste und Ladewunsch). -1 = nicht moeglich (why).
    int CoopSaveSyncPrepareSlot(const std::string& sid, std::string& why) {
        if (sid.empty()) {
            why = CoopTr("ohne Kennung", "no id");
            return -1;
        }
        for (int s = 1; s <= (int)CoopAddr::saveSlotCount; s++) {   // u15: G1 15, G2 20 Slots
            CoopSaveMeta sm;
            if (CoopReadMeta(CoopSlotDir(s), sm) && sm.sid == sid && CoopMetaMine(sm))
                return s;
        }
        const std::string own = CoopOwnCopyDir(sid);
        if (own.empty()) {
            why = CoopTr("keine eigene Kopie", "no own copy");
            return -1;
        }
        const int slot = CoopNextReservedSlot();
        const int n = CoopSlotReplace(slot, own, nullptr, why);
        SaveSyncLog("Liste: %s aus dem Archiv in Slot %d gelegt (%d Dateien%s%s)", sid.c_str(), slot, n, n <= 0 ? ", FEHLER: " : ", geprueft",
            n <= 0 ? why.c_str() : "");
        if (n > 0)
            WxOverlaySlot(slot, sid);   // u39 (P81)
        return n > 0 ? slot : -1;
    }

    // Status fuer das COOP-Menue. Gleich bleibend, solange sich nichts Wesentliches aendert (er wird bei jeder Aenderung
    // geloggt) - den laufenden Fortschritt liefert CoopSaveSyncMenuProgress.
    std::string CoopSaveSyncMenuStatus() {
        if (RemoteLoadPending)
            return CoopTr("Der Host l\xE4" "dt - bereite den Stand vor ...", "The host is loading - preparing the save ...");
        if (TakeJob.active) {
            if (TakeJob.step <= 1) {
                char b[300];
                _snprintf(b, sizeof(b), CoopTr("Hole den Stand \"%s\" vom Host", "Fetching the save \"%s\" from the host"), TakeJob.name.c_str());
                b[sizeof(b) - 1] = 0;
                return b;
            }
            return CoopTr("Stand ist da - lade ...", "Save is here - loading ...");
        }
        return CoopTakeError;
    }

    // v71: Fortschritt der laufenden Uebertragung fuer die Anzeige (nicht fuers Log), hoechstens zweimal je Sekunde neu
    std::string CoopSaveSyncMenuProgress() {
        static std::string text;
        static long long ms = 0;
        const long long now = GetCurrentMs();
        if (now < ms + 500)
            return text;
        ms = now;
        text.clear();
        if (!TakeJob.active || TakeJob.step > 1)
            return text;
        auto it = FilesIn.find(TakeJob.sid + "|" + TakeJob.src);
        char b[200];
        if (it == FilesIn.end() || it->second.total <= 0)
            _snprintf(b, sizeof(b), CoopTr(": warte auf die ersten Daten (%d s) ...", ": waiting for the first data (%d s) ..."), TakeJob.requested ? (int)((now - TakeJob.since) / 1000) : 0);
        else {
            const CoopFileIn& in = it->second;
            const double secs = (now - in.startMs) / 1000.0;
            _snprintf(b, sizeof(b), CoopTr(": %.1f von %.1f MB (%d %%, %.0f KB/s) - bitte warten", ": %.1f of %.1f MB (%d %%, %.0f KB/s) - please wait"), in.bytes / 1048576.0, in.total / 1048576.0,
                (int)(in.bytes * 100 / in.total), secs > 0.5 ? in.bytes / 1024.0 / secs : 0.0);
        }
        b[sizeof(b) - 1] = 0;
        text = b;
        return text;
    }

    // --- v39: voller Abgleich nach "Restoring world synchronization" und nach jedem Laden ------------------------------
    //
    // Nutzer: "wenn man disconnected und dann reconnected, dann sind die Sachen nicht mehr synchron, z. B. Position und Leben
    // des Mitspielers". Die Verbinden-Taste beim Client schaltet nur IsCoopPaused um (Plugin.cpp); in der Pause verwirft der
    // Client alle Pakete (ProcessCoopPacket). GT schickt nur Aenderungen (Lage ab 5 Einheiten, HP bei Aenderung) - was sich in
    // der Pause beim Partner geaendert hat und seitdem ruht, blieb alt. Beim Verbinden macht GT dagegen alles neu (Host:
    // LocalNpc::Reinit fuer den eigenen Helden und alle gesendeten NPCs; Client: Stand des Hosts uebernehmen, Weltbestand).
    // Jetzt: Fortsetzen = wie Verbinden; ausserdem fordert der Client nach jedem Laden den vollen Stand an (Paket 47 RESYNC).
    void CoopResyncRequest(const char* why) {
        if (!ClientThread || ServerThread || MyselfId == "_player_")
            return;
        if (Myself)
            Myself->Reinit();   // eigener Stand voll an den Host
        json j;
        j["type"] = SYNC_RESYNC;
        j["id"] = MyselfId.ToChar();
        j["why"] = why;
        CoopTraceCount(TRACE_SENT, SYNC_RESYNC);
        ReadyToSendJsons.enqueue(j);
        SaveSyncLog("voller Stand beim Host angefordert (%s), eigener Stand neu gesendet", why);
    }

    void CoopNamenNeuFragen(const char* warum);   // u306 (P464): CoopNamen.cpp

    void CoopResyncResumed() {
        if (!ClientThread || ServerThread)
            return;
        CoopNamenNeuFragen("Synchronisation fortgesetzt");   // in der Pause kam nichts an
        CoopResyncRequest("Synchronisation fortgesetzt");
        CoopWorldSyncRequestAgain();   // Truhen und Gegenstaende neu vom Host
        if (CoopRuleTakeOnConnect()) { // wie beim Verbinden: Stand des Hosts uebernehmen, eigener Held bleibt (v75: Regel des Hosts)
            CoopConnectTakeSent = false;
            CoopFirstActiveMs = CurrentMs;
            ChatLog(CoopTr("Synchronisation fortgesetzt - der Stand des Hosts wird wie beim Verbinden " "\xFC" "bernommen.", "Synchronization resumed - taking over the host's state as when connecting."));
        }
    }

    void CoopFarSyncSendAllDead();   // v41: CoopFarSync.cpp
    void CoopStorySendAllNpcs(const char* why);   // v110: CoopDialogSync.cpp

    void CoopResyncReceive(json& e, const std::string& id) {
        if (!ServerThread || e.contains("by"))
            return;   // nur der Host antwortet; andere Clients bekommen die weitergeleitete Fassung
        CoopFarSyncSendAllDead();   // v41: alle Toten - auch die, die der Client ausserhalb der Reichweite oder in der Pause verpasst hat
        CoopStorySendAllNpcs(("RESYNC von " + id).c_str());   // v110: Tagesablauf/Haltung aller NPCs (frueher verlorene Aenderungen)
        if (Myself)
            Myself->Reinit();
        int n = 0;
        for (auto& b : BroadcastNpcs) {
            b.second->Reinit();
            n++;
        }
        const std::string why = e.contains("why") && e["why"].is_string() ? e["why"].get<std::string>() : std::string("-");
        SaveSyncLog("%s bittet um den vollen Stand (%s) - eigener Held und %d NPCs neu gesendet", id.c_str(), why.c_str(), n);
    }

    // u211 (P247, Archolos-Dauerlauf 5, Host: dreimal beim Laden von Slot 6 abgestuerzt - zweimal "U:PAR: AUTORUN\PC_MULTIPLAYER_HERO.D:
    // Error DoStack. ( line 26 )", einmal C0000005 in zCParser::GetParameter, Skript FADESCREENTOBLACKLOOP <- FRAMEFUNCTIONS <- _FF_HOOK):
    // Ikarus' MEM_GetFuncPtr liefert eine Speicheradresse im Skript-Code (Codebeginn parser->stack.stack + Funktionsanfang).
    // Archolos legt sie in FADEOUTFUNCPTR ab (FADESCREENTOBLACKF), und FADESCREENTOBLACKLOOP ruft sie am Ende des Abblendens mit
    // MEM_CallByPtr. Die Variable steht im Spielstand. Ein neuer Prozess hat den Code oft woanders - der Aufruf sprang dann ins Leere.
    // Ein Spieler speichert selten genau waehrend des Abblendens, im Coop aber loest der Partner die gemeinsame Sicherung jederzeit aus
    // (hier mitten in einem Ruecksetzer der Mod). Darum: beim Speichern die Code-Adresse in den Slot (COOPCODE.TXT, beide PCs), nach
    // dem Laden jede Skript-Ganzzahl, die genau auf einen Funktionsanfang des alten Codes zeigt, auf den neuen umrechnen.
    void CoopCodePtrSaveEnd() {
        const int slot = UnionCore::SaveLoadGameInfo.slotID;
        if (slot < 0 || IsLoadingLevel || !parser || !parser->stack.stack)
            return;
        char buf[200];
        _snprintf(buf, sizeof(buf), "// GothicCoop " COOP_FASSUNG ": Skript-Code beim Speichern (P247)\nbase %u\nsize %d\n",
            (unsigned)(uintptr_t)parser->stack.stack, parser->stack.stacksize);
        buf[sizeof(buf) - 1] = 0;
        if (!CoopWriteTextAtomic(CoopSlotDir(slot) + "COOPCODE.TXT", buf))
            SaveSyncLog("COOPCODE.TXT in Slot %d nicht schreibbar (P247)", slot);
    }

    void CoopCodePtrLoadEnd() {
        const int slot = UnionCore::SaveLoadGameInfo.slotID;
        if (slot < 0 || !parser || !parser->stack.stack || parser->stack.stacksize <= 0)
            return;
        unsigned alt = 0;
        int altSize = -1;
        if (FILE* f = fopen((CoopSlotDir(slot) + "COOPCODE.TXT").c_str(), "r")) {
            char line[200];
            while (fgets(line, sizeof(line), f)) {
                unsigned u = 0;
                int n = 0;
                if (sscanf(line, "base %u", &u) == 1)
                    alt = u;
                else if (sscanf(line, "size %d", &n) == 1)
                    altSize = n;
            }
            fclose(f);
        }
        const unsigned neu = (unsigned)(uintptr_t)parser->stack.stack;
        const int size = parser->stack.stacksize;
        if (!alt || alt == neu)
            return;
        if (altSize != size) {
            SaveSyncLog("Code-Zeiger: Slot %d stammt von einem anderen Skript (Code %d statt %d Bytes) - nichts umgerechnet (P247)", slot, altSize, size);
            return;
        }
        std::set<int> starts;
        const int cnt = parser->symtab.table.GetNum();
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (s && !(s->flags & (zPAR_FLAG_EXTERNAL | zPAR_FLAG_CLASSVAR)) &&
                (s->type == zPAR_TYPE_FUNC || s->type == zPAR_TYPE_PROTOTYPE || s->type == zPAR_TYPE_INSTANCE) &&
                s->single_intdata >= 0 && s->single_intdata < size)
                starts.insert(s->single_intdata);
        }
        int n = 0;
        std::string names;
        for (int i = 0; i < cnt; i++) {
            zCPar_Symbol* s = parser->symtab.table[i];
            if (!s || s->type != zPAR_TYPE_INT || (s->flags & (zPAR_FLAG_CONST | zPAR_FLAG_CLASSVAR | zPAR_FLAG_EXTERNAL)))
                continue;
            const int ele = s->ele > 1 ? (int)s->ele : 1;
            for (int k = 0; k < ele; k++) {
                int v = 0;
                s->GetValue(v, k);
                const unsigned u = (unsigned)v;
                if (u < alt || u >= alt + (unsigned)size || !starts.count((int)(u - alt)))
                    continue;
                s->SetValue((int)(neu + (u - alt)), k);
                n++;
                if (names.size() < 300)
                    names += (names.empty() ? "" : ", ") + std::string(s->name.ToChar()) + (ele > 1 ? "[" + std::to_string(k) + "]" : "");
            }
        }
        SaveSyncLog("Code-Zeiger: Skript-Code liegt jetzt bei %08X statt %08X - %d Zeiger auf Funktionen umgerechnet%s%s (P247)", neu, alt, n,
            n ? ": " : "", names.c_str());
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)
    void CoopCodePtrSaveEnd() {}
    void CoopCodePtrLoadEnd() {}
    void CoopSaveSyncSetMenu(bool) {}
    void CoopSaveSyncMenuPulse() {}
    void CoopSaveSyncSkipConnectTake() {}
    void CoopSaveSyncPeersReset() {}
    std::string CoopSaveSyncSlotSid(int) { return std::string(); }
    void CoopSaveSyncTestAutoAgo(int) {}   // u105
    void CoopSaveSyncTestAutoInfo(int& zahl, int& slot, long long& faelligMs, bool& frei) { zahl = 0; slot = -1; faelligMs = 0; frei = true; }
    bool CoopSaveSyncWorldFileCrc(int, const std::string&, unsigned& crc, long long& size) { crc = 0; size = 0; return false; }   // u39
    int CoopSaveSyncWxPending() { return 0; }
    std::string CoopSaveSyncMyPc() { return std::string(); }   // u55
    int CoopSaveSyncNewestSlot() { return -1; }                // u57
    bool CoopSaveSyncHasBackupOf(const std::string&, const std::string&) { return false; }
    std::string CoopSaveSyncLastRestoredSid() { return std::string(); }
    bool CoopSaveSyncTestHideOwnCopy(const std::string&, std::string& what) { what = "Speichern-Modul aus"; return false; }
    int CoopSaveSyncTestSave(std::string& why) { why = "Speichern-Modul aus"; return -1; }   // u30
    bool CoopSaveSyncModVerbietet(std::string&) { return false; }   // u299 (NB17)
    bool CoopSaveSyncBeschaeftigt() { return false; }   // u299 (NB20)
    void CoopSaveSyncTestAllowCam(const std::string&) {}   // u247 (P297)
    bool CoopSaveSyncSceneBlocks(std::string& why) { why.clear(); return false; }   // u247 (P297)
    bool CoopSaveSyncPartnerBusy(std::string& why) { why.clear(); return false; }   // u237 (P282)
    int CoopSaveSyncEnterSave(const std::string&, const std::string&, std::string& why) { why = "Speichern-Modul aus"; return -1; }   // u47
    int CoopSaveSyncEnterState(std::string& note) { note = "Speichern-Modul aus"; return 1; }
    bool CoopSaveSyncTestLoad(int, std::string& why) { why = "Speichern-Modul aus"; return false; }
    std::string CoopSaveSyncLastLoadSid() { return std::string(); }
    bool CoopSaveSyncHasOwnHero(const std::string&) { return false; }
    bool CoopSaveSyncSlotInfo(int, std::string&, std::string&, std::string&) { return false; }
    std::string CoopSaveSyncMenuStatus() { return std::string(); }
    std::string CoopSaveSyncMenuProgress() { return std::string(); }
    void CoopSaveSyncMenuPeerWantsState(const std::string&) {}
    int CoopSaveSyncStartStand() { return 0; }   // u299 (NB8)
    void CoopSaveSyncConnectionEnded() {}
    void CoopSaveSyncConnectionLost() {}
    void CoopSaveSyncOnNewGame() {}
    bool CoopSaveSyncHeroApplyPending() { return false; }
    void CoopSaveSyncRoleStart(bool) {}
    bool CoopSaveSyncPauseKey() { return false; }
    std::string CoopSaveSyncPcId() { return std::string(); }
    void CoopSaveSyncNotePc(const std::string&, const std::string&) {}
    void CoopSaveSyncPeerGone(const std::string&) {}
    void CoopResyncRequest(const char*) {}
    void CoopResyncResumed() {}
    void CoopResyncReceive(json&, const std::string&) {}
    void CoopSaveSyncOnSaveEnd() {}
    void CoopSaveSyncOnSaveBegin() {}   // u227 (P270)
    void CoopSaveSyncOnLoadBegin() {}
    void CoopLegoHandleRepair(int) {}              // u196 (P206)
    void CoopSaveSyncTestLoadInDialog() {}         // u155
    int CoopSaveSyncDialogWaits() { return 0; }
    int CoopSaveSyncTestTakeSlot(const std::string&) { return -1; }   // u159
    bool CoopSaveSyncTestOwnLoad(int, int, int&, std::string& why) { why = "Speichern-Modul aus"; return false; }
    void CoopSaveSyncTestOwnLoadEnd(int, int) {}
    void CoopSaveSyncWorldLoaded() {}
    void CoopSaveSyncApplyHeroAtLoad() {}
    void CoopSaveSyncStandHeroForget() {}   // u168
    bool CoopSaveSyncTestHeroAgain(float& moved, std::string& how) { moved = -1.f; how = "Speichern-Modul aus"; return false; }
    void CoopSaveSyncEntryVarsAtLoad() {}   // u140
    void CoopSaveSyncPeerJoined() {}
    void CoopSaveSyncPeerLeft() {}
    int CoopSaveSyncPeers() { return 0; }
    bool CoopSaveSyncHandles(int) { return false; }
    void CoopSaveSyncReceive(json&, const std::string&) {}
    bool CoopSaveSyncAskLoad(int) { return false; }
    void CoopSaveSyncLoadSoon(int) {}
    void CoopSaveSyncInit() {}
    void CoopSaveSyncPulse() {}
    void CoopSaveSyncListJoint(std::vector<CoopListEntry>& out) { out.clear(); }
    int CoopSaveSyncPrepareSlot(const std::string&, std::string& why) { why = "nicht G1"; return -1; }
    bool CoopSaveSyncAskLoadSid(const std::string&) { return false; }
    std::string CoopSaveSyncCurrentRun() { return std::string(); }
    void CoopSaveSyncSetRun(const std::string&, const char*) {}
    std::string CoopSaveSyncNewRun(const std::string&) { return std::string(); }
    void CoopSaveSyncNotePartnerNick(const std::string&) {}
    void CoopSaveSyncKnownRuns(std::set<std::string>& out) { out.clear(); }
    void CoopSaveSyncBackupsOf(const std::string&, std::vector<CoopListEntry>& out) { out.clear(); }   // u280 (P357)
    bool CoopSaveSyncFetchBackup(const CoopListEntry&, std::string& why) { why = "Speichern-Modul aus"; return false; }
    bool CoopSaveSyncFetchingBackup(const std::string&) { return false; }
    void CoopSaveSyncMenuHostPulse() {}
    bool CoopSaveSyncLoadNewestJoint(std::string& was) { was = "Speichern-Modul aus"; return false; }   // u282 (P364)
#endif
}
