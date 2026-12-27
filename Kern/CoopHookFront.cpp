// New Balance (Clockwork/RvZ-Union-Mod) - Haken des Coop vor die Ersatzfunktionen der Mod (u299, NB2).
// Die Mod haengt sich an 236 Engine-Funktionen, neun ersetzt sie vollstaendig (der Coop-Haken liesse sich nie erreichen) und bei
// acht weiteren muss der Coop zuerst entscheiden. Union haengt jeden neuen Haken an den Anfang der zuletzt eingehaengten
// Ersatzfunktion - laedt die Mod nach dem Coop, steht sie vorn. Diese Datei dreht die Reihenfolge bei diesen siebzehn um: erst der
// Coop, dann die Mod. Nur Gothic 2 (New Balance ist eine Mod von Gothic 2), nur im Profil New Balance.

namespace GOTHIC_ENGINE {

#if ENGINE == Engine_G2A

    // u299 (NB2): Engine-Funktionen, bei denen der Coop vor die Mod muss
    struct CoopHookFrontFn {
        DWORD a;
        const char* n;
    };

    static const CoopHookFrontFn CoopHookFrontListe[] = {
        // die neun, die die Mod vollstaendig ersetzt
        { 0x0042AD50, "CGameManager::HandleEvent" },
        { 0x004850D0, "oCSpell::Invest" },
        { 0x00666610, "oCNpc::OnDamage_Hit" },
        { 0x006C3140, "oCGame::UpdatePlayerStatus" },
        { 0x0070E040, "oCNpcInventory::HandleEvent" },
        { 0x0072FF60, "oCNpc::ChangeAttribute" },
        { 0x007319B0, "oCNpc::CanUse" },
        { 0x007558F0, "oCNpc::EV_UseItemToState" },
        { 0x0076D1A0, "oCNpc_States::DoAIState" },
        // acht, bei denen die Mod das Original aufruft, aber der Coop zuerst entscheiden muss (Speichern, Aufheben, Freundfeuer)
        { 0x0042A2D0, "CGameManager::Write_Savegame" },
        { 0x006629A0, "oCInformationManager::OnChoice" },
        { 0x006660E0, "oCNpc::OnDamage" },
        { 0x006A10E0, "oCAIArrow::SetupAIVob" },
        { 0x00736760, "oCNpc::DoDie" },
        { 0x007449C0, "oCNpc::DoTakeVob" },
        { 0x00744DD0, "oCNpc::DoDropVob" },
        { 0x00762970, "oCNpc::OpenDeadNpc" },
        { 0, NULL }
    };

    // u299 (NB2): eine Funktion umstellen. 1 = umgestellt, 0 = nichts zu tun, -1 = geht nicht
    static int CoopHookFrontVor(DWORD a, const char* name) {
        // Fehlschlaege je Funktion nur einmal melden
        static std::set<DWORD> gemeldet;
        bool gemeldetJetzt = false;
        auto meldung = [&](const char* text, size_t addresse, size_t erwartet) {
            if (gemeldetJetzt || !gemeldet.insert(a).second)
                return;
            gemeldetJetzt = true;
            if (erwartet)
                OthelloCompatLog("New Balance: %s (%08X) - %s (%p statt %p)", name, (unsigned)a, text, (void*)addresse,
                    (void*)erwartet);
            else
                OthelloCompatLog("New Balance: %s (%08X) - %s (%p)", name, (unsigned)a, text, (void*)addresse);
        };
        // a) Kette sammeln: vom Eingang aus ueber jeden Haken weiter zu dessen Ersatzfunktion
        THookInfo* kette[16];
        int anzahl = 0;
        size_t x = (size_t)a;
        while (anzahl < 16 && x) {
            THookInfo* h = CCallBack::FindHook((uint32)x);
            if (!h || !h->lpDetour)
                break;
            kette[anzahl++] = h;
            x = (size_t)h->lpDetour;
        }
        if (!anzahl)
            return 0;

        // b) den eigenen Haken suchen (Ersatzfunktion in diesem Modul), bei mehreren den letzten
        const void* gt = ModuleOf((const void*)&CoopHookFrontVor);
        THookInfo* own = NULL;
        int ownIndex = -1;
        for (int i = 0; i < anzahl; i++) {
            if (ModuleOf((const void*)kette[i]->lpDetour) == gt) {
                own = kette[i];
                ownIndex = i;
            }
        }
        if (!own)
            return 0;

        // c) steht der Coop schon vorn oder ist er das letzte Glied: nichts zu tun
        if (ownIndex == anzahl - 1)
            return 0;
        THookInfo* next = kette[ownIndex + 1];
        if (own->lpPointer == next->lpDetour)
            return 0;

        // d) Sicherheitspruefung: am Anfang des eigenen Hakens steht der Sprung zur naechsten Ersatzfunktion
        unsigned char* entry = (unsigned char*)own->lpDetour;
        if (!own->lpPointer || !next->lpPointer || !IsReadableMemory(entry, 5) || entry[0] != 0xE9) {
            meldung("Reihenfolge nicht umgestellt, Sprung am Haken fehlt oder Zeiger leer", (size_t)entry, 0);
            return -1;
        }
        size_t ziel = (size_t)entry + 5 + (size_t)(int)*(const int*)(entry + 1);
        if (ziel != (size_t)next->lpDetour) {
            meldung("Reihenfolge nicht umgestellt, Sprung am Haken zeigt auf", ziel, (size_t)next->lpDetour);
            return -1;
        }

        // e) umstellen: die Mod ruft als Original, was bisher der Coop rief, der Coop ruft als Original die Mod
        size_t unten = (size_t)own->lpPointer;
        size_t brett = (size_t)next->lpPointer;
        DWORD old = 0;
        if (!VirtualProtect(entry, 5, PAGE_EXECUTE_READWRITE, &old)) {
            meldung("Reihenfolge nicht umgestellt, VirtualProtect fehlgeschlagen", (size_t)entry, 0);
            return -1;
        }
        next->lpPointer = (void32)unten;
        own->lpPointer = (void32)next->lpDetour;
        *(int*)(entry + 1) = (int)(brett - ((size_t)entry + 5));
        VirtualProtect(entry, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), entry, 5);

        // f) melden
        char who[MAX_PATH];
        ModuleName((const void*)next->lpDetour, who, sizeof(who));
        OthelloCompatLog("New Balance: %s (%08X) - Coop steht jetzt vor %s", name, (unsigned)a, who);
        return 1;
    }

    // u299 (NB2): aus Game_Init und Game_Loop - hoechstens alle 5 s alle Eintraege pruefen
    void CoopHookFrontPulse(const char* wann) {
        if (!CoopProfileIsNewBalance())
            return;
        static long long next = 0;
        if (CurrentMs < next)
            return;
        next = CurrentMs + 5000;
        int umgestellt = 0;
        for (int i = 0; CoopHookFrontListe[i].n; i++) {
            if (CoopHookFrontVor(CoopHookFrontListe[i].a, CoopHookFrontListe[i].n) == 1)
                umgestellt++;
        }
        if (umgestellt)
            OthelloCompatLog("New Balance: %d Haken vor die Mod gesetzt (%s)", umgestellt, wann ? wann : "");
    }

#else

    void CoopHookFrontPulse(const char* wann) {
        (void)wann;
    }

#endif
}
