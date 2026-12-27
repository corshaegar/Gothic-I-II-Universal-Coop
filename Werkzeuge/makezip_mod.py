"""u187: ZIP einer Mod-Variante bauen (Fundament + Mod-Profil, docs\\MODULE.md).

Eine Variante ist das Paket ihrer Engine (gleiche DLL, gleiche Skripte) mit eigener Anleitung. Die DLL erkennt die Mod beim Start
selbst (CoopProfile, Mods\\CoopModList.h) und schaltet ihr Profil ein.

  builds\\zip\\Gothic-I-II-Universal-Coop <Variante> uNN.zip
    = builds\\zip\\Gothic-I-II-Universal-Coop <Engine-Paket> uNN.zip ohne dessen GothicCoop-LIESMICH.txt
    + GothicCoop-LIESMICH.txt der Mod

Aufruf (aus dem Repo):  python tools\\makezip_mod.py loa u187 [--force]
"""
import argparse, hashlib, os, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MODS = {
    'loa': {
        'name': 'Legend of Ahssun',
        'kurz': 'LoA',          # u195: Ini-Name wie in GothicCoop\Mods\CoopModList.h, Anleitung GothicCoop-LIESMICH-LoA.txt im Engine-Paket
        'geprueft': '1.2.0',    # u195: im Installer unter "Unterstuetzt" angezeigt
        'basis': 'Gothic II',
        'liesmich': """GothicCoop {f} - Legend of Ahssun (Mod fuer Gothic 2 Die Nacht des Raben), Union-Coop

Voraussetzung: Legend of Ahssun (geprueft mit 1.2.0) auf Gothic 2 Die Nacht des Raben 2.6. Union 1.0m liegt bei.
Beide PCs brauchen dieselbe GothicCoop-Fassung ({f}) und dieselbe LoA-Fassung.

Installation: den Inhalt dieser ZIP in den Ordner von Legend of Ahssun entpacken (der Ordner mit "system" und
"Data\\ModVDF\\LoA.mod") und vorhandene Dateien ersetzen. Gestartet wird wie gewohnt: im GothicStarter "Legend of Ahssun"
waehlen oder system\\Gothic2.exe -game:LoA.ini.

Was der Coop fuer LoA tut (im Log system\\GothicCoop.log steht "Profil: Legend of Ahssun"):
- LeGo-Haken vor GT: GT versetzt den kopierten Sprung selbst (P177). An der Reihenfolge der Plugins ist nichts zu tun.
- Hauptmenue mit den LoA-Eintraegen: COOP wird ins Raster eingehaengt (P178).
- Fernkampf ohne Munition und Fehler mitten im Laden sind abgefangen (P180, P181).
- Hinweis: Im Fenstermodus koennen Videos mit dem Renderer GD3D11 haengen. Randloses Vollbild ist empfohlen.
- Eigene Heldenwerte von LoA (z. B. AMBVAR_HERO_TALKING) bleiben je PC - das LoA-Profil ist eingebaut (P190, ab u194 im
  Format der Profil-Datei). Ergaenzungen ohne neue DLL: system\\GothicCoopMod-LoA.json (Vorlage mit Erklaerung:
  system\\GothicCoopMod.vorlage.json, ab u194). Beide PCs brauchen dieselbe Datei.
- Ab u196: kein Absturz mehr beim gemeinsamen Laden (LeGos Objektzaehler, P206; beschaedigte Spielstaende repariert der Coop
  beim Laden). Ab u197: Uebung, Talente, Rezepte und Erfolge bleiben auch beim Verbinden die eigenen (P207).
- Ab u195: dieselben Dateien wie im Paket "Gothic II" - ein Coop fuer Gothic 2 und jede Mod darin. Wer im GothicStarter
  zwischen Gothic 2 und Legend of Ahssun wechselt, muss nichts neu installieren; der Coop erkennt beim Start, was laeuft.

Alles andere ist das Fundament des Coops wie im Paket "Gothic II" derselben Fassung ({f}) - dessen Anleitung liegt als
GothicCoop-LIESMICH-Gothic2.txt bei.
""",
    },
    'newbalance': {
        'name': 'New Balance',
        'kurz': 'NewBalance',   # u299 (NB5): Ini-Name wie in GothicCoop\Mods\CoopModList.h
        'geprueft': '08.10.2026 und Hotfix 15.10.2026',
        'basis': 'Gothic II',
        'dll': 'GothicCoop.dll',   # u299 (NB5): die Mod prueft die Namen aller Plugins - die DLL darf nur so heiessen
        'liesmich': """GothicCoop {f} - New Balance (Mod fuer Gothic 2 Die Nacht des Raben), Union-Coop

Voraussetzung: New Balance, Stand 08.10.2026, mit oder ohne den Hotfix vom 15.10.2026. Beide PCs brauchen dieselbe Fassung der
Mod und dieselbe GothicCoop-Fassung ({f}). Union, GD3D11 und DXVK kommen von der Mod.

Mit dem Installer: den Ordner von New Balance waehlen (der Ordner mit "system" und "Data\\AB_Scripts.vdf"). Er legt die DLL als
system\\Autorun\\GothicCoop.dll ab, schaltet das alte Coop-Plugin der Mod ab (Data\\NB_CooperativePlugin.vdf, Sicherung in
CoopBackup) und legt den Coop-Renderer ueber GD3D11. "Letzte Installation rueckgaengig" stellt alles wieder her.

Mit der ZIP: den Inhalt in den Ordner von New Balance entpacken und vorhandene Dateien ersetzen. Danach Data\\NB_CooperativePlugin.vdf
in NB_CooperativePlugin.vdf.aus umbenennen - beide Coops zusammen gehen nicht. Die DLL muss system\\Autorun\\GothicCoop.dll heissen,
sonst startet die Mod nicht (in der Universal-ZIP heisst sie Gothic2Coop.dll - bitte umbenennen).

Gestartet wird wie gewohnt. Im Hauptmenue steht COOP ueber "Neues Spiel"; im Log system\\GothicCoop.log steht
"Profil: New Balance".

Was der Coop fuer die Mod tut:
- Heldenwerte, Talente und Fertigkeiten bleiben je PC. Quests, Tagebuch, Welt und Spielstaende sind gemeinsam.
- Schaden, den die Mod selbst berechnet (Magie, Gift, Flaeche), Einfrieren, Betaeuben und beschworene Wesen gelten auf beiden PCs.
- Am Mitspieler sieht man Ruestung, Waffen, Helm, Schild, Fackel und Trophaeen.
- Einem gefallenen Mitspieler hilft man mit der Funktion der Mod wieder auf.
- Gespeichert wird nur, wenn die Mod es erlaubt. Sonst nennt der Coop den Grund und versucht es spaeter noch einmal.

Hinweis: geprueft in automatischen Testlaeufen mit Host und Client auf einem PC, auch in Bosskaempfen. Von Hand auf zwei PCs und mit
langen Questreihen ist der Coop fuer New Balance noch nicht gespielt - vorher die Spielstaende sichern. Der Schnellmodus der Mod
(Zeitraffer) ist im Coop gesperrt.
""",
    },
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('mod', choices=sorted(MODS))
    ap.add_argument('fassung')
    ap.add_argument('--force', action='store_true')
    a = ap.parse_args()
    m = MODS[a.mod]
    zdir = os.path.join(ROOT, 'builds', 'zip')
    basis = os.path.join(zdir, 'Gothic-I-II-Universal-Coop %s %s.zip' % (m['basis'], a.fassung))
    ziel = os.path.join(zdir, 'Gothic-I-II-Universal-Coop %s %s.zip' % (m['name'], a.fassung))
    if not os.path.isfile(basis):
        sys.exit('Paket der Engine fehlt: %s (erst makezip_g2.py bzw. makezip_g1.py)' % basis)
    if os.path.exists(ziel) and not a.force:
        sys.exit('gibt es schon: %s (--force zum Ueberschreiben - nie bei einer getaggten oder verteilten Fassung)' % ziel)
    n = 0
    with zipfile.ZipFile(basis) as zin, zipfile.ZipFile(ziel, 'w', zipfile.ZIP_DEFLATED) as zout:
        # u299 (NB5): hat die Mod einen eigenen DLL-Namen, kommen Union und der Renderer von der Mod selbst mit
        dll = m.get('dll')
        union = None
        if dll:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import installer_bau
            union = set(e[0] for e in installer_bau.UNION_FILES)
        ueber = ('system/Autorun/Gothic2Coop.dll', 'system/Autorun/' + dll) if dll else None
        for info in zin.infolist():
            name = info.filename
            if name == 'GothicCoop-LIESMICH-%s.txt' % m['kurz']:
                continue   # u195: kommt hier als GothicCoop-LIESMICH.txt
            if dll:
                if name in union or any(name.startswith(o) for o in m.get('ohne', ())):
                    continue
                if name == ueber[0]:
                    info.filename = ueber[1]
            data = zin.read(name)
            if name == 'GothicCoop-LIESMICH.txt':
                info.filename = 'GothicCoop-LIESMICH-Gothic2.txt'   # u195: Anleitung des Fundaments bleibt dabei
            zout.writestr(info, data)
            n += 1
        text = m['liesmich'].format(f=a.fassung).replace('\n', '\r\n')
        zout.writestr('GothicCoop-LIESMICH.txt', text.encode('cp1252', errors='replace'))
    h = hashlib.sha256(open(ziel, 'rb').read()).hexdigest().upper()
    print('%s  %d Bytes  SHA-256 %s  (%d Dateien aus %s + Anleitung)' % (ziel, os.path.getsize(ziel), h[:16], n,
                                                                        os.path.basename(basis)))


if __name__ == '__main__':
    main()
