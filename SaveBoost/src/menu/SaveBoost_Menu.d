META
{
  Parser = Menu;
  After  = zUnionMenu.d;
};

// SaveBoost - Einstellungen im Spielmenü (mit Union: Einstellungen -> Union -> SaveBoost).
// Die Auswahlfelder schreiben in die Gothic.ini, Abschnitt [SAVEBOOST]; SaveBoost liest sie beim Speichern und
// nach dem Schließen des Menüs:
//   saveBar     0 = aus (Standard), 1 = Speicherbild mit Ladebalken wie im Originalspiel
//   saveMessage 0 = aus, 1 = "Spiel gespeichert" (Standard), 2 = mit Zeiten
//   keys        0 = SaveBoost reagiert auf keine Taste, 1 = an (Standard)
//   keySave, keyLoad   Schnellspeichern, Schnellladen: Nummer in der Liste
//               SAVEBOOST_KEYS (0 = aus, 1..12 = F1..F12, 13..24 = Umschalt+F1..F12, 25..36 = Strg+F1..F12,
//               37 = wie in SaveBoost.ini [Keys] eingetragen) - dieselbe Reihenfolge wie in saveboost.cpp
// Die Speicherart ist keine Einstellung mehr: SaveBoost speichert immer mit "Effizient".
// Quelltext in UTF-8; tools\package.ps1 legt die Datei in Windows-1252 (wegen der Umlaute) in SaveBoost.vdf ab,
// direkt unter SYSTEM\AUTORUN (nur Skripte dort lassen Union seinen zParserExtender laden).

instance MENUITEM_UNION_AUTO_SAVEBOOST(C_MENU_ITEM_UNION_DEF)
{
  onselaction[0]   = SEL_ACTION_STARTMENU;
  onselaction_s[0] = "MENU_OPT_SAVEBOOST";
  flags            = flags | IT_TXT_CENTER;
  text[0]          = "SaveBoost";
  text[1]          = "Ladebalken, Meldung und Tasten";
};

// Platz (gemessen bei 2560x1440 mit D3D11-Renderer, sonst eher weniger): Beschriftungen bis etwa 12 Zeichen
// (ab 5000 liegt das Auswahlfeld darüber), Infozeile unten (text[1]) bis etwa 45 Zeichen,
// Hinweiszeilen über die volle Breite bis etwa 55 Zeichen. Längeres schneidet Gothic ab.
// Fünf Zeilen im Abstand von 550 wie in Gothics eigenem Spiel-Menü; darunter ein Hinweis, dann "Zurück".
const int SAVEBOOST_DY = 550;
const string SAVEBOOST_KEYS = "aus|F1|F2|F3|F4|F5|F6|F7|F8|F9|F10|F11|F12|Umschalt+F1|Umschalt+F2|Umschalt+F3|Umschalt+F4|Umschalt+F5|Umschalt+F6|Umschalt+F7|Umschalt+F8|Umschalt+F9|Umschalt+F10|Umschalt+F11|Umschalt+F12|Strg+F1|Strg+F2|Strg+F3|Strg+F4|Strg+F5|Strg+F6|Strg+F7|Strg+F8|Strg+F9|Strg+F10|Strg+F11|Strg+F12|wie SaveBoost.ini";

instance MENU_OPT_SAVEBOOST(C_MENU_DEF)
{
  backpic        = MENU_BACK_PIC;
  items[0]       = "MENUITEM_SAVEBOOST_HEADLINE";
  items[1]       = "MENUITEM_SAVEBOOST_BAR";
  items[2]       = "MENUITEM_SAVEBOOST_BAR_CHOICE";
  items[3]       = "MENUITEM_SAVEBOOST_MESSAGE";
  items[4]       = "MENUITEM_SAVEBOOST_MESSAGE_CHOICE";
  items[5]       = "MENUITEM_SAVEBOOST_KEYS";
  items[6]       = "MENUITEM_SAVEBOOST_KEYS_CHOICE";
  items[7]       = "MENUITEM_SAVEBOOST_KEYSAVE";
  items[8]       = "MENUITEM_SAVEBOOST_KEYSAVE_CHOICE";
  items[9]       = "MENUITEM_SAVEBOOST_KEYLOAD";
  items[10]      = "MENUITEM_SAVEBOOST_KEYLOAD_CHOICE";
  items[11]      = "MENUITEM_SAVEBOOST_NOTE";
  items[12]      = "MENUITEM_SAVEBOOST_BACK";
  defaultoutgame = 1;
  defaultingame  = 1;
  flags          = flags | MENU_SHOW_INFO;
};

instance MENUITEM_SAVEBOOST_HEADLINE(C_MENU_ITEM_DEF)
{
  text[0] = "SAVEBOOST";
  type    = MENU_ITEM_TEXT;
  posx    = 0;
  posy    = MENU_TITLE_Y;
  dimx    = 8192;
  flags   = flags & ~IT_SELECTABLE;
  flags   = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Ladebalken
instance MENUITEM_SAVEBOOST_BAR(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Ladebalken";
  text[1]        = "Beim Speichern Balken wie im Original";
  posx           = 1000;
  posy           = MENU_OPT_START_Y + SAVEBOOST_DY * 0;
  dimx           = 4000;
  dimy           = 600;
  onselaction[0] = SEL_ACTION_UNDEF;
  flags          = flags | IT_EFFECTS_NEXT;
};

instance MENUITEM_SAVEBOOST_BAR_CHOICE(C_MENU_ITEM_DEF)
{
  backpic               = MENU_CHOICE_BACK_PIC;
  type                  = MENU_ITEM_CHOICEBOX;
  text[0]               = "aus|an";
  fontname              = MENU_FONT_SMALL;
  posx                  = 5000;
  posy                  = MENU_OPT_START_Y + SAVEBOOST_DY * 0 + MENU_CHOICE_YPLUS;
  dimx                  = MENU_SLIDER_DX;
  dimy                  = MENU_CHOICE_DY;
  onchgsetoption        = "saveBar";
  onchgsetoptionsection = "SAVEBOOST";
  flags                 = flags & ~IT_SELECTABLE;
  flags                 = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Meldung oben links
instance MENUITEM_SAVEBOOST_MESSAGE(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Meldung";
  text[1]        = "Hinweis oben links, auf Wunsch mit Zeiten";
  posx           = 1000;
  posy           = MENU_OPT_START_Y + SAVEBOOST_DY * 1;
  dimx           = 4000;
  dimy           = 600;
  onselaction[0] = SEL_ACTION_UNDEF;
  flags          = flags | IT_EFFECTS_NEXT;
};

instance MENUITEM_SAVEBOOST_MESSAGE_CHOICE(C_MENU_ITEM_DEF)
{
  backpic               = MENU_CHOICE_BACK_PIC;
  type                  = MENU_ITEM_CHOICEBOX;
  text[0]               = "aus|an|mit Zeiten";
  fontname              = MENU_FONT_SMALL;
  posx                  = 5000;
  posy                  = MENU_OPT_START_Y + SAVEBOOST_DY * 1 + MENU_CHOICE_YPLUS;
  dimx                  = MENU_SLIDER_DX;
  dimy                  = MENU_CHOICE_DY;
  onchgsetoption        = "saveMessage";
  onchgsetoptionsection = "SAVEBOOST";
  flags                 = flags & ~IT_SELECTABLE;
  flags                 = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Tasten an/aus
instance MENUITEM_SAVEBOOST_KEYS(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Tasten";
  text[1]        = "SaveBoosts eigene Tasten an oder aus";
  posx           = 1000;
  posy           = MENU_OPT_START_Y + SAVEBOOST_DY * 2;
  dimx           = 4000;
  dimy           = 600;
  onselaction[0] = SEL_ACTION_UNDEF;
  flags          = flags | IT_EFFECTS_NEXT;
};

instance MENUITEM_SAVEBOOST_KEYS_CHOICE(C_MENU_ITEM_DEF)
{
  backpic               = MENU_CHOICE_BACK_PIC;
  type                  = MENU_ITEM_CHOICEBOX;
  text[0]               = "aus|an";
  fontname              = MENU_FONT_SMALL;
  posx                  = 5000;
  posy                  = MENU_OPT_START_Y + SAVEBOOST_DY * 2 + MENU_CHOICE_YPLUS;
  dimx                  = MENU_SLIDER_DX;
  dimy                  = MENU_CHOICE_DY;
  onchgsetoption        = "keys";
  onchgsetoptionsection = "SAVEBOOST";
  flags                 = flags & ~IT_SELECTABLE;
  flags                 = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Taste: Schnellspeichern
instance MENUITEM_SAVEBOOST_KEYSAVE(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Speichern";
  text[1]        = "Taste zum Schnellspeichern";
  posx           = 1000;
  posy           = MENU_OPT_START_Y + SAVEBOOST_DY * 3;
  dimx           = 4000;
  dimy           = 600;
  onselaction[0] = SEL_ACTION_UNDEF;
  flags          = flags | IT_EFFECTS_NEXT;
};

instance MENUITEM_SAVEBOOST_KEYSAVE_CHOICE(C_MENU_ITEM_DEF)
{
  backpic               = MENU_CHOICE_BACK_PIC;
  type                  = MENU_ITEM_CHOICEBOX;
  text[0]               = SAVEBOOST_KEYS;
  fontname              = MENU_FONT_SMALL;
  posx                  = 5000;
  posy                  = MENU_OPT_START_Y + SAVEBOOST_DY * 3 + MENU_CHOICE_YPLUS;
  dimx                  = MENU_SLIDER_DX;
  dimy                  = MENU_CHOICE_DY;
  onchgsetoption        = "keySave";
  onchgsetoptionsection = "SAVEBOOST";
  flags                 = flags & ~IT_SELECTABLE;
  flags                 = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Taste: Schnellladen
instance MENUITEM_SAVEBOOST_KEYLOAD(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Laden";
  text[1]        = "Taste zum Laden des Schnellspeicherstands";
  posx           = 1000;
  posy           = MENU_OPT_START_Y + SAVEBOOST_DY * 4;
  dimx           = 4000;
  dimy           = 600;
  onselaction[0] = SEL_ACTION_UNDEF;
  flags          = flags | IT_EFFECTS_NEXT;
};

instance MENUITEM_SAVEBOOST_KEYLOAD_CHOICE(C_MENU_ITEM_DEF)
{
  backpic               = MENU_CHOICE_BACK_PIC;
  type                  = MENU_ITEM_CHOICEBOX;
  text[0]               = SAVEBOOST_KEYS;
  fontname              = MENU_FONT_SMALL;
  posx                  = 5000;
  posy                  = MENU_OPT_START_Y + SAVEBOOST_DY * 4 + MENU_CHOICE_YPLUS;
  dimx                  = MENU_SLIDER_DX;
  dimy                  = MENU_CHOICE_DY;
  onchgsetoption        = "keyLoad";
  onchgsetoptionsection = "SAVEBOOST";
  flags                 = flags & ~IT_SELECTABLE;
  flags                 = flags | IT_TXT_CENTER;
};

// ------------------------------------------------------------------ Hinweis und Zurück
instance MENUITEM_SAVEBOOST_NOTE(C_MENU_ITEM_DEF)
{
  fontname = MENU_FONT_SMALL;
  text[0]  = "Weitere Tasten: SaveBoost.ini, Abschnitt [Keys]";
  type     = MENU_ITEM_TEXT;
  posx     = 0;
  posy     = MENU_OPT_START_Y + SAVEBOOST_DY * 5 + 100;
  dimx     = 8192;
  dimy     = 350;
  flags    = IT_CHROMAKEYED | IT_TRANSPARENT | IT_TXT_CENTER;
};

instance MENUITEM_SAVEBOOST_BACK(C_MENU_ITEM_DEF)
{
  backpic        = MENU_ITEM_BACK_PIC;
  text[0]        = "Zurück";
  posx           = 1000;
  posy           = MENU_BACK_Y;
  dimx           = 6192;
  dimy           = MENU_OPT_DY;
  onselaction[0] = SEL_ACTION_BACK;
  flags          = flags | IT_TXT_CENTER;
};
