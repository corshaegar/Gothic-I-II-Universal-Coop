// u307 (P480): Schluessel fuer Tagebuchtexte, damit jeder sie in seiner Sprache liest. Ohne Engine, damit docs/nb-coop/pruefung/block49.py die Datei an den Skripten der Spiele laufen laesst.
// Schluessel = Name der Textkonstante (TOPIC_..., LOG_...) oder, bei Texten direkt im Aufruf, "FUNKTION#k/n": die k-te (ab 0) von n namenlosen Textkonstanten im Code dieser Funktion.
// Zwei Sprachfassungen eines Spiels haben denselben Aufbau, nur andere Texte (New Balance deutsch und russisch: alle 6428 Tagebuchtexte finden ihr Gegenstueck).
#pragma once

#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

inline unsigned CoopTextSumme(const char* t) {   // FNV-1a
    unsigned h = 2166136261u;
    for (; *t; t++)
        h = (h ^ (unsigned char)*t) * 16777619u;
    return h;
}

inline int CoopTextBefehl(unsigned char op) {   // Laenge eines Skriptbefehls in Byte (245 = Feldzugriff mit Index)
    return op == 245 ? 6 : op == 61 || op == 62 || op == 64 || op == 65 || op == 67 || op == 75 || op == 76 || op == 80 ? 5 : 1;
}

// Q zeigt die Skripte: int Zahl(); const char* Name(int); const char* Text(int) = Inhalt einer einzelnen Textkonstante, sonst NULL; int Adresse(int) = Codeadresse einer Funktion, Instanz
// oder eines Prototyps, sonst -1; bool Funktion(int); int Finde(const char*) = Symbolnummer oder -1; const unsigned char* Code(); int Groesse()
template <class Q> class CoopTextOrte {
    struct Ort {
        unsigned summe;
        int rang, sym, funk, nr;   // rang 0 = TOPIC.../LOG..., 1 = namenlos, 2 = andere Namen; funk -1 = Konstante mit Namen
    };
    std::vector<Ort> orte;      // nach summe, rang, Reihenfolge in den Skripten
    std::vector<int> grenzen;   // alle Codeadressen, aufsteigend
    int gebaut = -1;

    static bool Namenlos(const char* n) { return (unsigned char)n[0] == 255; }

    void Texte(Q& q, int funk, std::vector<int>& sym) const {   // namenlose Textkonstanten im Code der Funktion, der Reihe nach
        sym.clear();
        const unsigned char* code = q.Code();
        const int zahl = q.Zahl(), ab = q.Adresse(funk);
        auto e = std::upper_bound(grenzen.begin(), grenzen.end(), ab);
        const int bis = e == grenzen.end() ? q.Groesse() : *e;
        for (int p = ab; p >= 0 && p + 5 <= bis; p += CoopTextBefehl(code[p])) {
            const int s = code[p] == 65 ? *(const int*)(code + p + 1) : -1;
            if (s >= 0 && s < zahl && q.Text(s) && Namenlos(q.Name(s)))
                sym.push_back(s);
        }
    }

    typename std::vector<Ort>::const_iterator Erster(unsigned summe) const {
        return std::lower_bound(orte.begin(), orte.end(), summe, [](const Ort& a, unsigned b) { return a.summe < b; });
    }

public:
    void Verwirf() { gebaut = -1; }   // Texte im Speicher geaendert (Coop-Test): beim naechsten Mal neu aufbauen

    void Baue(Q& q) {
        const int zahl = q.Zahl();
        if (gebaut == zahl)
            return;
        gebaut = zahl;
        orte.clear();
        grenzen.clear();
        std::vector<std::pair<int, int>> funk;   // Adresse, Symbol
        for (int i = 0; i < zahl; i++) {
            const int a = q.Adresse(i);
            if (a >= 0) {
                grenzen.push_back(a);
                if (q.Funktion(i))
                    funk.push_back(std::make_pair(a, i));
                continue;
            }
            const char* t = q.Text(i);
            const char* n = t && *t ? q.Name(i) : NULL;
            if (n && !Namenlos(n))
                orte.push_back(Ort{ CoopTextSumme(t), !strncmp(n, "TOPIC", 5) || !strncmp(n, "LOG", 3) ? 0 : 2, i, -1, 0 });
        }
        std::sort(grenzen.begin(), grenzen.end());
        std::sort(funk.begin(), funk.end());
        std::vector<int> sym;
        for (size_t f = 0; f < funk.size(); f++) {
            if (f && funk[f].first == funk[f - 1].first)
                continue;   // zweiter Name fuer denselben Code
            Texte(q, funk[f].second, sym);
            for (size_t k = 0; k < sym.size(); k++)
                if (*q.Text(sym[k]))
                    orte.push_back(Ort{ CoopTextSumme(q.Text(sym[k])), 1, sym[k], funk[f].second, (int)k });
        }
        std::stable_sort(orte.begin(), orte.end(), [](const Ort& a, const Ort& b) { return a.summe != b.summe ? a.summe < b.summe : a.rang < b.rang; });
    }

    int Anzahl(Q& q, const char* text) {   // so oft steht der Text in den eigenen Skripten
        Baue(q);
        int n = 0;
        const unsigned h = CoopTextSumme(text);
        for (auto o = Erster(h); *text && o != orte.end() && o->summe == h; ++o)
            if (q.Text(o->sym) && !strcmp(q.Text(o->sym), text))
                n++;
        return n;
    }

    std::string Schluessel(Q& q, const char* text) {   // leer = keiner (zusammengesetzter Text)
        Baue(q);
        const unsigned h = CoopTextSumme(text);
        for (auto o = Erster(h); *text && o != orte.end() && o->summe == h; ++o) {
            if (!q.Text(o->sym) || strcmp(q.Text(o->sym), text))
                continue;
            if (o->funk < 0)
                return q.Name(o->sym);
            std::vector<int> sym;
            Texte(q, o->funk, sym);
            return std::string(q.Name(o->funk)) + "#" + std::to_string(o->nr) + "/" + std::to_string(sym.size());
        }
        return std::string();
    }

    int Symbol(Q& q, const std::string& schluessel) {   // Textkonstante zum Schluessel; -1 = unbekannt oder die Funktion ist hier anders gebaut
        const size_t r = schluessel.find('#');
        const int i = r == 0 || schluessel.empty() ? -1 : q.Finde(schluessel.substr(0, r).c_str());
        if (i < 0 || i >= q.Zahl())
            return -1;
        if (r == std::string::npos)
            return i;
        if (q.Adresse(i) < 0 || !q.Funktion(i))
            return -1;
        Baue(q);
        int nr = -1, n = -1;
        std::vector<int> sym;
        Texte(q, i, sym);
        return sscanf(schluessel.c_str() + r, "#%d/%d", &nr, &n) == 2 && nr >= 0 && nr < n && n == (int)sym.size() ? sym[nr] : -1;
    }

    const char* Eigen(Q& q, const std::string& schluessel) {   // eigener Text zum Schluessel; NULL = keiner
        const int s = Symbol(q, schluessel);
        const char* t = s < 0 ? NULL : q.Text(s);
        return t && *t ? t : NULL;
    }
};
