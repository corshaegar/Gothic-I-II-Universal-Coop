// Supported with union (c) 2018-2021 Union team
// Add your sources this

// Automatically generated block
#pragma region Includes
#include "SafeQueue.cpp"
#include "CustomTypes.cpp"
#include "Chat.cpp"
#include "Utils.cpp"
#include "CoopCore.cpp"        // u1: Fassung, Sprache, Spielordner, Profil (Othello/Vanilla), Log-Archiv, Hauptprotokoll - alle Engines
#include "CoopKeys.h"          // u226: Coop-Tasten (Liste, CoopKeyHit) - Umsetzung in CoopKeys.cpp
#include "CoopAddr.h"          // u2: Engine-Tabelle - jede feste Adresse mit Namen, Wert je Engine (G1, G1A, G2, G2A)
#include "OthelloCompat.cpp"
#include "Global.cpp"
#include "CoopDiag.cpp"
#include "CoopLook.cpp"        // v55: Name, Adresse, eigenes Aussehen aus dem COOP-Menue (Gothic.ini), NPC-Suche
#include "Helpers.cpp"
#include "CoopSpeicher.cpp"    // u304 (P459): Adressraum im Log, Warnung, bevor er voll ist
#include "CoopSaveBoost.cpp"   // u309 (P495): SaveBoost auf Wunsch mitladen (Gothic 2)
#include "CoopWorlds.cpp"      // u29: getrennte Welten - Weltschluessel in den Grundpaketen, Spieler -> Welt
#include "CoopDamage.cpp"
#include "CoopDiagClient.cpp"
#include "Debugger.cpp"
#include "PlayerAnimation.cpp"
#include "LocalNpc.cpp"
#include "CoopGestalt.cpp"     // u301 (NB26): verwandelter Held - der Mitspieler sieht das Tier
#include "RemoteNpc.cpp"
#include "SyncHelpers.cpp"
#include "CoopTrace.cpp"
#include "CoopWorldSync.cpp"   // v13: Truhen und Gegenstaende (Host fuehrt den Bestand)
#include "CoopPlace.cpp"       // u10: Platz neben einem Helden, Bewegung zuruecksetzen (Speichern, Teleport, Neues Spiel) - alle Engines
#include "CoopSaveSync.cpp"    // v17: gemeinsames Speichern/Laden, Archiv, Liste im Spiel
#include "CoopCamera.cpp"      // v44: Kamera beim Mitspieler (Shift+F5)
#include "CoopFarSync.cpp"     // v41: Verfolgungspunkt beim Mitspieler, Todesabgleich ausserhalb der Reichweite
#include "CoopHitAuthority.cpp" // v53: Treffer auf den Helden eines Clients entscheidet der Client
#include "CoopDialogSync.cpp"  // v26: Dialoge - einer je NPC, von aussen beobachtbar
#include "CoopNamen.cpp"       // u306 (P464): Namen der NPCs nach dem Beitritt wie beim Host
#include "CoopGildenwelt.cpp"  // u303 (NB38): Welt-Inhalte fuer die Gilden beider Helden
#include "CoopSzenen.cpp"      // u303 (NB40): Szenen aus Tagesablaeufen - was ein Merker nur einmal zulaesst
#include "CoopTruhe.cpp"       // u97: gemeinsame Coop-Truhe im Inventar (ITMI_COOP_TRUHE, Inhalt beim Host, im Spielstand)
#include "CoopLogShip.cpp"     // v34/v35: Coop-Logs zum Partner (GothicCoopOthelloClient.log / GothicCoopOthelloHost.log)
#include "CoopCombatLead.cpp"  // v72: Kampf-Uebergabe - NPCs, die gegen einen Client kaempfen, rechnet dessen PC
#include "CoopTeleport.cpp"    // v102: Teleport-Rune zum Mitspieler (COOP_ITEMS.D, Ziel Mitspieler, Mana 0, Startausstattung)
#include "CoopPartnerMarker.cpp" // v104: Mitspieler-Markierung (Name ueber dem Kopf, Pfeil am Bildrand, Marke auf Othellos Karte)
#include "Client.cpp"
#include "Server.cpp"
#include "MappedPort.cpp"
#include "GameStats.cpp"
#include "PacketProcessor.cpp"
#include "DamageProcessor.cpp"
#include "VisibleNpcsUpdater.cpp"
#include "SpellCastProcessor.cpp"
#include "ReviveFriendLoop.cpp"
#include "Hooks.cpp"
#include "CoopWeltStoff.cpp"     // u298b (P454): Diagnose - Materialien und Texturen des Weltgelaendes (-coopweltstoff)
#include "OthelloHookOrder.cpp"
#include "CoopHookFront.cpp"    // u299 (NB2): Haken des Coop vor die Ersatzfunktionen der Mod New Balance (Reihenfolge umstellen)
#include "CoopDialogWatch.cpp"   // 18.10.2026: Dialog-Waechter (EV_PROCESSINFOS verloren)
#include "CoopAudit.cpp"
#include "CoopZeiger.cpp"      // u246 (P293): Zeiger-Pruefungen "> 0" im Skript-Bytecode auf "!= 0" (Objekte ueber 2 GB, Xeres u. a.)
#include "CoopBlutspritzer.cpp" // u249 (P300): Blutspritzer-Schleife - Wahrnehmung des Helden ruft LeGos _B_HeroDamage selbst auf (Xeres u. a.)
#include "CoopMauskaefig.cpp"   // u251 (P301): auf einem eigenen Desktop (Testlauf, Weltprozess) sperren GRawInput/GD3D11 die Maus nicht mehr ein
#include "CoopWorldProcess.cpp" // u33: Weltprozess - zweites Gothic beim Host, laedt die Welt eines Mitspielers (startet von selbst; u237: ohne Shift+F12)
#include "Mods\ModLoA.cpp"     // u187: Mod-Profil Legend of Ahssun (Fundament + Mod-Varianten, docs\MODULE.md)
#include "Mods\ModXeres.cpp"    // u246: Mod-Profil Xeres' Rueckkehr (-game:Xeres.ini)
#include "Mods\ModArcholos.cpp" // u204: Mod-Profil The Chronicles of Myrtana: Archolos (ohne -game, erkannt an Data\KM_Scripts.mod)
#include "Mods\ModNewBalanceProfil.h" // u299 (NB5): alle Werte, die der Coop fuer New Balance kennt (CoopModNewBalanceTeile, von einem Werkzeug erzeugt)
#include "Mods\ModNewBalance.cpp" // u299 (NB1): Mod-Profil New Balance (ohne -game, erkannt an Data\AB_Scripts.vdf)
#include "Mods\ModNewBalanceEinst.cpp" // u301 (NB23): New Balance - Einstellungen der Mod mit dem Mitspieler vergleichen
#include "Mods\ModNewBalanceStrafe.cpp" // u299 (NB17): New Balance - Strafe der Mod fuer gesperrte Welten
#include "Mods\CoopModForward.cpp"   // u299 (NB10): Weltfunktionen der Mod weiterleiten
#include "Mods\ModNewBalanceFlaeche.cpp" // u301 (NB24): New Balance - Flaechenangriffe der Bosse treffen beide Helden
#include "Mods\ModNewBalanceEp.cpp" // u301 (NB25): New Balance - Quest-Erfahrung ausserhalb von Gespraechen fuer beide Helden
#include "Mods\ModNewBalanceZaehler.cpp" // u303 (NB39): New Balance - Zaehler aus Todesskripten zaehlen jeden Tod genau einmal
#include "Mods\ModNewBalanceFern.cpp" // u303 (NB41): New Balance - Regeln "zu weit weg" gelten erst, wenn kein Held mehr in der Naehe ist
#include "Mods\ModNewBalanceKrone.cpp" // u302 (NB37): New Balance - Eiskrone, Zepter und Schlaeferhelm gelten fuer beide Helden
#include "Mods\CoopMods.cpp"   // u187: Verteiler der Mod-Profile (CoopModsInit)
#include "Plugin.cpp"
#include "CoopMenuLobby.cpp"   // v40: Mehrspieler im Hauptmenue (COOP_MENU.D, Haken auf zCMenu::HandleSelAction)
#include "CoopKeys.cpp"        // u226: Coop-Tasten, Hilfe, Coop-Fenster im Spiel, Einfuehrung vor neuem Spiel, Hinweise (P264-P268)
#include "CoopMenuInject.cpp"  // v81: COOP-Eintrag zur Laufzeit in Othellos MENU_MAIN / MENU_OPTIONS (vtable-Platz SetByScript)
#include "CoopSavePreview.cpp" // v77: Vorschau in der Liste "Spielstand waehlen" (Bilder beider PCs, Kapitel, Tag, Aufgaben)
#include "CoopMenuMouse.cpp"   // v57: Maus in Gothics Menues (Zeiger, Ueberfahren, Klick; GRawInput RegisterWrapCheck)
#include "CoopTitle.cpp"       // v82: "Hauptmenue" im Esc-Menue - zurueck zum Startbildschirm ohne Neustart
#include "CoopSteam.cpp"       // v87: Coop ueber Steam (Tunnel unter ENet, Rich Presence, Steam-Menue)
#include "CoopPreview.cpp"     // v60: 3D-Vorschau der eigenen Figur im COOP-Menue (Renderer coop6, GDX_CoopPreviewDraw)
#include "CoopDifficulty.cpp"  // v67: Schwierigkeitsgrad (Schaden, Leben der Gegner, Kampf-EP; Host gibt vor)
#include "CoopTempo.cpp"       // u181: gemeinsames Spieltempo der Testinstanzen (Abgleich Host/Client, Anzeige "Zeitraffer x2")
#include "CoopNewGame.cpp"     // v91: gemeinsames neues Spiel (Intro fuer beide ueberspringen, Platz neben dem Host, Diego)
// u237 (Nutzer 09.11.: "debug sachen nicht in der Release version ... Dazu zaehlt auch zB ... die Tests"; Tests nur noch ueber die
// automatischen Laeufe, nicht per Taste): Testlauf, Vorfuehrung und automatischer Testlauf gehoeren nur zum Entwicklungsbau. Der
// oeffentliche Bau nimmt stattdessen die leeren Gegenstuecke aus CoopOhneTests.cpp
#include "CoopOhneTests.cpp"   // u237: oeffentlicher Bau - ohne Testlauf, Vorfuehrung und automatischen Testlauf (nur leere Gegenstuecke)
#include "UnionHooks.cpp"
#pragma endregion

// ...