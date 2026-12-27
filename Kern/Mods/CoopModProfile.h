// Mod-Profil als Datei (u194, P196; docs\MODULE.md Abschnitt 6). Wird in CoopCore.cpp im Namensraum der Engine eingebunden, nach
// Mods\CoopModList.h und vor CoopProfile() - ohne #pragma once, weil Mehr-Engine-Builds Sources.h je Engine neu einbinden.
//
// Was eine Mod nur an Daten braucht, steht in einer Datei im Ordner system\ - ohne neuen Bau der DLL:
//   system\GothicCoopMod-<Ini>.json   Mod mit eigener Spiel-Ini (-game:<Ini>.ini), z. B. GothicCoopMod-LoA.json
//   system\GothicCoopMod.json         Spiel ohne -game (etwa eine Mod mit eigenem Gothic-Ordner)
// Bekannte Mods (Mods\CoopModList.h) bringen ihr Profil im selben Format eingebaut mit; die Datei ergaenzt es. Eintraege:
//   "name"            Anzeigename (Log, Abgleich mit dem Partner) - sonst der Titel aus [INFO] der Ini
//   "engine"          "G1", "G1A", "G2" oder "G2A" - passt sie nicht, gilt die Datei nicht
//   "perPcVars"       Skript-Ganzzahlen, die je PC bleiben (nie im Story-Abgleich, P190); "NAME_*" = alle mit dieser Vorsilbe.
//                     Beim Laden und Uebernehmen gilt der Wert des geladenen Stands (Zustand dieses PCs: Anzeigen, Handles, Zeiger)
//   "heroVars"        u197 (P207): Werte des eigenen Helden (Talente, Rezepte, Uebung, Erfolge, Boni) - nie im Story-Abgleich und
//                     wie Gothics eigene Heldenwerte mit dem Helden gesichert (COOPHERO.TXT): beim Uebernehmen des Host-Stands
//                     (bei jedem Verbinden) behaelt der Client seine eigenen. Schreibweise wie "perPcVars"
//   "deltaVars"       u199 (P213): Zaehler, die nur Spieler-Skripte hochzaehlen (+= in Mob-, Gegenstands-, Dialogskripten) - der
//                     Abgleich schickt die Aenderung statt des Werts, damit gleichzeitige Schritte beider Spieler nicht verloren gehen.
//                     Nie fuer Zaehler aus Schleifen, die auf beiden PCs laufen (dort zaehlte jeder Schritt doppelt). Schreibweise wie oben
//   "maskVars"        u299 (NB3): Ganzzahlen, deren einzelne Bits Merker sind (RX_SetIntMaskValue) - der Abgleich schickt den Wert, der
//                     Empfaenger uebernimmt nur die geaenderten Bits, damit gleichzeitige Setzungen beider Spieler nicht verloren gehen.
//                     Auch grosse Werte (ab 0x400000) sind erlaubt. Schreibweise wie oben
//   "startVars"       u207 (P241): Ablauf-Zaehler, die ein Skript-Takt auf jedem PC weiterschaltet (Zwischensequenzen mit dem eigenen
//                     Helden) - nur der Start (0 -> Wert) geht an den Partner, danach zaehlt jeder PC selbst; beim Empfaenger beginnt
//                     der Ablauf immer bei 1 (u220, P258 - der Absender kann zwischen zwei Abgleichen schon weiter sein). Nicht in der Pruefrunde
//                     "Alle Skript-Variablen gleich". Schreibweise wie oben
//   "heroStates"     u199 (P221): KI-Zustaende von NPCs (ZS_...), deren Skripte HERO als "den Spieler hier" meinen (Beschwoerung um den
//                     Helden, Hinrichtung, Arena-Regeln): waehrend des Zustands zeigt HERO auf den Spieler, gegen den der NPC kaempft,
//                     sonst auf den naechsten Spieler. Schreibweise wie oben ("ZS_ARENA_*")
//   "worldVars"       u200 (P224): reine Waechter aus Welt-Inits {"NAME": "WELT"} (WELT = Dateiname ohne Pfad und Endung, z. B. "GOLDMINE"):
//                     wie Gothics Eintritts-Merker (P139) nie im Abgleich, sie gehoeren zur Weltdatei - wer die Welt mit der eigenen Datei
//                     betritt, fuehrt ihren Init-Block selbst aus. Nur fuer Werte, die allein die Welt-Init setzt
//   "vobSync"         u201 (P226): Namen von Welt-Objekten, deren Sichtbarkeit, Kollision, Durchsichtigkeit und Aussehen Skripte im eigenen
//                     Prozess aendern (Ikarus: zCVob-Bits, SetVisual) - der Coop gleicht diese Felder zwischen PCs in derselben Welt ab.
//                     Nur ganze Namen (kein *)
//   "npcVars"         u299 (NB6): Skriptkonstanten mit der Nummer eines Zusatzwerts je NPC (AIVRX_..., VAR_...) - der Coop gleicht
//                     diese Werte zwischen PCs ab. Nur ganze Namen (kein *)
//   "joinVars"        u299 (NB6): Ganzzahlen, deren Aenderung in einem Gespraech wie ein Gildenbeitritt zaehlt (Druide, Schamane):
//                     die Werte gelten je Held - der Partner hat sie nicht hoeren muessen. Nur ganze Namen (kein *)
//   "heroFiles"       u299 (NB6): Dateien eines Spielstands, die dem eigenen Helden gehoeren (Schnellleisten) - beim Uebernehmen einer
//                     fremden Welt bleibt die eigene Kopie erhalten. Nur Dateinamen ohne Pfad, mit Endung .SAV
//   "worldFuncs"      u299 (NB10): Skriptfunktionen der Mod, die die Welt veraendern (Objekte einsetzen und entfernen, Tueren und
//                     Truhen sperren, Truhen fuellen, Uebergaenge aendern) - der Coop leitet sie weiter, damit die Wirkung nicht auf
//                     dem PC bleibt, dessen Skript sie aufruft. Schreibweise "NAME(S[IFNK]|[SIFNK])[:HOST|:TRUHE]": Name, in Klammern
//                     ein Buchstabe je Parameter (S Text, I Ganzzahl, F Kommazahl, N hoechstens ein NPC, K Nummer einer Instanz),
//                     hinter "|" die Parameter, die beim Erkennen gleicher Ereignisse nicht mitzaehlen, ":host" nur der Host fuehrt
//                     aus, ":truhe" aendert einen Truheninhalt (die normale Truhenmeldung bleibt stumm)
//   "missionItems"    u299 (NB17): die echten Quest-Gegenstaende der Mod - nur sie spiegelt der Coop (bekommen und abgeben beide Helden).
//                     Fuer Mods, in denen fast jeder Gegenstand das Zeichen ITEM_MISSION traegt; ohne diese Liste entscheidet das Zeichen.
//                     Erzeugt von tools\mod_questgegenstaende.py. Nur ganze Namen (kein *)
//   "startFlag"       u299 (NB6): Ganzzahl, die ungleich 0 wird, wenn das Startgespraech der Mod fertig ist (Ganzzahl oder Konstante)
//   "saveFlag"        u299 (NB6): Ganzzahl oder Konstante, die 0 ist, solange die Mod das Speichern verbietet
//   "testWorld"       u275 (P347): zweite Welt fuer die Welten-Schritte des Coop-Tests ("ARCHOLOS_SEWERS.ZEN", "LOA\WUESTE.ZEN") -
//                     sonst Khorinis bzw. Minental, sofern die Skripte deren Startfunktion haben. Nicht in der Pruefsumme
//   "configDefaults"  Vorgaben fuer Schalter aus GothicCoopConfig.json ("coop..."), solange die Datei des Spielers sie nicht setzt
//   "notes"           Hinweise, die beim Start ins Log gehen (bekannte Grenzen der Mod)
// Kommentare (// und /* */) sind erlaubt, Eintraege mit "_" am Anfang werden uebergangen. Hier wird nur gelesen, kein Log
// geschrieben: CoopProfile() laeuft schon bei der ersten Logzeile. Die Meldungen schreibt CoopModsInit (Mods\CoopMods.cpp).

// u299 (NB10): ein Eintrag aus "worldFuncs" - eine Skriptfunktion der Mod, die die Welt veraendert (Mods\CoopModForward.cpp)
struct CoopModWorldFunc {
    std::string name;   // Skript-External, gross
    std::string sig;    // Signatur in Grossbuchstaben ohne "|" (alle Parameter), z. B. "SKI"
    int zaehlt;         // Zahl der Parameter vor dem "|" (ohne "|" alle) - nur diese gehen in den Schluessel
    bool host;          // ":host" - nur der Host fuehrt aus, der Client fragt an
    bool truhe;         // ":truhe" - aendert einen Truheninhalt, die normale Truhenmeldung bleibt stumm
};

struct CoopModData {
    std::string source;                    // woher: "eingebaut", "system\GothicCoopMod-LoA.json", "eingebaut + ..." (leer = nichts)
    std::string fileShown;                 // gesuchte Datei (system\...), auch wenn sie fehlt - fuer den Hinweis im Log
    bool fileFound = false;
    bool fileUsed = false;
    std::string fileError;                 // warum eine gefundene Datei nicht gilt
    std::string name;                      // "name"
    std::vector<std::string> perPcExact;   // "perPcVars" ohne *, gross, sortiert
    std::vector<std::string> perPcPrefix;  // "perPcVars" mit * am Ende (nur die Vorsilbe), gross, sortiert
    std::vector<std::string> heroExact;    // u197 (P207): "heroVars" ohne *, gross, sortiert
    std::vector<std::string> heroPrefix;   // u197 (P207): "heroVars" mit * am Ende (nur die Vorsilbe)
    std::vector<std::string> deltaExact;   // u199 (P213): "deltaVars" ohne *
    std::vector<std::string> deltaPrefix;  // u199 (P213): "deltaVars" mit * am Ende (nur die Vorsilbe)
    std::vector<std::string> maskExact;    // u299 (NB3): "maskVars" ohne *, gross, sortiert
    std::vector<std::string> maskPrefix;   // u299 (NB3): "maskVars" mit * am Ende (nur die Vorsilbe)
    std::vector<std::string> startExact;   // u207 (P241): "startVars" ohne *
    std::vector<std::string> startPrefix;  // u207 (P241): "startVars" mit * am Ende (nur die Vorsilbe)
    std::vector<std::string> zsExact;      // u199 (P221): "heroStates" ohne *
    std::vector<std::string> zsPrefix;     // u199 (P221): "heroStates" mit * am Ende (nur die Vorsilbe)
    std::map<std::string, std::string> worldVars;   // u200 (P224): "worldVars" Name -> Welt (beides gross)
    std::vector<std::string> vobSync;               // u201 (P226): "vobSync" Objektnamen (gross, sortiert)
    std::vector<std::string> npcVars;               // u299 (NB6): "npcVars" Skriptkonstanten der Zusatzwerte je NPC (gross, sortiert)
    std::vector<std::string> joinVars;              // u299 (NB6): "joinVars" Ganzzahlen wie ein Gildenbeitritt (gross, sortiert)
    std::vector<std::string> heroFiles;             // u299 (NB6): "heroFiles" Dateien des eigenen Helden (gross, sortiert)
    std::vector<std::string> worldFuncs;            // u299 (NB10): "worldFuncs" Skriptfunktionen der Mod, die die Welt veraendern (gross, sortiert)
    std::vector<std::string> missionItems;          // u299 (NB17): "missionItems" echte Quest-Gegenstaende (gross, sortiert)
    std::string startFlag;                          // u299 (NB6): "startFlag" Merker des Startgespraechs der Mod (gross)
    std::string saveFlag;                           // u299 (NB6): "saveFlag" Merker gegen das Speichern (gross)
    std::string testWorld;                          // u275 (P347): "testWorld" Welt fuer den Coop-Test (gross)
    json configDefaults = json::object();  // "configDefaults" (nur "coop..."-Schalter)
    std::vector<std::string> notes;        // "notes"
    std::vector<std::string> warnings;     // uebergangene Eintraege (Log)
    std::vector<std::string> applied;      // was CoopModApplyConfigDefaults gesetzt hat (Log)
    unsigned stamp = 0;                    // Pruefsumme der Daten, 0 = keine Daten (Abgleich mit dem Partner)
};

static CoopModData& CoopModDataRef() {
    static CoopModData d;
    return d;
}

static const char* CoopModEngineName() {
    return COOP_ENGINE_SWITCH("G1", "G1A", "G2", "G2A");
}

// Schalter, die das COOP-Menue beim ersten Start aus GothicCoopConfig.json in Gothic.ini [GOTHICCOOP] uebernimmt (CoopDifficulty.cpp,
// CoopDiffDefaults) - aus einem Mod-Profil blieben sie dort auch fuer andere Mods derselben Installation stehen
static bool CoopModMenuKey(const std::string& k) {
    return k == "coopStorySync" || k == "coopAutoSaveMinutes" || k == "coopTakeHostStateOnConnect";
}

static std::string CoopModUpperTrim(const std::string& in) {
    const size_t a = in.find_first_not_of(" \t\r\n"), b = in.find_last_not_of(" \t\r\n");
    std::string s = a == std::string::npos ? std::string() : in.substr(a, b - a + 1);
    for (char& c : s)
        c = (char)toupper((unsigned char)c);
    return s;
}

// u299 (NB10): einen "worldFuncs"-Eintrag zerlegen. Format: NAME(S[IFNK]|[SIFNK])[:HOST|:TRUHE] - Name, in Klammern ein Buchstabe je
// Parameter, nach einem "|" die Parameter, die beim Erkennen gleicher Ereignisse nicht mitzaehlen; der Zusatz steht hinter der Klammer.
// false bei: leerem Namen, fremden Zeichen im Namen, fehlenden Klammern, fremden Buchstaben, mehr als 8 Parametern, mehr als einem N,
// mehr als einem "|", fremdem Zusatz, Text nach dem Zusatz. Leere Klammern (NAME()) sind erlaubt.
static bool CoopModWorldFuncParse(const std::string& text, CoopModWorldFunc& f) {
    const std::string s = CoopModUpperTrim(text);
    f = CoopModWorldFunc();
    if (s.empty())
        return false;
    const size_t kl = s.find('(');
    if (kl == std::string::npos || kl == 0)
        return false;
    const std::string name = s.substr(0, kl);
    for (char c : name)
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    const size_t sch = s.find(')', kl);
    if (sch == std::string::npos)
        return false;
    const std::string innen = s.substr(kl + 1, sch - kl - 1), rest = s.substr(sch + 1);
    bool host = false, truhe = false;
    if (!rest.empty()) {
        if (rest == ":HOST")
            host = true;
        else if (rest == ":TRUHE")
            truhe = true;
        else
            return false;   // anderer Zusatz oder Text danach
    }
    std::string mit, ohne;
    const size_t pipe = innen.find('|');
    if (pipe != std::string::npos) {
        if (innen.find('|', pipe + 1) != std::string::npos)
            return false;   // mehr als ein "|"
        mit = innen.substr(0, pipe);
        ohne = innen.substr(pipe + 1);
    }
    else
        mit = innen;
    const std::string alle = mit + ohne;
    if (alle.size() > 8)
        return false;
    int nN = 0;
    for (char c : alle) {
        if (c == 'S' || c == 'I' || c == 'F' || c == 'K')
            continue;
        if (c == 'N')
            nN++;
        else
            return false;
    }
    if (nN > 1)
        return false;
    f.name = name;
    f.sig = alle;
    f.zaehlt = (int)mit.size();
    f.host = host;
    f.truhe = truhe;
    return true;
}

// Ein Profil im Dateiformat lesen und in d ergaenzen. false (mit err) bei kaputtem JSON, keinem Objekt oder fremder Engine - dann
// bleibt d unberuehrt. Einzelne ungueltige Eintraege werden uebergangen und in d.warnings gemeldet.
static bool CoopModParse(const std::string& text, const std::string& what, CoopModData& d, std::string& err) {
    json j;
    try {
        j = json::parse(text, nullptr, true, true);   // Kommentare erlaubt
    }
    catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    if (!j.is_object()) {
        err = "kein JSON-Objekt { ... }";
        return false;
    }
    if (j.contains("engine")) {
        if (!j["engine"].is_string()) {
            err = "\"engine\" ist kein Text";
            return false;
        }
        const std::string e = j["engine"].get<std::string>();
        if (_stricmp(e.c_str(), CoopModEngineName())) {
            err = "gilt fuer die Engine " + e + ", hier laeuft " + CoopModEngineName();
            return false;
        }
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        const std::string k = it.key();
        const json& v = it.value();
        if (k.empty() || k[0] == '_' || k == "$schema" || k == "engine")
            continue;
        if (k == "name") {
            if (v.is_string() && !v.get<std::string>().empty())
                d.name = v.get<std::string>().substr(0, 80);
            else
                d.warnings.push_back(what + ": \"name\" ist kein Text - uebergangen");
        }
        else if (k == "perPcVars" || k == "heroVars" || k == "deltaVars" || k == "heroStates" || k == "startVars" ||
            k == "maskVars") {   // u197 (P207), u199 (P213, P221), u207 (P241), u299 (NB3)
            if (!v.is_array()) {
                d.warnings.push_back(what + ": \"" + k + "\" ist keine Liste [ ... ] - uebergangen");
                continue;
            }
            std::vector<std::string>& exact = k == "heroVars" ? d.heroExact : k == "deltaVars" ? d.deltaExact : k == "heroStates" ? d.zsExact :
                k == "startVars" ? d.startExact : k == "maskVars" ? d.maskExact : d.perPcExact;   // u299 (NB3)
            std::vector<std::string>& prefix = k == "heroVars" ? d.heroPrefix : k == "deltaVars" ? d.deltaPrefix : k == "heroStates" ? d.zsPrefix :
                k == "startVars" ? d.startPrefix : k == "maskVars" ? d.maskPrefix : d.perPcPrefix;   // u299 (NB3)
            for (const json& x : v) {
                if (!x.is_string()) {
                    d.warnings.push_back(what + ": Eintrag in \"" + k + "\" ist kein Text - uebergangen");
                    continue;
                }
                std::string s = CoopModUpperTrim(x.get<std::string>());
                const size_t star = s.find('*');
                if (s.empty() || (star != std::string::npos && (star + 1 != s.size() || star < 2))) {
                    d.warnings.push_back(what + ": \"" + x.get<std::string>() + "\" in \"" + k + "\" ungueltig (ein * nur am Ende, "
                        "davor mindestens zwei Zeichen) - uebergangen");
                    continue;
                }
                if (star == std::string::npos)
                    exact.push_back(s);
                else
                    prefix.push_back(s.substr(0, star));
            }
        }
        else if (k == "vobSync" || k == "npcVars" || k == "joinVars" || k == "heroFiles" || k == "missionItems") {   // u201 (P226), u299 (NB6, NB17)
            if (!v.is_array()) {
                d.warnings.push_back(what + ": \"" + k + "\" ist keine Liste [ ... ] - uebergangen");
                continue;
            }
            for (const json& x : v) {
                const std::string s = x.is_string() ? CoopModUpperTrim(x.get<std::string>()) : std::string();
                if (s.empty() || s.find('*') != std::string::npos) {
                    d.warnings.push_back(what + ": Eintrag in \"" + k + "\" ungueltig (ganzer Name als Text) - uebergangen");
                    continue;
                }
                if (k == "heroFiles") {   // u299 (NB6): nur ein Dateiname, kein Pfad
                    if (s.find('\\') != std::string::npos || s.find('/') != std::string::npos || s.find(':') != std::string::npos ||
                        s.find("..") != std::string::npos || s.size() < 5 || s.compare(s.size() - 4, 4, ".SAV")) {
                        d.warnings.push_back(what + ": Eintrag in \"heroFiles\" ungueltig (Dateiname ohne Pfad, mit Endung .SAV) - uebergangen");
                        continue;
                    }
                    d.heroFiles.push_back(s);
                    continue;
                }
                if (k == "npcVars")
                    d.npcVars.push_back(s);
                else if (k == "joinVars")
                    d.joinVars.push_back(s);
                else if (k == "missionItems")   // u299 (NB17)
                    d.missionItems.push_back(s);
                else
                    d.vobSync.push_back(s);
            }
        }
        else if (k == "worldFuncs") {   // u299 (NB10)
            if (!v.is_array()) {
                d.warnings.push_back(what + ": \"worldFuncs\" ist keine Liste [ ... ] - uebergangen");
                continue;
            }
            for (const json& x : v) {
                if (!x.is_string()) {
                    d.warnings.push_back(what + ": Eintrag in \"worldFuncs\" ist kein Text - uebergangen");
                    continue;
                }
                const std::string s = x.get<std::string>();
                CoopModWorldFunc f;
                if (!CoopModWorldFuncParse(s, f)) {
                    d.warnings.push_back(what + ": \"" + s + "\" in \"worldFuncs\" ungueltig - uebergangen");
                    continue;
                }
                d.worldFuncs.push_back(CoopModUpperTrim(s));
            }
        }
        else if (k == "startFlag" || k == "saveFlag") {   // u299 (NB6)
            const std::string s = v.is_string() ? CoopModUpperTrim(v.get<std::string>()) : std::string();
            if (s.empty() || s.find('*') != std::string::npos)
                d.warnings.push_back(what + ": \"" + k + "\" ist kein Name als Text (ohne *) - uebergangen");
            else if (k == "startFlag")
                d.startFlag = s;
            else
                d.saveFlag = s;
        }
        else if (k == "testWorld") {   // u275 (P347)
            const std::string s = v.is_string() ? CoopModUpperTrim(v.get<std::string>()) : std::string();
            if (s.empty())
                d.warnings.push_back(what + ": \"testWorld\" ist kein Weltname als Text - uebergangen");
            else
                d.testWorld = s;
        }
        else if (k == "worldVars") {   // u200 (P224)
            if (!v.is_object()) {
                d.warnings.push_back(what + ": \"worldVars\" ist kein Objekt { \"NAME\": \"WELT\" } - uebergangen");
                continue;
            }
            for (auto c = v.begin(); c != v.end(); ++c) {
                const std::string n = CoopModUpperTrim(c.key());
                if (n.empty() || n.find('*') != std::string::npos || !c.value().is_string() || CoopModUpperTrim(c.value().get<std::string>()).empty()) {
                    d.warnings.push_back(what + ": \"" + c.key() + "\" in \"worldVars\" ungueltig (Name ohne *, Welt als Text) - uebergangen");
                    continue;
                }
                d.worldVars[n] = CoopModUpperTrim(c.value().get<std::string>());
            }
        }
        else if (k == "configDefaults") {
            if (!v.is_object()) {
                d.warnings.push_back(what + ": \"configDefaults\" ist kein Objekt { ... } - uebergangen");
                continue;
            }
            for (auto c = v.begin(); c != v.end(); ++c) {
                const std::string ck = c.key();
                if (ck.compare(0, 4, "coop") != 0)
                    d.warnings.push_back(what + ": Vorgabe \"" + ck + "\" - nur Coop-Schalter (\"coop...\") - uebergangen");
                else if (CoopModMenuKey(ck))
                    d.warnings.push_back(what + ": Vorgabe \"" + ck + "\" gilt ueber das COOP-Menue - uebergangen");
                else if (c.value().is_null() || c.value().is_object())
                    d.warnings.push_back(what + ": Vorgabe \"" + ck + "\" ohne gueltigen Wert - uebergangen");
                else
                    d.configDefaults[ck] = c.value();
            }
        }
        else if (k == "notes") {
            if (!v.is_array()) {
                d.warnings.push_back(what + ": \"notes\" ist keine Liste [ ... ] - uebergangen");
                continue;
            }
            for (const json& x : v)
                if (x.is_string() && !x.get<std::string>().empty() && d.notes.size() < 10)
                    d.notes.push_back(x.get<std::string>().substr(0, 300));
        }
        else
            d.warnings.push_back(what + ": unbekannter Eintrag \"" + k + "\" (fuer eine neuere Fassung?) - uebergangen");
    }
    return true;
}

static unsigned CoopModFnv(const std::string& s) {
    unsigned h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

// Listen ordnen, doppelte weg, Pruefsumme ueber alle Daten (gleiche Daten in anderer Reihenfolge = gleiche Pruefsumme, ausser "notes")
static void CoopModFinish(CoopModData& d) {
    for (std::vector<std::string>* v : { &d.perPcExact, &d.perPcPrefix, &d.heroExact, &d.heroPrefix, &d.deltaExact, &d.deltaPrefix,
        &d.startExact, &d.startPrefix, &d.zsExact, &d.zsPrefix, &d.maskExact, &d.maskPrefix, &d.vobSync, &d.npcVars, &d.joinVars,   // u299 (NB3)
        &d.heroFiles, &d.worldFuncs, &d.missionItems }) {   // u299 (NB6), u299 (NB10), u299 (NB17)
        std::sort(v->begin(), v->end());
        v->erase(std::unique(v->begin(), v->end()), v->end());
    }
    if (d.perPcExact.empty() && d.perPcPrefix.empty() && d.heroExact.empty() && d.heroPrefix.empty() && d.deltaExact.empty() &&
        d.deltaPrefix.empty() && d.startExact.empty() && d.startPrefix.empty() && d.zsExact.empty() && d.zsPrefix.empty() &&
        d.maskExact.empty() && d.maskPrefix.empty() && d.worldVars.empty() &&   // u299 (NB3)
        d.vobSync.empty() && d.npcVars.empty() && d.joinVars.empty() && d.heroFiles.empty() && d.worldFuncs.empty() &&   // u299 (NB10)
        d.missionItems.empty() && d.startFlag.empty() && d.saveFlag.empty() &&   // u299 (NB6), u299 (NB17)
        d.configDefaults.empty() && d.notes.empty()) {
        d.stamp = 0;
        return;
    }
    std::string all;
    for (const std::string& s : d.perPcExact)
        all += s + ",";
    all += "|";
    for (const std::string& s : d.perPcPrefix)
        all += s + "*,";
    all += "|" + d.configDefaults.dump() + "|";
    for (const std::string& s : d.notes)
        all += s + "\n";
    if (!d.heroExact.empty() || !d.heroPrefix.empty()) {   // u197 (P207): nur mit Heldenwerten - Kennungen aelterer Profile bleiben gleich
        all += "|hero:";
        for (const std::string& s : d.heroExact)
            all += s + ",";
        for (const std::string& s : d.heroPrefix)
            all += s + "*,";
    }
    if (!d.deltaExact.empty() || !d.deltaPrefix.empty()) {   // u199 (P213): nur mit Zaehlern - aeltere Kennungen bleiben gleich
        all += "|delta:";
        for (const std::string& s : d.deltaExact)
            all += s + ",";
        for (const std::string& s : d.deltaPrefix)
            all += s + "*,";
    }
    if (!d.maskExact.empty() || !d.maskPrefix.empty()) {   // u299 (NB3): nur mit Bitmasken - aeltere Kennungen bleiben gleich
        all += "|mask:";
        for (const std::string& s : d.maskExact)
            all += s + ",";
        for (const std::string& s : d.maskPrefix)
            all += s + "*,";
    }
    if (!d.startExact.empty() || !d.startPrefix.empty()) {   // u207 (P241): nur mit Ablauf-Zaehlern - aeltere Kennungen bleiben gleich
        all += "|start:";
        for (const std::string& s : d.startExact)
            all += s + ",";
        for (const std::string& s : d.startPrefix)
            all += s + "*,";
    }
    if (!d.zsExact.empty() || !d.zsPrefix.empty()) {   // u199 (P221): nur mit Zustaenden - aeltere Kennungen bleiben gleich
        all += "|zs:";
        for (const std::string& s : d.zsExact)
            all += s + ",";
        for (const std::string& s : d.zsPrefix)
            all += s + "*,";
    }
    if (!d.worldVars.empty()) {   // u200 (P224): nur mit Welt-Waechtern - aeltere Kennungen bleiben gleich
        all += "|world:";
        for (auto& w : d.worldVars)
            all += w.first + "=" + w.second + ",";
    }
    if (!d.vobSync.empty()) {   // u201 (P226)
        all += "|vob:";
        for (const std::string& s : d.vobSync)
            all += s + ",";
    }
    if (!d.npcVars.empty()) {   // u299 (NB6): nur mit Zusatzwerten je NPC - aeltere Kennungen bleiben gleich
        all += "|npcv:";
        for (const std::string& s : d.npcVars)
            all += s + ",";
    }
    if (!d.joinVars.empty()) {   // u299 (NB6): nur mit Beitritts-Werten - aeltere Kennungen bleiben gleich
        all += "|join:";
        for (const std::string& s : d.joinVars)
            all += s + ",";
    }
    if (!d.heroFiles.empty()) {   // u299 (NB6): nur mit Dateien des Helden - aeltere Kennungen bleiben gleich
        all += "|hfile:";
        for (const std::string& s : d.heroFiles)
            all += s + ",";
    }
    if (!d.startFlag.empty()) {   // u299 (NB6)
        all += "|startflag:" + d.startFlag;
    }
    if (!d.saveFlag.empty()) {   // u299 (NB6)
        all += "|saveflag:" + d.saveFlag;
    }
    if (!d.worldFuncs.empty()) {   // u299 (NB10): nur mit Weltfunktionen - aeltere Kennungen bleiben gleich
        all += "|wf:";
        for (const std::string& s : d.worldFuncs)
            all += s + ",";
    }
    if (!d.missionItems.empty()) {   // u299 (NB17): nur mit eigener Liste - aeltere Kennungen bleiben gleich
        all += "|mi:";
        for (const std::string& s : d.missionItems)
            all += s + ",";
    }
    d.stamp = CoopModFnv(all);
    if (!d.stamp)
        d.stamp = 1;
}

static bool CoopModReadFile(const std::string& path, std::string& text, std::string& err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        err = "nicht lesbar (gesperrt oder ohne Leserecht?)";
        return false;
    }
    char buf[4096];
    size_t k;
    text.clear();
    while ((k = fread(buf, 1, sizeof(buf), f)) > 0 && text.size() <= (256u << 10))
        text.append(buf, k);
    fclose(f);
    if (text.size() > (256u << 10)) {
        err = "groesser als 256 KB";
        return false;
    }
    return true;
}

// Aus CoopProfile(): eingebautes Profil der bekannten Mod, dann die Datei. iniBase = Ini-Name ohne Endung (leer ohne -game).
static void CoopModDataLoad(CoopProfileInfo& p, const CoopModKnown* known, const std::string& iniBase) {
    CoopModData& d = CoopModDataRef();
    if (known && known->builtin) {
        std::string err;
        if (CoopModParse(known->builtin(), "eingebautes Profil", d, err))
            d.source = "eingebaut";
        else
            d.warnings.push_back("eingebautes Profil nicht lesbar (" + err + ") - Baufehler, bitte melden");
    }
    d.fileShown = iniBase.empty() ? std::string("system\\GothicCoopMod.json") : "system\\GothicCoopMod-" + iniBase + ".json";
    const std::string path = CoopGameRoot() + "\\" + d.fileShown;
    if (CoopProfileFileExists(path)) {
        d.fileFound = true;
        std::string text, err;
        if (!CoopModReadFile(path, text, err))
            d.fileError = err;
        else if (CoopModParse(text, d.fileShown, d, err)) {
            d.fileUsed = true;
            d.source += (d.source.empty() ? "" : " + ") + d.fileShown;
        }
        else
            d.fileError = err;
    }
    if (!d.name.empty())
        p.name = d.name;
    if (d.fileUsed) {
        if (p.id == COOP_PROFILE_VANILLA) {   // Spiel ohne -game mit Profil-Datei: eine Mod im eigenen Ordner
            p.id = COOP_PROFILE_MOD;
            p.why = "Profil-Datei " + d.fileShown;
        }
        else if (p.id == COOP_PROFILE_MOD)
            p.why = "-game:" + p.modIni + " (Profil aus " + d.fileShown + ")";
        else
            p.why += ", dazu " + d.fileShown;
    }
    CoopModFinish(d);
}
