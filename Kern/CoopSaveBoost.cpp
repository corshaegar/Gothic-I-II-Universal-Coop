// CoopSaveBoost.cpp - u309 (P495): SaveBoost auf Wunsch mitladen (schnelleres Speichern und Laden in Gothic 2)
//
// Nutzer 30.12.2026: "ich moechte ausserdem dass du das Projekt saveboost mit einbindest und in den Coop einstellungen einen optionalen Schalter
// erstellst". Schalter im COOP-Menue, Gothic.ini [GOTHICCOOP] coopSaveBoost, seit u310 (P497) ab Werk an (Nutzer: "mach saveboost standard
// gemaess an"). Er gilt ab dem naechsten Spielstart: SaveBoost haengt sich beim Laden der DLL in die Speicherfunktionen und laesst sich danach
// nicht mehr loesen. Quelltext seit u310 im Ordner SaveBoost.
// Nur Gothic 2 Die Nacht des Raben - SaveBoost prueft die Programmdatei und jede Stelle selbst und bleibt sonst untaetig. DLL und SaveBoost.ini
// liegen in system\GothicCoop: SaveBoost liest die ini neben seiner DLL und schreibt sein Log daneben, die Gothic.ini bleibt unveraendert. Seine
// Tasten zum Schnellspeichern und Schnellladen sind in dieser ini aus, im Coop speichert und laedt man wie bisher.
// New Balance bringt SaveBoost selbst mit (Data\Plugins\SaveBoost.vdf), dann laedt der Coop nichts dazu. Der Weltprozess laedt es nie.
// u310 (P498): Archolos stuerzte mit SaveBoost 0.1 beim ersten Bild nach jedem Laden ab. LeGo kopiert die ersten 7 Bytes von oCGame::Render in
// seinen Puffer, darunter SaveBoosts relativen Sprung - der zeigt dort ins Leere. P177 (CoopAudit.cpp) versetzt solche Kopien, sieht sie in
// Archolos aber nicht, weil KmLib.dll noch einmal davor haengt. SaveBoost 0.2 schreibt einen absoluten Sprung, der ueberall gilt.

namespace GOTHIC_ENGINE {
    static std::string CoopSaveBoostText;     // ins Log in Game_Init, wie bei der Skript-Weiche
    static bool CoopSaveBoostEigen = false;   // vom Coop geladen - ohne eigene Tasten (SchnellladeTaste, CoopSaveSync.cpp)

    void CoopSaveBoostLaden(const char* system) {   // Game_Entry: vor dem Fenster, vor dem ersten Menue
#if ENGINE == Engine_G2A
        const std::string ordner = system;
        if (CoopWpIsWorld() || GetPrivateProfileIntA("GOTHICCOOP", "coopSaveBoost", 1, (ordner + "\\Gothic.ini").c_str()) != 1)
            return;
        if (GetModuleHandleA("SAVEBOOST.DLL") || GetFileAttributesA((ordner + "\\..\\Data\\Plugins\\SaveBoost.vdf").c_str()) != INVALID_FILE_ATTRIBUTES) {
            CoopSaveBoostText = "SaveBoost (P495): eingeschaltet, das Spiel bringt aber schon ein eigenes mit - der Coop laedt keines dazu";
            return;
        }
        const std::string dll = ordner + "\\GothicCoop\\SaveBoost.dll";
        char fehler[160] = "";
        if (GetFileAttributesA(dll.c_str()) == INVALID_FILE_ATTRIBUTES)
            _snprintf(fehler, sizeof(fehler) - 1, "system\\GothicCoop\\SaveBoost.dll fehlt");
        else if (LoadLibraryA(dll.c_str()))
            CoopSaveBoostEigen = true;
        else
            _snprintf(fehler, sizeof(fehler) - 1, "system\\GothicCoop\\SaveBoost.dll laesst sich nicht laden (Fehler %u)", (unsigned)GetLastError());
        CoopSaveBoostText = CoopSaveBoostEigen ? "SaveBoost (P495): geladen, sein Log ist system\\GothicCoop\\SaveBoost.log"
                                               : std::string("SaveBoost (P495): eingeschaltet, aber ") + fehler + " - gespeichert wird wie ohne SaveBoost";
#endif
    }

    void CoopSaveBoostMelden() {   // Game_Init
        if (!CoopSaveBoostText.empty())
            OthelloCompatLog("%s", CoopSaveBoostText.c_str());
    }
}
