// Supported with union (c) 2020 Union team
// Union SOURCE file

namespace GOTHIC_ENGINE {

    // --- Pruefebene 1: Selbstpruefung beim Start ----------------------------------------------
    //
    // Einmal je Start, sobald die Welt geladen ist (alle Plugins haben dann gepatcht):
    //  1. .text von GothicMod.exe im Speicher gegen die Datei auf der Platte - JEDE Aenderung,
    //     egal von wem (Othello, Union, GD3D11, GT selbst), mit Ziel-Modul bei Sprung/Aufruf.
    //  2. Jede Engine-Funktion, die GT fest verdrahtet aufruft (aus GTs eigenem Code gelesen:
    //     mov r32,imm32 / call|jmp r32) und jeder GT-Hook: unveraendert, umgeleitet (wohin),
    //     GT-Hook, PLATZHALTER (Ziel gibt nur eine Konstante zurueck / springt sofort zurueck)
    //     oder ERSETZT (Eingang ueberschrieben, kein Sprung). Bekannte, behandelte Faelle sind
    //     markiert.
    //  3. Die pro Start gewuerfelten bzw. verlegten Felder (oCWorld-Listen, oCNpc::guildTrue).
    // Ausgabe: system\GothicCoopAudit.log (je Start neu), Zusammenfassung + Alarme zusaetzlich
    // in system\GothicCoopOthello.log.
    //
    // v43 (Nutzer: "alle Hooks in einem Testlauf durchgehen, dann sehen wir die veraenderten Funktionen"):
    //  - jede Stelle mit Funktion (CoopHookTable.h aus tools\hooktable.py: Grenzen aller 8329 SDK-Funktionen, Namen der
    //    GT-Haken und der von GT aufgerufenen Funktionen; sonst Anfangsadresse + Abstand),
    //  - alle GT-Haken aus den Quellen (33 statt einer festen Liste mit 12),
    //  - je von GT benutzter Funktion auch die Aenderungen im Rumpf (wer hat hineingepatcht),
    //  - 4. .rdata (vtable-Plaetze und Konstanten; Importtabelle ausgenommen),
    //  - Fingerabdruck je Verursacher-Modul: der Coop-Testlauf (Entwicklungsbau) vergleicht ihn mit dem Partner; weicht er ab,
    //    schreiben beide ihre ganze Liste ins GT-Log (das geht ohnehin zum Partner) - Auswertung mit tools\auditnames.py.

#if COOP_BUILD(Audit)   // u3: bis u2 nur G1 - Freigabe je Engine in CoopCore.cpp

    // u20 (Gothic 2): die Tabelle bindet in G1 das Othello-Modul ein (OthelloHookOrder.cpp). Ohne es (G2A) hier die Tabelle der
    // Engine - tools\hooktable.py GothicCoop GothicCoop\ZenGin\Gothic_II_Addon\API <G2A-Build> GothicCoop\CoopHookTable_G2A.h --engine g2a
#if !COOP_BUILD(HookOrder)   // (Pruefbau: das Othello-Modul wird mitgebaut und bindet die Tabelle schon ein)
#if ENGINE == Engine_G2A
#include "CoopHookTable_G2A.h"
#else
#include "CoopHookTable.h"
#endif
#endif

    struct CoopAuditKnown { DWORD addr; const char* note; };
    static const CoopAuditKnown CoopAuditHandled[] = {
#if ENGINE == Engine_G1   // Othellos Eingriffe (G1-Adressen)
        { 0x006B86A0, "MakeSpellBook - Nachbildung (OthelloCompat.cpp)" },
        { 0x006B8B40, "UseStandAI - Nachbildung (OthelloCompat.cpp)" },
        { 0x006D0DE0, "DeleteNpc - Engine-eigene Fassung (OthelloCompat.cpp)" },
        { 0x006284C0, "CanParade - Host entscheidet (OthelloCompat.cpp)" },
        { 0x0068EF00, "CanUse - Coop-Vorbau (OthelloHookOrder.cpp)" },
        { 0x0068DFC0, "GetTrueGuild - von Othello auf das verlegte Feld +0xA34 umgeschrieben (gewollt, v19)" },
        { 0x0068DFD0, "SetTrueGuild - von Othello auf das verlegte Feld +0xA34 umgeschrieben (gewollt, v19)" },
        { 0x00663340, "oCGuilds::SetAttitude - Othello ersetzt nur die Grenzpruefungen (jge +0x7/+0x10 -> nop), Aufruf sicher (v35)" },
#elif ENGINE == Engine_G2A   // u28: aus dem Lauf u26 (24.10.2026) eingeordnet - beide nur Zusatz, Original laeuft
        { 0x00462390, "zCOption::ReadInt - GD3D11 (g2a_avx2.dll) liefert eigene Werte fuer Aufloesung/Textur-/Tonspeicher, sonst Original (allgemein)" },
        { 0x00778E70, "oCSpawnManager::SpawnNpc - GD3D11 ruft das Original und meldet die Figur danach beim Renderer neu an (allgemein)" },
#else
        { 0, "" },
#endif
    };

    // u299 (NB17): Module, die sich vor einen Haken setzen und jeden Aufruf an die Kette weitergeben. SaveBoost (New Balance) liegt so vor
    // Write_Savegame und HandleEvent; sein eigenes Protokoll nennt "chained in front of it", und die Sicherungen im ersten Lauf kamen bei uns an
    static bool CoopAuditReichtWeiter(DWORD dest) {
        char owner[MAX_PATH] = "";
        ModuleName((const void*)dest, owner, sizeof(owner));
        return !_stricmp(owner, "SAVEBOOST.DLL");
    }

    // u305 (P463): In Othello steht OTHELLO_ABI vorn auf diesen fuenf Funktionen und reicht nicht weiter - GT loest es dort anders: Inventar und
    // Coop-Fenster ueber P336/P337, die Fokussuche ueber den Haken auf SetFocusVob (P381, P408). Die Zaehlung nimmt sie als aktiv, sonst war der
    // Pruefschritt "Engine-Aenderungen wie beim Partner" in Othello immer rot (u275 70 von 71, u304 80 von 85) und ein neuer Ausfall fiele nicht auf
    static bool CoopAuditOthelloAnders(DWORD a) {
        return a && CoopProfileIsOthello() && (a == CoopAddr::oCItemContainer_Close || a == CoopAddr::oCItemContainer_TransferItem ||
            a == CoopAddr::oCItemContainer_HandleEvent || a == CoopAddr::oCNpcInventory_HandleEvent || a == CoopAddr::oCNpc_CollectFocusVob);
    }

    static const char* CoopAuditHandledNote(DWORD a) {
        for (auto& k : CoopAuditHandled)
            if (k.addr == a)
                return k.note;
        return NULL;
    }

    // u28: bekannte Aenderungen im Rumpf von GT benutzter Funktionen (Adresse der Aenderung) - Herkunft aus system\Union.patch
    // (SystemPack-Abschnitte "#engine [G2A]", Name des #patch) bzw. dem Zielmodul. Keine stoert GT: Schaden rechnet der Host, die
    // Partner laufen mit denselben Patches (Fingerabdruck im Coop-Testlauf).
    static const CoopAuditKnown CoopAuditInnerKnown[] = {
#if ENGINE == Engine_G2A
        { 0x00401EFD, "SystemPack: Assert 'deleting an already deleted zCObject' aus" },
        { 0x005A8D1D, "SystemPack: Assert 'deleting an already deleted zCObject' aus" },
        { 0x005AAF1D, "SystemPack: Allow undeclarated instances" },
        { 0x0042A27F, "Union (Shw32): Spielstand laden" },
        { 0x0042A5AA, "vermutlich Union (nicht in Union.patch, neben dessen Aufruf +0x2FC): Spielstand speichern" },
        { 0x0042A5CC, "Union (Shw32): Spielstand speichern" },
        { 0x004C8D56, "zMouseFix im Absturz-Filter (Maus freigeben)" },
        { 0x0061CDB7, "SystemPack: Aligning npc by ladder" },
        { 0x0061DB71, "SystemPack: Aligning npc by ladder" },
        { 0x00666495, "SystemPack: Ignore damage from GIL_SKELETON_MAGE to GIL_SKELETON" },
        { 0x006670E0, "SystemPack: Interface scaling (Code-Hoehle, liegt hinter OnDamage_Hit)" },
        { 0x0066741A, "SystemPack: The last used scroll gives full damage" },
        { 0x007326FF, "SystemPack: UnequipItem" },
        { 0x00736011, "SystemPack: Lootfix Unconscious" },
        { 0x0073761D, "SystemPack: Dropped arrows, bolts and torches will be removed after loading save" },
        { 0x00737673, "SystemPack: Dropped arrows, bolts and torches will be removed after loading save" },
        { 0x00789518, "SystemPack: Interface scaling" },
        { 0x007926FE, "zParserExtender" },
        { 0x00792B38, "zParserExtender" },
        { 0x0079393A, "zParserExtender" },
        { 0x007A6457, "SystemPack: Fix 1px cutline in zCView objects" },
        { 0x007A646A, "SystemPack: Fix 1px cutline in zCView objects" },
        { 0x007A64D6, "SystemPack: Fix 1px cutline in zCView objects" },
        { 0x007A6512, "SystemPack: Fix 1px cutline in zCView objects" },
        { 0x007A668E, "SystemPack: CView_Blit_farZ_65534" },
#else
        { 0, "" },
#endif
    };

    static const char* CoopAuditInnerNote(DWORD a) {
        for (auto& k : CoopAuditInnerKnown)
            if (k.addr && k.addr == a)
                return k.note;
        return NULL;
    }

    static FILE* CoopAuditFile = NULL;

    static void AuditOut(const char* fmt, ...) {
        if (!CoopAuditFile)
            return;
        va_list ap;
        va_start(ap, fmt);
        vfprintf(CoopAuditFile, fmt, ap);
        va_end(ap);
        fputc('\n', CoopAuditFile);
    }

    static bool AuditReadFile(const char* path, std::vector<unsigned char>& out) {
        HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE)
            return false;
        const DWORD size = GetFileSize(h, NULL);
        out.resize(size);
        DWORD got = 0;
        const BOOL ok = size && ReadFile(h, &out[0], size, &got, NULL) && got == size;
        CloseHandle(h);
        return ok != FALSE;
    }

    // Sektion einer geladenen PE-Datei (Speicherabbild) nach Namen.
    static const IMAGE_SECTION_HEADER* AuditSection(const unsigned char* base, const char* name) {
        const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
        const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
            if (strncmp((const char*)s->Name, name, 8) == 0)
                return s;
        return NULL;
    }

    // Gibt die Ziel-Funktion nur eine Konstante zurueck oder kehrt sofort zurueck?
    static bool AuditStubKind(DWORD a, char* out, size_t len) {
        const unsigned char* p = (const unsigned char*)a;
        if (!IsReadableMemory(p, 8))
            return false;
        auto isRet = [](const unsigned char* q) { return q[0] == 0xC3 || (q[0] == 0xC2 && q[2] == 0x00); };
        if (isRet(p)) { _snprintf(out, len, "springt sofort zurueck"); return true; }
        if (p[0] == 0xB8 && isRet(p + 5)) { _snprintf(out, len, "gibt immer %d zurueck", *(const int*)(p + 1)); return true; }
        if ((p[0] == 0x33 || p[0] == 0x31) && p[1] == 0xC0 && isRet(p + 2)) { _snprintf(out, len, "gibt immer 0 zurueck"); return true; }
        if (p[0] == 0xB0 && isRet(p + 2)) { _snprintf(out, len, "gibt immer %d zurueck (8 Bit)", p[1]); return true; }
        return false;
    }

    static DWORD AuditFollowJumps(DWORD a, int* hops) {
        *hops = 0;
        for (int i = 0; i < 4; i++) {
            const unsigned char* p = (const unsigned char*)a;
            if (!IsReadableMemory(p, 6))
                break;
            if (p[0] == 0xE9) a = a + 5 + *(const int*)(p + 1);
            else if (p[0] == 0x68 && p[5] == 0xC3) a = *(const DWORD*)(p + 1);
            else if (p[0] == 0xFF && p[1] == 0x25) {
                const DWORD* slot = *(const DWORD* const*)(p + 2);
                if (!IsReadableMemory(slot, 4)) break;
                a = *slot;
            }
            else break;
            (*hops)++;
        }
        return a;
    }

    static void AuditCollectGtTargets(DWORD textLo, DWORD textHi, std::vector<DWORD>& out) {
        HMODULE self = NULL;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                (LPCSTR)&AuditCollectGtTargets, &self) || !self)
            return;
        const unsigned char* base = (const unsigned char*)self;
        const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
        const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
            if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE))
                continue;
            const unsigned char* b = base + s->VirtualAddress;
            const DWORD n = s->Misc.VirtualSize;
            for (DWORD k = 0; k + 7 <= n; k++) {
                if (b[k] < 0xB8 || b[k] > 0xBF || b[k + 5] != 0xFF)
                    continue;
                const unsigned char m = b[k + 6];
                if (!((m >= 0xD0 && m <= 0xD7) || (m >= 0xE0 && m <= 0xE7)) || (m & 7) != (b[k] - 0xB8))
                    continue;
                const DWORD t = *(const DWORD*)(b + k + 1);
                if (t >= textLo && t < textHi)
                    out.push_back(t);
            }
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

    // --- v43: Funktionen zu Adressen (CoopHookTable.h) -------------------------------------------

    static DWORD AuditFnStart(DWORD a) {
        const DWORD* end = CoopFnStarts + sizeof(CoopFnStarts) / sizeof(CoopFnStarts[0]);
        const DWORD* it = std::upper_bound(CoopFnStarts, end, a);
        if (it == CoopFnStarts)
            return 0;
        const DWORD s = *(it - 1);
        return a - s <= 0x2000 ? s : 0;
    }

    // naechster Funktionsanfang nach a (Ende des Rumpfs von a)
    static DWORD AuditFnEnd(DWORD a) {
        const DWORD* end = CoopFnStarts + sizeof(CoopFnStarts) / sizeof(CoopFnStarts[0]);
        const DWORD* it = std::upper_bound(CoopFnStarts, end, a);
        const DWORD e = it != end ? *it : a + 0x400;
        return e - a > 0x2000 ? a + 0x2000 : e;
    }

    static const CoopFnName* AuditFnInfo(DWORD start) {
        const CoopFnName* end = CoopFnNames + sizeof(CoopFnNames) / sizeof(CoopFnNames[0]);
        const CoopFnName* it = std::lower_bound(CoopFnNames, end, start,
            [](const CoopFnName& n, DWORD v) { return n.a < v; });
        return it != end && it->a == start ? it : NULL;
    }

    // "oCNpc::DoDie+0x12" bzw. "006A1234+0x12" (Name nur fuer GT-Haken und von GT aufgerufene Funktionen - die anderen
    // benennt tools\auditnames.py)
    static void AuditLabel(DWORD a, char* out, size_t len) {
        const DWORD s = AuditFnStart(a);
        if (!s) {
            _snprintf(out, len, "?");
        }
        else {
            const CoopFnName* f = AuditFnInfo(s);
            if (f)
                _snprintf(out, len, "%s+0x%X%s", f->n, a - s, f->hook ? " [GT-Haken]" : " [GT ruft auf]");
            else
                _snprintf(out, len, "%08X+0x%X", s, a - s);
        }
        out[len - 1] = 0;
    }

    // --- v43: Abtastung, Fingerabdruck, Liste fuer den Partner -----------------------------------

    struct AuditEntry {
        DWORD va, len, target, off;   // off = Ziel - Modulanfang (0 ohne Modul)
        char kind;                    // 'B' Bytes, 'C' Aufruf, 'J' Sprung, 'R' .rdata-Eintrag
        DWORD oldv, newv;             // nur 'R'
        std::string owner;
    };
    static std::vector<AuditEntry> AuditList;
    static unsigned long AuditHash = 0, AuditRdHash = 0, AuditHooksActive = 0, AuditHooksTotal = 0, AuditHooksBehindLego = 0, AuditHooksAnders = 0;
    static std::set<DWORD> CoopLegoFixedAt;   // u170 (P177): Eingaenge mit LeGo-Haken davor, kopierter GT-Sprung versetzt ("behandelt")
    static std::map<std::string, unsigned long> AuditOwners, AuditRdOwners;
    static bool AuditHave = false, AuditDumped = false;
    static std::string AuditError;

    static unsigned long AuditFnv(unsigned long h, const char* s) {
        for (; *s; s++) {
            h ^= (unsigned char)*s;
            h *= 16777619UL;
        }
        return h;
    }

    // v44: liegt a in ausfuehrbarem Speicher? Sonst ist "E8/E9 + 4 Byte" kein Aufruf/Sprung, sondern ein Wert, den Othello je
    // Start neu setzt (Test v43: CollectInfos+0x19E zeigte beim Client "nach AMDXX32.DLL", beim Host "kein Modul").
    static bool AuditIsCode(DWORD a) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void*)a, &mbi, sizeof(mbi)) != sizeof(mbi) || mbi.State != MEM_COMMIT)
            return false;
        return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
    }

    static bool AuditIsWindows(DWORD a) {   // u307: Datei aus dem Windows-Ordner (Grafiktreiber, D3DCOMPILER) - die greifen nicht in Gothic ein, der "Aufruf" ist dann ein Wert
        char datei[MAX_PATH] = "", ordner[MAX_PATH] = "";
        const void* modul = ModuleOf((const void*)a);
        const UINT n = GetWindowsDirectoryA(ordner, MAX_PATH);
        return modul && n && GetModuleFileNameA((HMODULE)modul, datei, MAX_PATH) && !_strnicmp(datei, ordner, n);
    }

    static void AuditOwnerOf(DWORD target, std::string& owner, DWORD& off) {
        char name[MAX_PATH];
        ModuleName((const void*)target, name, sizeof(name));
        owner = name;
        const void* base = ModuleOf((const void*)target);
        off = (base && strcmp(name, "kein Modul") != 0) ? target - (DWORD)base : 0;
        // u199 (P220, LoA-Volltest u199): Windows laedt dieselbe Datei je Ordner in der Schreibweise des Eintrags - beim Host
        // "Shw32.dll", im Testordner "SHW32.DLL"; der Fingerabdruck wich nur deshalb ab ("Engine-Aenderungen wie beim Partner" FEHLER).
        // Modulnamen gross vergleichen. Allgemein.
        // u202 (P228, LoA-Volltest u202: "(Wert) hier 1 / KEIN MODUL beim Partner"): "kein Modul" selbst nicht gross schreiben - sonst
        // greift die Zuordnung zu "(Wert)" unten nicht (eine Adresse ausserhalb jedes Moduls, je Prozess anders lesbar)
        if ((off || base) && strcmp(name, "kein Modul") != 0)
            for (char& c : owner)
                c = (char)toupper((unsigned char)c);
    }

    // Speicher gegen Datei: .text (Bereiche) und .rdata (DWORDs, ohne Importtabelle). false = Datei/Sektion nicht lesbar.
    static bool AuditScan(std::vector<unsigned char>& file, DWORD& textVa, DWORD& textLen) {
        AuditList.clear();
        AuditOwners.clear();
        AuditRdOwners.clear();
        AuditHash = AuditRdHash = 2166136261UL;
        char path[MAX_PATH];
        GetModuleFileNameA(NULL, path, MAX_PATH);
        const unsigned char* image = (const unsigned char*)GetModuleHandleA(NULL);
        const IMAGE_SECTION_HEADER* text = AuditSection(image, ".text");
        if (!text || !AuditReadFile(path, file) || text->PointerToRawData + text->SizeOfRawData > file.size()) {
            AuditError = std::string(path) + " bzw. .text nicht lesbar";
            return false;
        }
        textVa = (DWORD)image + text->VirtualAddress;
        textLen = text->Misc.VirtualSize < text->SizeOfRawData ? text->Misc.VirtualSize : text->SizeOfRawData;
        const unsigned char* mem = (const unsigned char*)textVa;
        const unsigned char* fil = &file[text->PointerToRawData];
        // v44: Fingerabdruck je Funktion (Anfang, Art, Ziel-Modul+Abstand) statt je Bytebereich - Othello wuerfelt verlegte
        // Feld-Abstaende und Trampolin-Adressen je Start neu, die Bereichsgrenzen schwanken dann (Test v43: SetScriptValues
        // +0x51 4 Byte gegen +0x52 3 Byte), obwohl beide PCs dieselben Eingriffe haben
        std::set<std::string> textKeys;
        for (DWORD i = 0; i < textLen;) {
            if (mem[i] == fil[i]) { i++; continue; }
            DWORD j = i, last = i;
            while (j < textLen && j - last <= 4) {
                if (mem[j] != fil[j]) last = j;
                j++;
            }
            AuditEntry e = {};
            e.va = textVa + i;
            e.len = last + 1 - i;
            e.kind = 'B';
            // u307 (Spieltest 29.12.): neue Adresse hinter "push" oder "mov reg" (LoA 0x00791962, Othello 0x0063E10A) begann zufaellig mit E8/E9 - beim Host "Aufruf" in D3DCOMPILER_47.DLL
            // bzw. IGC32.DLL, beim Client nicht: "Engine-Aenderungen wie beim Partner" FEHLER bei gleichen Eingriffen. Eine Adresse ist kein Aufruf
            const unsigned char vor = i && mem[i - 1] == fil[i - 1] ? mem[i - 1] : 0;
            const bool adresse = e.len <= 4 && (vor == 0x68 || vor == 0xA1 || vor == 0xA3 || (vor & 0xF8) == 0xB8);
            for (DWORD s = e.va >= 4 ? e.va - 4 : e.va; s <= e.va && !adresse; s++) {
                const unsigned char* p = (const unsigned char*)s;
                if ((p[0] == 0xE8 || p[0] == 0xE9) && s + 5 > e.va && s >= textVa) {
                    const DWORD t = s + 5 + *(const int*)(p + 1);
                    if (!AuditIsCode(t))
                        continue;   // v44: kein Code am Ziel - geaenderter Wert, kein Sprung
                    e.target = t;
                    e.kind = p[0] == 0xE8 ? 'C' : 'J';
                    break;
                }
            }
            if (e.target)
                AuditOwnerOf(e.target, e.owner, e.off);
            // u298b (P456, Test Gothic 1): 1 geaendertes Byte (0x004294C6, ein Wert) hinter einem zufaelligen E9 - beim Client lag am "Ziel"
            // gerade ausfuehrbarer Speicher, beim Host nicht: "Engine-Aenderungen wie beim Partner" FEHLER bei gleichen Eingriffen. Ein
            // umgebogener Sprung in ein Trampolin aendert mindestens zwei Bytes des Abstands
            if (e.target && ((e.len < 2 && e.owner == "kein Modul") || AuditIsWindows(e.target))) {
                e.target = 0;
                e.off = 0;
                e.kind = 'B';
            }
            if (!e.target)
                e.owner = "(Bytes)";
            AuditOwners[e.owner]++;
            char key[160];
            const DWORD fs = AuditFnStart(e.va);
            if (e.kind == 'B')
                _snprintf(key, sizeof(key), "%08X:B", fs ? fs : e.va);
            else
                _snprintf(key, sizeof(key), "%08X:%c:%s:%X", fs ? fs : e.va, e.kind, e.owner.c_str(),
                    e.owner == "kein Modul" ? 0 : e.off);
            key[sizeof(key) - 1] = 0;
            textKeys.insert(key);
            AuditList.push_back(e);
            i = last + 1;
        }
        for (auto& k : textKeys)
            AuditHash = AuditFnv(AuditFnv(AuditHash, k.c_str()), ";");

        // .rdata: vtable-Plaetze und Konstanten (Importtabelle ausgenommen - die fuellt der Lader)
        const IMAGE_SECTION_HEADER* rd = AuditSection(image, ".rdata");
        if (rd && rd->PointerToRawData + rd->SizeOfRawData <= file.size()) {
            const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)image;
            const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(image + dos->e_lfanew);
            const IMAGE_DATA_DIRECTORY& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
            const DWORD iatLo = (DWORD)image + iat.VirtualAddress, iatHi = iatLo + iat.Size;
            const DWORD rdVa = (DWORD)image + rd->VirtualAddress;
            const DWORD rdLen = (rd->Misc.VirtualSize < rd->SizeOfRawData ? rd->Misc.VirtualSize : rd->SizeOfRawData) & ~3u;
            const DWORD* rm = (const DWORD*)rdVa;
            const DWORD* rf = (const DWORD*)&file[rd->PointerToRawData];
            for (DWORD k = 0; k < rdLen / 4; k++) {
                const DWORD va = rdVa + k * 4;
                if (rm[k] == rf[k] || (va >= iatLo && va < iatHi))
                    continue;
                AuditEntry e = {};
                e.va = va;
                e.len = 4;
                e.kind = 'R';
                e.oldv = rf[k];
                e.newv = rm[k];
                if (IsReadableMemory((const void*)e.newv, 1))
                    AuditOwnerOf(e.newv, e.owner, e.off);
                // v108 (Test v107): 0x007D305C (Gleitkomma 0.5 -> 1.0, ein Plugin) war beim Host "kein Modul" (0x3F800000 zufaellig
                // lesbar), beim Client "(Wert)" - Fingerabdruck verschieden bei gleichen Aenderungen. Ausserhalb eines Moduls ist es
                // kein Zeiger, sondern ein Wert.
                // u299 (NB20): ebenso 0x7FFFFFFF (groesste Zahl, 0x0083C474: 1024 -> unbegrenzt) - beim Client lag dort zufaellig steamclient.dll
                if (e.owner.empty() || e.owner == "kein Modul" || e.newv == 0x7FFFFFFF) {
                    e.owner = "(Wert)";
                    e.off = 0;
                }
                // u307 (Spieltest 29.12., New Balance und Gothic II unsichtbar): zMouseFix ersetzt zCInput_Win32::ProcessInputEvents (G2A 0x00830BD8) erst, wenn sein Fenster einmal vorn
                // war - auf dem versteckten Desktop nur bei einem von beiden. Betrifft nur die eigene Maus: steht in der Liste, zaehlt aber nicht zum Fingerabdruck
                if (e.owner == "ZMOUSEFIX.DLL") {
                    AuditList.push_back(e);
                    continue;
                }
                AuditRdOwners[e.owner]++;
                char key[160];
                _snprintf(key, sizeof(key), "%08X:%08X:%s:%X;", e.va, e.oldv, e.owner.c_str(), e.off);
                key[sizeof(key) - 1] = 0;
                AuditRdHash = AuditFnv(AuditRdHash, key);
                AuditList.push_back(e);
            }
        }

        // GT-Haken aktiv? (Sprung am Eingang ins GT-Modul, auch ueber Union-Trampoline)
        // u189 (P191): Ein Haken hinter einem LeGo-Haken, dessen kopierten GT-Sprung P177 versetzt hat, laeuft ebenso - LeGos Puffer
        // springt nach seinem Skript weiter zu GT. Bis u188 zaehlte er als "nicht aktiv" (LoA: 66 von 72, Pruefschritt "Engine-
        // Aenderungen wie beim Partner" FEHLER bei gleichem Fingerabdruck). Allgemein (jede Mod mit LeGo-Haken auf GT-Funktionen).
        AuditHooksActive = AuditHooksTotal = AuditHooksBehindLego = AuditHooksAnders = 0;
        const void* gtModule = ModuleOf((const void*)&AuditScan);
        for (auto& h : CoopFnNames) {
            if (!h.hook || CoopHookOffForProfile(h.a))   // u64 (B9): unter Othello absichtlich aus
                continue;
            AuditHooksTotal++;
            int hops = 0;
            const DWORD dest = AuditFollowJumps(h.a, &hops);
            if (hops > 0 && (ModuleOf((const void*)dest) == gtModule || CoopAuditReichtWeiter(dest)))   // u299 (NB17)
                AuditHooksActive++;
            else if (CoopLegoFixedAt.count(h.a)) {
                AuditHooksActive++;
                AuditHooksBehindLego++;
            }
            else if (CoopAuditOthelloAnders(h.a)) {   // u305 (P463)
                AuditHooksActive++;
                AuditHooksAnders++;
            }
        }
        AuditHave = true;
        AuditError.clear();
        return true;
    }

    static void AuditEntryLine(const AuditEntry& e, char* out, size_t len) {
        char fn[160];
        AuditLabel(e.va, fn, sizeof(fn));
        if (e.kind == 'R') {
            char was[160];
            AuditLabel(e.oldv, was, sizeof(was));
            _snprintf(out, len, "%08X .rdata %08X -> %08X %s+0x%X (vorher %s)", e.va, e.oldv, e.newv, e.owner.c_str(), e.off,
                AuditFnStart(e.oldv) ? was : "Wert");
        }
        else if (e.kind == 'B')
            _snprintf(out, len, "%08X %4u Bytes  %s", e.va, e.len, fn);
        else
            _snprintf(out, len, "%08X %4u %-6s -> %s+0x%X  %s", e.va, e.len, e.kind == 'C' ? "Aufruf" : "Sprung", e.owner.c_str(),
                e.off, fn);
        out[len - 1] = 0;
    }

    static std::string AuditOwnerList(const std::map<std::string, unsigned long>& m) {
        std::string s;
        for (auto& o : m) {
            char b[96];
            _snprintf(b, sizeof(b), "%s%s %lu", s.empty() ? "" : ", ", o.first.c_str(), o.second);
            b[sizeof(b) - 1] = 0;
            s += b;
        }
        return s;
    }

    // Fuer den Coop-Testlauf: Zusammenfassung (refresh = neu abtasten, z. B. weil Mods spaeter patchen).
    json CoopAuditSummaryJson(bool refresh) {
        json j;
        if (refresh || !AuditHave) {
            std::vector<unsigned char> file;
            DWORD tva = 0, tlen = 0;
            AuditScan(file, tva, tlen);
        }
        j["ok"] = AuditHave && AuditError.empty() ? 1 : 0;
        if (!AuditError.empty())
            j["err"] = AuditError;
        unsigned long nText = 0, nRd = 0;
        for (auto& e : AuditList)
            (e.kind == 'R' ? nRd : nText)++;
        char h[16];
        _snprintf(h, sizeof(h), "%08lX", AuditHash);
        h[sizeof(h) - 1] = 0;
        j["n"] = nText;
        j["h"] = std::string(h);
        _snprintf(h, sizeof(h), "%08lX", AuditRdHash);
        h[sizeof(h) - 1] = 0;
        j["rn"] = nRd;
        j["rh"] = std::string(h);
        j["ha"] = AuditHooksActive;
        j["ht"] = AuditHooksTotal;
        json o = json::object(), ro = json::object();
        for (auto& x : AuditOwners)
            o[x.first] = x.second;
        for (auto& x : AuditRdOwners)
            ro[x.first] = x.second;
        j["o"] = o;
        j["ro"] = ro;
        return j;
    }

    // Ganze Liste ins GT-Log (einmal je Start) - das Log geht zum Partner, beide Listen lassen sich dann vergleichen.
    void CoopAuditDumpToLog(const char* why) {
        if (AuditDumped || !AuditHave)
            return;
        AuditDumped = true;
        OthelloCompatLog("[%lld s, %s] Haken-Liste (%s): %u Eintraege - Spalten Adresse, Laenge, Art, Ziel-Modul+Abstand, Funktion",
            DiagSeconds(), DiagRole(), why, (unsigned)AuditList.size());
        // in einem Zug schreiben (OthelloCompatLog oeffnet die Datei je Zeile - bei ~2100 Zeilen ein spuerbarer Ruckler)
        EnterCriticalSection(OthelloCompatLogLock());
        if (FILE* f = fopen(("system\\" + CoopLogMainName()).c_str(), "a")) {
            for (auto& e : AuditList) {
                char line[400];
                AuditEntryLine(e, line, sizeof(line));
                fprintf(f, "  HL %s\n", line);
            }
            fclose(f);
        }
        LeaveCriticalSection(OthelloCompatLogLock());
        OthelloCompatLog("[%lld s, %s] Haken-Liste Ende", DiagSeconds(), DiagRole());
    }

    // u170 (P177): LeGo-Haken vor GT. LeGo (HookEngineI, in Legend of Ahssun 2.7.1) kopiert die ersten oldInstr Bytes einer Funktion
    // unveraendert in seinen Sprungpuffer und springt danach mit "push Eingang+oldInstr; ret" zurueck. Hat GT die Funktion schon
    // eingehaengt, steht dort Unions Sprung zu GT (E9 + Abstand) - an der neuen Stelle zeigt der Abstand ins Leere: Zugriffsfehler beim
    // ersten Aufruf nach LeGos Skript (LoA: jeder Treffer ueber oCNpc::OnDamage_Hit, dazu ChangeLevel, DoTakeVob, DoDropVob,
    // EV_AttackFinish). GT merkt sich in Game_Init (vor den Skripten) das Ziel seines Sprungs an jedem Eingang. Steht spaeter ein fremder
    // Sprung davor, sucht GT in dessen Ziel die unveraenderte Kopie (E9 mit dem alten Abstand, wenige Bytes dahinter LeGos Ruecksprung
    // "68 <Eingang+n> C3") und versetzt den Abstand, so dass er wieder GT trifft. Allgemein (jeder Mod mit LeGo-Haken auf GT-Funktionen)
    struct CoopEntryJump { DWORD entry; DWORD target; const char* name; bool gt; };
    static std::vector<CoopEntryJump> CoopEntryJumps;   // CoopLegoFixedAt steht oben bei den Zaehlern der Selbstpruefung
    int CoopLegoFixed = 0;

    // u239 (P286): Archolos (LeGo 2.7.0 mit LeGo_Saves) stuerzte mit u237/u238 beim ersten Speichern ab - "C0000005 bei 0xFAA64D81" aus
    // CoopDoSave -> CGameManager::Write_Savegame. LeGos Haken _BW_SaveGame sitzt auf demselben Eingang wie der GT-Haken aus P282, die
    // Haken-Tabelle stammte aber noch von u197 (tools\hooktable.py lief seitdem nicht): Write_Savegame und fuenf weitere neue GT-Haken
    // fehlten darin, P177 merkte sich ihre Eingaenge nicht und versetzte LeGos kopierten Sprung nie. Darum zusaetzlich zur Tabelle jeder
    // Funktionsanfang, an dem jetzt (vor den Skripten) ein Sprung steht: GT-Haken, die in der Tabelle fehlen (Logzeile), und die
    // Spruenge anderer Plugins - LeGos Kopie eines solchen Sprungs zeigt ebenso ins Leere und wird nur bei genau diesem Muster versetzt
    void CoopLegoNoteEntries() {   // auch im Weltprozess - dort laufen die Skripte des Mods ebenso
        if (!CoopEntryJumps.empty())
            return;
        for (auto& h : CoopFnNames) {
            const unsigned char* p = (const unsigned char*)h.a;
            if (h.hook && IsReadableMemory(p, 5) && p[0] == 0xE9)
                CoopEntryJumps.push_back({ h.a, h.a + 5 + *(const int*)(p + 1), h.n, true });
        }
        const void* gtModule = ModuleOf((const void*)&CoopLegoNoteEntries);
        std::string fehlen;
        int nFehlen = 0, nFremd = 0;
        for (DWORD a : CoopFnStarts) {
            const unsigned char* p = (const unsigned char*)a;
            if (!IsReadableMemory(p, 5) || p[0] != 0xE9)
                continue;
            const CoopFnName* info = AuditFnInfo(a);
            if (info && info->hook)
                continue;   // schon aus der Tabelle (oben), auch wenn dort gerade kein Sprung steht
            int hops = 0;
            const bool gt = ModuleOf((const void*)AuditFollowJumps(a, &hops)) == gtModule;
            CoopEntryJumps.push_back({ a, a + 5 + *(const int*)(p + 1), info ? info->n : NULL, gt });
            if (!gt) {
                nFremd++;
                continue;
            }
            nFehlen++;
            if (fehlen.size() < 600) {
                char b[128];
                _snprintf(b, sizeof(b), "%s%08X %s", fehlen.empty() ? "" : ", ", (unsigned)a, info ? info->n : "?");
                b[sizeof(b) - 1] = 0;
                fehlen += b;
            }
        }
        if (nFehlen)
            OthelloCompatLog("Haken-Tabelle veraltet: %d GT-Haken fehlen darin (%s) - tools\\hooktable.py neu laufen lassen; P177 schuetzt sie trotzdem (P286)",
                nFehlen, fehlen.c_str());
        OthelloCompatLog("LeGo-Schutz (P177, P286): %d Eingaenge mit Sprung gemerkt - %d GT-Haken, %d andere", (int)CoopEntryJumps.size(),
            (int)CoopEntryJumps.size() - nFremd, nFremd);
    }

    // cur: die 5 Bytes, die jetzt am Eingang stehen (Testschritt: ein nachgebauter Eingang). 1 = Kopie versetzt, 2 = Kopie zeigt schon
    // auf GT (u247, P295: eine neuere HookEngine versetzt sie selbst)
    int CoopLegoFixAt(DWORD entry, const unsigned char* cur, DWORD gt, char* how, size_t hn) {
        if (cur[0] != 0xE9)
            return 0;
        const DWORD front = entry + 5 + *(const int*)(cur + 1);
        if (front == gt)
            return 0;   // GT steht vorn
        const unsigned char* t = (const unsigned char*)front;
        const int span = 512;
        if (!IsReadableMemory(t, span))
            return 0;
        const int oldRel = (int)(gt - (entry + 5));
        for (int i = 0; i + 5 + 6 <= span; i++) {
            if (t[i] != 0xE9)
                continue;
            const int rel = *(const int*)(t + i + 1);
            // u247 (P295, Xeres' Rueckkehr 10.11.: das Union-Toolkit (Data\Toolkit.vdf) ersetzt per MergeMode Xeres' LeGo 2.5.0 durch
            // LeGo 2.9.0 - dessen HookEngine sichert den Daedalus-Stapel, der kopierte Sprung ist schon versetzt und trifft GT; P177 suchte nur die unveraenderte Kopie, die Selbstpruefung meldete
            // "FREMDER HOOK VOR GT" an oCGame::ChangeLevel und oCAIArrow::SetupAIVob und 76 von 78 GT-Haken aktiv, obwohl die Kette
            // bis GT lief - nachgesehen im Speicher von Host und Client)
            const bool moved = front + (DWORD)i + 5u + (DWORD)rel == gt;
            if (rel != oldRel && !moved)
                continue;
            int n = 0;
            for (int k = 5; k <= 32 && i + k + 6 <= span && !n; k++)
                if (t[i + k] == 0x68 && *(const DWORD*)(t + i + k + 1) == entry + (DWORD)k && t[i + k + 5] == 0xC3)
                    n = k;
            if (!n)
                continue;
            if (moved) {
                char who[MAX_PATH];
                ModuleName((const void*)front, who, sizeof(who));
                _snprintf(how, hn, "Sprung bei %08X (%s), kopierter GT-Sprung %d Bytes dahinter zeigt schon auf GT (von der HookEngine versetzt), "
                    "%d Bytes alter Code", (unsigned)front, who, i, n);
                how[hn - 1] = 0;
                return 2;
            }
            unsigned char* w = (unsigned char*)(t + i);
            DWORD old = 0;
            if (!VirtualProtect(w, 5, PAGE_EXECUTE_READWRITE, &old))
                return 0;
            *(int*)(w + 1) = (int)(gt - ((DWORD)w + 5));
            VirtualProtect(w, 5, old, &old);
            FlushInstructionCache(GetCurrentProcess(), w, 5);
            char who[MAX_PATH];
            ModuleName((const void*)front, who, sizeof(who));
            _snprintf(how, hn, "Sprung bei %08X (%s), kopierter GT-Sprung %d Bytes dahinter, %d Bytes alter Code", (unsigned)front, who, i, n);
            how[hn - 1] = 0;
            return 1;
        }
        return 0;
    }

    bool CoopLegoFirstEntry(DWORD& entry, DWORD& target, const char*& name) {   // Testschritt
        if (CoopEntryJumps.empty())
            return false;
        entry = CoopEntryJumps[0].entry;
        target = CoopEntryJumps[0].target;
        name = CoopEntryJumps[0].name;
        return true;
    }

    // LoadEnd (Plugin.cpp) und jede Sekunde im Spiel: billig (je Haken 5 Bytes lesen, gesucht wird nur hinter einem fremden Sprung)
    static std::set<DWORD> CoopLegoChainSeen;   // u247 (P295): Eingaenge, deren Kette schon gemeldet ist (versetzt oder schon richtig)
    void CoopLegoFixPulse() {
        for (auto& e : CoopEntryJumps) {
            if (!IsReadableMemory((const void*)e.entry, 5))
                continue;
            char how[260];
            const int r = CoopLegoFixAt(e.entry, (const unsigned char*)e.entry, e.target, how, sizeof(how));
            if (r == 2) {   // u247 (P295): die Kette laeuft schon bis GT bzw. zum alten Ziel - einmal melden, als behandelt zaehlen
                if (CoopLegoChainSeen.insert(e.entry).second) {
                    char nm[16];
                    _snprintf(nm, sizeof(nm), "%08X", (unsigned)e.entry);
                    nm[sizeof(nm) - 1] = 0;
                    if (e.gt)
                        CoopLegoFixedAt.insert(e.entry);
                    OthelloCompatLog("[%lld s, %s] LeGo-Haken vor %s an %s (%08X): %s - nichts zu versetzen, die Kette laeuft bis %s (P295)",
                        DiagSeconds(), DiagRole(), e.gt ? "GT" : "fremdem Sprung", e.name ? e.name : nm, (unsigned)e.entry, how,
                        e.gt ? "GT" : "zum alten Ziel");
                }
                continue;
            }
            if (r) {
                CoopLegoChainSeen.insert(e.entry);
                CoopLegoFixed++;
                char nm[16];
                _snprintf(nm, sizeof(nm), "%08X", (unsigned)e.entry);
                nm[sizeof(nm) - 1] = 0;
                if (e.gt) {
                    CoopLegoFixedAt.insert(e.entry);
                    OthelloCompatLog("[%lld s, %s] LeGo-Haken vor GT an %s (%08X): %s - Abstand versetzt, die Kette laeuft wieder bis GT",
                        DiagSeconds(), DiagRole(), e.name ? e.name : nm, (unsigned)e.entry, how);
                }
                else   // u239 (P286): Sprung eines anderen Plugins - die Selbstpruefung zaehlt ihn nicht als GT-Haken
                    OthelloCompatLog("[%lld s, %s] LeGo-Haken vor fremdem Sprung an %s (%08X): %s - Abstand versetzt, die Kette laeuft wieder wie vor LeGo",
                        DiagSeconds(), DiagRole(), e.name ? e.name : nm, (unsigned)e.entry, how);
            }
        }
    }

    void CoopAuditOnce() {
        static bool done = false;
        if (done || !player || !ogame || !ogame->GetGameWorld() || CoopWpIsWorld())   // u33: nicht im Weltprozess (Datei des Hauptspiels)
            return;
        done = true;

        CoopLogArchiveOnce();   // v35: altes Audit-Log wird archiviert statt ueberschrieben
        CoopAuditFile = fopen("system\\GothicCoopAudit.log", "w");
        SYSTEMTIME st;
        GetLocalTime(&st);
        AuditOut("Selbstpruefung GothicCoop gegen die Engine, %04d-%02d-%02d %02d:%02d:%02d (Fassung %s)",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, COOP_FASSUNG);

        // --- 1. Speicher gegen Datei ---------------------------------------------------------
        char path[MAX_PATH];
        GetModuleFileNameA(NULL, path, MAX_PATH);
        std::vector<unsigned char> file;
        DWORD textVa = 0, textLen = 0;
        if (!AuditScan(file, textVa, textLen)) {
            AuditOut("FEHLER: %s - Vergleich entfaellt", AuditError.c_str());
            OthelloCompatLog("Selbstpruefung: %s - Vergleich entfaellt", AuditError.c_str());
            if (CoopAuditFile) fclose(CoopAuditFile);
            CoopAuditFile = NULL;
            return;
        }
        const unsigned char* image = (const unsigned char*)GetModuleHandleA(NULL);
        const IMAGE_SECTION_HEADER* text = AuditSection(image, ".text");
        const unsigned char* fil = &file[text->PointerToRawData];

        unsigned long nText = 0, nRd = 0;
        for (auto& e : AuditList)
            (e.kind == 'R' ? nRd : nText)++;
        AuditOut("\n== 1. Geaenderte Bereiche in %s .text: %lu (Spalten: Adresse, Laenge, Art, Ziel, Funktion)", path, nText);
        for (auto& e : AuditList) {
            if (e.kind == 'R')
                continue;
            char fn[160];
            AuditLabel(e.va, fn, sizeof(fn));
            const unsigned char* m = (const unsigned char*)e.va;
            const unsigned char* f = fil + (e.va - textVa);
            if (e.target)
                AuditOut("%08X %4u %-6s -> %08X %s  | %s", e.va, e.len, e.kind == 'C' ? "Aufruf" : "Sprung", e.target,
                    e.owner.c_str(), fn);
            else
                AuditOut("%08X %4u Bytes  Speicher %02X %02X %02X %02X %02X %02X | Datei %02X %02X %02X %02X %02X %02X  | %s",
                    e.va, e.len, m[0], m[1], m[2], m[3], m[4], m[5], f[0], f[1], f[2], f[3], f[4], f[5], fn);
        }
        AuditOut("Nach Ziel-Modul:");
        for (auto& o : AuditOwners)
            AuditOut("  %6lu  %s", o.second, o.first.c_str());

        // --- 2. Engine-Funktionen, die GT aufruft, und GT-Hooks --------------------------------
        std::vector<DWORD> targets;
        AuditCollectGtTargets(textVa, textVa + textLen, targets);
        for (auto& h : CoopFnNames)   // v43: alle GT-Haken (CoopHookTable.h)
            if (h.hook)
                targets.push_back(h.a);
        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end()), targets.end());

        const void* gtModule = ModuleOf((const void*)&CoopAuditOnce);
        unsigned long nSame = 0, nRedir = 0, nGt = 0, nStub = 0, nRepl = 0, nHandled = 0, nInner = 0, nFnInner = 0;
        std::vector<std::string> alarms;
        AuditOut("\n== 2. Von GT benutzte Engine-Funktionen und GT-Hooks: %u (je Funktion: Eingang, dann Aenderungen im Rumpf)",
            (unsigned)targets.size());
        for (DWORD t : targets) {
            const unsigned char* m = (const unsigned char*)t;
            const unsigned char* f = fil + (t - textVa);
            const CoopFnName* info = AuditFnInfo(t);
            const bool isHook = info && info->hook;
            const char* fname = info ? info->n : "?";
            const char* handled = CoopAuditHandledNote(t);
            if (!handled && CoopLegoFixedAt.count(t))
                handled = "LeGo-Haken davor, die Kette laeuft bis GT (kopierter GT-Sprung versetzt, P177, bzw. von der HookEngine versetzt, P295)";
            char line[512];
            if (memcmp(m, f, 16) == 0) {
                nSame++;
                _snprintf(line, sizeof(line), "%08X %s unveraendert%s", t, fname,
                    isHook ? (CoopHookOffForProfile(t) ? "  (GT-Hook absichtlich aus, B9/P454)" : "  (GT-Hook NICHT aktiv?)") : "");
            }
            else if (m[0] == 0xE9 || (m[0] == 0x68 && m[5] == 0xC3) || (m[0] == 0xFF && m[1] == 0x25)) {
                int hops = 0;
                const DWORD dest = AuditFollowJumps(t, &hops);
                char owner[MAX_PATH], stub[96];
                ModuleName((const void*)dest, owner, sizeof(owner));
                if (ModuleOf((const void*)dest) == gtModule) {
                    nGt++;
                    _snprintf(line, sizeof(line), "%08X %s GT-Hook vorn%s", t, fname, isHook ? "" : "  (?)");
                }
                else if (AuditStubKind(dest, stub, sizeof(stub))) {
                    nStub++;
                    _snprintf(line, sizeof(line), "%08X %s PLATZHALTER: Sprung nach %08X %s - %s%s%s", t, fname, dest, owner, stub,
                        handled ? " | behandelt: " : "", handled ? handled : "");
                }
                else {
                    if (!handled && isHook && CoopAuditReichtWeiter(dest))   // u299 (NB17)
                        handled = "SaveBoost davor, reicht an die Kette weiter (NB17)";
                    nRedir++;
                    _snprintf(line, sizeof(line), "%08X %s umgeleitet nach %08X %s (%d Sprung/Spruenge)%s%s%s", t, fname, dest, owner,
                        hops, isHook ? "  FREMDER HOOK VOR GT" : "", handled ? " | behandelt: " : "", handled ? handled : "");
                }
            }
            else {
                nRepl++;
                _snprintf(line, sizeof(line), "%08X %s ERSETZT: Speicher %02X %02X %02X %02X %02X %02X, Datei %02X %02X %02X %02X %02X %02X%s%s",
                    t, fname, m[0], m[1], m[2], m[3], m[4], m[5], f[0], f[1], f[2], f[3], f[4], f[5],
                    handled ? " | behandelt: " : "", handled ? handled : "");
            }
            line[sizeof(line) - 1] = 0;
            AuditOut("  %s", line);
            // v43: Aenderungen im Rumpf (nach den ersten 16 Bytes bis zum naechsten Funktionsanfang)
            const DWORD end = AuditFnEnd(t);
            unsigned long inner = 0;
            for (auto& e : AuditList) {
                if (e.kind == 'R' || e.va < t + 16 || e.va >= end)
                    continue;
                inner++;
                const char* known = CoopAuditInnerNote(e.va);
                if (e.target)
                    AuditOut("      +0x%X %s -> %s+0x%X%s%s", e.va - t, e.kind == 'C' ? "Aufruf" : "Sprung", e.owner.c_str(), e.off,
                        known ? " | bekannt: " : "", known ? known : "");
                else
                    AuditOut("      +0x%X %u Bytes geaendert%s%s", e.va - t, e.len, known ? " | bekannt: " : "", known ? known : "");
            }
            if (inner) {
                nInner += inner;
                nFnInner++;
            }
            if (handled)
                nHandled++;
            const bool alarm = (strstr(line, "PLATZHALTER") || strstr(line, "ERSETZT") ||
                strstr(line, "FREMDER HOOK") || strstr(line, "NICHT aktiv")) && !handled;
            if (alarm)
                alarms.push_back(line);
        }

        // --- 3. Verlegte Felder ---------------------------------------------------------------
#if ENGINE == Engine_G1   // u20: Othellos Feld-Verlegungen (G1-Befehlsstellen) - in G2 nicht
        AuditOut("\n== 3. Felder, die Othello verlegt (Engine-Befehle lesen)");
        static const struct { DWORD insn; const char* name; } fields[] = {
            { 0x006D76A1, "oCWorld::voblist" }, { 0x006D76F9, "oCWorld::voblist_npcs" },
            { 0x006D7722, "oCWorld::voblist_items" } };
        for (auto& fd : fields) {
            const unsigned char* p = (const unsigned char*)fd.insn;
            const unsigned char* q = fil + (fd.insn - textVa);
            AuditOut("  %-24s Datei +%04X, Speicher +%04X", fd.name, *(const DWORD*)(q + 2), *(const DWORD*)(p + 2));
        }
        {
            const unsigned char* p = (const unsigned char*)0x0068B9B2;
            const unsigned char* q = fil + (0x0068B9B2 - textVa);
            AuditOut("  %-24s Datei +%04X, Speicher +%04X (0x0068B9B2)", "oCNpc::guildTrue",
                *(const DWORD*)(q + 2), *(const DWORD*)(p + 2));
        }
#else
        AuditOut("\n== 3. (verlegte Felder nur unter Othello/Gothic 1)");
#endif

        // --- 4. .rdata (v43): vtable-Plaetze und Konstanten -----------------------------------
        AuditOut("\n== 4. Geaenderte Eintraege in .rdata (ohne Importtabelle): %lu", nRd);
        for (auto& e : AuditList) {
            if (e.kind != 'R')
                continue;
            char line[400];
            AuditEntryLine(e, line, sizeof(line));
            AuditOut("  %s", line);
        }
        AuditOut("Nach Ziel-Modul:");
        for (auto& o : AuditRdOwners)
            AuditOut("  %6lu  %s", o.second, o.first.c_str());
        AuditOut("\nFingerabdruck: .text %08lX, .rdata %08lX; GT-Haken aktiv %lu von %lu", AuditHash, AuditRdHash,
            AuditHooksActive, AuditHooksTotal);

        if (CoopAuditFile) fclose(CoopAuditFile);
        CoopAuditFile = NULL;

        OthelloCompatLog("Selbstpruefung: %lu geaenderte Bereiche in der Engine; GT nutzt %u Engine-Funktionen/Hooks:"
            " unveraendert %lu, umgeleitet %lu, GT-Hook vorn %lu, PLATZHALTER %lu, ERSETZT %lu (behandelt %lu)"
            " - Details system\\GothicCoopAudit.log", nText, (unsigned)targets.size(),
            nSame, nRedir, nGt, nStub, nRepl, nHandled);
        OthelloCompatLog("Selbstpruefung (v43): .text nach Verursacher: %s", AuditOwnerList(AuditOwners).c_str());
        OthelloCompatLog("Selbstpruefung (v43): .rdata %lu Eintraege: %s", nRd, AuditOwnerList(AuditRdOwners).c_str());
        OthelloCompatLog("Selbstpruefung (v43): GT-Haken aktiv %lu von %lu (davon %lu hinter einem LeGo-Haken, P191; %lu in Othello anders geloest, P463); %lu der von GT"
            " benutzten Funktionen haben Aenderungen im Rumpf (%lu Stellen); Fingerabdruck .text %08lX, .rdata %08lX", AuditHooksActive,
            AuditHooksTotal, AuditHooksBehindLego, AuditHooksAnders, nFnInner, nInner, AuditHash, AuditRdHash);
        for (auto& a : alarms)
            OthelloCompatLog("  ALARM (unbehandelt): %s", a.c_str());
        if (alarms.empty())
            OthelloCompatLog("  keine unbehandelten Platzhalter, Ersetzungen oder fremden Hooks vor GT");
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)

    int CoopLegoFixed = 0;
    void CoopLegoNoteEntries() {}
    int CoopLegoFixAt(DWORD, const unsigned char*, DWORD, char* how, size_t hn) { _snprintf(how, hn, "Selbstpruefung aus"); return 0; }
    bool CoopLegoFirstEntry(DWORD&, DWORD&, const char*&) { return false; }
    void CoopLegoFixPulse() {}
    void CoopAuditOnce() {}
    json CoopAuditSummaryJson(bool) { return json::object(); }
    void CoopAuditDumpToLog(const char*) {}

#endif
}
