// Union SOURCE file
// CoopWeltStoff.cpp - u298b (P454, Diagnose): Materialien und Texturen des Weltgelaendes ueberwachen. Nur mit -coopweltstoff in der Kommandozeile.
//
// Anlass: Gothic 1, voller Coop-Test u298a (26.12.), Host 1041 s: C0000005 bei GothicMod.exe+0x1B6303 (Lesen von 0x00000004), 4 s nach einem
// gemeinsamen Laden in derselben Welt, 1 s nachdem das Zuschau-Fenster wieder aufging. Aufruf: GD3D11 RenderCoopSecondView -> DrawWorldMesh ->
// zCTexture::CacheIn -> zCResourceManager::InsertCacheInQueue -> ThreadProc: die Textur einer Weltoberflaeche war kein gueltiges Objekt mehr.
// Laedt Gothic 1 einen Stand derselben Welt, behaelt es das Weltgelaende; GD3D11 baut seine Weltliste dann nicht neu auf und haelt darin nur
// nackte Zeiger auf die Materialien. Gothic teilt Materialien und Texturen nach Namen zwischen Weltgelaende und Modellen
// (zCMaterial::SearchName in zCMesh::LoadMSH und beim Laden der ProgMeshs) - gibt irgendwo jemand einmal zu viel frei, fehlt es der Welt.
//
// Jedes Weltpolygon haelt einen Verweis auf sein Material, jedes Material einen auf seine Textur. Der Zaehler darf also nie kleiner sein als die
// Zahl der Polygone bzw. der lebenden Materialien. Geprueft wird vor und nach jedem Laden und jede Sekunde; dazu meldet der Haken auf
// zCClassDef::ObjectDeleted jede Loeschung eines dieser Objekte mit Aufrufkette.

namespace GOTHIC_ENGINE {
    static bool CoopWsAn() {
        static int an = -1;
        if (an < 0)
            an = strstr(GetCommandLineA(), "-coopweltstoff") ? 1 : 0;
        return an != 0;
    }

    struct CoopWsStoff {
        zCMaterial* mat;
        zCTexture* tex;
        zCClassDef* texKlasse;
        int polys;
        int matRef;
        int texRef;
        int matRefLaden;   // Stand nach dem vorigen Laden
        int texRefLaden;
        bool matWeg;
        bool texWeg;
        zVEC3 ort;
        std::string name;
        std::string texName;
    };

    static std::vector<CoopWsStoff> CoopWsListe;
    static std::map<const void*, int> CoopWsZeiger;   // Material: 2 * Nummer, Textur: 2 * Nummer + 1
    static zCMesh* CoopWsMesh = NULL;
    static bool CoopWsTexListe = false;               // stehen die Texturen in der Objektliste ihrer Klasse?
    static int CoopWsGeloescht = 0;                   // Loeschungen seit dem letzten Laden
    static int CoopWsMeldungen = 0;

    static void CoopWsLebende(std::set<const void*>& lebt, std::map<const void*, int>& nutzung) {
        zCArray<zCObject*>& ml = zCMaterial::classDef->objectList;
        for (int i = 0; i < ml.GetNum(); i++) {
            zCMaterial* m = (zCMaterial*)ml[i];
            if (!m)
                continue;
            lebt.insert(m);
            if (m->texture)
                nutzung[m->texture]++;
            if (m->detailTexture)
                nutzung[m->detailTexture]++;
        }
        std::set<zCClassDef*> klassen;
        for (auto& e : CoopWsListe)
            if (e.texKlasse)
                klassen.insert(e.texKlasse);
        for (auto k : klassen)
            for (int i = 0; i < k->objectList.GetNum(); i++)
                lebt.insert(k->objectList[i]);
    }

    static void CoopWsMerken(const char* wann) {
        CoopWsListe.clear();
        CoopWsZeiger.clear();
        CoopWsMesh = ogame->GetWorld()->bspTree.mesh;
        zCMesh* m = CoopWsMesh;
        if (!m || m->numPoly <= 0 || (!m->polyList && !m->polyArray)) {
            OthelloCompatLog("[%lld s, %s] Weltstoff (%s): kein Weltgelaende (%p, %d Polygone) (P454)", DiagSeconds(), DiagRole(), wann, (void*)m, m ? m->numPoly : 0);
            return;
        }
        std::map<zCMaterial*, int> nr;
        zCMaterial* zuletzt = NULL;
        int zuletztNr = -1;
        for (int i = 0; i < m->numPoly; i++) {
            zCPolygon* p = m->polyList ? m->polyList[i] : &m->polyArray[i];
            if (!p || !p->material)
                continue;
            if (p->material == zuletzt) {
                CoopWsListe[zuletztNr].polys++;
                continue;
            }
            auto it = nr.find(p->material);
            if (it == nr.end()) {
                CoopWsStoff e;
                e.mat = p->material;
                e.tex = p->material->texture;
                e.texKlasse = e.tex ? e.tex->_GetClassDef() : NULL;
                e.polys = 0;
                e.matRef = e.mat->refCtr;
                e.texRef = e.tex ? e.tex->refCtr : 0;
                e.matRefLaden = e.matRef;
                e.texRefLaden = e.texRef;
                e.matWeg = false;
                e.texWeg = false;
                e.ort = p->vertex && p->vertex[0] ? p->vertex[0]->position : zVEC3(0, 0, 0);
                e.name = e.mat->objectName.ToChar();
                e.texName = e.tex ? e.tex->objectName.ToChar() : "-";
                CoopWsListe.push_back(e);
                it = nr.insert(std::make_pair(p->material, (int)CoopWsListe.size() - 1)).first;
            }
            zuletzt = p->material;
            zuletztNr = it->second;
            CoopWsListe[zuletztNr].polys++;
        }
        std::set<const void*> lebt;
        std::map<const void*, int> nutzung;
        CoopWsLebende(lebt, nutzung);
        int ohneMat = 0, ohneTex = 0, tex = 0, wenigMat = 0, wenigTex = 0;
        std::set<const void*> gezaehlt;
        for (size_t i = 0; i < CoopWsListe.size(); i++) {
            CoopWsStoff& e = CoopWsListe[i];
            CoopWsZeiger[e.mat] = (int)i * 2;
            if (!lebt.count(e.mat))
                ohneMat++;
            if (e.mat->refCtr < e.polys)
                wenigMat++;
            if (!e.tex)
                continue;
            if (!CoopWsZeiger.count(e.tex))
                CoopWsZeiger[e.tex] = (int)i * 2 + 1;
            if (gezaehlt.insert(e.tex).second) {
                tex++;
                if (!lebt.count(e.tex))
                    ohneTex++;
                if (e.tex->refCtr < nutzung[e.tex])
                    wenigTex++;
            }
        }
        CoopWsTexListe = ohneTex == 0;
        OthelloCompatLog("[%lld s, %s] Weltstoff (%s): Gelaende %p mit %d Polygonen, %d Materialien, %d Texturen; nicht in der Objektliste %d/%d; Zaehler zu klein: "
            "%d Materialien, %d Texturen (P454)", DiagSeconds(), DiagRole(), wann, (void*)m, m->numPoly, (int)CoopWsListe.size(), tex, ohneMat, ohneTex, wenigMat, wenigTex);
    }

    static void CoopWsPruefen(const char* wann, bool immerMelden) {
        if (CoopWsListe.empty())
            return;
        std::set<const void*> lebt;
        std::map<const void*, int> nutzung;
        CoopWsLebende(lebt, nutzung);
        int matWeg = 0, texWeg = 0, wenigMat = 0, wenigTex = 0;
        long long summeMat = 0, summeTex = 0;
        for (auto& e : CoopWsListe) {
            if (!lebt.count(e.mat)) {
                matWeg++;
                if (!e.matWeg && ++CoopWsMeldungen <= 200)
                    OthelloCompatLog("[%lld s, %s] Weltstoff (%s): MATERIAL WEG %s (%p, Textur %s, %d Polygone bei %.0f/%.0f/%.0f, zuletzt Zaehler %d) (P454)",
                        DiagSeconds(), DiagRole(), wann, e.name.c_str(), (void*)e.mat, e.texName.c_str(), e.polys, e.ort[VX], e.ort[VY], e.ort[VZ], e.matRef);
                e.matWeg = true;
                continue;
            }
            const int ref = e.mat->refCtr;
            summeMat += ref;
            if (ref < e.polys) {
                wenigMat++;
                if (ref != e.matRef && ++CoopWsMeldungen <= 200)
                    OthelloCompatLog("[%lld s, %s] Weltstoff (%s): Material %s hat Zaehler %d (vorher %d) bei %d Polygonen, Textur %s (P454)",
                        DiagSeconds(), DiagRole(), wann, e.name.c_str(), ref, e.matRef, e.polys, e.texName.c_str());
            }
            e.matRef = ref;
            if (e.mat->texture != e.tex) {
                if (++CoopWsMeldungen <= 200)
                    OthelloCompatLog("[%lld s, %s] Weltstoff (%s): Material %s hat eine andere Textur: %s (%p) -> %p (P454)",
                        DiagSeconds(), DiagRole(), wann, e.name.c_str(), e.texName.c_str(), (void*)e.tex, (void*)e.mat->texture);
                e.tex = e.mat->texture;
                e.texName = e.tex && lebt.count(e.tex) ? e.tex->objectName.ToChar() : "?";
                e.texRef = -1;
                if (e.tex)
                    CoopWsZeiger[e.tex] = (int)(&e - &CoopWsListe[0]) * 2 + 1;
            }
            if (!e.tex)
                continue;
            if (CoopWsTexListe && !lebt.count(e.tex)) {
                texWeg++;
                if (!e.texWeg && ++CoopWsMeldungen <= 200)
                    OthelloCompatLog("[%lld s, %s] Weltstoff (%s): TEXTUR WEG %s (%p) von Material %s, %d Polygone bei %.0f/%.0f/%.0f, zuletzt Zaehler %d (P454)",
                        DiagSeconds(), DiagRole(), wann, e.texName.c_str(), (void*)e.tex, e.name.c_str(), e.polys, e.ort[VX], e.ort[VY], e.ort[VZ], e.texRef);
                e.texWeg = true;
                continue;
            }
            const int tref = e.tex->refCtr, soll = nutzung[e.tex];
            summeTex += tref;
            if (tref < soll) {
                wenigTex++;
                if (tref != e.texRef && ++CoopWsMeldungen <= 200)
                    OthelloCompatLog("[%lld s, %s] Weltstoff (%s): Textur %s hat Zaehler %d (vorher %d) bei %d Materialien, Material %s (P454)",
                        DiagSeconds(), DiagRole(), wann, e.texName.c_str(), tref, e.texRef, soll, e.name.c_str());
            }
            e.texRef = tref;
        }
        if (immerMelden)
            OthelloCompatLog("[%lld s, %s] Weltstoff (%s): %d Materialien, davon weg %d, Zaehler zu klein %d (Summe %lld); Texturen weg %d, Zaehler zu klein %d "
                "(Summe %lld); Loeschungen seit dem Laden %d (P454)", DiagSeconds(), DiagRole(), wann, (int)CoopWsListe.size(), matWeg, wenigMat, summeMat, texWeg,
                wenigTex, summeTex, CoopWsGeloescht);
        if (matWeg * 2 > (int)CoopWsListe.size())
            CoopWsListe.clear();   // die Welt ist weg (Weltwechsel) - nach dem Laden neu aufnehmen
    }

    // Derselbe Stand, dieselbe Welt: nach jedem Laden muessen dieselben Dinge dieselben Materialien halten
    static void CoopWsVergleichen() {
        std::set<const void*> lebt;
        std::map<const void*, int> nutzung;
        CoopWsLebende(lebt, nutzung);
        int matWeniger = 0, matMehr = 0, texWeniger = 0, texMehr = 0;
        std::string beispiele;
        for (auto& e : CoopWsListe) {
            if (e.matWeg || !lebt.count(e.mat))
                continue;
            const int ref = e.mat->refCtr;
            if (ref != e.matRefLaden) {
                (ref < e.matRefLaden ? matWeniger : matMehr)++;
                if (ref < e.matRefLaden && matWeniger <= 12) {
                    char zeile[200];
                    _snprintf(zeile, sizeof(zeile), "%s %d -> %d (%d Polygone); ", e.name.c_str(), e.matRefLaden, ref, e.polys);
                    zeile[sizeof(zeile) - 1] = 0;
                    beispiele += zeile;
                }
            }
            e.matRefLaden = ref;
            if (e.tex && (!CoopWsTexListe || lebt.count(e.tex))) {
                const int tref = e.tex->refCtr;
                if (tref != e.texRefLaden)
                    (tref < e.texRefLaden ? texWeniger : texMehr)++;
                e.texRefLaden = tref;
            }
        }
        OthelloCompatLog("[%lld s, %s] Weltstoff: gegen den Stand nach dem vorigen Laden - Materialien mit weniger Verweisen %d, mit mehr %d; Texturen %d/%d %s (P454)",
            DiagSeconds(), DiagRole(), matWeniger, matMehr, texWeniger, texMehr, beispiele.c_str());
    }

    // Loeschung eines ueberwachten Objekts - laeuft nach dem Destruktor, darum nur der Zeiger und die gemerkten Namen
    void __cdecl zCClassDef_ObjectDeleted_Ws(zCObject* obj, zCClassDef* klasse);
    CInvoke<void(__cdecl*)(zCObject*, zCClassDef*)> Ivk_zCClassDef_ObjectDeleted_Ws(CoopAddr::zCClassDef_ObjectDeleted, &zCClassDef_ObjectDeleted_Ws,
        CoopWsAn() ? IVK_AUTO : IVK_DISABLED);
    void __cdecl zCClassDef_ObjectDeleted_Ws(zCObject* obj, zCClassDef* klasse) {
        if (!CoopWsZeiger.empty()) {
            auto it = CoopWsZeiger.find(obj);
            if (it != CoopWsZeiger.end()) {
                const int nr = it->second / 2;
                const bool tex = (it->second & 1) != 0;
                CoopWsZeiger.erase(it);
                CoopWsGeloescht++;
                if (CoopWsGeloescht <= 25 && nr >= 0 && nr < (int)CoopWsListe.size()) {
                    static char spur[1800];
                    CoopStackTrail(spur, sizeof(spur), 32);
                    const CoopWsStoff& e = CoopWsListe[nr];
                    OthelloCompatLog("[%lld s, %s] Weltstoff: %s %s (%p) wird geloescht, Material %s, %d Polygone, zuletzt Zaehler %d - Aufrufer: %s (P454)",
                        DiagSeconds(), DiagRole(), tex ? "Textur" : "Material", tex ? e.texName.c_str() : e.name.c_str(), (void*)obj, e.name.c_str(), e.polys,
                        tex ? e.texRef : e.matRef, spur);
                }
            }
        }
        Ivk_zCClassDef_ObjectDeleted_Ws(obj, klasse);
    }

    void CoopWeltStoffLadenBeginnt() {
        if (!CoopWsAn() || !ogame || !ogame->GetWorld())
            return;
        CoopWsPruefen("vor dem Laden", true);
        CoopWsGeloescht = 0;
    }

    void CoopWeltStoffGeladen() {
        if (!CoopWsAn() || !ogame || !ogame->GetWorld())
            return;
        if (!CoopWsListe.empty() && ogame->GetWorld()->bspTree.mesh == CoopWsMesh)
            CoopWsPruefen("nach dem Laden", true), CoopWsVergleichen();
        if (CoopWsListe.empty() || ogame->GetWorld()->bspTree.mesh != CoopWsMesh)
            CoopWsMerken("nach dem Laden");
    }

    void CoopWeltStoffPuls() {
        if (!CoopWsAn() || IsLoadingLevel || !ogame || !ogame->GetWorld() || CoopWsListe.empty() || ogame->GetWorld()->bspTree.mesh != CoopWsMesh)
            return;
        static long long naechste = 0, naechsteMeldung = 0;
        const long long jetzt = GetCurrentMs();
        if (jetzt < naechste)
            return;
        naechste = jetzt + 1000;
        const bool melden = jetzt >= naechsteMeldung;
        if (melden)
            naechsteMeldung = jetzt + 60000;
        CoopWsPruefen("laufend", melden);
    }
}
