// u307 (P479): duennt das Coop-Archiv (saves\coop_archiv) und die Logs (<Spiel>\CoopLogs) aus.
// Bewusst ohne Engine (nur Windows und std), damit die Pruefung die Datei allein uebersetzen kann.

#pragma once

#include <windows.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>

struct CoopAufStand {
    std::string kennung, zeit;         // zeit = "JJJJ-MM-TT_hh-mm-ss" aus der Kennung
    std::vector<std::string> ordner;   // volle Pfade ohne "\" am Ende - Partnerkopien zuerst, der eigene Stand zuletzt
    bool technisch = false, schutz = false, weg = false;
};

struct CoopAufZiel {
    std::vector<std::string> ordner;
    bool log = false;
};

// Ab Stelle ab stehen 19 Zeichen JJJJ-MM-TT_hh-mm-ss
inline bool CoopAufZeit(const std::string& s, size_t ab, std::string& zeit) {
    if (s.size() < ab + 19)
        return false;
    static const size_t strich[] = { 4, 7, 13, 16 };
    for (size_t i = 0; i < 19; i++) {
        const char c = s[ab + i];
        if (i == 10) {
            if (c != '_')
                return false;
            continue;
        }
        bool trenner = false;
        for (size_t k = 0; k < 4; k++)
            if (i == strich[k])
                trenner = true;
        if (trenner) {
            if (c != '-')
                return false;
            continue;
        }
        if (c < '0' || c > '9')
            return false;
    }
    zeit = s.substr(ab, 19);
    return true;
}

inline bool CoopAufZiffern(const std::string& s, size_t ab, size_t bis) {
    if (bis <= ab)
        return false;
    for (size_t i = ab; i < bis; i++)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}

inline bool CoopAufZeichen(const std::string& s, size_t ab, size_t bis) {
    if (bis <= ab)
        return false;
    for (size_t i = ab; i < bis; i++) {
        const char c = s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')
            continue;
        return false;
    }
    return true;
}

// Rolle ab Stelle ab bis zum Ende: HOST oder FRIEND_<Ziffern>, dahinter darf noch -<Ziffern> stehen
inline bool CoopAufRolle(const std::string& s, size_t ab) {
    if (s.size() < ab + 4)
        return false;
    size_t i = ab + 4;
    if (s.compare(ab, 4, "HOST") != 0) {
        if (s.compare(ab, 7, "FRIEND_") != 0)
            return false;
        i = ab + 7;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9')
            i++;
        if (i == ab + 7)
            return false;
    }
    return i == s.size() || (s[i] == '-' && CoopAufZiffern(s, i + 1, s.size()));
}

// Zerlegt einen Ordnernamen des Archivs (Gross- und Kleinschreibung zaehlt). Kennung = alles vor "__von_". Technisch sind vorUebernahme_<Zeit>_<Rolle>,
// vorher_slot<N>_<Zeit>_<Rolle> und rest_slot<N>_<Zeit>.part. false = kein Ordner des Archivs, den laesst das Aufraeumen in Ruhe
inline bool CoopAufKennung(const std::string& name, std::string& kennung, std::string& zeit, bool& technisch) {
    const size_t von = name.find("__von_");
    const std::string kopf = name.substr(0, von);
    if (von != std::string::npos && !CoopAufZeichen(name, von + 6, name.size()))
        return false;
    size_t ab = 0;   // hier beginnt die Zeit
    bool rest = false;
    if (kopf.compare(0, 14, "vorUebernahme_") == 0)
        ab = 14;
    else if (kopf.compare(0, 11, "vorher_slot") == 0 || kopf.compare(0, 9, "rest_slot") == 0) {
        rest = kopf[0] == 'r';
        ab = rest ? 9 : 11;
        const size_t s = kopf.find('_', ab);
        if (s == std::string::npos || !CoopAufZiffern(kopf, ab, s))
            return false;
        ab = s + 1;
    }
    technisch = ab > 0;
    if (!CoopAufZeit(kopf, ab, zeit))
        return false;
    if (rest) {
        if (von != std::string::npos || kopf.substr(ab + 19) != ".part")
            return false;
    }
    else if (kopf.size() < ab + 20 || kopf[ab + 19] != '_' || !CoopAufRolle(kopf, ab + 20))
        return false;
    kennung = kopf;
    return true;
}

// CRC32 wie zlib (Polynom 0xEDB88320, Start und Ende mit ~)
inline unsigned CoopAufCrc(const std::string& s) {
    unsigned crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < s.size(); i++) {
        crc ^= (unsigned char)s[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (unsigned)(-(int)(crc & 1)));
    }
    return ~crc;
}

// Nullbits am Ende dieser CRC, hoechstens 31
inline int CoopAufStufe(const std::string& kennung) {
    const unsigned c = CoopAufCrc(kennung);
    int n = 0;
    while (n < 31 && !((c >> n) & 1u))
        n++;
    return n;
}

// Die neuesten hoechstens/2 bleiben. Von den aelteren bleibt, wer Stufe >= L hat; L steigt ab 1, bis hoechstens "hoechstens" uebrig sind. Die Stufe kommt aus der Kennung, nicht
// aus der Stelle in der Liste: so behalten beide PCs dieselben Staende, auch wenn ihre Listen verschieden lang sind. false = Gegenprobe falsch, dann faellt nichts weg
inline bool CoopAufAuswahl(std::vector<CoopAufStand>& v, int hoechstens, int& stufe) {
    stufe = 0;
    for (auto& s : v)
        s.weg = false;
    std::sort(v.begin(), v.end(), [](const CoopAufStand& a, const CoopAufStand& b) { return a.zeit != b.zeit ? a.zeit > b.zeit : a.kennung > b.kennung; });
    const size_t neu = hoechstens > 0 ? (size_t)hoechstens / 2 : 0;
    if (hoechstens <= 0 || v.size() <= neu)
        return true;
    size_t bleibt = 0;
    for (stufe = 1; stufe <= 32; stufe++) {
        bleibt = neu;
        for (size_t i = neu; i < v.size(); i++)
            if (v[i].schutz || CoopAufStufe(v[i].kennung) >= stufe)
                bleibt++;
        if (bleibt <= (size_t)hoechstens)
            break;
    }
    size_t weg = 0;
    for (size_t i = neu; i < v.size(); i++)
        if (!v[i].schutz && CoopAufStufe(v[i].kennung) < stufe) {
            v[i].weg = true;
            weg++;
        }
    if (weg + bleibt == v.size())
        return true;
    for (auto& s : v)
        s.weg = false;
    return false;
}

// wie CoopAufAuswahl, aber alles ab Stelle neueste ohne schutz faellt weg
inline void CoopAufAuswahlTechnisch(std::vector<CoopAufStand>& v, size_t neueste) {
    std::sort(v.begin(), v.end(), [](const CoopAufStand& a, const CoopAufStand& b) { return a.zeit != b.zeit ? a.zeit > b.zeit : a.kennung > b.kennung; });
    for (auto& s : v)
        s.weg = false;
    for (size_t i = 0; i < v.size(); i++)
        if (i >= neueste && !v[i].schutz)
            v[i].weg = true;
}

inline std::string CoopAufOben(const std::string& s) {
    std::string r = s;
    for (auto& c : r)
        c = (char)toupper((unsigned char)c);
    return r;
}

// false, wenn der Ordner einen Unterordner enthaelt oder nicht lesbar ist; bei stand auch, wenn weder COOPSYNC.TXT noch eine Datei *.SAV darin liegt
inline bool CoopAufLoeschbar(const std::string& ordner, bool stand) {
    std::string basis = ordner;
    while (!basis.empty() && (basis[basis.size() - 1] == '\\' || basis[basis.size() - 1] == '/'))
        basis.erase(basis.size() - 1);
    if (basis.empty())
        return false;
    const DWORD att = GetFileAttributesA(basis.c_str());
    if (att == INVALID_FILE_ATTRIBUTES || !(att & FILE_ATTRIBUTE_DIRECTORY) || (att & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    bool sync = false, sav = false, unter = false;
    WIN32_FIND_DATAA fd;
    const HANDLE h = FindFirstFileA((basis + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    do {
        const std::string n = fd.cFileName;
        if (n == "." || n == "..")
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            unter = true;
            break;
        }
        const std::string ob = CoopAufOben(n);
        if (ob == "COOPSYNC.TXT")
            sync = true;
        else if (ob.size() > 4 && ob.compare(ob.size() - 4, 4, ".SAV") == 0)
            sav = true;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (unter)
        return false;
    if (stand && !sync && !sav)
        return false;
    return true;
}

// Endet der Pfad nicht auf "\.weg", sofort 0. Sonst in jedem Unterordner davon alle Dateien loeschen und den Unterordner entfernen. Rueckgabe: geloeschte Bytes
inline long long CoopAufLeeren(const std::string& weg) {
    if (weg.size() < 5 || weg.compare(weg.size() - 5, 5, "\\.weg") != 0)
        return 0;
    long long bytes = 0;
    WIN32_FIND_DATAA fd;
    const HANDLE h = FindFirstFileA((weg + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        const std::string n = fd.cFileName;
        if (n == "." || n == "..")
            continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        const std::string sub = weg + "\\" + n;
        WIN32_FIND_DATAA f2;
        const HANDLE h2 = FindFirstFileA((sub + "\\*").c_str(), &f2);
        if (h2 != INVALID_HANDLE_VALUE) {
            do {
                const std::string m = f2.cFileName;
                if (m == "." || m == "..")
                    continue;
                const std::string p = sub + "\\" + m;
                if (f2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    continue;   // nicht tiefer gehen
                SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                const ULARGE_INTEGER groesse = { { f2.nFileSizeLow, f2.nFileSizeHigh } };
                if (DeleteFileA(p.c_str()))
                    bytes += (long long)groesse.QuadPart;
            } while (FindNextFileA(h2, &f2));
            FindClose(h2);
        }
        SetFileAttributesA(sub.c_str(), FILE_ATTRIBUTE_NORMAL);
        RemoveDirectoryA(sub.c_str());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return bytes;
}

// u307 (P479): ein eigener Faden sucht und waehlt, der Hauptfaden (Takt) verschiebt je Aufruf hoechstens einen Stand nach .weg
class CoopAufraeumer {
public:
    // vor Start() fuellen (Hauptfaden)
    std::string saves, archiv, logs;   // Ordner mit "\" am Ende
    int archivMax = 0, logMax = 0;     // 0 = nie loeschen
    int abstandMs = 30;                // Hauptfaden: hoechstens ein Stand je Abstand
    std::set<std::string> schutz;      // Kennungen, die bleiben
    // ab Bereit()
    int staende = 0, staendeFallen = 0, stufe = 0, logZahl = 0, logsFallen = 0;
    // nach Fertig()
    int staendeWeg = 0, logsWeg = 0, gescheitert = 0;
    long long bytes = 0;
    std::string fehler;

    bool Start();                                  // legt den Faden an; false = laeuft schon oder geht nicht
    bool Laeuft() const;                           // Phase nicht 0
    bool Bereit() const;                           // Phase 2: die Liste steht
    const std::vector<CoopAufZiel>& Liste() const; // nur ansehen, solange Bereit()
    bool Takt(bool frei);                          // Hauptfaden, je Bild; true = etwas verschoben
    void Abbruch();                                // Rest der Liste verwerfen
    bool Fertig();                                 // genau einmal true, wenn der Faden zu Ende ist (Phase 4 -> 0, Handle schliessen)

private:
    volatile LONG phase = 0;     // 0 nichts, 1 der Faden sucht, 2 die Liste steht, der Hauptfaden verschiebt, 3 Liste zu Ende, 4 Faden fertig
    volatile LONG abbruch = 0;
    HANDLE faden = NULL;
    std::vector<CoopAufZiel> ziel;
    size_t dran = 0;                       // naechstes Ziel (Hauptfaden)
    std::vector<CoopAufStand> stand;
    std::map<std::string, size_t> index;   // Kennung -> Stelle in stand
    DWORD letzter = 0;
    int laufNr = 0;

    LONG Phase() const { return InterlockedCompareExchange(const_cast<volatile LONG*>(&phase), 0, 0); }
    bool Abgebrochen() const { return InterlockedCompareExchange(const_cast<volatile LONG*>(&abbruch), 0, 0) != 0; }

    static std::string AufBasis(const std::string& p) {
        std::string s = p;
        while (s.size() > 1 && (s[s.size() - 1] == '\\' || s[s.size() - 1] == '/'))
            s.erase(s.size() - 1);
        return s;
    }

    static bool AufDatei(const std::string& p) {
        const DWORD a = GetFileAttributesA(p.c_str());
        return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }

    // direkte Unterordner (ohne "\"), Namen mit "." am Anfang und Verknuepfungen ausserhalb
    static void AufListen(std::vector<std::string>& out, const std::string& base) {
        out.clear();
        WIN32_FIND_DATAA fd;
        const HANDLE h = FindFirstFileA((base + "*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            const std::string n = fd.cFileName;
            if (n == "." || n == ".." || n[0] == '.')
                continue;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                continue;
            out.push_back(n);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }

    // Zeile "sid=..." der Datei, leer = nicht lesbar oder fehlt
    static std::string AufSidDatei(const std::string& datei) {
        FILE* f = fopen(datei.c_str(), "rb");
        if (!f)
            return std::string();
        char zeile[512];
        std::string sid;
        while (fgets(zeile, sizeof(zeile), f)) {
            if (strncmp(zeile, "sid=", 4))
                continue;
            std::string s = zeile + 4;
            while (!s.empty() && (s[s.size() - 1] == '\r' || s[s.size() - 1] == '\n' || s[s.size() - 1] == ' '))
                s.erase(s.size() - 1);
            sid = s;
            break;
        }
        fclose(f);
        return sid;
    }

    // Fassungsordner: u/v/b mit Ziffern und hoechstens einem kleinen Buchstaben dahinter, oder vor-v35
    static bool AufFassung(const std::string& n) {
        if (n == "vor-v35")
            return true;
        if (n.empty())
            return false;
        const char c = n[0];
        if (c != 'u' && c != 'v' && c != 'b')
            return false;
        size_t i = 1;
        while (i < n.size() && n[i] >= '0' && n[i] <= '9')
            i++;
        if (i == 1)
            return false;
        if (i < n.size() && (n[i] < 'a' || n[i] > 'z' || i + 1 != n.size()))
            return false;
        return true;
    }

    size_t AufStand(const std::string& kennung) {
        auto it = index.find(kennung);
        if (it != index.end())
            return it->second;
        stand.push_back(CoopAufStand());
        const size_t i = stand.size() - 1;
        stand[i].kennung = kennung;
        index[kennung] = i;
        return i;
    }

    // Ordner eines Stands: Partnerkopien zuerst, der eigene Stand zuletzt
    void AufOrdnerHinzu(size_t i, const std::string& voll) {
        if (voll.find("__von_") != std::string::npos)
            stand[i].ordner.insert(stand[i].ordner.begin(), voll);
        else
            stand[i].ordner.push_back(voll);
    }

    // was wegfaellt, kommt in die Liste, die aeltesten zuerst; laesst sich ein Ordner davon nicht loeschen, bleibt der ganze Stand. Rueckgabe: Zahl
    int AufMerken(std::vector<CoopAufStand>& v, bool log) {
        std::sort(v.begin(), v.end(), [](const CoopAufStand& a, const CoopAufStand& b) { return a.zeit != b.zeit ? a.zeit < b.zeit : a.kennung < b.kennung; });
        int n = 0;
        for (auto& s : v) {
            bool geht = s.weg;
            for (size_t i = 0; geht && i < s.ordner.size(); i++)
                geht = CoopAufLoeschbar(s.ordner[i], !log && !s.technisch);
            if (!geht)
                continue;
            ziel.push_back(CoopAufZiel{ s.ordner, log });
            n++;
        }
        return n;
    }

    void AufSuchen();
    void AufFaden();
    static DWORD WINAPI AufFadenProc(LPVOID p);
};

inline bool CoopAufraeumer::Start() {
    if (InterlockedCompareExchange(&phase, 1, 0) != 0)
        return false;
    InterlockedExchange(&abbruch, 0);
    ziel.clear();
    stand.clear();
    index.clear();
    dran = 0;
    staende = staendeFallen = stufe = logZahl = logsFallen = staendeWeg = logsWeg = gescheitert = 0;
    bytes = 0;
    fehler.clear();
    faden = CreateThread(NULL, 0, &CoopAufraeumer::AufFadenProc, this, 0, NULL);
    if (!faden)
        InterlockedExchange(&phase, 0);
    return faden != NULL;
}

inline bool CoopAufraeumer::Laeuft() const {
    return Phase() != 0;
}

inline bool CoopAufraeumer::Bereit() const {
    return Phase() == 2;
}

inline const std::vector<CoopAufZiel>& CoopAufraeumer::Liste() const {
    return ziel;
}

inline void CoopAufraeumer::Abbruch() {   // in Phase 1 sieht der Faden den Merker
    InterlockedExchange(&abbruch, 1);
    InterlockedCompareExchange(&phase, 3, 2);
}

inline bool CoopAufraeumer::Fertig() {
    if (Phase() != 4)
        return false;
    CloseHandle(faden);
    faden = NULL;
    InterlockedExchange(&phase, 0);
    return true;
}

inline bool CoopAufraeumer::Takt(bool frei) {
    if (!frei || Phase() != 2 || Abgebrochen())
        return false;
    const DWORD jetzt = GetTickCount();
    if (letzter && jetzt - letzter < (DWORD)abstandMs)
        return false;
    letzter = jetzt ? jetzt : 1;
    if (dran < ziel.size()) {
        const CoopAufZiel& z = ziel[dran++];   // auch nach einem Fehlschlag kommt das naechste
        const std::string weg = AufBasis(z.log ? logs : archiv) + "\\.weg";
        bool ok = CreateDirectoryA(weg.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
        for (size_t i = 0; ok && i < z.ordner.size(); i++) {
            const std::string& o = z.ordner[i];
            ok = MoveFileA(o.c_str(), (weg + "\\" + std::to_string(++laufNr) + "_" + o.substr(o.find_last_of('\\') + 1)).c_str()) != 0;
        }
        if (!ok)
            gescheitert++;   // der Rest dieses Stands bleibt liegen
        else if (z.log)
            logsWeg++;
        else
            staendeWeg++;
    }
    if (dran >= ziel.size())
        InterlockedCompareExchange(&phase, 3, 2);
    return true;
}

// Faden: schutz ergaenzen, Archiv und Logs lesen, auswaehlen, die Liste fuellen
inline void CoopAufraeumer::AufSuchen() {
    // Was in einem Slot liegt, bleibt: die Kennung in COOPSYNC.TXT
    const std::string slotBasis = AufBasis(saves) + "\\";
    std::vector<std::string> slots;
    AufListen(slots, slotBasis);
    for (auto& s : slots) {
        const std::string sid = CoopAufOben(s) == "COOP_ARCHIV" ? std::string() : AufSidDatei(slotBasis + s + "\\COOPSYNC.TXT");
        if (!sid.empty())
            schutz.insert(sid);
    }
    if (archivMax > 0) {
        const std::string basis = AufBasis(archiv) + "\\";
        std::vector<std::string> top, haupt, durchlauf;
        AufListen(top, basis);
        for (auto& n : top)
            (AufDatei(basis + n + "\\COOPRUN.TXT") ? durchlauf : haupt).push_back(n);
        for (size_t d = 0; d <= durchlauf.size() && !Abgebrochen(); d++) {   // 0 = der Hauptordner
            const std::string hier = d ? basis + durchlauf[d - 1] + "\\" : basis;
            std::vector<std::string> namen;
            if (d)
                AufListen(namen, hier);
            else
                namen = haupt;
            std::set<size_t> normalHier;
            for (auto& n : namen) {
                std::string kennung, zeit;
                bool technisch = false;
                if (!CoopAufKennung(n, kennung, zeit, technisch))
                    continue;
                const size_t i = AufStand(kennung);
                stand[i].zeit = zeit;
                stand[i].technisch = technisch;
                AufOrdnerHinzu(i, hier + n);
                if (!technisch)
                    normalHier.insert(i);
            }
            std::vector<size_t> je(normalHier.begin(), normalHier.end());   // die 5 neuesten Staende je Durchlauf bleiben immer
            std::sort(je.begin(), je.end(), [&](size_t a, size_t b) { return stand[a].zeit != stand[b].zeit ? stand[a].zeit > stand[b].zeit : stand[a].kennung > stand[b].kennung; });
            for (size_t k = 0; k < je.size() && k < 5; k++)
                stand[je[k]].schutz = true;
        }
        std::vector<CoopAufStand> normal, tech;
        for (auto& s : stand) {
            if (schutz.count(s.kennung))
                s.schutz = true;
            (s.technisch ? tech : normal).push_back(s);
        }
        staende = (int)stand.size();
        if (Abgebrochen())
            return;
        if (CoopAufAuswahl(normal, archivMax, stufe))
            CoopAufAuswahlTechnisch(tech, 20);
        else
            fehler = "Archiv: Gegenprobe fehlgeschlagen";   // dann faellt hier nichts weg
        normal.insert(normal.end(), tech.begin(), tech.end());
        staendeFallen = AufMerken(normal, false);
    }
    if (logMax > 0 && !Abgebrochen()) {
        const std::string basis = AufBasis(logs) + "\\";
        std::vector<std::string> top;
        AufListen(top, basis);
        std::vector<CoopAufStand> fassung, welt;   // alle Fassungen zusammen, die Weltprozesse fuer sich
        for (auto& n : top) {
            const bool w = n == "Weltprozess";
            if (!w && !AufFassung(n))
                continue;   // Testinstanz, Test, Teststaende ... wird nicht einmal gelesen
            std::vector<std::string> namen;
            AufListen(namen, basis + n + "\\");
            for (auto& o : namen) {
                CoopAufStand s;
                if (!CoopAufZeit(o, 0, s.zeit) || (o.size() > 19 && (o[19] != '_' || !CoopAufZiffern(o, 20, o.size()))))
                    continue;
                s.kennung = n + "\\" + o;
                s.ordner.push_back(basis + s.kennung);
                (w ? welt : fassung).push_back(s);
            }
        }
        logZahl = (int)(fassung.size() + welt.size());
        int egal = 0;
        const bool f = CoopAufAuswahl(fassung, logMax, egal), w = CoopAufAuswahl(welt, logMax, egal);
        if (!f || !w)
            fehler += "Logs: Gegenprobe fehlgeschlagen";
        logsFallen = AufMerken(fassung, true);
        logsFallen += AufMerken(welt, true);
    }
}

inline void CoopAufraeumer::AufFaden() {
    const std::string wegStaende = AufBasis(archiv) + "\\.weg", wegLogs = AufBasis(logs) + "\\.weg";
    CoopAufLeeren(wegStaende);   // Reste frueherer Durchgaenge (Spiel mittendrin beendet), zaehlen nicht zu bytes
    CoopAufLeeren(wegLogs);
    if (!Abgebrochen())
        AufSuchen();
    if (!ziel.empty() && !Abgebrochen()) {
        InterlockedExchange(&phase, 2);
        while (Phase() == 2 && !Abgebrochen()) {
            bytes += CoopAufLeeren(wegStaende) + CoopAufLeeren(wegLogs);
            Sleep(200);
        }
    }
    InterlockedExchange(&phase, 3);
    bytes += CoopAufLeeren(wegStaende) + CoopAufLeeren(wegLogs);
    RemoveDirectoryA(wegStaende.c_str());   // geht nur, wenn leer
    RemoveDirectoryA(wegLogs.c_str());
    if (logMax > 0) {
        std::vector<std::string> top;
        AufListen(top, AufBasis(logs) + "\\");
        for (auto& n : top)
            if (AufFassung(n))
                RemoveDirectoryA((AufBasis(logs) + "\\" + n).c_str());   // leere Fassungsordner
    }
    InterlockedExchange(&phase, 4);
}

inline DWORD WINAPI CoopAufraeumer::AufFadenProc(LPVOID p) {
    if (!SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN))
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    ((CoopAufraeumer*)p)->AufFaden();
    return 0;
}
