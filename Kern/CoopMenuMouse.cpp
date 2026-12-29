// Supported with union (c) 2020 Union team
// Union SOURCE file

namespace GOTHIC_ENGINE {

    // --- v57: Maus in Gothics Menues (20.10.2026) -----------------------------------------------------------------------
    //
    // Nutzer: "im Menue soll die Maus verfuegbar sein, vielleicht hilft da GRawInput der auch fuer die advanced Inventory
    // verwendet wird"; Zeiger: Othellos OTHELLO_CURSOR.TGA. Gilt fuer jedes Gothic-Menue (Hauptmenue, Einstellungen, COOP,
    // Laden/Speichern, Spielmenue mit Esc). Geprueft am Speicherabbild:
    //
    // Gothic selbst (allgemein, G1-Engine): zCMenu::HandleFrame (0x004CF470) -> zCInputCallback::GetInput (0x006FB9D0) holt
    // eine Taste je Bild aus dem Tastenpuffer und schickt bei eingeschalteter Maus (enableMouse=1) zusaetzlich 0x802 (links),
    // 0x804 (rechts), 0x809/0x80A (Rad). zCMenu::HandleEvent (0x004CEE10, Othello leitet ueber +0x9CEE0 weiter) macht daraus
    // RETURN (auf dem gerade markierten Eintrag), ESCAPE, UP, DOWN. Es fehlen Zeiger und "Eintrag unter der Maus". Ausserdem
    // feuert 0x804 in jedem Bild, solange rechts gehalten wird: GetInput vergleicht mit dem Vorzustand von LINKS (0x008DE1B0),
    // und die Knopfzustaende 0x0086CCB8/0x0086CCC0 setzt nur ein Maus-Ereignis (0x004C800A) - ein Rechtsklick konnte also
    // mehrere Menue-Ebenen schliessen.
    //
    // Neu:
    //  - Zeiger frei (nur mit GRawInput, Othello): system\DINPUT.dll setzt den Windows-Zeiger jedes Bild in die Fenstermitte,
    //    ausser ein Rueckruf aus RegisterWrapCheck (Export, stdcall, 0x1000A1F0, std::list) gibt false zurueck (Schleife bei
    //    +0x7D10: erstes false -> nicht zentrieren). Othello meldet dort seine Fenster an (Inventar); wir melden "Menue offen".
    //  - Zeiger zeichnen: eigenes zCView mit OTHELLO_CURSOR.TGA (Speicher von Gothics operator new 0x0054EBA0, wird nie
    //    freigegeben), Kind von screen mit stayOnTop (zCView::InsertItem 0x00701EA0, Flag 0x800 - spaeter geoeffnete Menues
    //    liegen darunter). zCMenu::Render (0x004D0DA0) zeichnet screen; Union ruft Game_MenuLoop erst danach - die neue Lage
    //    erscheint im naechsten Bild. Ohne offenes Menue (Game_Loop) und beim Laden wird es entfernt (RemoveItem 0x007020E0).
    //  - Ueberfahren (nur wenn die Maus sich bewegt): Eintrag unter dem Zeiger (pposx/pposy/psizex/psizey, CalcPixelPos rechnet
    //    absolut) markieren wie zCMenu::NextOption (0x004CEAA0): SetIsActive(0), HandleLeaveItem (vtable +8), m_mainSel,
    //    HandleEnterItem (+4), SetIsActive(1) bei cursorEn; dazu browseSnd wie HandleEvent (zsound vtable +0x28). Ein
    //    Wahlfeld/Regler hinter einem Text mit IT_EFFECTS_NEXT (0x80) markiert den Text (HandleEvent wirkt dann aufs naechste).
    //  - Linksklick: Gothics 0x802 abgeschaltet (Vorzustand 0x008DE1B0 = 1; nur GetInput liest ihn), wir legen selbst eine Taste
    //    in den Tastenpuffer (zCArray<int> 0x0086D2DC wie zCInput_Win32 bei 0x004C7DD1, Vergroessern mit Gothics AllocDelta
    //    0x00417FA0): Eintrag -> RETURN, Auswahlfeld -> SPACE (= rechts mit Umlauf; SPACE ist keyWeapon, laeuft in HandleEvent
    //    den Rohweg), Regler -> LEFT/RIGHT je nach Haelfte. Klick ins Leere tut nichts. GD3D11 (g1_avx2) reicht GetKey durch.
    //  - Rechtsklick: bleibt Gothics 0x804 (= ESCAPE), aber nur einmal je Klick (rechter Zustand nach jedem Menuebild auf 0).
    //  - Rad: bleibt Gothics 0x809/0x80A (hoch/runter).
    //  - Texteingabe (zCMenuItemInput::Run meldet das Eingabefeld als Empfaenger an, GetEnableHandleEvent 0x006FB970 = 1):
    //    kein Markieren; ein Linksklick schickt RETURN (= Eingabe fertig).
    // Gothic.ini [GOTHICCOOP]: coopMenuMouse=0 schaltet nur die Maus in den Menues ab (Inventar, Truhen, Pluendern und Handel behalten sie);
    // coopMenuCursor (Textur), coopMenuCursorSize (Pixel, 0 = auto).
    //
    // v86 (Nutzer 22.10.2026: "Wenn eine Option gewaehlt ist, soll diese gewaehlt werden, auch wenn die Maus nicht draufzeigt.
    // Wenn man eine Option z. B. mit Mausrad oder Hoch/Runter waehlt, dann soll Linksklick das auswaehlen, auch wenn die Maus auf
    // etwas anderes zeigt"): Hat der Spieler im aktiven Menue selbst gewaehlt - Rad/Pfeiltasten (m_mainSel aendert sich ohne GT)
    // oder Ueberfahren mit bewegter Maus -, gilt ein Linksklick dem markierten Eintrag, wo der Zeiger auch steht (Wertfeld des
    // markierten Eintrags: wie bisher zurueck/weiter je Haelfte). Schutz: in einem gerade geoeffneten Menue zaehlt die
    // Vorauswahl erst nach eigener Wahl dort - sonst loeste ein schneller zweiter Klick nach "Gothic beenden" das vorgewaehlte
    // "Ja" aus. Ohne eigene Wahl wie bisher: Eintrag unter dem Zeiger, Klick ins Leere tut nichts. Allgemein G1.

    void CoopMenuMousePulse();
    void CoopMenuMouseHide();
    void CoopMenuMouseGameFrame();

#if COOP_BUILD(Mouse)   // u3: bis u2 nur G1 - Freigabe je Engine in CoopCore.cpp

    static bool MouseInitDone = false;
    static bool MouseEnabled = true;
    static bool MouseWrapRegistered = false;
    static std::string MouseCursorTex = "OTHELLO_CURSOR.TGA";
    static int MouseCursorSize = 0;

    // u5: ohne Othello gibt es OTHELLO_CURSOR.TGA nicht - eigener Pfeil (tools\cursortex.py, assets\coop-cursor.tex), den GT als
    // GOTHICCOOP_CURSOR-C.TEX in Gothics Ordner fuer vorkompilierte Texturen legt (Gothic sucht zu NAME.TGA dort NAME-C.TEX)
    // u21 (Test u20, Nutzer: "als Mauszeiger ... den Standard-G2-Anzeigepfeil der Map ... so geneigt wie eine Maus"): der eigene
    // Pfeil ist jetzt Gothics Spielerpfeil der Karte (O-C.TEX aus Gothic 2, 30 Grad gegen den Uhrzeigersinn gedreht, 64 x 64).
    // Seine Spitze liegt nicht genau oben links - der Zeiger rueckt um CoopCursorHotX/HotY (Texturpixel, auf die Zeigergroesse
    // umgerechnet), damit der Klick an der Spitze sitzt. u22 (Nutzer: "leicht kleiner und am besten mit einem leichten Rand"):
    // dunkler Umriss in der Textur, Groesse Bildhoehe / 36 statt / 30.
#include "CoopCursorTex.h"
#include "CoopCursorOthTex.h"   // u298 (P411): Ersatz fuer OTHELLO_CURSOR.TGA, Spitze an Othellos Stelle (tools\cursortex.py --spitze)
    static const char* const MOUSE_CURSOR_OWN = "GOTHICCOOP_CURSOR.TGA";
    static bool MouseCursorOwn = false;

    // u288 (P372, Nutzer 18.11.: "Ich moechte, dass du die Maus ersetzt mit der Standard-Gothic-1-Maus, die wir fuer Coop da haben"): auch
    // unter Othello zeichnet GT seinen eigenen Pfeil (GOTHICCOOP_CURSOR wie in Gothic 1 und Gothic II) statt Othellos OTHELLO_CURSOR.TGA.
    // Othellos eigene Fenster (Inventar, B-Fenster) zeichnen ihren Zeiger selbst. Gothic.ini [GOTHICCOOP] coopMenuCursor stellt ihn um.
    // u298 (P411): auch Othellos Fenster zeigen jetzt GTs Pfeil (Haken auf zCTexture::Load, Abschnitt "Othellos Zeiger" unten);
    // Gothic.ini [GOTHICCOOP] coopOthelloCursor=0 behaelt dort Othellos Zeiger
    static std::string MouseCursorDefault() {
        return MOUSE_CURSOR_OWN;
    }
    static zCView* MouseView = NULL;
    static volatile bool MouseMenuOn = false;
    static volatile DWORD MouseMenuTick = 0;
    static int MouseLastX = -1, MouseLastY = -1;
    static bool MouseLeftWas = false;
    static volatile bool MouseOwnsClicks = false;   // u8b: GT steuert im aktiven Menue die Linksklicks (G2A: GetKey-Haken)
    // u298 (P410): Zustand der Inventar-Maus (Abschnitt "Inventar-Maus" unten) - hier oben, weil der GetKey-Haken ihn braucht
    static bool InvMouseOn = false;                   // GT zeigt in Inventar/Handel den Zeiger und steuert die Maus
    static volatile bool InvMouseOwnsClicks = false;  // G2A: GT steuert dort die Linksklicks (GetKey-Haken)
    static volatile DWORD InvMouseTick = 0;
    static volatile int InvMouseX = -1, InvMouseY = -1;   // Zeigerlage (Bildpunkte in screen) des letzten Spielbilds
    static bool InvMouseClickKey();    // G2A-GetKey-Haken: true = Gothic bekommt den Klick mit dem gewaehlten Feld
    static void InvMouseFrame();       // CoopMenuMouseGameFrame
    static zCMenu* MouseLoggedMenu = NULL;
    static int MouseClicksLogged = 0;
    static const char* MouseHiddenWhy = NULL;   // v58: warum der Zeiger gerade nicht gezeigt wird (einmal je Wechsel ins Log)
    static bool MouseShownLogged = false;
    static int MouseReorderLogged = 0;
    // v86: eigene Wahl im aktiven Menue (Rad/Pfeiltasten/Ueberfahren) - dann gilt der Linksklick dem markierten Eintrag
    static zCMenu* MouseSelMenu = NULL;    // Menue, fuer das MouseSelSeen/MouseUserSel gelten (NULL = kein Menue offen)
    static int MouseSelSeen = -1;          // m_mainSel beim letzten Menuebild
    static DWORD MouseSelSince = 0;        // seit wann dieses Menue aktiv ist
    static bool MouseUserSel = false;
    static int MouseUserSelLogged = 0;
    static unsigned MouseSelectSeq = 0;    // v93: jede Markierung durch die Maus (Liste "Spielstand waehlen": kein Blaettern)
    // v99 (H27c): Tagebuch - siehe MouseListWatch
    static bool MouseSwallowLeft = false;     // nach einem Klick, den GT umsetzt: Gothics Linksklick aus, bis der Knopf los ist
    static zCMenuItem* MouseListRun = NULL;   // Themenliste, deren Schleife (zCMenuItemList::Run) laeuft
    static DWORD MouseListLostSince = 0;      // seit wann sie weder oben liegt noch ein Thema offen ist

    unsigned CoopMenuMouseSelectSeq() {
        return MouseSelectSeq;
    }

    static void MouseLog(const char* fmt, ...) {
        char buf[700];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        OthelloCompatLog("[%lld s, %s] Men" COOP_UE "-Maus: %s", DiagSeconds(), DiagRole(), buf);
    }

    static void MouseDumpScreen(zCMenu* menu, const char* why);
    static DWORD MouseDiagStart = 0;   // v61: erster Menue-Takt (Start der Lebenslauf-Diagnose, 60 s)

    // GRawInput fragt das jedes Bild ab: false = Zeiger nicht in die Fenstermitte setzen (true laesst andere Rueckrufe,
    // z. B. Othellos Inventar, weiter entscheiden)
    static bool __cdecl MouseWrapCheck() {
        if (MouseMenuOn && GetTickCount() - MouseMenuTick < 500)
            return false;
        // v61-Diagnose ("beim Start nur Hintergrundbild, Hauptmenue erst nach Esc"): GRawInput fragt auch ohne Menue - in der
        // ersten Minute alle 2 s melden, wenn kein Menue aktiv ist (Spiel ohne Welt = Hintergrund-/Schwarzbild)
        if (MouseDiagStart && GetTickCount() - MouseDiagStart < 60000 && !zCMenu::GetActive()) {
            static DWORD last = 0;
            if (GetTickCount() - last > 2000) {
                last = GetTickCount();
                MouseDumpScreen(NULL, "kein Men" COOP_UE " aktiv");
            }
        }
        return true;
    }

    static void MouseInit() {
        if (MouseInitDone)
            return;
        MouseInitDone = true;
        MouseCursorTex = IniStr("coopMenuCursor", MouseCursorDefault().c_str());
        MouseCursorSize = IniInt("coopMenuCursorSize", 0);
        // u171: in Aufnahmen steuert die Vorfuehrung das Menue (CoopShow.cpp) - die Maus des Nutzers ueber dem Fenster verschob sonst die
        // Markierung (Probe 04.11. 17:20: "Neues Spiel" nicht erreicht)
        if (CoopRecordMode()) {
            MouseEnabled = false;
            MouseLog("aus (Aufnahme, -coopaufnahme)");
            return;
        }
        MouseCursorOwn = !_stricmp(MouseCursorTex.c_str(), MOUSE_CURSOR_OWN);
        if (MouseCursorOwn) {
            std::string where;
            const bool ok = CoopAssetWrite(DIR_COMPILED_TEXTURES, "GOTHICCOOP_CURSOR-C.TEX", CoopCursorZtex, sizeof(CoopCursorZtex), where);
            MouseLog("eigener Zeiger %s: %s", ok ? "bereit" : "NICHT schreibbar", where.c_str());
        }
        typedef int(__stdcall* RegisterWrapCheckFn)(bool(__cdecl*)());
        HMODULE h = GetModuleHandleA("DINPUT.DLL");
        RegisterWrapCheckFn reg = h ? (RegisterWrapCheckFn)GetProcAddress(h, "RegisterWrapCheck") : NULL;
        if (reg) {
            reg(&MouseWrapCheck);
            MouseWrapRegistered = true;
        }
        MouseLog("an - Zeiger %s, Gr" COOP_OE "%se %s, GRawInput %s", MouseCursorTex.c_str(),
            "\xDF", MouseCursorSize > 0 ? std::to_string(MouseCursorSize).c_str() : "auto",
            MouseWrapRegistered ? "angemeldet (RegisterWrapCheck)" : "nicht gefunden - Zeiger evtl. in der Fenstermitte gefangen");
    }

    // u307 (P483, Nutzer 29.12.: "die Maus in den Menues soll optional sein, die Maus beim Inventar sollte bleiben"): Schalter Einstellungen > COOP (Gothic.ini coopMenuMouse).
    // Gilt sofort fuer Menues, Tagebuch und Coop-Fenster; Inventar, Truhen, Pluendern und Handel behalten die Maus immer
    static bool MenuMouseAn() {
        static DWORD gelesen = 0;
        static bool an = true;
        const DWORD jetzt = GetTickCount();
        if (!gelesen || jetzt - gelesen > 250) {
            gelesen = jetzt ? jetzt : 1;
            const bool neu = IniInt("coopMenuMouse", 1) != 0;
            if (neu != an)
                MouseLog("Maus in Menues %s (Gothic.ini [GOTHICCOOP] coopMenuMouse, P483)", neu ? "an" : "aus");
            an = neu;
        }
        return an;
    }

    static zCView* MouseCursorView() {
        if (MouseView)
            return MouseView;
        const unsigned int size = sizeof(zCView) + 0x20;
        void* mem = ((void*(__cdecl*)(unsigned int))CoopAddr::zOperatorNew)(size);   // Gothics operator new
        if (!mem)
            return NULL;
        memset(mem, 0, size);
        MouseView =::new (mem) zCView(0, 0, 256, 256, zTviewID::VIEW_ITEM);
        MouseView->InsertBack(zSTRING(MouseCursorTex.c_str()));
        zTRnd_AlphaBlendFunc blend = zRND_ALPHA_FUNC_BLEND;
        MouseView->SetAlphaBlendFunc(blend);
        MouseView->SetTransparency(255);
        MouseView->SetColor(zCOLOR(255, 255, 255, 255));
        MouseLog("Zeiger angelegt (%s, Textur %s)", MouseCursorTex.c_str(), MouseView->backTex ? "geladen" : "FEHLT");
        return MouseView;
    }

    // Taste in Gothics Tastenpuffer legen - wie zCInput_Win32 (0x004C7DD1); GetInput holt sie im naechsten Bild ab
    static void MousePushKey(int key) {
        int*& data = *(int**)CoopAddr::zCInput_Win32_keyBuffer;          // zCArray<int>: Daten +0, Platz +4, Anzahl +8
        int& alloc = *(int*)(CoopAddr::zCInput_Win32_keyBuffer + 4);
        int& num = *(int*)(CoopAddr::zCInput_Win32_keyBuffer + 8);
        if (alloc < num + 1)
            ((void(__thiscall*)(void*, int))CoopAddr::zCArray_int_AllocDelta)((void*)CoopAddr::zCInput_Win32_keyBuffer,
                alloc < 16 ? 16 : alloc / 2);   // zCArray<int>::AllocDelta
        if (!data || alloc < num + 1)
            return;
        data[num++] = key;
    }

    // u298 (P409, Nutzer 25.11.: "die Maus funktioniert nicht wenn man zwei mal auf den Speichern klicken moechte, das erste geht, doch das
    // Speichern abschliessen, geht nicht mit dem Klick"): wie MousePushKey, aber VORN im Puffer. Ein laufendes Eingabefeld (Speicherplatz:
    // zCMenuItemInput::Run -> zCMenuItem::Input, G1 0x004D4600, G2A 0x004E1550) dreht eine eigene Schleife: je Runde HandleFrame (GetInput
    // nimmt EINE Taste aus dem Puffer und gibt sie dem Feld, dessen HandleEvent nichts tut = Taste verloren), danach selbst GetKey(1, 1);
    // Ende bei 0x1C (RETURN). In G2A lag Gothics Klick (0x20C) schon im Puffer, GTs RETURN dahinter - die Schleife holte den 0x20C (GT macht
    // 0 daraus), das RETURN holte erst die naechste Runde GetInput -> weg. Vorn eingelegt holt die Schleife es selbst noch in dieser Runde.
    static void MousePushKeyFront(int key) {
        int*& data = *(int**)CoopAddr::zCInput_Win32_keyBuffer;          // zCArray<int>: Daten +0, Platz +4, Anzahl +8
        int& alloc = *(int*)(CoopAddr::zCInput_Win32_keyBuffer + 4);
        int& num = *(int*)(CoopAddr::zCInput_Win32_keyBuffer + 8);
        if (alloc < num + 1)
            ((void(__thiscall*)(void*, int))CoopAddr::zCArray_int_AllocDelta)((void*)CoopAddr::zCInput_Win32_keyBuffer,
                alloc < 16 ? 16 : alloc / 2);   // zCArray<int>::AllocDelta
        if (!data || alloc < num + 1)
            return;
        if (num > 0)
            memmove(data + 1, data, num * sizeof(int));
        data[0] = key;
        num++;
    }

    // u8b: G2A - Gothics Linksklick-Code 0x20C (aus zCInput_Win32::ProcessInputEvents) nicht ans Menue geben, solange GT dort die
    // Klicks steuert; GT setzt den Klick selbst um (Eintrag unter dem Zeiger, Wertfeld-Haelften, v86). Nur bei offenem Menue
    // (Takt juenger als 0,5 s) - im Spiel bleibt der Code bei Gothic. G1: kein Haken (CoopAddr.h zCInput_Win32_GetKey = 0; dort
    // schaltet der Merker zCInputCallback_prevMouseLeft Gothics Klick ab).
    // u298 (P410): auch in Inventar/Handel (kein Menue) - dort laeuft Gothics Klick nur, wenn der Zeiger ein Feld trifft; GT macht das Feld
    // vorher zum gewaehlten (und sein Fenster aktiv), Gothic fuehrt dann die Aktion aus (G2A: keyAction hat Maus links, 0x20C)
    unsigned short __fastcall zCInput_Win32_GetKey_Coop(void* _this, void* edx, int a, int b);
    CInvoke<unsigned short(__thiscall*)(void*, int, int)> Ivk_zCInput_Win32_GetKey_Coop(CoopAddr::zCInput_Win32_GetKey,
        &zCInput_Win32_GetKey_Coop, CoopAddr::zCInput_Win32_GetKey ? COOP_IVK(Mouse) : IVK_DISABLED);
    unsigned short __fastcall zCInput_Win32_GetKey_Coop(void* _this, void* edx, int a, int b) {
        const unsigned short k = Ivk_zCInput_Win32_GetKey_Coop(_this, a, b);
        if (k == 0x20C && MouseEnabled && MouseOwnsClicks && MouseMenuOn && GetTickCount() - MouseMenuTick < 500) {
            static int logged = 0;
            if (logged < 3) {
                logged++;
                MouseLog("Gothics Linksklick (0x20C) im Men" COOP_UE " abgefangen - GT setzt den Klick um");
            }
            return 0;
        }
        if (k == 0x20C && MouseEnabled && InvMouseOwnsClicks && GetTickCount() - InvMouseTick < 500)   // u298 (P410)
            return InvMouseClickKey() ? k : 0;
        return k;
    }

    // --- u22: markierter Eintrag gruen statt leuchtend ---------------------------------------------------------------------
    // Nutzer (Test u21): "die Elemente, auf die man mit der Maus geht, sollen gruen angezeigt werden statt aufleuchten".
    // Engine (G2A wie G1, Speicherabbild): zCMenuItem::UpdateFX (G2A 0x004E1A60, G1 0x004D4AB0; aus DrawFront vor dem Schreiben
    // des Texts) setzt im Fenster des Eintrags (m_pInnerWindow) Schrift und Farbe: markiert (active) m_pFontSel (die leuchtende
    // _HI-Schrift) in Weiss, gesperrt m_pFontDis in Grau, sonst m_pFont in Weiss. GT hakt UpdateFX ein und setzt danach fuer einen
    // markierten Eintrag die normale Schrift in Gruen. Die Themenlisten des Tagebuchs schreiben ihre Zeilen selbst
    // (zCMenuItemList::DrawFront: die markierte Zeile mit m_pFontHi) - dort setzt GT nach DrawFront die Zeile mit m_pFontHi auf
    // m_pFont in Gruen, alle anderen Zeilen in Weiss; jede Zeile mit eigener Farbe (zCViewText colored = 1 - zCView::BlitText setzt
    // die Fensterfarbe je Zeile, ohne das bliebe das Gruen fuer die folgenden Zeilen stehen). Nur ohne Othello (Othellos Menues bleiben, wie sie sind); Gothic.ini
    // [GOTHICCOOP] coopMenuGreen=0 schaltet es ab. Allgemein G1/G2.
    static int MouseGreenOn = -1;   // -1: noch nicht gelesen

    static bool MouseGreenWanted() {
        if (MouseGreenOn < 0)
            MouseGreenOn = !CoopProfileIsOthello() && IniInt("coopMenuGreen", 1) != 0 ? 1 : 0;
        return MouseGreenOn == 1;
    }

    // u23 (Nutzer: "vielleicht ein etwas intensiveres Gruen"): 45/235/45 statt 110/225/95; Gothic.ini [GOTHICCOOP]
    // coopMenuGreenColor = "R G B" stellt es ein
    static const zCOLOR& MouseGreenColor() {
        static zCOLOR c(45, 235, 45, 255);
        static bool read = false;
        if (!read) {
            read = true;
            int v[3] = { 45, 235, 45 };
            if (sscanf(IniStr("coopMenuGreenColor", "45 235 45").c_str(), "%d %d %d", &v[0], &v[1], &v[2]) == 3) {
                for (int& k : v)
                    k = k < 0 ? 0 : (k > 255 ? 255 : k);
                c = zCOLOR((unsigned char)v[0], (unsigned char)v[1], (unsigned char)v[2], 255);
            }
        }
        return c;
    }

    void __fastcall zCMenuItem_UpdateFX_Coop(zCMenuItem* _this, void* edx);
    // u64 (B9, nur Othello): unter Othello nicht einhaken - OTHELLO_ABI hakt UpdateFX schon ein, Gruen gilt nur ohne Othello
    CInvoke<void(__thiscall*)(zCMenuItem*)> Ivk_zCMenuItem_UpdateFX_Coop(CoopAddr::zCMenuItem_UpdateFX, &zCMenuItem_UpdateFX_Coop,
        CoopHookOffForProfile(CoopAddr::zCMenuItem_UpdateFX) ? IVK_DISABLED : COOP_IVK(Mouse));
    void __fastcall zCMenuItem_UpdateFX_Coop(zCMenuItem* _this, void* edx) {
        Ivk_zCMenuItem_UpdateFX_Coop(_this);
        if (!_this || !_this->active || !_this->m_bVisible || !_this->m_pInnerWindow || !MouseGreenWanted())
            return;
        if (_this->m_pFont)
            _this->m_pInnerWindow->SetFont(_this->m_pFont);
        _this->m_pInnerWindow->SetFontColor(MouseGreenColor());
    }

    void __fastcall zCMenuItemList_DrawFront_Coop(zCMenuItemList* _this, void* edx);
    CInvoke<void(__thiscall*)(zCMenuItemList*)> Ivk_zCMenuItemList_DrawFront_Coop(CoopAddr::zCMenuItemList_DrawFront,
        &zCMenuItemList_DrawFront_Coop, CoopHookOffForProfile(CoopAddr::zCMenuItemList_DrawFront) ? IVK_DISABLED : COOP_IVK(Mouse));   // u64 (B9)
    void __fastcall zCMenuItemList_DrawFront_Coop(zCMenuItemList* _this, void* edx) {
        Ivk_zCMenuItemList_DrawFront_Coop(_this);
        if (!_this || !_this->m_pInnerWindow || !_this->m_pFontHi || !_this->m_pFont || !MouseGreenWanted())
            return;
        static const zCOLOR white(255, 255, 255, 255);
        int guard = 0;
        for (auto* n = _this->m_pInnerWindow->textLines.GetNextInList(); n && guard < 512; n = n->GetNextInList(), guard++) {
            zCViewText* t = n->GetData();
            if (!t)
                continue;
            if (t->font == _this->m_pFontHi) {
                t->font = _this->m_pFont;
                t->color = MouseGreenColor();
            }
            else
                t->color = white;   // Gothics Listenfarbe; CreateText nimmt sonst die Fensterfarbe, die nach dem Gruen stehen bleibt
            t->colored = 1;
        }
    }

    // --- u23: Auswahlfelder mit "<" und ">" --------------------------------------------------------------------------------
    // Nutzer (Test u22): "Pfeile, wo man nach links und rechts scrollen kann, die z. B. so aussehen: < > - damit man weiss, dass man
    // wechseln kann". Engine (G2A wie G1): zCMenuItemChoice::DrawFront (G2A 0x004E4C20, G1 0x004D79E0) leert das Fenster des Felds
    // (m_pInnerWindow), setzt Schrift/Farbe (UpdateFX) und schreibt den gewaehlten Wert - mit IT_TXT_CENTER mittig (PrintCXY),
    // sonst 20 Pixel vom linken Rand, mehrzeilig (0x800) ueber Printwin. GT schreibt danach in dieselbe Zeile "<" an den linken und
    // ">" an den rechten Rand (3 Pixel Abstand), nur bei mindestens zwei Werten, nicht gesperrt, nicht mehrzeilig. Farbe: wie der
    // Wert; gruen, wenn die Zeile markiert ist (das Feld selbst oder der Eintrag direkt davor, wie bei IT_EFFECTS_NEXT). Neue Texte
    // behalten ihre Farbe (zCView::CreateText: colored = 1 mit der Fensterfarbe beim Schreiben). Klicks: links/rechts der Mitte
    // schalteten schon seit v62 zurueck/weiter. Nur ohne Othello; Gothic.ini [GOTHICCOOP] coopMenuArrows=0 schaltet es ab.
    // Allgemein G1/G2.
    static int MouseArrowsOn = -1;

    static bool MouseArrowsWanted() {
        if (MouseArrowsOn < 0)
            MouseArrowsOn = !CoopProfileIsOthello() && IniInt("coopMenuArrows", 1) != 0 ? 1 : 0;
        return MouseArrowsOn == 1;
    }

    static bool MouseChoiceRowSelected(zCMenuItem* it) {
        zCMenu* m = zCMenu::GetActive();
        if (!m)
            return false;
        const int sel = m->m_mainSel, n = m->m_listItems.GetNum();
        if (sel < 0 || sel >= n)
            return false;
        return m->m_listItems[sel] == it || (sel + 1 < n && m->m_listItems[sel + 1] == it);
    }

    // u24 (Test u23, Nutzer: "die Pfeile bei der Auswahl bleiben gruen, sobald man einmal mit der Maus rueber geht"): Gothic
    // zeichnet ein Auswahlfeld nur neu, wenn sich an ihm etwas aendert (DrawFront aus ToggleValue/InitMenuItem/SetIsActive) -
    // wandert die Markierung zur naechsten Zeile, wird nur der Eintrag davor neu gezeichnet, die Pfeile blieben gruen. GT merkt
    // sich je Feld, ob die Pfeile gruen gezeichnet sind, und ruft in jedem Menuebild DrawFront (vtable) fuer jedes Feld, dessen
    // Zeile inzwischen anders markiert ist (MouseChoiceRefresh). Gilt auch fuer Tasten und Rad.
    static std::map<zCMenuItem*, int> MouseChoiceDrawn;   // Feld -> Pfeile gruen (1) oder nicht (0)

    void __fastcall zCMenuItemChoice_DrawFront_Coop(zCMenuItemChoice* _this, void* edx);
    CInvoke<void(__thiscall*)(zCMenuItemChoice*)> Ivk_zCMenuItemChoice_DrawFront_Coop(CoopAddr::zCMenuItemChoice_DrawFront,
        &zCMenuItemChoice_DrawFront_Coop, CoopHookOffForProfile(CoopAddr::zCMenuItemChoice_DrawFront) ? IVK_DISABLED : COOP_IVK(Mouse));   // u64 (B9)
    void __fastcall zCMenuItemChoice_DrawFront_Coop(zCMenuItemChoice* _this, void* edx) {
        Ivk_zCMenuItemChoice_DrawFront_Coop(_this);
        zCView* w = _this ? _this->m_pInnerWindow : NULL;
        if (_this)
            MouseChoiceDrawn.erase(_this);
        if (!w || !_this->m_bVisible || (_this->m_parItemFlags & 0x800) || !MouseArrowsWanted())   // 0x800: mehrzeilig
            return;
        if (_this->GetIsDisabled() || _this->GetNumOptions() < 2)
            return;
        const int fy = w->FontY();
        if (fy <= 0 || fy >= 8192)
            return;
        int y = -1;   // Zeile des Werts
        for (auto* n = w->textLines.GetNextInList(); n && y < 0; n = n->GetNextInList())
            if (zCViewText* t = n->GetData())
                y = t->posy;
        if (y < 0)
            y = (_this->m_parItemFlags & IT_TXT_CENTER) ? (8192 - fy) / 2 : 0;
        const zCOLOR base = w->fontColor;
        zSTRING l("<"), r(">");
        const int gap = w->anx(3);
        const bool green = MouseChoiceRowSelected(_this) && MouseGreenWanted();
        w->SetFontColor(green ? MouseGreenColor() : base);
        w->Print(gap, y, l);
        w->Print(8192 - w->FontSize(r) - gap, y, r);
        w->SetFontColor(base);
        MouseChoiceDrawn[_this] = green ? 1 : 0;
    }

    // u24: Felder im aktiven Menue neu zeichnen, deren Zeile anders markiert ist als beim letzten Zeichnen
    static void MouseChoiceRefresh(zCMenu* menu) {
        if (MouseChoiceDrawn.empty() || !menu)
            return;
        typedef void(__thiscall* VoidFn)(zCMenuItem*);
        for (int i = 0; i < menu->m_listItems.GetNum(); i++) {
            zCMenuItem* it = menu->m_listItems[i];
            auto f = it ? MouseChoiceDrawn.find(it) : MouseChoiceDrawn.end();
            if (f == MouseChoiceDrawn.end() || !it->ondesk)
                continue;
            const int want = MouseChoiceRowSelected(it) && MouseGreenWanted() ? 1 : 0;
            if (f->second != want)
                ((VoidFn)(*(DWORD**)it)[CoopAddr::vtslot_zCMenuItem_DrawFront / 4])(it);   // zCMenuItemChoice::DrawFront
        }
    }

    static bool MouseInRect(zCView* v, int x, int y) {
        return v && v->ondesk && v->psizex > 0 && v->psizey > 0 &&
            x >= v->pposx && y >= v->pposy && x < v->pposx + v->psizex && y < v->pposy + v->psizey;
    }

    // Eintrag unter dem Zeiger: Index des waehlbaren Eintrags; valueIdx = Wahlfeld/Regler dahinter (IT_EFFECTS_NEXT), sonst -1
    static int MouseHit(zCMenu* menu, int x, int y, int& valueIdx) {
        valueIdx = -1;
        const int n = menu->m_listItems.GetNum();
        for (int i = n - 1; i >= 0; i--) {   // spaeter eingefuegt = obenauf
            zCMenuItem* it = menu->m_listItems[i];
            if (!MouseInRect(it, x, y))
                continue;
            if (it->GetIsSelectable())
                return i;
            if (i > 0) {
                zCMenuItem* label = menu->m_listItems[i - 1];
                // Wahlfeld/Regler hinter IT_EFFECTS_NEXT - oder (v61, Test v60: "die Auswahlfelder auch anklickbar, nicht nur der
                // Text") ein Eingabe-/Auswahl-/Reglerfeld in derselben Zeile wie der waehlbare Eintrag davor: die Beschriftung
                // eines Eingabefelds startet es mit SEL_ACTION_STARTITEM (RETURN), hat aber kein IT_EFFECTS_NEXT
                const bool valueType = it->m_parType == MENU_ITEM_INPUT || it->m_parType == MENU_ITEM_CHOICEBOX || it->m_parType == MENU_ITEM_SLIDER;
                const bool sameRow = label && label->psizey > 0 &&
                    it->pposy < label->pposy + label->psizey && label->pposy < it->pposy + it->psizey;
                if (label && label->GetIsSelectable() && ((label->m_parItemFlags & IT_EFFECTS_NEXT) || (valueType && sameRow))) {
                    valueIdx = i;
                    return i - 1;
                }
            }
        }
        // u289 (P374, Othello-Test u288 18.11.: "wenn ich z. B. ueber die Auftraege gehe, dann bewegt sich die Auswahl der Menues links";
        // Log: "Tagebuch: Zeiger auf MENU_ITEM_SEL_MISSIONS_FAILED - Esc an die Liste", waehrend der Zeiger ueber der Themenliste stand):
        // die Zeilen-Regel von u267 nahm im Tagebuch den Reiter derselben Hoehe, sobald der Zeiger ueber der Liste in der Mitte kein Thema
        // traf (unter dem letzten Thema, neben den Zeilen) - die Kategorie wechselte, eine laufende Liste bekam Esc. Menues mit Themenliste
        // (MENU_ITEM_LISTBOX: das Tagebuch) nehmen die Regel nicht. Allgemein G1/G2 (seit u267)
        for (int i = 0; i < n; i++)
            if (menu->m_listItems[i] && menu->m_listItems[i]->m_parType == MENU_ITEM_LISTBOX)
                return -1;
        // u267 (P326, Nutzer 15.11.: "in den Othello Einstellungen fuer Steuerung kann man die einzelnen Zeilen nicht anklicken"): kein
        // Eintrag unter dem Zeiger bzw. ein Wertefeld, dessen Beschriftung nicht direkt davor in der Liste steht (Othellos Tastenmenue) - dann
        // gilt der waehlbare Eintrag derselben Zeile (Hoehe ueberlappt), bei mehreren der waagrecht naechste; ein Wertefeld (Eingabe, Auswahl,
        // Regler) unter dem Zeiger in dieser Zeile wird valueIdx
        int best = -1, bestDx = 0x7FFFFFFF, under = -1;
        for (int i = 0; i < n; i++) {
            zCMenuItem* it = menu->m_listItems[i];
            if (!it || !it->ondesk || it->psizey <= 0 || y < it->pposy || y >= it->pposy + it->psizey)
                continue;
            if (!it->GetIsSelectable()) {
                if (MouseInRect(it, x, y) && (it->m_parType == MENU_ITEM_INPUT || it->m_parType == MENU_ITEM_CHOICEBOX || it->m_parType == MENU_ITEM_SLIDER))
                    under = i;
                continue;
            }
            const int dx = x < it->pposx ? it->pposx - x : (x >= it->pposx + it->psizex ? x - (it->pposx + it->psizex) + 1 : 0);
            if (dx < bestDx) {
                bestDx = dx;
                best = i;
            }
        }
        if (best >= 0 && under >= 0)
            valueIdx = under;
        return best;
    }

    static void MouseBrowseSound() {
        if (zCMenu::browseSnd && zsound) {
            typedef int(__thiscall* PlayFn)(void*, zCSoundFX*, int);
            ((PlayFn)(*(DWORD**)zsound)[0x28 / 4])(zsound, zCMenu::browseSnd, 0);
        }
    }

    // wie zCMenu::NextOption (0x004CEAA0), nur mit festem Ziel
    static void MouseSelect(zCMenu* menu, int idx) {
        const int n = menu->m_listItems.GetNum();
        if (idx < 0 || idx >= n || idx == menu->m_mainSel)
            return;
        MouseSelectSeq++;
        zCMenuItem* now = menu->m_listItems[idx];
        if (!now || !now->GetIsSelectable())
            return;
        typedef int(__thiscall* ItemFn)(zCMenu*, zCMenuItem*);
        const int old = menu->m_mainSel;
        if (old >= 0 && old < n && menu->m_listItems[old]) {
            zCMenuItem* was = menu->m_listItems[old];
            was->SetIsActive(0);
            ((ItemFn)(*(DWORD**)menu)[0x08 / 4])(menu, was);   // HandleLeaveItem
        }
        menu->m_mainSel = idx;
        ((ItemFn)(*(DWORD**)menu)[0x04 / 4])(menu, now);       // HandleEnterItem
        if (menu->cursorEn)
            now->SetIsActive(1);
        // v77 (Nutzer: "Vorschaubild der Savegames direkt anzeigen, wenn man mit der Maus rueber geht"): Gothics Ladefenster
        // (oCMenuSavegame, vtable 0x007D115C) wechselt Bild und Angaben nur in HandleEvent (0x0042C830, also nur per Taste):
        // m_selSlot (+0xCCC) aus dem markierten Eintrag (GetMenuItemSlotNr 0x0042D6E0), bei Wechsel HandleSlotChange (vtable
        // +0x48 - unter Othello OTHELLO_ABI+0xC2DE0, ruft das Original 0x0042C420 und setzt den Schwierigkeitsgrad). Allgemein G1.
        if (*(DWORD*)menu == CoopAddr::vt_oCMenuSavegame()) {
            int* selSlot = &((oCMenuSavegame*)menu)->m_selSlot;   // u3: SDK-Felder (+0xCCC/+0xCD0, in allen Engines gleich)
            const int oldSlot = *selSlot;
            ((oCMenuSavegame*)menu)->m_selSlotItemIndex = idx;
            typedef int(__thiscall* SlotNrFn)(zCMenu*, zCMenuItem*);
            *selSlot = ((SlotNrFn)CoopAddr::oCMenuSavegame_GetMenuItemSlotNr)(menu, now);
            if (*selSlot != oldSlot) {
                typedef void(__thiscall* SlotChangeFn)(zCMenu*, int);
                ((SlotChangeFn)(*(DWORD**)menu)[0x48 / 4])(menu, oldSlot);
            }
        }
        MouseBrowseSound();
    }

    // v62: Auswahlfeld/Regler, den ein Linksklick auf den (markierten) Eintrag sel umschaltet - wie zCMenu::HandleEvent: bei
    // IT_EFFECTS_NEXT das naechste Element, sonst das angeklickte Wertfeld selbst; NULL = RETURN schicken
    static zCMenuItem* MouseToggleTarget(zCMenu* menu, int sel, int valueIdx) {
        const int n = menu->m_listItems.GetNum();
        zCMenuItem* it = menu->m_listItems[sel];
        zCMenuItem* t = NULL;
        if (it && (it->m_parItemFlags & IT_EFFECTS_NEXT) && sel + 1 < n)
            t = menu->m_listItems[sel + 1];
        else if (valueIdx >= 0 && valueIdx < n)
            t = menu->m_listItems[valueIdx];
        if (t && (t->m_parType == MENU_ITEM_CHOICEBOX || t->m_parType == MENU_ITEM_SLIDER))
            return t;
        return NULL;
    }

    // v62: oberster Eingabe-Empfaenger (zCInputCallback::inputList 0x008DE1A4, erster Knoten bei +4 = 0x008DE1A8, Knoten
    // {Daten +0, naechster +4} - SetHandleEventTop 0x006FB880 / GetInput 0x006FB9ED lesen ihn so)
    static zCInputCallback* MouseTopInput() {
        void** node = *(void***)CoopAddr::zCInputCallback_inputListFirst;
        return node ? (zCInputCallback*)node[0] : NULL;
    }

    static bool MouseMenuOnTopWas = true;
    static zCInputCallback* MouseTopWas = NULL;
    static int MouseTopLogged = 0;

    // v59: Zeiger als letztes Kind von screen halten. Test v58: "Maus sichtbar, jedoch hinter der Schrift und hinter den
    // Fenstern". zCView::DrawItems (0x006FCBD0) zeichnet die Kinder vom ersten (zList root, screen+0x34) ueber next (+0x08)
    // bis zum letzten; zCView::InsertItem setzt stayOnTop fuer modale Fenster (Flag 0x40, 0x00701ED5) selbst und haengt sie
    // ans Ende (InsertLast) - ein danach geoeffnetes Menue lag also hinter dem Zeiger und wurde darueber gezeichnet.
    // v63: Ende-Zeiger der Kinderliste von screen reparieren. Ursache von "beim Start nur Hintergrundbild, Hauptmenue erst nach
    // Esc" (seit v58) und "kurz zu sehen, dann weg" (v62): zList<zCView> (screen+0x28: Anzahl +0x2C, Ende +0x30, Anfang +0x34,
    // Kette ueber zCView::next +0x08). zCView::InsertItem ohne stayOnTop haengt nach dem letzten normalen Kind an (0x007020D0:
    // new->next = e->next, e->next = new, Anzahl+1) und fuehrt das Ende NICHT nach; mit stayOnTop nimmt es
    // zList::InsertLast (0x00702C40: Ende->next = new, new->next = 0, Ende = new). Der Zeiger (stayOnTop) landete so hinter dem
    // veralteten Ende (Kind [3]) und schnitt alles danach ab - Othellos Versionsleiste und das Fenster des Hauptmenues (blieb
    // "ondesk", fehlte aber in der Kette; Diagnose v62). Allgemeiner Engine-Fehler, trifft jeden, der InsertLast nach normalem
    // Einhaengen benutzt. GT stellt das Ende vor jedem eigenen Einhaengen und je Menuebild auf das echte letzte Kind.
    static int MouseLastFixed = 0;

    static void MouseFixScreenLast() {
        if (!screen)
            return;
        // u3: Kindliste zList<zCView> childs - root (+0xC) und das private last (+8); G1 screen+0x34/+0x30, G2/G2A +0x38/+0x34
        zCView* c = screen->childs.root;
        for (int guard = 0; c && c->next && guard < 4096; guard++)
            c = c->next;
        zCView*& last = *(zCView**)((char*)&screen->childs + 8);
        if (last != c) {
            if (MouseLastFixed < 10) {
                MouseLastFixed++;
                MouseLog("Ende-Zeiger von screen veraltet (%p statt %p) - korrigiert (%d. Mal)", (void*)last, (void*)c, MouseLastFixed);
            }
            last = c;
        }
    }

    static bool MouseIsLastChild(zCView* v) {
        zCView* c = screen->childs.root;
        for (int guard = 0; c && c->next && guard < 4096; guard++)
            c = c->next;
        return c == v;
    }

    // v64: markierter Eintrag mit Bereichspruefung. zCMenu::GetActiveItem (0x004D0EF0) liest m_listItems[m_mainSel] (+0xCB8,
    // Index +0xC40) ungeprueft - bei einem Menue ohne Eintraege ist das Feld NULL: Absturz. Test v63: "Bei Steuerung stuerzt das
    // Spiel ab" - Othellos MENU_OTHELLO_CONTROLS hat im Skript keine Eintraege (MENU.DAT: nur backpic; OTHELLO_ABI fuehrt es
    // selbst unter dem Namen, Zeichenkette 0x1011F2D0), GTs Menue-Maus fragte im ersten Bild den aktiven Eintrag ab.
    static zCMenuItem* MouseActiveItem(zCMenu* menu) {
        const int sel = menu->m_mainSel;
        return sel >= 0 && sel < menu->m_listItems.GetNum() ? menu->m_listItems[sel] : NULL;
    }

    // Texteingabe laeuft: zCMenuItemInput::Run (0x004D541D) meldet das Eingabefeld selbst (zCInputCallback bei +4) als
    // Empfaenger an und laesst es oben die Tasten nehmen
    static bool MouseEditing(zCMenu* menu) {
        zCMenuItem* it = MouseActiveItem(menu);
        return it && it->m_parType == MENU_ITEM_INPUT && static_cast<zCInputCallback*>(it)->GetEnableHandleEvent();
    }

    // v92 (Test v91: "Im Tagebuch konnte ich Linksklick nicht verwenden, um den Eintrag anzuzeigen"): Nach der Wahl einer Kategorie
    // laeuft Gothics Themenliste. zCMenuItemList::Run (0x004D8B50) meldet sie mit SetEnableHandleEvent(1) (0x006FB8F0 -> zList-Einfuegen
    // vorn 0x00702B80) als obersten Eingabe-Empfaenger an und dreht eine eigene Schleife ueber zCMenu::HandleFrame, bis m_bLeaveItem
    // (+0x374) gesetzt ist. Ihr HandleEvent (0x004D9640) kennt RETURN und Gothics 0x802 -> ShowContent (0x004D98A0, der Aufruf bei
    // 0x004D96EF geht unter Othello an zUtilities), ESC/0x804 -> zurueck, Rad/Pfeile -> naechstes/voriges Thema. Bis v91 sah GT nur
    // "Eingabe oben ist nicht das Menue" und tat nichts - Gothics Klick kommt aber nur mit Gothics eigener Maus (Steuerung) an.
    // Jetzt: Liste oben -> Gothics Links-Code aus, Linksklick = RETURN (zeigt das markierte Thema). Die Zeilen zeichnet zUtilities
    // (vtable 0x007D2BE8 +0x34 DrawFront -> ZUTILITIES), darum kein Markieren unter dem Zeiger - waehlen per Rad/Pfeiltasten.
    // Allgemein G1 (Gothics Liste); zUtilities nur Othello.
    static zCMenuItem* MouseRunningItem(zCMenu* menu, zCInputCallback* top, int type) {
        if (!menu || !top)
            return NULL;
        for (int i = 0; i < menu->m_listItems.GetNum(); i++) {
            zCMenuItem* it = menu->m_listItems[i];
            if (it && it->m_parType == type && static_cast<zCInputCallback*>(it) == top)
                return it;
        }
        return NULL;
    }

    static zCMenuItem* MouseRunningList(zCMenu* menu, zCInputCallback* top) {
        return MouseRunningItem(menu, top, MENU_ITEM_LISTBOX);
    }

    // u298 (P409): laufendes Eingabefeld (Speicherplatz, Name) - die Beschriftung davor startet es (SEL_ACTION_STARTITEM), markiert bleibt
    // die Beschriftung; oben im Eingabe-Stapel liegt aber das Feld selbst (zCMenuItemInput::Run: SetEnableHandleEvent)
    static zCMenuItem* MouseRunningInput(zCMenu* menu, zCInputCallback* top) {
        zCMenuItem* it = MouseRunningItem(menu, top, MENU_ITEM_INPUT);
        return it && static_cast<zCInputCallback*>(it)->GetEnableHandleEvent() ? it : NULL;
    }

    // v99 (H27c): Test v98 (Host): "Man kann nicht den Eintrag anklicken, und sobald man Esc drueckt, kommt man nicht mehr aus dem
    // Tagebuch raus". Log: Klick auf die Themenliste -> RETURN -> Thema offen (zCMenuItemText, vtable 007D2DF8) -> im selben Moment
    // oben wieder das Menue (oCMenu_Log 007D1FD4), nicht die Liste; danach 45 s nur Klicks auf MENU_ITEM_SEL_MISSIONS_ACT ohne
    // Wirkung. Beim Mitspieler ging es meist (Thema -> Liste -> Menue). Engine (Speicherabbild): zCMenuItemList::Run (0x004D8B50,
    // unveraendert) meldet die Liste an (SetEnableHandleEvent 0x006FB8F0), setzt m_bLeaveItem (+0x374) = 0 und dreht HandleFrame,
    // bis m_bLeaveItem gesetzt ist - das setzt nur ihr HandleEvent (0x004D9640: ESC/0x804; RETURN/0x802 -> ShowContent, unter
    // Othello an ZUTILITIES.DLL+0x24FB0). Verliert die Liste die Anmeldung, laufen alle Tasten ins Menue: Esc setzt dessen
    // m_exitState, das in der Schleife der Liste niemand prueft - man kommt nicht mehr heraus. Wer sie abmeldet: zUtilities beim
    // Schliessen des Themas (Gothics eigenes ShowContent meldet nichts an oder ab). Jetzt: (1) nach einem Klick bleibt Gothics
    // Linksklick aus, bis der Knopf los ist (der gehaltene Knopf schloss das gerade geoeffnete Thema); (2) Thema offen: Linksklick
    // = ESCAPE (der Tastaturweg schliesst es), Gothics 0x802 aus; (3) laeuft die Liste ohne Anmeldung und ohne offenes Thema
    // 300 ms weiter, wird sie wieder vorn angemeldet (SetEnableHandleEvent 0 und 1 - mit 1 allein bliebe sie, wo sie ist).
    // Allgemein G1 (Gothics Liste) + nur Othello (zUtilities).
    static void MouseListWatch(zCMenu* menu, zCInputCallback* top, zCMenuItem* runList, zCMenuItem* runText) {
        if (runList) {
            MouseListRun = runList;
            MouseListLostSince = 0;
            return;
        }
        zCMenuItem* l = MouseListRun;
        if (!l)
            return;
        bool inMenu = false;
        for (int i = 0; i < menu->m_listItems.GetNum() && !inMenu; i++)
            inMenu = menu->m_listItems[i] == l;
        if (!inMenu || l->m_bLeaveItem) {   // anderes Menue oder Schleife regulaer zu Ende
            MouseListRun = NULL;
            MouseListLostSince = 0;
            return;
        }
        if (runText) {   // Thema offen - die Liste wartet zu Recht
            MouseListLostSince = 0;
            return;
        }
        if (!MouseListLostSince) {
            MouseListLostSince = MouseMenuTick ? MouseMenuTick : 1;
            return;
        }
        if (MouseMenuTick - MouseListLostSince < 300)
            return;
        zCInputCallback* cb = static_cast<zCInputCallback*>(l);
        const int had = cb->GetEnableHandleEvent();
        cb->SetEnableHandleEvent(0);
        cb->SetEnableHandleEvent(1);
        MouseListLostSince = 0;
        MouseLog("Tagebuch: Themenliste %s lief ohne Eingabe weiter (oben %p, vtable %08X, angemeldet %d) - wieder vorn angemeldet",
            l->id.ToChar(), (void*)top, top ? *(DWORD*)top : 0, had);
    }

    // u21 (Test u20, Nutzer: "bei dem Tagebuch sollte es so sein, dass wenn man mit der Maus ueber die Eintraege geht, diese auch
    // direkt anklickbar sind - das ist aktuell nicht so, und man muss auch links erstmal auf den jeweiligen Reiter druecken"):
    // Engine (G2A wie G1, Speicherabbild): zCMenuItemList::DrawFront (G2A 0x004E6550, G1 0x004D9330) schreibt die Themen in
    // m_pInnerWindow, je Thema eine Zeile - Hoehe FontY() des Fensters (virtuelle Einheiten), ab m_top_element, solange
    // y < 8192 - Hoehe; m_cur_element steht in m_pFontHi, wenn die Liste laeuft (active). Das Tagebuch (oCMenu_Log) zeigt beim
    // Markieren eines Reiters dessen Liste (HandleEnterItem G2A 0x0047C8E0: onSelAction_S "EFFECTS <Liste>" -> Show), RETURN auf dem
    // Reiter startet sie (zCMenuItemList::Run, Liste oberster Eingabe-Empfaenger), Esc in der Liste fuehrt zurueck ins Menue.
    // Jetzt:
    //  - Zeiger auf einem Thema der gezeigten Liste, Liste laeuft nicht: RETURN auf dem Reiter (startet sie), danach wird das Thema
    //    markiert - bei einem Klick auch gezeigt (RETURN in der Liste).
    //  - Liste laeuft: Ueberfahren markiert das Thema unter dem Zeiger (m_cur_element, browseSnd), Klick zeigt es.
    //  - Liste laeuft, Zeiger auf einem Reiter: Esc an die Liste, danach wird der Reiter markiert (bei Klick auch gewaehlt).
    // Nur mit Gothics eigenem DrawFront (vtable-Platz geprueft) - unter Othello zeichnet zUtilities die Zeilen, dort bleibt v92/v99
    // (Klick = RETURN auf das markierte Thema). Allgemein G1/G2.
    static zCMenuItem* MouseListWant = NULL;   // Liste, die GT mit RETURN auf ihrem Reiter startet
    static int MouseListWantIdx = -1;          // Thema, das danach markiert wird
    static bool MouseListWantOpen = false;     // ... und gezeigt (Klick)
    static DWORD MouseListWantAt = 0;
    static int MouseListTabIdx = -1;           // Reiter, der nach dem Esc an die Liste markiert wird
    static bool MouseListTabClick = false;     // ... und gewaehlt
    static DWORD MouseListEscAt = 0;
    static int MouseListLogged = 0;

    static void MouseListLog(const char* fmt, ...) {
        if (MouseListLogged >= 60)
            return;
        MouseListLogged++;
        char buf[400];
        va_list ap;
        va_start(ap, fmt);
        _vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        buf[sizeof(buf) - 1] = 0;
        MouseLog("Tagebuch: %s", buf);
    }

    // u288 (P373, Nutzer 18.11.: "alle Elemente des Tagebuchs muessen anklickbar sein und bereits beim Hovern darueber klickbar sein"):
    // unter Othello steht auf dem vtable-Platz zUtilities (G1 0x007D2C1C -> ZUTILITIES.DLL+0x25150). Gemessen (ZUTILITIES.DLL aus Othellos
    // $Templates$): es ruft zuerst Gothics DrawFront (Union-Original) und faerbt danach in den vier Tagebuch-Listen nur einzelne Zeilen
    // (zCViewText Farbe +0x2C, colored +0x34) - die Zeilen liegen also wie bei Gothic. Darum gilt u21 (Ueberfahren markiert das Thema,
    // Klick zeigt es, Zeiger auf einem Reiter wechselt die Liste) jetzt auch mit zUtilities' DrawFront
    static bool MouseListZUtilities(DWORD fn) {
        HMODULE zu = GetModuleHandleA("ZUTILITIES.DLL");
        HMODULE von = NULL;
        return zu && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)fn, &von) &&
            von == zu;
    }

    static bool MouseListOwnDraw(zCMenuItem* it) {
        if (!it || it->m_parType != MENU_ITEM_LISTBOX)
            return false;
        DWORD* slot = *(DWORD**)it + CoopAddr::vtslot_zCMenuItem_DrawFront / 4;
        return IsReadableMemory(slot, 4) && (*slot == CoopAddr::zCMenuItemList_DrawFront || MouseListZUtilities(*slot));
    }

    // Thema unter dem Zeiger (Zeilen wie zCMenuItemList::DrawFront), sonst -1
    static int MouseListLine(zCMenuItem* it, int x, int y) {
        zCMenuItemList* l = (zCMenuItemList*)it;
        zCView* w = l->m_pInnerWindow;
        if (!w || !MouseInRect(w, x, y))
            return -1;
        const int fy = w->FontY();
        const int n = l->m_list.GetNum();
        if (fy <= 0 || fy >= 8192 || n <= 0)
            return -1;
        const int line = (y - w->pposy) * 8192 / w->psizey / fy;
        if (line * fy >= 8192 - fy)
            return -1;
        const int idx = (l->m_top_element > 0 ? l->m_top_element : 0) + line;
        return idx < n ? idx : -1;
    }

    // Liste eines Reiters ("EFFECTS <Liste>", wie oCMenu_Log::HandleEnterItem)
    static zCMenuItem* MouseTabList(zCMenu* menu, zCMenuItem* tab) {
        if (!tab)
            return NULL;
        const std::string s = LobbyUpper(tab->m_parOnSelAction_S[0]);
        if (s.compare(0, 8, "EFFECTS ") != 0)
            return NULL;
        std::string name = s.substr(8);
        while (!name.empty() && name[0] == ' ')
            name.erase(0, 1);
        while (!name.empty() && name[name.size() - 1] == ' ')
            name.erase(name.size() - 1);
        for (int i = 0; i < menu->m_listItems.GetNum(); i++) {
            zCMenuItem* it = menu->m_listItems[i];
            if (it && it->m_parType == MENU_ITEM_LISTBOX && LobbyUpper(it->id) == name)
                return it;
        }
        return NULL;
    }

    // u290 (P375, Othello-Test u289 18.11.: "nur der erste wird gehighlightet, wenn man weiter ueber die anderen Eintraege geht, dann werden
    // die nicht hervorgehoben, aber wenn man draufklickt, ist es der korrekte Eintrag"): GT setzte beim Ueberfahren nur m_cur_element - die
    // Zeilen schreibt aber erst zCMenuItemList::DrawFront neu; Gothics HandleEvent ruft es nach jedem Wechsel ueber den vtable-Platz
    // (G1 0x004D96C3: call [edx+0x58]). Jetzt zeichnet GT die Liste nach jedem Wechsel ebenso neu (unter Othello steht dort zUtilities, das
    // Gothics DrawFront ruft und die Farben setzt). Allgemein G1/G2
    static void MouseListRedraw(zCMenuItem* it) {
        typedef void(__thiscall* VoidFn)(zCMenuItem*);
        if (it)
            ((VoidFn)(*(DWORD**)it)[CoopAddr::vtslot_zCMenuItem_DrawFront / 4])(it);
    }

    // true = Bild erledigt (der Rest der Menue-Maus nicht)
    static bool MouseListFrame(zCMenu* menu, zCMenuItem* runList, bool menuOnTop, int x, int y, bool moved, bool click) {
        const DWORD now = MouseMenuTick;
        if (runList) {
            if (!MouseListOwnDraw(runList))
                return false;
            zCMenuItemList* l = (zCMenuItemList*)runList;
            if (MouseListWant && (MouseListWant != runList || now - MouseListWantAt > 1500)) {   // anderer/alter Start: vergessen
                MouseListWant = NULL;
                MouseListWantIdx = -1;
                MouseListWantOpen = false;
            }
            if (MouseListWant == runList && MouseListWantIdx >= 0) {   // von GT gestartet: Thema markieren, bei Klick zeigen
                const bool ok = MouseListWantIdx < l->m_list.GetNum();
                if (ok) {
                    l->m_cur_element = MouseListWantIdx;
                    MouseListRedraw(runList);   // u290 (P375)
                    if (MouseListWantOpen)
                        MousePushKey(0x1C);
                }
                MouseListLog("Liste %s l" COOP_AE "uft - Thema %d %s", runList->id.ToChar(), MouseListWantIdx,
                    !ok ? "nicht mehr da" : MouseListWantOpen ? "markiert und gezeigt (RETURN)" : "markiert");
                MouseListWant = NULL;
                MouseListWantIdx = -1;
                MouseListWantOpen = false;
                return true;
            }
            const int idx = MouseListLine(runList, x, y);
            if (idx >= 0) {
                if ((moved || click) && idx != l->m_cur_element) {
                    l->m_cur_element = idx;
                    MouseListRedraw(runList);   // u290 (P375): Markierung sichtbar nachziehen
                    MouseBrowseSound();
                }
                if (click) {
                    MousePushKey(0x1C);   // RETURN -> ShowContent des Themas unter dem Zeiger
                    MouseListLog("Klick auf Thema %d der Liste %s -> RETURN (Thema anzeigen)", idx, runList->id.ToChar());
                }
                return true;
            }
            int valueIdx = -1;
            const int hit = (moved || click) ? MouseHit(menu, x, y, valueIdx) : -1;
            // u289 (P374, Log u288: "Klick in MENU_LOG auf MENU_ITEM_SEL_MISSIONS_ACT -> RETURN", gleich danach "Zeiger auf
            // MENU_ITEM_SEL_MISSIONS_ACT - Esc an die Liste"): der Zeiger auf dem eigenen Reiter der laufenden Liste verlaesst sie nicht -
            // nur ein anderer Reiter wechselt die Liste
            if (hit >= 0 && MouseTabList(menu, menu->m_listItems[hit]) == runList)
                return true;
            if (hit >= 0 && now - MouseListEscAt > 500) {   // Zeiger auf einem Reiter: Liste verlassen
                MouseListEscAt = now;
                MouseListTabIdx = hit;
                MouseListTabClick = click;
                MousePushKey(0x01);   // ESCAPE an die Liste (zurueck ins Menue)
                MouseListLog("Zeiger auf %s - Esc an die Liste %s%s", menu->m_listItems[hit]->id.ToChar(), runList->id.ToChar(),
                    click ? ", danach w" COOP_AE "hlen" : "");
                return true;
            }
            if (click && hit < 0) {
                MousePushKey(0x1C);   // wie v92: Klick daneben zeigt das markierte Thema
                MouseListLog("Klick neben die Themen der Liste %s -> RETURN (markiertes Thema %d)", runList->id.ToChar(), l->m_cur_element);
            }
            return true;
        }
        if (!menuOnTop)
            return false;
        if (MouseListTabIdx >= 0) {   // nach dem Esc an die Liste: Reiter markieren, bei Klick waehlen
            const int tab = MouseListTabIdx;
            const bool sel = MouseListTabClick;
            MouseListTabIdx = -1;
            MouseListTabClick = false;
            if (now - MouseListEscAt < 1500 && tab < menu->m_listItems.GetNum()) {
                MouseSelect(menu, tab);
                if (sel && menu->m_mainSel == tab)
                    MousePushKey(0x1C);
                return true;
            }
        }
        zCMenuItem* list = MouseTabList(menu, MouseActiveItem(menu));
        if (!list || !MouseListOwnDraw(list) || !(moved || click))
            return false;
        const int idx = MouseListLine(list, x, y);
        if (idx < 0)
            return false;
        if (MouseListWant && now - MouseListWantAt < 1000) {   // Start laeuft schon - Klick merken
            MouseListWantIdx = idx;
            MouseListWantOpen = MouseListWantOpen || click;
            return true;
        }
        MouseListWant = list;
        MouseListWantIdx = idx;
        MouseListWantOpen = click;
        MouseListWantAt = now;
        MousePushKey(0x1C);   // RETURN auf dem markierten Reiter -> Liste laeuft
        MouseListLog("Zeiger auf Thema %d der Liste %s - RETURN auf dem Reiter %s (Liste starten)%s", idx, list->id.ToChar(),
            MouseActiveItem(menu)->id.ToChar(), click ? ", danach zeigen" : "");
        return true;
    }

    static void MouseLogMenu(zCMenu* menu, int cw, int ch) {
        if (menu == MouseLoggedMenu)
            return;
        MouseLoggedMenu = menu;
        int onDesk = 0, selectable = 0;
        for (int i = 0; i < menu->m_listItems.GetNum(); i++) {
            zCMenuItem* it = menu->m_listItems[i];
            if (!it)
                continue;
            if (it->ondesk)
                onDesk++;
            if (it->GetIsSelectable())
                selectable++;
        }
        MouseLog("Men" COOP_UE " %s: %d Eintr" COOP_AE "ge, %d sichtbar, %d w" COOP_AE "hlbar; Bild %dx%d, Fenster %dx%d",
            menu->name.ToChar(), menu->m_listItems.GetNum(), onDesk, selectable, screen->psizex, screen->psizey, cw, ch);
    }

    // v60: Diagnose zu "beim Start nur Hintergrundbild, Hauptmenue erst nach Esc" (Test v59) - Kinder von screen und Zustand
    // des Menuefensters (zCView: flags +0x10, ondesk +0x18, backTex +0x3C, isOpen +0xAC, isClosed +0xB0) in den ersten Sekunden
    static void MouseDumpScreen(zCMenu* menu, const char* why) {
        if (!screen)
            return;
        int n = 0;
        std::string list;
        for (zCView* c = screen->childs.root; c && n < 40; c = c->next, n++) {
            char b[160];
            const char* tex = c->backTex ? c->backTex->GetObjectName().ToChar() : "-";
            _snprintf(b, sizeof(b), "%s[%d %s fl%X vt%X %d,%d %dx%d]", n ? " " : "", n, tex, c->flags, *(DWORD*)c, c->pposx, c->pposy,
                c->psizex, c->psizey);
            b[sizeof(b) - 1] = 0;
            list += b;
        }
        zCView* w = menu ? (zCView*)menu->m_pWindow : NULL;
        // v62: Eingabe-Empfaenger von oben (Zeiger + vtable; das Menue selbst ist ein zCInputCallback bei +0)
        std::string inputs;
        int k = 0;
        for (void** node = *(void***)CoopAddr::zCInputCallback_inputListFirst; node && k < 8; node = (void**)node[1], k++) {
            char b[48];
            _snprintf(b, sizeof(b), "%s%p/%08X", k ? " " : "", node[0], node[0] ? *(DWORD*)node[0] : 0);
            b[sizeof(b) - 1] = 0;
            inputs += b;
        }
        MouseLog("%s: Men" COOP_UE " %s (%p, Fenster %p vt%X auf screen %d, offen %d, zu %d, Alpha %d), Eingabe von oben: %s; %d Kinder von "
            "screen: %s", why, menu ? menu->name.ToChar() : "-", (void*)menu, (void*)w, w ? *(DWORD*)w : 0, w ? w->ondesk : -1,
            w ? w->isOpen : -1, w ? w->isClosed : -1, w ? w->alpha : -1, inputs.c_str(), n, list.c_str());   // u3: SDK (G1 +0xAC/+0xB0)
    }

    // v60: Zeigerlage (Gothic-Bildpunkte) und linker Knopf fuer die Vorschau (Drehen durch Ziehen)
    bool CoopMenuMouseState(int& x, int& y, bool& left) {
        x = MouseLastX;
        y = MouseLastY;
        left = MouseLeftWas;
        return MouseMenuOn && MouseLastX >= 0 && MouseView && MouseView->ondesk;
    }

    void CoopMenuMouseHide() {
        MouseMenuOn = false;
        MouseSelMenu = NULL;   // v86: naechstes Menue (auch an derselben Adresse) beginnt ohne eigene Wahl
        MouseListRun = NULL;   // v99: ohne Menue laeuft keine Themenliste
        MouseListLostSince = 0;
        MouseListWant = NULL;   // u21
        MouseListWantIdx = -1;
        MouseListTabIdx = -1;
        InvMouseOn = false;   // u298 (P410)
        InvMouseOwnsClicks = false;
        if (MouseView && MouseView->ondesk && MouseView->owner) {
            MouseView->owner->RemoveItem(MouseView);
            MouseFixScreenLast();   // v63
        }
    }

    // Game_Loop: im Spiel ohne offenes Menue Zeiger weg (das Spielmenue zeichnet ueber denselben Weg - dort bleibt er)
    // u298 (P410): ausser in Inventar, Truhe, Pluendern und Handel - dort zeigt die Inventar-Maus (InvMouseFrame) den Zeiger
    void CoopMenuMouseGameFrame() {
        if (zCMenu::GetActive())
            return;   // der Menue-Takt (CoopMenuMousePulse) zeigt den Zeiger
        if (MouseMenuOn)
            CoopMenuMouseHide();   // Menue eben zu
        InvMouseFrame();
    }

    // u27 (Test u26, Nutzer: "die Maus ging nicht mehr, z. B. im Esc-Menue"; Log: Klicks trafen im Esc-Menue immer "Spiel speichern"
    // - die Zeile in der Bildmitte - bzw. "Zeiger auf anderem Eintrag", beim Start schon "GRawInput nicht gefunden - Zeiger evtl. in
    // der Fenstermitte gefangen"): Im Spiel liest Gothic die Maus ueber DirectInput (Gothic 2: Mausgeraet 0x008D1D70, je Bild
    // GetDeviceData -> Bewegung 0x008D165C/0x008D1660, zCInput_Win32 0x004D3D90) und behaelt sie auch bei offenem Esc-Menue - der
    // Windows-Zeiger (GetCursorPos) bewegt sich dann nicht, GTs Zeiger blieb stehen. Unter Othello verhinderte das GRawInput
    // (RegisterWrapCheck). Jetzt: bewegt sich der Windows-Zeiger, gilt er (wie bisher, z. B. im Startmenue ohne gefangene Maus);
    // steht er, folgt GTs Zeiger Gothics eigener Mausbewegung dieses Bilds (DirectInput-Einheiten ~ Bildpunkte; Gothic.ini
    // [GOTHICCOOP] coopMenuMouseSpeed, Vorgabe 1.0). Klicks kamen schon immer aus Gothics Knopfzustand. Allgemein G1/G2.
    static float MouseVX = -1.f, MouseVY = -1.f;   // GTs Zeigerlage in Fensterpunkten
    static POINT MouseWinLast = { -100000, -100000 };
    static float MouseSpeed = -1.f;
    static bool MouseFollowLogged = false;

    static void MouseFollowGame(POINT& pt, int cw, int ch) {
        if (MouseSpeed < 0.f) {
            MouseSpeed = (float)atof(IniStr("coopMenuMouseSpeed", "1.0").c_str());
            if (MouseSpeed <= 0.f || MouseSpeed > 10.f)
                MouseSpeed = 1.f;
        }
        const bool winMoved = pt.x != MouseWinLast.x || pt.y != MouseWinLast.y;
        MouseWinLast = pt;
        int dx = 0, dy = 0;
        if (CoopAddr::zCInput_Win32_mouseDX) {
            dx = *(volatile int*)CoopAddr::zCInput_Win32_mouseDX;
            dy = *(volatile int*)(CoopAddr::zCInput_Win32_mouseDX + 4);
        }
        if (winMoved || MouseVX < 0.f) {
            MouseVX = (float)pt.x;
            MouseVY = (float)pt.y;
            return;
        }
        if (dx || dy) {
            MouseVX += dx * MouseSpeed;
            MouseVY += dy * MouseSpeed;
            MouseVX = MouseVX < 0.f ? 0.f : (MouseVX > cw - 1 ? (float)(cw - 1) : MouseVX);
            MouseVY = MouseVY < 0.f ? 0.f : (MouseVY > ch - 1 ? (float)(ch - 1) : MouseVY);
            if (!MouseFollowLogged) {
                MouseFollowLogged = true;
                MouseLog("Windows-Zeiger steht (Gothic hat die Maus, DirectInput) - Zeiger folgt Gothics Mausbewegung (Tempo %.2f)", MouseSpeed);
            }
        }
        pt.x = (LONG)MouseVX;
        pt.y = (LONG)MouseVY;
    }

    // u298 (P410): Zeigerlage und Zeiger aus dem Menue-Takt herausgezogen (Verhalten und Logzeilen unveraendert) - die Inventar-Maus braucht
    // dieselben Schritte im Spiel. MousePointerPos: Fenster vorn, Windows-Zeiger (bzw. Gothics Mausbewegung, u27), Umrechnung in Bildpunkte
    // von screen; false = Zeiger nicht lesbar/ausserhalb (der Zeiger wurde aus screen genommen, Grund im Log)
    static int MousePtrCw = 0, MousePtrCh = 0;   // Fenstergroesse des letzten MousePointerPos (fuer das Log in MouseShowCursorAt)

    static bool MousePointerPos(int& x, int& y, int& cw, int& ch) {
        // v58: Fenster vorn auch, wenn das Vordergrundfenster ein Eltern-/Besitzerfenster von hWndApp ist (Renderer-Fenster);
        // ohne Fenster-Handle das von zCInput (GetKey vergleicht GetFocus mit 0x0086D30C)
        HWND w = hWndApp ? hWndApp : *(HWND*)CoopAddr::zCInput_Win32_focusWindow;
        HWND fg = GetForegroundWindow();
        const bool front = w && fg && (fg == w || GetAncestor(w, GA_ROOT) == fg || GetAncestor(w, GA_ROOTOWNER) == GetAncestor(fg, GA_ROOTOWNER));
        POINT pt;
        RECT rc;
        const char* why = !w ? "kein Spielfenster" : !front ? "Spielfenster nicht vorn" :
            (!GetCursorPos(&pt) || !ScreenToClient(w, &pt) || !GetClientRect(w, &rc)) ? "Zeigerlage nicht lesbar" : NULL;
        cw = why ? 0 : rc.right - rc.left;
        ch = why ? 0 : rc.bottom - rc.top;
        if (!why && (cw <= 0 || ch <= 0 || pt.x < 0 || pt.y < 0 || pt.x >= cw || pt.y >= ch))
            why = "Zeiger au" "\xDF" "erhalb des Fensters";
        if (why) {
            if (MouseView && MouseView->ondesk) {
                screen->RemoveItem(MouseView);
                MouseFixScreenLast();
            }
            if (MouseHiddenWhy != why) {
                MouseHiddenWhy = why;
                MouseLog("Zeiger aus: %s (Spiel %p, vorn %p)", why, (void*)w, (void*)fg);
            }
            return false;
        }
        if (MouseHiddenWhy) {
            MouseLog("Zeiger wieder an (vorher: %s)", MouseHiddenWhy);
            MouseHiddenWhy = NULL;
        }
        MouseFollowGame(pt, cw, ch);   // u27: Windows-Zeiger steht (DirectInput) - Gothics Mausbewegung nehmen
        const int sw = screen->psizex, sh = screen->psizey;
        x = pt.x * sw / cw;
        y = pt.y * sh / ch;
        MousePtrCw = cw;
        MousePtrCh = ch;
        return true;
    }

    // Zeiger anlegen, als letztes Kind von screen halten (stayOnTop), Groesse und Spitze setzen; where = Name fuer das Log (Menue bzw. "Inventar")
    static void MouseShowCursorAt(int x, int y, const char* where) {
        zCView* v = MouseCursorView();
        if (!v)
            return;
        const int sw = screen->psizex, sh = screen->psizey;
        MouseFixScreenLast();   // v63: vor jedem InsertLast das echte Ende setzen
        if (!v->ondesk)
            screen->InsertItem(v, 1);   // stayOnTop
        else if (!MouseIsLastChild(v)) {   // v59: ein spaeter eingehaengtes (modales) Fenster liegt dahinter - neu ans Ende
            screen->RemoveItem(v);
            MouseFixScreenLast();
            screen->InsertItem(v, 1);
            if (MouseReorderLogged < 5) {
                MouseReorderLogged++;
                MouseLog("Zeiger wieder nach oben gelegt (Men" COOP_UE " %s)", where);
            }
        }
        int size = MouseCursorSize > 0 ? MouseCursorSize : sh / 36;   // u22: etwas kleiner (bis u21 sh / 30)
        if (size < 16)
            size = 16;
        if (size > 96)
            size = 96;
        v->SetSize(size * 8192 / sw, size * 8192 / sh);
        // u21: Spitze des eigenen Pfeils auf die Mauslage
        const int hx = MouseCursorOwn ? (int)(CoopCursorHotX * size / CoopCursorTexSize + 0.5f) : 0;
        const int hy = MouseCursorOwn ? (int)(CoopCursorHotY * size / CoopCursorTexSize + 0.5f) : 0;
        v->SetPos((x - hx) * 8192 / sw, (y - hy) * 8192 / sh);
        if (!MouseShownLogged) {
            MouseShownLogged = true;
            MouseLog("Zeiger gezeigt in %s bei %d,%d (Bild %dx%d, Fenster %dx%d, %d Pixel, in screen %s, Textur %s)", where,
                x, y, sw, sh, MousePtrCw, MousePtrCh, size, v->ondesk && v->owner == screen ? "ja" : "NEIN", v->backTex ? "da" : "FEHLT");
        }
    }

    // --- u298 (P410): Maus in Inventar, Truhe, Pluendern und Handel (allgemein Gothic 1/2, nicht unter Othello) ---------------------------
    //
    // Nutzer 25.11.: "Ich moechte, dass die Maus ... auch in jedem Menue ist, also Handelsmenue, Inventar etc." Befund (Speicherabbild):
    // Gothic zeichnet jedes Feld eines Behaelters in oCItemContainer::Draw (G1 0x00667660, G2A 0x007076B0; oCNpcInventory::Draw springt
    // am Ende dorthin): Fenster an die Feldlage setzen, dann oCItem::RenderItem(zCWorld*, zCViewBase*, float) (G1 0x00672F70, G2A 0x00713AC0)
    // mit diesem Fenster. GT hakt beide ein: RenderItem merkt sich Behaelter, Gegenstand und Fensterlage (GetViewport, Bildpunkte wie
    // screen->pposx) - ausser dem Infofenster (viewItemInfoItem/viewItemInfo) -, Draw sagt, zu welchem Behaelter es gehoert. Die Felder
    // des fertigen Bilds gelten im naechsten Spielbild (zCViewDraw::Render von screen tauscht die Listen). selectedItem ist der Index in
    // contents (erster Knoten contents->next, wie GetSelectedItem). Activate() deaktiviert alle anderen offenen Behaelter, meldet sich
    // als obersten Eingabe-Empfaenger an und sperrt die Bewegung des Helden (die Maus dreht ihn dann nicht). Handel (oCInformationManager
    // .DlgTrade) schaltet OnSection(Abschnitt) um: G2A zwei Abschnitte (LEFT_INVENTORY = DlgInventoryNpc->StealContainer, RIGHT_INVENTORY
    // = DlgInventoryPlayer->Inventory), G1 vier (dazu LEFT_CONTAINER = DlgContainerNpc->ItemContainer, RIGHT_CONTAINER =
    // DlgContainerPlayer->ItemContainer); DlgChoice (Annehmen/Zuruecksetzen/Ende) bleibt bei der Tastatur.
    // Aktion: G2A belegt keyAction mit Strg und Maus links (0x20C) - ein echter Klick ist schon die Aktion auf dem gewaehlten Feld (die
    // Behaelter pruefen IsBindedToggled, eine eingelegte Taste waere nicht "getoggelt"); GT nimmt dort Gothics Klick nur dann durch, wenn
    // der Zeiger ein Feld trifft (GetKey-Haken oben), und waehlt das Feld vorher. G1 belegt keyAction=1d00, prueft IsBinded ohne Toggle:
    // dort legt GT die erste Taste der Aktion (GetBinding) in den Tastenpuffer; Gothics 0x802 ist dort keine Aktion und wird wie im
    // Menue abgeschaltet (Merker zCInputCallback_prevMouseLeft). Rad: G1 0x809/0x80A machen die Behaelter selbst; Rad und Rechtsklick
    // bleiben bei Gothic. Der Zeiger ist Kind von screen; weil Gothic danach die Behaelter (Container_Draw) und die Handels-Dialoge
    // (zCViewDraw::GetScreen().Render()) zeichnet, blittet GT ihn nach dem Render von screen noch einmal obenauf.
    // Coop-Inventar (CoopTruhe.cpp): ist es neben dem eigenen Inventar offen (TruheMitInv), haelt der Puls den Fokus (Coop-Fenster passiv, wenn
    // das eigene Inventar den Fokus hat, P337; Tab/Coop-Taste wechseln ueber TruheFokusInventar/TruheFokusTruhe). Ein blosses Activate()
    // der Maus kaempfte dagegen - darum wechselt GT dort ueber CoopTruheMausFokus (kleiner Helfer in CoopTruhe.cpp, ruft dieselben
    // Fokus-Funktionen). Sonst (Coop-Inventar allein, Truhe der Welt, Pluendern) reicht Activate(). Unter Othello aus: OTHELLO_ABI liegt vorn
    // auf oCItemContainer::Draw und bedient die Maus in seinem Inventar selbst (CoopHookOffForProfile, OthelloCompat.cpp).
    // Gothic.ini [GOTHICCOOP] coopInvMouse=0 schaltet es ab.
    struct InvCell {
        oCItemContainer* cont;
        oCItem* item;
        int x, y, cx, cy;   // Bildpunkte in screen
    };
    static std::vector<InvCell> InvCells, InvCellsBuild;   // letztes fertiges Bild / Bild in Arbeit
    static oCItemContainer* InvDrawCont = NULL;            // Behaelter, dessen Draw gerade laeuft
    static bool InvDrawSeen = false;                       // seit der letzten Uebernahme lief ein Draw (auch ohne Gegenstand)
    static int InvMouseOpt = -1;
    static int InvLastX = -1, InvLastY = -1;
    static bool InvLeftWas = false;
    static DWORD InvNoCellsSince = 0;
    static bool InvNoCellsLogged = false;
    static int InvLogOnOff = 0, InvLogSel = 0, InvLogClick = 0, InvLogMiss = 0, InvLogKey = 0;
    int CoopTruheMausFokus(oCItemContainer* c);   // u298: CoopTruhe.cpp (Coop-Inventar neben dem eigenen Inventar)

    static bool InvMouseOptOn() {
        if (InvMouseOpt < 0)
            InvMouseOpt = IniInt("coopInvMouse", 1) != 0 ? 1 : 0;
        return InvMouseOpt == 1;
    }

    static bool InvMouseBudget(int& n, int max) {
        if (n >= max)
            return false;
        n++;
        return true;
    }

    void __fastcall oCItemContainer_Draw_Coop(oCItemContainer* _this, void* edx);
    CInvoke<void(__thiscall*)(oCItemContainer*)> Ivk_oCItemContainer_Draw_Coop(CoopAddr::oCItemContainer_Draw, &oCItemContainer_Draw_Coop,
        (!CoopAddr::oCItemContainer_Draw || CoopHookOffForProfile(CoopAddr::oCItemContainer_Draw)) ? IVK_DISABLED : COOP_IVK(Mouse));
    void __fastcall oCItemContainer_Draw_Coop(oCItemContainer* _this, void* edx) {
        oCItemContainer* was = InvDrawCont;   // verschachtelt (Draw ruft nie Draw eines anderen, aber sicher ist sicher)
        InvDrawCont = _this;
        InvDrawSeen = true;
        Ivk_oCItemContainer_Draw_Coop(_this);
        InvDrawCont = was;
    }

    void __fastcall oCItem_RenderItemView_Coop(oCItem* _this, void* edx, zCWorld* world, zCViewBase* view, float f);
    CInvoke<void(__thiscall*)(oCItem*, zCWorld*, zCViewBase*, float)> Ivk_oCItem_RenderItemView_Coop(CoopAddr::oCItem_RenderItemView,
        &oCItem_RenderItemView_Coop,
        (!CoopAddr::oCItem_RenderItemView || CoopHookOffForProfile(CoopAddr::oCItem_RenderItemView)) ? IVK_DISABLED : COOP_IVK(Mouse));
    void __fastcall oCItem_RenderItemView_Coop(oCItem* _this, void* edx, zCWorld* world, zCViewBase* view, float f) {
        oCItemContainer* c = InvDrawCont;
        if (c && _this && view && InvCellsBuild.size() < 512 && MouseEnabled && InvMouseOptOn() &&
            view != static_cast<zCViewBase*>(c->viewItemInfoItem) && view != static_cast<zCViewBase*>(c->viewItemInfo)) {
            int x = 0, y = 0, cx = 0, cy = 0;
            view->GetViewport(x, y, cx, cy);
            if (cx > 0 && cy > 0) {
                InvCell cell = { c, _this, x, y, cx, cy };
                InvCellsBuild.push_back(cell);
            }
        }
        Ivk_oCItem_RenderItemView_Coop(_this, world, view, f);
    }

    // Gothic zeichnet nach den Behaeltern die Handels-Dialoge mit zCViewDraw::GetScreen().Render() - danach ist das Bild fertig: Felder
    // uebernehmen, Zeiger obenauf (er liegt als Kind von screen sonst unter Inventar und Handel)
    void __fastcall zCViewDraw_Render_Coop(zCViewDraw* _this);
    CInvoke<void(__fastcall*)(zCViewDraw*)> Ivk_zCViewDraw_Render_Coop(CoopAddr::zCViewDraw_Render, &zCViewDraw_Render_Coop,
        (!CoopAddr::zCViewDraw_Render || CoopHookOffForProfile(CoopAddr::zCViewDraw_Render)) ? IVK_DISABLED : COOP_IVK(Mouse));
    void __fastcall zCViewDraw_Render_Coop(zCViewDraw* _this) {
        Ivk_zCViewDraw_Render_Coop(_this);
        if (_this != &zCViewDraw::GetScreen())
            return;
        // Render von screen mehrfach je Bild: nur uebernehmen, wenn seitdem ein Behaelter gezeichnet wurde (ein leerer Behaelter liefert
        // eine leere Liste - auch die gilt, sonst blieben Felder eines eben geleerten oder geschlossenen Behaelters stehen)
        if (InvDrawSeen || !InvCellsBuild.empty()) {
            InvCells.swap(InvCellsBuild);
            InvCellsBuild.clear();
            InvDrawSeen = false;
        }
        if (InvMouseOn && MouseView && MouseView->ondesk)
            MouseView->Blit();
    }

    static oCViewDialogTrade* InvMouseTrade() {
        oCViewDialogTrade* t = oCInformationManager::GetInformationManager().DlgTrade;
        return t && t->IsActive() ? t : NULL;
    }

    static int InvMouseOpenCount() {
        int n = 0;
        for (zCList<oCItemContainer>* l = oCItemContainer::contList.GetNextInList(); l; l = l->GetNextInList())
            if (l->GetData() && l->GetData()->IsOpen())
                n++;
        return n;
    }

    static bool InvMouseWanted() {
        if (CoopProfileIsOthello() || !MouseEnabled || !InvMouseOptOn() || !player || IsLoadingLevel || zCMenu::GetActive())
            return false;
        return InvMouseTrade() || InvMouseOpenCount() > 0;
    }

    // Index von it in der Liste des Behaelters (wie oCItemContainer::selectedItem), sonst -1
    static int InvMouseItemIndex(oCItemContainer* c, oCItem* it) {
        if (!c || !c->contents || !it)
            return -1;
        int j = 0;
        for (zCListSort<oCItem>* l = c->contents->next; l && j < 10000; l = l->next, j++)
            if (l->data == it)
                return j;
        return -1;
    }

    // Feld waehlen: Behaelter aktiv machen (Handel: Abschnitt umschalten), selectedItem setzen. Rueckgabe: der Gegenstand (aus der Liste des
    // Behaelters bestaetigt - die Felder sind vom letzten Bild und koennten veraltet sein), sonst NULL
    // Behaelter lebt noch: steht in oCItemContainer::contList (Close nimmt ihn heraus, bevor Gothic einen Pluender- oder Handelsbehaelter
    // loescht) oder gehoert zum offenen Handel - erst danach virtuelle Aufrufe (die Felder sind vom letzten Bild)
    static bool InvMouseContLive(oCItemContainer* c) {
        if (!c)
            return false;
        for (zCList<oCItemContainer>* l = oCItemContainer::contList.GetNextInList(); l; l = l->GetNextInList())
            if (l->GetData() == c)
                return true;
        oCViewDialogTrade* tr = InvMouseTrade();
        if (!tr)
            return false;
        if ((tr->DlgInventoryNpc && c == tr->DlgInventoryNpc->StealContainer) || (tr->DlgInventoryPlayer && c == tr->DlgInventoryPlayer->Inventory))
            return true;
#if ENGINE < Engine_G2
        if ((tr->DlgContainerNpc && c == tr->DlgContainerNpc->ItemContainer) || (tr->DlgContainerPlayer && c == tr->DlgContainerPlayer->ItemContainer))
            return true;
#endif
        return false;
    }

    static oCItem* InvMouseSelect(const InvCell& cell, bool click) {
        oCItemContainer* cont = cell.cont;
        if (!InvMouseContLive(cont) || !cont->IsOpen())
            return NULL;
        const int idx = InvMouseItemIndex(cont, cell.item);
        if (idx < 0)
            return NULL;
        oCItem* it = cell.item;   // steht in der Liste von cont, also lebt er
        bool changed = false;
        const bool wasActive = cont->IsActive() != 0;
        oCViewDialogTrade* tr = InvMouseTrade();
        if (tr) {
            int section = -1;
            if (tr->DlgInventoryNpc && cont == tr->DlgInventoryNpc->StealContainer)
                section = oCViewDialogTrade::TRADE_SECTION_LEFT_INVENTORY;
            else if (tr->DlgInventoryPlayer && cont == tr->DlgInventoryPlayer->Inventory)
                section = oCViewDialogTrade::TRADE_SECTION_RIGHT_INVENTORY;
#if ENGINE < Engine_G2
            else if (tr->DlgContainerNpc && cont == tr->DlgContainerNpc->ItemContainer)
                section = oCViewDialogTrade::TRADE_SECTION_LEFT_CONTAINER;
            else if (tr->DlgContainerPlayer && cont == tr->DlgContainerPlayer->ItemContainer)
                section = oCViewDialogTrade::TRADE_SECTION_RIGHT_CONTAINER;
#endif
            if (section < 0)
                return NULL;   // gehoert zu keinem Abschnitt des Handels - nichts anfassen
            if ((int)tr->SectionTrade != section) {
                tr->OnSection((oCViewDialogTrade::zTTradeSection)section);
                changed = true;
            }
        }
        else if (!CoopTruheMausFokus(cont) && !cont->IsActive()) {
            cont->Activate();
            changed = true;
        }
        if (!changed && !wasActive && cont->IsActive())
            changed = true;   // Coop-Fokus gewechselt
        if (cont->selectedItem != idx) {
            cont->selectedItem = idx;
            changed = true;
        }
        if (changed && InvMouseBudget(InvLogSel, 30))
            MouseLog("Inventar-Maus: %s in %s gew" COOP_AE "hlt%s (P410)", it->GetInstanceName().ToChar(),
                tr ? "Handel" : (player && cont == &player->inventory2) ? "Inventar" : "Beh" COOP_AE "lter", click ? " per Klick" : "");
        return it;
    }

    // Feld unter (x, y): das zuletzt gezeichnete (obenauf), der Behaelter muss noch offen sein
    static const InvCell* InvMouseHit(int x, int y) {
        for (int i = (int)InvCells.size() - 1; i >= 0; i--) {
            const InvCell& c = InvCells[i];
            if (x >= c.x && y >= c.y && x < c.x + c.cx && y < c.y + c.cy)
                return InvMouseContLive(c.cont) && c.cont->IsOpen() ? &c : NULL;
        }
        return NULL;
    }

    static bool InvMouseClickKey() {
        const InvCell* hit = InvMouseHit(InvMouseX, InvMouseY);
        const InvCell c = hit ? *hit : InvCell();
        if (hit && InvMouseSelect(c, true))
            return true;
        if (InvMouseBudget(InvLogMiss, 10))
            MouseLog("Inventar-Maus: Klick neben die Felder - nichts (P410)");
        return false;
    }

    static void InvMouseFrame() {
        MouseInit();
        const bool want = MouseEnabled && screen && screen->psizex > 0 && screen->psizey > 0 && InvMouseWanted();
        if (!want) {
            if (InvMouseOn && InvMouseBudget(InvLogOnOff, 40))
                MouseLog("Inventar-Maus: aus (P410)");
            InvMouseOn = false;
            InvMouseOwnsClicks = false;
            InvNoCellsSince = 0;
            InvNoCellsLogged = false;
            InvCells.clear();   // kein Behaelter offen: keine Felder mit alten Zeigern aufheben
            InvCellsBuild.clear();
            InvDrawSeen = false;
            if (MouseView && MouseView->ondesk && MouseView->owner) {   // wie CoopMenuMouseHide: Zeiger aus screen nehmen
                MouseView->owner->RemoveItem(MouseView);
                MouseFixScreenLast();
            }
            return;
        }
        int x = 0, y = 0, cw = 0, ch = 0;
        if (!MousePointerPos(x, y, cw, ch)) {   // Zeiger nicht lesbar/ausserhalb: er ist schon aus screen genommen
            InvMouseOn = false;
            InvMouseOwnsClicks = false;
            return;
        }
        MouseShowCursorAt(x, y, "Inventar");
        const bool wasOn = InvMouseOn;
        InvMouseOn = true;
        const bool left = CoopAddr::zCInput_Win32_mouseLeft && *(volatile int*)CoopAddr::zCInput_Win32_mouseLeft != 0;
        const DWORD now = GetTickCount();
        if (!wasOn) {   // gerade aufgegangen: Lage und Knopf nur merken (nichts ueberfahren, kein Klick)
            InvLastX = x;
            InvLastY = y;
            InvLeftWas = left;
            if (InvMouseBudget(InvLogOnOff, 40)) {
                oCViewDialogTrade* tr = InvMouseTrade();
                MouseLog("Inventar-Maus: an - %d Beh" COOP_AE "lter offen, Handel %s, %d Felder (P410)", InvMouseOpenCount(),
                    tr ? "ja" : "nein", (int)InvCells.size());
            }
        }
        const bool moved = x != InvLastX || y != InvLastY;
        const bool click = left && !InvLeftWas;
        InvLastX = x;
        InvLastY = y;
        InvLeftWas = left;
        InvMouseX = x;
        InvMouseY = y;
        // Gothics eigenen Linksklick steuern: G2A ueber den GetKey-Haken (0x20C), G1 ueber den Merker (kein 0x802 an die Behaelter)
        InvMouseOwnsClicks = true;
        InvMouseTick = now;
        if (CoopAddr::zCInputCallback_prevMouseLeft)
            *(volatile int*)CoopAddr::zCInputCallback_prevMouseLeft = 1;
        const InvCell* hit = InvMouseHit(x, y);
        if (moved && hit) {
            const InvCell c = *hit;
            InvMouseSelect(c, false);
        }
        if (click && CoopAddr::zCInputCallback_prevMouseLeft) {   // G1: Aktionstaste einlegen (G2A: Gothics Klick, GetKey-Haken)
            oCItem* it = NULL;
            if (hit) {
                const InvCell c = *hit;
                it = InvMouseSelect(c, true);
            }
            if (!it) {
                if (InvMouseBudget(InvLogMiss, 10))
                    MouseLog("Inventar-Maus: Klick neben die Felder - nichts (P410)");
            }
            else {
                zCArray<unsigned short> keys;
                zinput->GetBinding(GAME_ACTION, keys);
                int key = 0;
                for (int i = 0; i < keys.GetNum() && !key; i++)
                    if (keys[i] < 0x100)
                        key = keys[i];
                if (!key && keys.GetNum() > 0)
                    key = keys[0];
                if (key) {
                    MousePushKey(key);
                    if (InvMouseBudget(InvLogClick, 40))
                        MouseLog("Inventar-Maus: Klick auf %s -> Aktion (Taste 0x%X) (P410)", it->GetInstanceName().ToChar(), key);
                }
                else if (InvMouseBudget(InvLogKey, 1))
                    MouseLog("Inventar-Maus: keine Taste f" COOP_UE "r die Aktion gebunden (GetBinding) - Klick ohne Wirkung (P410)");
            }
        }
        // Behaelter offen, aber keine Felder erfasst (RenderItem umgeleitet?): einmal je Oeffnen melden
        if (!InvCells.empty()) {
            InvNoCellsSince = 0;
            InvNoCellsLogged = false;
        }
        else if (!InvNoCellsSince)
            InvNoCellsSince = now;
        else if (!InvNoCellsLogged && now - InvNoCellsSince > 2000) {
            InvNoCellsLogged = true;
            MouseLog("Inventar-Maus: keine Felder erfasst (RenderItem umgeleitet?) (P410)");
        }
    }

    // --- u298 (P411): Othellos Zeiger durch GTs Pfeil ersetzen (nur Othello) ----------------------------------------------------------
    //
    // Nutzer 25.11. (siehe P410): die Maus soll in jedem Fenster dieselbe sein. Seit u288 (P372) zeichnet GT in Gothics Menues unter Othello
    // seinen eigenen Pfeil; Othellos Fenster (Inventar, Handel, B-Fenster ...) zeichnen OTHELLO_CURSOR.TGA selbst. OTHELLO_ABI laedt sie
    // ueber zCTexture::Load(zSTRING&, int) (G1 0x005C8AF0) in zwei Tabellen (OTHELLO_ABI+0xBC80 Fall 28, +0xB2221 Fall 13) und zeichnet sie
    // an der aus GetCursorPos gerechneten Lage. OTHELLO_CURSOR-C.TEX (TexturesOthello4.0.vdf): 512 x 512 DXT5, klassischer Pfeil, Spitze bei
    // Pixel (154, 44) = (0.30078, 0.08594) der Textur. GT ersetzt den Namen beim Laden durch GOTHICCOOP_CURSOR_OTH.TGA (-C.TEX in Gothics
    // Ordner fuer vorkompilierte Texturen, assets\coop-cursor-othello.tex, tools\cursortex.py --spitze 0.30078 0.08594): derselbe Pfeil wie im
    // Menue, Spitze an derselben relativen Stelle - Othello zeichnet ihn mit unveraendertem Klickpunkt und in seiner Ebene (ueber seinen
    // Fenstern). Gothic.ini [GOTHICCOOP] coopOthelloCursor=0 behaelt Othellos Zeiger (auch coopMenuMouse=0, das nur die Maus in den
    // Menues abschaltet, und coopMenuCursor mit
    // anderer Textur lassen ihn). Haken nur unter Othello (CoopHookOffForProfile, OthelloCompat.cpp).
    static bool OthCursorWanted() {
        if (!CoopProfileIsOthello() || !zoptions)
            return false;
        MouseInit();
        return MouseEnabled && MouseCursorOwn && IniInt("coopOthelloCursor", 1) != 0;
    }

    static int OthCursorState = 0;   // 0 noch nicht versucht, 1 Textur liegt bereit, -1 nicht schreibbar

    zCTexture* __cdecl zCTexture_Load_Coop(zSTRING& name, int flags);
    CInvoke<zCTexture*(__cdecl*)(zSTRING&, int)> Ivk_zCTexture_Load_Coop(CoopAddr::zCTexture_Load, &zCTexture_Load_Coop,
        (!CoopAddr::zCTexture_Load || CoopHookOffForProfile(CoopAddr::zCTexture_Load)) ? IVK_DISABLED : COOP_IVK(Mouse));
    zCTexture* __cdecl zCTexture_Load_Coop(zSTRING& name, int flags) {
        const char* n = name.ToChar();
        if (n && (!_stricmp(n, "OTHELLO_CURSOR.TGA") || !_stricmp(n, "OTHELLO_CURSOR")) && OthCursorWanted()) {
            if (!OthCursorState) {
                std::string where;
                const bool ok = CoopAssetWrite(DIR_COMPILED_TEXTURES, "GOTHICCOOP_CURSOR_OTH-C.TEX", CoopCursorOthZtex, sizeof(CoopCursorOthZtex), where);
                OthCursorState = ok ? 1 : -1;
                if (ok)
                    MouseLog("Othellos Zeiger ersetzt (OTHELLO_CURSOR.TGA -> GOTHICCOOP_CURSOR_OTH.TGA, Spitze an Othellos Stelle) (P411)");
                else
                    MouseLog("Othellos Zeiger bleibt (P411): GOTHICCOOP_CURSOR_OTH-C.TEX nicht schreibbar (%s)", where.c_str());
            }
            if (OthCursorState > 0) {
                zSTRING alt("GOTHICCOOP_CURSOR_OTH.TGA");
                return Ivk_zCTexture_Load_Coop(alt, flags);
            }
        }
        return Ivk_zCTexture_Load_Coop(name, flags);
    }

    void CoopMenuMousePulse() {
        MouseInit();
        zCMenu* menu = zCMenu::GetActive();
        if (!MouseEnabled || !MenuMouseAn() || !menu || !screen || screen->psizex <= 0 || screen->psizey <= 0) {
            CoopMenuMouseHide();
            return;
        }
        const bool wasOn = MouseMenuOn;
        MouseMenuTick = GetTickCount();
        MouseMenuOn = true;
        InvMouseOn = false;   // u298 (P410): im Menue zeigt der Menue-Takt den Zeiger
        InvMouseOwnsClicks = false;
        MouseFixScreenLast();   // v63: Ende-Zeiger je Menuebild richtig halten (auch fuer InsertLast anderer)
        MouseChoiceRefresh(menu);   // u24: Pfeile der Auswahlfelder nach Wechsel der Markierung

        // v60: Start-Diagnose (erstes Menuebild, dann nach 1, 3 und 6 s)
        if (!MouseDiagStart)
            MouseDiagStart = MouseMenuTick;
        const DWORD diagStart = MouseDiagStart;
        static int diagStep = 0;
        // v61: Menue-Lebenslauf in der ersten Minute - Wechsel des aktiven Menues und jeder m_exitState (+0xC24) ungleich 0
        // (1 = zurueck/Esc, 2 = ausfuehren), mit ForceSelAction-Merker (+0xCB4); zCMenu::Run prueft m_exitState nach HandleFrame
        if (MouseMenuTick - diagStart < 60000) {
            static zCMenu* lastMenu = NULL;
            static int lastExit = 0;
            const int ex = (int)menu->m_exitState;
            if (menu != lastMenu) {
                MouseLog("Lebenslauf: aktives Men" COOP_UE " %s (%p), vorher %p, m_exitState %d, inGame %d, ogame %p", menu->name.ToChar(),
                    (void*)menu, (void*)lastMenu, ex, zCMenu::inGameMenu, (void*)ogame);
                lastMenu = menu;
                lastExit = ex;
            }
            else if (ex != lastExit) {
                MouseLog("Lebenslauf: Men" COOP_UE " %s m_exitState %d -> %d (erzwungen %d)", menu->name.ToChar(), lastExit, ex,
                    menu->forcedSelAction);
                lastExit = ex;
            }
        }
        static const DWORD diagAt[] = { 0, 1000, 3000, 6000 };
        if (diagStep < 4 && MouseMenuTick - diagStart >= diagAt[diagStep]) {
            char why[40];
            _snprintf(why, sizeof(why), "Start-Diagnose %d (%u ms)", diagStep + 1, (unsigned)(MouseMenuTick - diagStart));
            why[sizeof(why) - 1] = 0;
            MouseDumpScreen(menu, why);
            diagStep++;
        }

        // Gothics eigene Knoepfe: links aus (wir schicken die Taste selbst), rechts nur einmal je Klick.
        // v62: nur, wenn das Menue (oder sein laufendes Eingabefeld) oberster Eingabe-Empfaenger ist. Test v58-v61: "beim Start
        // nur Hintergrundbild, Hauptmenue erst nach Esc" - erst seit der Maus; das Hauptmenue war dabei aktiv (Lebenslauf v61),
        // ueber ihm lagen zwei Othello-Fenster, und Othello wertet Gothics Linksklick-Code 0x802 in eigenen Eingabe-Behandlern
        // aus (OTHELLO_ABI, 11 Stellen). Liegt ein anderer Empfaenger oben (zCInputCallback::inputList, erster Knoten
        // *0x008DE1A8 {Daten, naechster} - GetInput fragt von dort aus), bekommt er Gothics Klicks wie vor v58.
        // v64: Menue ohne Eintraege (Othellos Steuerung zeichnet und bedient sich selbst) - GT kann darin nichts anklicken und
        // laesst Gothics Klicks wie vor v58 durch
        zCInputCallback* top = MouseTopInput();
        zCMenuItem* activeItem = MouseActiveItem(menu);
        // u298 (P409): laeuft ein Eingabefeld, das die markierte Beschriftung gestartet hat (Speicherplatz), liegt oben das Feld selbst - auch
        // das ist "Menue oben" (sonst blieb Gothics Klick an, G1: Unions Patch SAVE MENU CONFIRM LMB, G2A: 0x20C landete vor GTs RETURN)
        zCMenuItem* runInput = MouseRunningInput(menu, top);
        const bool menuOnTop = menu->m_listItems.GetNum() > 0 && (top == static_cast<zCInputCallback*>(menu) ||
            (activeItem && top == static_cast<zCInputCallback*>(activeItem)) || runInput != NULL);
        zCMenuItem* runList = menuOnTop ? NULL : MouseRunningList(menu, top);   // v92: Themenliste (Tagebuch) laeuft
        zCMenuItem* runText = (menuOnTop || runList) ? NULL : MouseRunningItem(menu, top, MENU_ITEM_TEXT);   // v99: Thema offen
        MouseListWatch(menu, top, runList, runText);   // v99 (H27c)
        if (menuOnTop != MouseMenuOnTopWas || top != MouseTopWas) {
            if (MouseTopLogged < 80) {   // v92: 40 statt 20 (Test v91: Grenze vor dem Tagebuch erreicht); v99: 80
                MouseTopLogged++;
                MouseLog("Eingabe oben: %p (vtable %08X) - %s", (void*)top, top ? *(DWORD*)top : 0,
                    menuOnTop ? "Men" COOP_UE " selbst, GT steuert Klicks" : runList ? "Liste im Men" COOP_UE " (Tagebuch), Linksklick = RETURN"
                    : runText ? "Thema offen (Tagebuch), Linksklick = Esc"
                    : "NICHT das Men" COOP_UE " - Gothics Klicks gehen an diesen Empf" COOP_AE "nger");
            }
            MouseMenuOnTopWas = menuOnTop;
            MouseTopWas = top;
        }
        const bool left = *(volatile int*)CoopAddr::zCInput_Win32_mouseLeft != 0;
        if (!left)
            MouseSwallowLeft = false;
        if (CoopAddr::zCInputCallback_mouseCodes && (menuOnTop || runList || runText || MouseSwallowLeft)) {   // v99: auch nach eigenem Klick, bis der Knopf los ist
            if (CoopAddr::zCInputCallback_prevMouseLeft)   // u2: in G2A gibt es den Merker nicht (CoopAddr.h)
                *(volatile int*)CoopAddr::zCInputCallback_prevMouseLeft = 1;
            *(volatile int*)CoopAddr::zCInput_Win32_mouseRight = 0;
        }
        const bool click = left && !MouseLeftWas && (menuOnTop || runList || runText);
        MouseLeftWas = left;
        if (click)
            MouseSwallowLeft = true;
        // u8b (Test u8, G2A): G2A legt Rad, Links- und Rechtsklick selbst als Codes in den Tastenpuffer, zCMenu::HandleEvent macht
        // daraus UP/DOWN, RETURN, ESCAPE (CoopAddr.h). Die eigene Umsetzung in u8 verdoppelte jeden Radschritt und jeden
        // Rechtsklick - im Esc-Menue sprang die Auswahl ueber "Weiterspielen" hinaus, der Klick ins Leere galt dann "Neues Spiel".
        // Jetzt: Rad und rechts macht Gothic, nur Gothics Linksklick 0x20C nimmt GT heraus, solange GT die Klicks steuert
        // (Haken auf zCInput_Win32::GetKey unten) - wie in G1.
        MouseOwnsClicks = menuOnTop || runList || runText;

        // v58 ff.: Fenster vorn, Zeigerlage, Zeiger zeichnen - seit u298 in MousePointerPos / MouseShowCursorAt (auch fuer die Inventar-Maus)
        int x = 0, y = 0, cw = 0, ch = 0;
        if (!MousePointerPos(x, y, cw, ch))
            return;
        MouseLogMenu(menu, cw, ch);
        MouseShowCursorAt(x, y, menu->name.ToChar());

        if (!wasOn) {   // Menue gerade aufgegangen: Vorauswahl nicht ueberfahren, solange die Maus ruht
            MouseLastX = x;
            MouseLastY = y;
        }
        const bool moved = x != MouseLastX || y != MouseLastY;
        MouseLastX = x;
        MouseLastY = y;

        // u21: Tagebuch - Themen unter dem Zeiger markieren und anklicken, ohne erst den Reiter zu waehlen (MouseListFrame)
        if (!runText && MouseListFrame(menu, runList, menuOnTop, x, y, moved, click))
            return;
        // v92: laufende Themenliste - die Menue-Eintraege dahinter nicht markieren (sonst wechselte die Kategorie unter der Liste)
        if (runList) {
            if (click) {
                MousePushKey(0x1C);   // RETURN -> ShowContent des markierten Themas
                if (MouseClicksLogged < 80) {
                    MouseClicksLogged++;
                    MouseLog("Klick in %s auf die Liste %s -> RETURN (Thema anzeigen)", menu->name.ToChar(), runList->id.ToChar());
                }
            }
            return;
        }
        // v99 (H27c): Thema offen - Linksklick schliesst es wie Esc (Tastaturweg); Gothics 0x802 bleibt aus
        if (runText) {
            if (click) {
                MousePushKey(0x01);   // ESCAPE
                if (MouseClicksLogged < 80) {
                    MouseClicksLogged++;
                    MouseLog("Klick in %s auf das Thema %s -> Esc (Thema schlie" "\xDF" "en)", menu->name.ToChar(), runText->id.ToChar());
                }
            }
            return;
        }

        const bool editing = runInput != NULL || MouseEditing(menu);   // u298 (P409): auch das von der Beschriftung gestartete Feld
        int valueIdx = -1;
        const int hit = editing ? -1 : MouseHit(menu, x, y, valueIdx);

        // v86: eigene Wahl erkennen. Neues aktives Menue = noch keine; m_mainSel aendert sich ohne GT (Rad 0x809/0x80A und
        // Pfeiltasten laufen ueber zCMenu::HandleEvent vor diesem Takt) = gewaehlt - in den ersten 200 ms nicht (Aufbau)
        bool wheel = false;
        if (menu != MouseSelMenu) {
            MouseSelMenu = menu;
            MouseSelSeen = menu->m_mainSel;
            MouseSelSince = MouseMenuTick;
            MouseUserSel = false;
        }
        else if (menu->m_mainSel != MouseSelSeen && CoopLoadListWheel(menu, MouseSelSeen, menu->m_mainSel)) {
            // v95: Liste "Spielstand waehlen" - das Rad blaettert den Inhalt, die Markierung bleibt (CoopMenuLobby.cpp)
            wheel = true;
            MouseSelSeen = menu->m_mainSel;
        }
        else if (menu->m_mainSel != MouseSelSeen) {
            if (MouseSelSeen >= 0 && MouseMenuTick - MouseSelSince > 200 && !MouseUserSel) {
                MouseUserSel = true;
                if (MouseUserSelLogged < 20) {
                    MouseUserSelLogged++;
                    MouseLog("Wahl per Rad/Taste in %s (Eintrag %d) - Linksklick gilt dem markierten Eintrag", menu->name.ToChar(),
                        menu->m_mainSel);
                }
            }
            MouseSelSeen = menu->m_mainSel;
        }
        // v95: Leiste der Liste (Griff ziehen, Schiene anklicken) - Klick und Ziehen gehoeren ihr, kein Ueberfahren dabei
        if (!editing && CoopLoadListBar(menu, x, y, left && (menuOnTop || runList), click)) {
            MouseSelSeen = menu->m_mainSel;
            return;
        }
        if (moved && hit >= 0 && !wheel) {
            if (hit != menu->m_mainSel)
                MouseSelect(menu, hit);
            if (menu->m_mainSel == hit)
                MouseUserSel = true;   // ueberfahren = gewaehlt
            MouseSelSeen = menu->m_mainSel;
        }

        if (!click)
            return;
        if (editing) {
            // u298 (P409, Nutzer 25.11.: "Speichern abschliessen geht nicht mit dem Klick"): RETURN VORN in den Puffer - die Schleife des Felds
            // (zCMenuItem::Input) holt es noch in dieser Runde selbst, hinten verlor es GetInput an das Feld (siehe MousePushKeyFront)
            MousePushKeyFront(0x1C);   // Eingabe fertig
            if (MouseClicksLogged < 80) {
                MouseClicksLogged++;
                zCMenuItem* ei = runInput ? runInput : MouseActiveItem(menu);
                MouseLog("Klick in %s: Eingabe %s fertig -> RETURN vorn in den Tastenpuffer (P409)", menu->name.ToChar(),
                    ei ? ei->id.ToChar() : "?");
            }
            return;
        }
        // v86: nach eigener Wahl gilt der markierte Eintrag, auch wenn der Zeiger daneben oder auf einem anderen steht
        const int sel = menu->m_mainSel;
        const bool selOk = sel >= 0 && sel < menu->m_listItems.GetNum() && menu->m_listItems[sel] &&
            menu->m_listItems[sel]->GetIsSelectable();
        const bool useSel = MouseUserSel && selOk && hit != sel;
        int target = hit;
        if (useSel) {
            target = sel;
            valueIdx = -1;   // nicht das Wertfeld unter dem Zeiger - das gehoert zu einer anderen Zeile
        }
        else {
            if (hit < 0)
                return;   // Klick ins Leere ohne eigene Wahl
            MouseSelect(menu, hit);
            if (menu->m_mainSel != hit)
                return;
        }
        const char* where = useSel ? (hit < 0 ? " (markiert, Zeiger im Leeren)" : " (markiert, Zeiger auf anderem Eintrag)") : "";
        zCMenuItem* it = menu->m_listItems[target];
        // v62: Auswahlfeld/Regler direkt umschalten wie zCMenu::HandleEvent bei LEFT/RIGHT (vtable +0x30 ToggleValue(Schritt,
        // Umlauf), zCMenuItemChoice 0x004D6F30) - linke Haelfte des Werts zurueck, sonst weiter; Auswahl mit Umlauf, Regler ohne.
        // Test v61: "bei der Modellauswahl nicht mehr davor waehlen, nur das naechste" (bis v61 immer SPACE = weiter)
        zCMenuItem* toggle = MouseToggleTarget(menu, target, valueIdx);
        if (toggle) {
            const bool slider = toggle->m_parType == MENU_ITEM_SLIDER;
            const int step = (valueIdx >= 0 && x < toggle->pposx + toggle->psizex / 2) ? -1 : 1;
            ((int(__thiscall*)(zCMenuItem*, int, int))(*(DWORD**)toggle)[CoopAddr::vtslot_zCMenuItem_ToggleValue / 4])(toggle, step,
                slider ? 0 : 1);
            if (MouseClicksLogged < 80) {
                MouseClicksLogged++;
                MouseLog("Klick in %s auf %s%s%s -> %s", menu->name.ToChar(), it ? it->id.ToChar() : "?", valueIdx >= 0 ? " (Wert)" : "",
                    where, step < 0 ? "zur" COOP_UE "ck" : "weiter");
            }
            return;
        }
        MousePushKey(0x1C);   // RETURN - Gothics HandleEvent wirkt auf den markierten Eintrag (m_mainSel = target)
        if (MouseClicksLogged < 80) {
            MouseClicksLogged++;
            MouseLog("Klick in %s auf %s%s%s -> RETURN", menu->name.ToChar(), it ? it->id.ToChar() : "?", valueIdx >= 0 ? " (Wert)" : "",
                where);
        }
    }

    // u171: Vorfuehrung fuer Aufnahmen (CoopShow.cpp) - eine Taste wie vom Spieler; das Menue holt sie im naechsten Bild ab (auch in
    // verschachtelten Untermenues, die Gothic in zCMenu::Run laufen laesst)
    bool CoopMenuPushKey(int key) {
        MousePushKey(key);
        return true;
    }

#else   // Modul in dieser Engine nicht freigegeben (CoopModulesReport)
    bool CoopMenuPushKey(int) { return false; }   // u171
    void CoopMenuMousePulse() {}
    void CoopMenuMouseHide() {}
    void CoopMenuMouseGameFrame() {}
    bool CoopMenuMouseState(int& x, int& y, bool& left) { x = y = -1; left = false; return false; }
    unsigned CoopMenuMouseSelectSeq() { return 0; }
#endif
}
