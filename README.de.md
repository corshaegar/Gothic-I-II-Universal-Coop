# Gothic-I-II-Universal-Coop

**Koop-Mehrspieler für Gothic 1 und Gothic 2 Die Nacht des Raben samt Mods – unterstützt sind Othello (Gothic 1), Legend of
Ahssun, The Chronicles of Myrtana: Archolos, Xeres' Rückkehr und New Balance (Gothic 2).** Zwei oder mehr Spieler erleben
dieselbe Geschichte gemeinsam: Welt, NPCs, Kämpfe, Dialoge, Tagebuch, Truhen und Spielstände werden zwischen den PCs
abgeglichen. Ein Union-Plugin auf Grundlage von [GothicCoop / Gothic Together](https://gitlab.com/gothiccoop/gothiccoop)
(AGPL-3.0), Nachfolger des [Othello-Coops](https://github.com/corshaegar/Othello-Coop).

> *English version: [README.md](README.md). The changelog, menus and the installer are available in German and English.*

**Inhalt:** [Versionen](#versionen) · [Was funktioniert](#was-funktioniert) · [Teststand](#teststand) ·
[Installation](#installation) · [Spielen](#spielen) · [Einstellungen](#einstellungen) · [Probleme](#probleme-lösen) ·
[Wie es funktioniert](#wie-es-funktioniert) · [Was noch kommt](#was-noch-kommt) · [Bauen](#selbst-bauen) · [Lizenz](#lizenz-und-herkunft)

## Versionen

Projektversion **0.17.0** – je Spiel/Mod die Coop-Fassung (sie zählt nur hoch, wenn sich an diesem Spiel etwas ändert):

| Spiel / Mod | Coop-Fassung |
|---|---|
| Gothic I | u311 |
| Gothic II | u311 |
| Othello | u311 |
| Legend of Ahssun | u311 |
| The Chronicles of Myrtana: Archolos | u311 |
| Xeres' Rückkehr | u311 |
| New Balance | u311 |

**Beide PCs brauchen dieselbe Coop-Fassung** – beim Verbinden wird sie verglichen. Sie steht im Hauptmenü unten
(„GothicCoop uNN“). Änderungen je Version: [`CHANGELOG.de.md`](CHANGELOG.de.md) (englisch: [`CHANGELOG.md`](CHANGELOG.md)).
## Was funktioniert

**Spiele und Mods**
- **Ein Coop für alle:** je Engine eine DLL mit den Skripten aller Varianten. Wechselt die Mod (GothicStarter, Othello dazu oder
  weg), stellt sich der Coop beim Start selbst um (Log „Skript-Weiche“) – neu installieren muss man nicht.
- **Unterstützte Mods:** Othello (Gothic 1), Legend of Ahssun, The Chronicles of Myrtana: Archolos, Xeres' Rückkehr und New Balance (Gothic 2) mit eigenem Profil. Andere Mods, die mit
  `-game:<ini>` starten, erkennt der Coop; was sie brauchen, kommt aus einer Profil-Datei (siehe [Einstellungen](#einstellungen)).

**Grundabgleich**
- Spieler und NPCs in der Nähe: Lage, Bewegung, Animationen, Waffen, Leben und Tod.
- Ein **Host** führt die Welt; Clients schicken ihre Handlungen an ihn, er verteilt das Ergebnis. Jeder spielt seinen eigenen
  Helden (Ausrüstung, Erfahrung, Gilde, Talente bleiben beim eigenen Helden).
- **Fern-Abgleich:** der Partner und die NPCs um ihn bleiben auch dann richtig, wenn er weit weg ist (Tode, Erfahrung).

**Kampf**
- Treffer auf den eigenen Helden entscheidet der eigene PC (kein „Schaden durch Verzögerung“).
- **Kampf-Übergabe:** NPCs, die gegen einen Client kämpfen, rechnet dessen PC – flüssiger Nahkampf auch beim Client.
- **COOP-Schwierigkeit:** Schaden, Leben der Gegner und Kampf-Erfahrung einstellbar; der Host gibt vor.
- **Liegen statt Sterben** (u282): Wer im Coop von einem Gegner getötet wird, bleibt bewusstlos liegen, bis bei keinem Coop-Spieler
  in der Nähe mehr gekämpft wird oder der Mitspieler ihn aufhebt (Shift+F4, 4 Sekunden). Liegen alle, sterben alle wirklich, und der
  Host lädt nach 5 Sekunden den letzten gemeinsamen Stand. Das gilt auch für Gift, Feuer und Flächenangriffe, solange in der Nähe
  gekämpft wird (u303). Ertrinken, Stürze und Skript-Tode bleiben Tod.
- **Verwandelte Helden** (u301): Der Mitspieler sieht das Tier, und dessen Treffer zählen.
- **Kein Schaden zwischen den Spielern** (u296); im Kampf lässt sich der Mitspieler nicht anvisieren (u297).
- **Schüsse des Mitspielers** sind auch auf dem eigenen PC zu sehen (u279, nur als Bild).
- **NPCs reagieren auf den Client** (u293): auf Angriffe, Eindringen in Häuser und gezogene Waffen – dafür übernimmt der PC des
  Clients den NPC vom Host.

**Geschichte**
- **Dialoge:** einer spricht mit einem NPC, der andere hört zu; Fortschritt, Tagebuch, Kapitel und Quest-Erfahrung gelten
  für beide. Story-Videos laufen bei beiden; überspringt einer, endet es bei beiden.
- **Gilden je Held:** Gilden-Dialoge teilen nur Helden derselben Gilde (samt Belohnung). Der Gildenfortschritt (Werte,
  Gespräche, Tagebuch-Themen, Haltungen von NPCs aus Gilden-Quests und Beitritten) bleibt beim eigenen Helden, auch beim
  gemeinsamen Laden. Gehören die Helden verschiedenen Gilden an, enthält die Welt alles für die Aufgaben beider Gilden (u303, Gothic 2).
- Was ein Dialog an NPCs ändert (Tagesablauf, Haltung, Schutz, Gilde, Inventar wie die Händlerware) gilt für beide; ebenso
  Teleport, Skript-Tod und Entfernen eines NPCs, auch wenn ein Dialog beim Client sie auslöst.
- Skript-Ereignisse (Gegenstände aus Skripten, Spawns, Uhrzeit und Spieltag) kommen vom Host. NPCs und Gegenstände, die ein
  Skript beim Client einfügt oder spawnt (auch `Wld_SpawnNpcRange`: Beschwörungen, Gräber, Fallen), gibt es beim Client sofort
  und bei beiden.
- **Begleiter und Beschwörungen**, die ein Client anwirbt oder beschwört, folgen diesem Client (die KI der NPCs läuft beim Host).
- **Zauber des Partners** werden nur noch für die Darstellung nachgespielt – ihre Skripte wirken nicht ein zweites Mal auf dem
  eigenen PC (in Gothic 2 erzeugte eine Beschwörung des Partners bisher eine feindliche Kopie).
- **NPC-Zustände, die „den Spieler“ meinen** (Mod-Profil `heroStates`): Beschwörungen um den Helden, Arena-Regeln und Ziele von
  Bossen wirken auf den Spieler, der dort ist, nicht immer auf den Host (Legend of Ahssun).
- Begleiter, Beschwörungen, Zauber und `heroStates` sind neu in u199 – am Code geprüft (der Mechanismus von `heroStates` auch im
  automatischen Testlauf), im echten Spielablauf noch nicht gesehen.
- **Spielende** (Gothic 2): Nach dem Abspann stehen beide im Hauptmenü.

**Welt und Gegenstände**
- Truhen, Gegenstände am Boden und Plündern – der Host führt den Bestand, nichts verdoppelt sich.
- **Handel** (neu in u201): Kaufen und Verkaufen bei einem Händler gilt für beide – Ware und Gold des Händlers stimmen auf beiden PCs
  überein (im echten Spielablauf noch nicht gesehen).
- **Gegenstände der NPCs:** Was NPCs fallen lassen oder werfen (Waffen bei Tod oder Bewusstlosigkeit, Werkzeuge), liegt bei
  beiden an derselben Stelle. Pfeile und Bolzen bleiben je PC (sie stecken im Ziel oder verschwinden nach Sekunden).
- **Coop-Inventar:** eine gemeinsame Truhe, die Taste (Vorgabe I, Einstellungen › COOP) öffnet sie direkt und ohne Bewegung. Beide können
  sie gleichzeitig offen haben; der Inhalt liegt beim Host und im Spielstand, Gegenstände daraus zählen bei Quests.
- **Gemeinsame Missions-Gegenstände:** bekommt einer einen, hat ihn der Partner auch; gibt einer ihn ab, verliert ihn der Partner.
  Im Namen steht „(gemeinsam)“.
- **Mechanismen:** Türen, Hebel, Steinplatten und Portale, die ein Held benutzt, gelten für beide, samt den Skripten und Kamerafahrten dahinter; ziehen beide zugleich am selben Hebel, zählt das einmal. Auch bewegliche Teile, die selbst auf Berührung reagieren (Zielsteine im Schläfertempel, Vinos Kellertür), bewegen sich bei beiden (im automatischen Testlauf geprüft). Türen, die NPCs benutzen, gleicht der Host ab, dazu alle 30 Sekunden die Türen in der Nähe der Spieler (u291).
- **Auslöser**, die ein Held, ein NPC oder ein Pfeil oder Zauber berührt (Tore, Fallen, die Brücke auf Irdorath, der
  Schläfertempel in Gothic 1), lösen bei beiden aus. Im automatischen Testlauf geprüft, im echten Spielablauf noch nicht gesehen.
- **Getrennte Welten:** jeder kann in einer anderen Welt sein (Khorinis, Minental, Jharkendar, Irdorath bzw. die Welten von
  Gothic 1). **Gemeinsamer Weltwechsel** auf Wunsch (Übergang bestätigen, der Partner kommt nach).
- **Weltprozess und Zuschau-Fenster:** ist der Partner in einer anderen Welt, zeigt ein unsichtbares zweites Gothic dessen Welt;
  das Zuschau-Fenster (Shift+F5) zeigt ihn dort (braucht den Coop-Renderer).
- **Teleport-Rune** zum Mitspieler (auch über Welten) – jeder Held hat immer genau eine (u238: fehlt sie, kommt sie wieder, nach dem Laden im Zauberbuch, eine zweite aufgehobene oder in der Welt liegende verschwindet); Mitspieler-Markierung (Name über dem Kopf, Pfeil am Bildrand, auf der Karte).

**Spielstände**
- **Speichern nur gemeinsam** (u237): beide PCs speichern im selben Moment (gemessen: innerhalb einer Zehntelsekunde). Kann der
  Mitspieler gerade nicht mitspeichern (Dialog, mitten im Schlag, Laden), wartet das Speichern bis zu 20 Sekunden auf ihn und nennt
  den Grund („Diego: Dialog“), die Auto-Sicherung wartet ebenso (u293); ein offenes Inventar des Mitspielers schließt sich dafür
  (u281). Solange jemand am Boden liegt, wird nicht gespeichert.
- **Gemeinsames Speichern und Laden:** der Host wählt, beide laden denselben Stand, jeder mit seinem Helden; fehlende Weltdateien
  werden geprüft übertragen. Vorschau beider PCs in der Liste. Wer einen Stand mit der Welt des Partners allein lädt (etwa nach
  einem Neustart), bekommt ebenfalls seinen eigenen Helden.
- **Sicherung beim Partner:** jeder bekommt den Stand des anderen als Kopie; fehlt einem sein Stand (Saves verloren), holt er
  ihn vom Partner zurück – solche Stände stehen in der Liste mit „(beim Partner)“ (u280).
- **Gemeinsames neues Spiel:** Intro für beide, Start nebeneinander.
- **Auto-Sicherung** gemeinsam, auf Wunsch alle 3 Minuten.
- **SaveBoost** (ab Werk an, seit u311 in jedem Spiel): schnelleres Speichern und Laden, in Gothic 1, Gothic 2 und allen unterstützten
  Mods. Abschalten unter Einstellungen › COOP, das gilt ab dem nächsten Spielstart.

**Bedienung**
- **COOP-Menü** im Hauptmenü: Figur, Aussehen (auch „wie ein NPC“) mit 3D-Vorschau, Verbinden über IP oder **Steam**
  (Freundesliste, Einladungen), Spielstand-Liste. Maus in allen Gothic-Menüs, dazu im Inventar, an Truhen, beim Plündern und beim
  Handel (u298). Deutsch und Englisch.
- Im Esc-Menü „Spielstand wählen“ und „Hauptmenü“ (zurück zum Startbildschirm ohne Neustart).
- **Menüs ohne Pause** (u284): Im Coop läuft die Welt weiter, während ein Menü offen ist (Esc-Menü, Tagebuch, Charakter,
  Coop-Fenster); der eigene Held ruht so lange. **Notfall-Taste** (Shift+F8, u283): beendet einen hängenden Dialog oder löst einen
  festsitzenden Helden.
- **Coop-Tasten** (neu in u226): jede Coop-Taste ist unter Einstellungen › COOP › Coop-Tasten einstellbar (jede Taste, auch mit
  Shift/Strg/Alt); belegt Gothic die Taste selbst, steht das dabei. **Hilfe** im Spiel (H, bzw. F1, wenn Gothic H belegt) mit allen
  Tasten, **Coop-Fenster** (Shift+K) zum Hosten, Beitreten und Trennen auch im Spiel, kurze **Einführung** vor einem neuen Spiel.
- **Mitspieler-Anzeige** (u226): Name über dem Kopf, Entfernung, hinter Wänden und der Pfeil am Bildrand sind einstellbar
  (Einstellungen › COOP › Mitspieler-Anzeige).

## Teststand

**Version 0.17.0 (u311):** Alle sieben Spiele und Mods aus der Tabelle sind in automatischen Testläufen geprüft, Host und
Client auf einem PC, SaveBoost war überall eingeschaltet. Am 31.12.2026 lief der volle Testlauf in Gothic 1 und Othello und fast der
ganze in Archolos und Xeres, dazu kürzere Läufe in New Balance, Gothic 2 und Legend of Ahssun (deren voller Lauf war am Tag davor mit
u310). Nach der letzten Korrektur lief in allen sieben noch einmal das gemeinsame Speichern und Laden, in Gothic 1, Archolos und New
Balance auch bei getrennten Welten; dabei werden die Werte und das ganze Inventar beider Helden verglichen. Abgestürzt ist nichts. In
Gothic 1 und Gothic 2 liefen Host und Client außerdem mit genau den DLLs dieser Ausgabe zusammen. Speicherbedarf und Ladezeiten haben
wir auf einem PC mit Intel-Grafik gemessen, auf anderen PCs können die Zahlen abweichen.
Von Hand auf zwei PCs ist diese Version noch nicht gespielt.

| | Stand |
|---|---|
| **Gothic 2 Die Nacht des Raben** (2.6) | Hauptspiel der Entwicklung. Automatischer Testlauf auf einem PC (Host und Client) mit der Entwicklungs-DLL u200 (die Release-Pakete sind aus demselben Quelltext gebaut und nicht eigens getestet): Gilden, Coop-Inventar, Truhen, Türen, Mechanismen, Auslöser, Gegenstände der NPCs, Speichern und Laden Host 110 OK, Client 109 OK, 0 Fehler (7 bzw. 8 Schritte nur auf der anderen Seite); getrennte Welten und Weltprozess (u199) Host 60 OK, Client 55 OK, 0 Fehler. Lange automatische Läufe mit Prüfrunden (Vergleich beider Seiten), inzwischen bis zum Spielende (mit erhöhtem Leben, also kein echter Test der Kämpfe) – meist ohne Abweichung, gelegentlich einzelne Abweichungen. Die allgemeinen Änderungen aus u201 bis u217 sind in den Läufen von Legend of Ahssun und Archolos geprüft, nicht noch einmal in Gothic 2 selbst. Das Coop-Inventar ist vor allem automatisch geprüft; ein Spieltest mit zwei Personen über das echte Netz steht noch aus. Mit u237 (0.10.0): automatischer Welten-Testlauf auf einem PC (Verbinden, getrennte Welten, Weltprozess, gemeinsames Speichern und Laden, Teleport) Host 60 OK, Client 56 OK, 0 Fehler; „Speichern nur gemeinsam“ im Log nachvollzogen („kann gerade nicht mitspeichern: lädt / Dialog“, danach „kann wieder mitspeichern“). Mit u238 (0.10.1) derselbe Welten-Testlauf noch einmal Host 60 OK, Client 56 OK, 0 Fehler; die Teleport-Rune lag nach dem Laden auf beiden PCs im Zauberbuch. Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 ohne Absturz, Host 280 OK, Client 275 OK, 1 bzw. 0 Fehler. Er liegt am Test, nicht am Spiel: Ein neuer Prüfschritt zum Schnellplündern nahm dem Partner selbst einen Apfel vom Boden weg; er ist nachgebessert und lief mit der fertigen Fassung auf beiden Seiten ohne Fehler. |
| **Gothic 1** (1.08k, Steam/GOG) | Zuletzt getestet mit genau der Release-DLL von 0.6.0 (u197): Gilden, Coop-Inventar, Türen, Gegenstände der NPCs, Speichern und Laden Host 84 OK, Client 82 OK, je 1 Fehler im Testwerkzeug selbst (ein Diagnose-Schritt suchte den Apfel unter seinem Gothic-2-Namen, behoben in u198) – 31 bzw. 33 Schritte übersprungen, am Test-Spielstand stehen keine Truhe und kein passender Hebel oder Auslöser; getrennte Welten und Weltprozess Host 55 OK, Client 50 OK, 0 Fehler (4 bzw. 9 übersprungen). Die allgemeinen Änderungen aus u198 bis u217 (Beitritt nur mit demselben Spiel, Skripte des Clients, Begleiter, Zauber des Partners, Handel, Schlafen beim Client, Tote nach dem Weltwechsel, Laden, Absicherungen gegen Gesprächssperren) sind in Gothic 1 noch nicht getestet. Hebel und Auslöser sind in Gothic 1 noch nicht im Spiel geprüft. Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 mit der fertigen Fassung ohne Absturz, Host 238 OK, Client 238 OK, 0 Fehler. Von Hand zuletzt mit u44 gespielt; die Neuerungen seitdem (Coop-Inventar, Missions-Gegenstände, Mechanismen, Auslöser) noch nicht von Hand und nicht über das echte Netz. |
| **Othello** 4.x (Gothic 1) | Zuletzt getestet mit genau der Release-DLL von 0.6.0 (u197), gestartet mit den Gothic-1-Skripten (die Skript-Weiche stellte beim Start auf Othello um): Gilden, Coop-Inventar, Truhen, Türen, Mechanismen, Auslöser, Gegenstände der NPCs, Speichern und Laden Host 99 OK, Client 97 OK, je 4 Fehler – 3 an einem Tor (siehe unten), 1 im Testwerkzeug selbst (behoben in u198); getrennte Welten und Weltprozess Host 55 OK, Client 50 OK, 0 Fehler. Die allgemeinen Änderungen aus u198 bis u217 sind in Othello noch nicht getestet. Von Hand zuletzt mit dem Othello-Coop v106 (= Othello-Coop 0.1.2) gespielt; seitdem sind die allgemeinen Änderungen dazugekommen. Mit u242 (0.10.3): automatischer Testlauf über 40 Minuten am 09.11.2026 ohne Absturz – die Kämpfe des Clients funktionieren wieder (13 von 13 mit Treffern; vorher traf der Client in 9 von 10 Kämpfen nichts), im Mittel alle 0,26 s ein Schlag, wie in Gothic 2. Für 0.12.0 (u274–u297) wurde Othello von Hand gespielt, Host und Client, auch über das Internet (16.–19.11.2026, Fassungen bis u292); daraus stammen die meisten Änderungen. u293 bis u297 sind noch nicht im Spiel geprüft. Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 ohne Absturz, Host 265 OK, Client 250 OK, 3 bzw. 2 Fehler – alle betreffen das bekannte Tor (siehe unten). |
| **Legend of Ahssun** 1.2.0 (Gothic 2) | Eigenes Profil in der Gothic-2-DLL – derselbe Coop wie für Gothic 2, kein eigenes Paket. Vor u199 wurden alle 3.914 eigenen Skript-Funktionen der Mod gelesen und jeder schwere Befund am Code geprüft, seit u200 auch alle Werte-Vorschläge, alle NPC-Zustände, die den Helden ansprechen, und alle Wächter der Welt-Inits. Voller automatischer Testlauf mit einem Spielstand der Mod (Entwicklungs-DLL u204): Host 240 OK, Client 236 OK, 0 Fehler – die tote Fleischwanze nach dem Betreten einer Welt ist behoben (u203); gemeinsames Laden, Weltwechsel, Weltprozess und Zuschau-Fenster darin bestanden. Dazu automatische Läufe in der Mod seit u170. Seit 0.8.0 (u211–u217): sieben einstündige automatische Testläufe am 08.11.2026 – kein Absturz, ein Hänger beim Weltwechsel im zweiten Lauf (danach kam in u213 eine Hänger-Diagnose, seitdem keiner mehr); vergrößerte Monster schweben beim Client nicht mehr über ihrem Platz (u214/u215); abschließende Prüfrunden der letzten fünf Läufe 0 Fehler (Host 31 OK, Client 25–31 OK). Mit u238 (0.10.1): ein 40-minütiger automatischer Testlauf am 09.11.2026 ohne Absturz, abschließende Prüfrunden Host 31 OK, Client 31 OK, 0 Fehler. Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 ohne Absturz, Host 258 OK, Client 267 OK, 4 bzw. 3 Fehler. Drei davon kommen daher, dass der Client während der Prüfung in einer Zwischensequenz steckte, und auf beiden Seiten wich die Haltung bei einem von 1.803 NPCs ab. Die übrigen zwei liegen am Test, nicht am Spiel: Ein neuer Prüfschritt zum Schnellplündern nahm dem Partner selbst einen Apfel vom Boden weg; er ist nachgebessert und lief mit der fertigen Fassung auf beiden Seiten ohne Fehler. |
| **The Chronicles of Myrtana: Archolos** (Gothic 2) | Neu in 0.8.0: eigenes Profil in der Gothic-2-DLL (erkannt an `Data\KM_Scripts.mod`), derselbe Coop wie für Gothic 2, kein eigenes Paket. Dafür behoben: ein Absturz beim ersten Speichern, der Prolog auf dem Schiff kam im Coop nicht zu Ende, Werte der Mod je PC (Abblenden, Abstands-Warnungen, Zähler der Zwischensequenzen). Geprüft in langen automatischen Testläufen auf einem PC (Host und Client, beide Helden automatisch gespielt): zusammen etwa 7 Stunden ohne Absturz; Prüfrunden ohne Fehler bis auf eine Sitzung (Waffenmodus und Animation von NPCs in der Nähe). Gespielt sind darin bisher der Prolog und Kapitel 1 bis Silbach (Ruperts Geleit). Seit 0.8.0 (u211–u217) dafür behoben: ein Absturz beim Laden von Spielständen, die während eines Abblendens gespeichert wurden, NPCs, die nach einem nie beendeten Abblenden nicht mehr mit dem Helden redeten (u217), vergrößerte Monster, die beim Client hoch über ihrem Platz schwebten; dazu eine Absicherung gegen eine Gesprächssperre nach abgebrochenen Gesprächen (aus den Mod-Skripten abgeleitet, in den Läufen nicht ausgelöst). Sieben einstündige automatische Testläufe am 08.11.2026: kein Absturz, abschließende Prüfrunden 0 Fehler (Host 25–31 OK, Client 25–31 OK). Seit 0.9.1 (u218–u237) behoben: Szenen und Zwischensequenzen des Prologs auf dem Schiff (der Kapitän bleibt nicht mehr hinter dem Gitter), Trialoge (Sprecher, Reihenfolge und Plätze der NPCs beim Partner), Kopfdrehung gleich, beide PCs speichern im selben Moment – geprüft in automatischen Testläufen mit Aufnahmen am 09.11.2026. 0.10.0 und 0.10.1 stürzten in Archolos bei jedem Speichern ab (behoben in u239), und das Ende des Prologs auf dem Schiff konnte hängen bleiben, wenn der Ablauf beim Client vorn lag (behoben in u240). Beides geprüft in automatischen Testläufen am 09.11.2026, der Client trat mitten im Prolog bei: Startstand und gemeinsame Sicherungen, das Prolog-Ende auf beiden PCs, die Helden kamen an den Strand. Mit u243 (0.10.3) lief der ganze Prolog noch einmal durch, der Client trat mitten darin bei – die Kapitäns-Szene in der richtigen Reihenfolge, danach das Finale – ohne Absturz. Ab 0.11.0 installiert der Installer auch in Archolos – bis 0.10.3 lehnte er den Ordner ab, weil Archolos die Addon-Welt nur als leere Datei beilegt. Coop über Steam bleibt in Archolos aus (die Mod bringt eine eigene Steam-Anbindung mit) – dort über IP verbinden. In 0.11.0 außerdem behoben (in Testläufen gefunden): ein NPC, der im Gespräch stehen blieb, und doppelte NPCs, nachdem ein Skript einen NPC eingesetzt hatte (Ana und Lea). In 0.11.1 nach den Logs zweier Spieler behoben: Beim Start aus Steam (`-game:TheChroniclesOfMyrtana.ini`) bekommt Archolos jetzt ebenfalls sein eigenes Profil – vorher lief es dort wie eine unbekannte Mod; und das Spiel des Hosts steht nicht mehr alle 5 Sekunden still (Ursache war eine alte Diagnose, in jedem Spiel). Beides ist in Testläufen noch nicht geprüft. Für 0.12.0 haben Spieler Archolos von Hand über das Internet gespielt (Fassungen bis u295); ihre Logs führten zu den Korrekturen in u296 (Pfeile, Zauber zwischen den Spielern, Gegner-Magie, Türen, Weltprozess ohne GD3D11). u296 und u297 sind noch nicht im Spiel geprüft. Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 ohne Absturz, Host 269 OK, Client 268 OK, 2 bzw. 0 Fehler. Beide liegen am Test, nicht am Spiel: Ein neuer Prüfschritt zum Schnellplündern nahm dem Partner selbst einen Apfel vom Boden weg; er ist nachgebessert und lief mit der fertigen Fassung auf beiden Seiten ohne Fehler. Eine nachgestellte Zwischenszene mit einer zweiten Person läuft jetzt auch beim Client weiter; ein echtes Gespräch dieser Art ist noch nicht geprüft. |
| **Xeres' Rückkehr** 1.0.9 (Gothic 2) | Neu in 0.11.0: eigenes Profil in der Gothic-2-DLL (Start mit `-game:Xeres.ini`), derselbe Coop wie für Gothic 2, kein eigenes Paket. Vorher wurden alle 6.583 Skript-Funktionen der Mod gelesen und jeder schwere Befund am Code geprüft. Jeder Held behält Gifte, Krankheiten, Übung, Götterbonus, Verwandlungen und Perks; die Zähler der Szenen, die Lorenfahrt und die Einstellungen der Mod gelten je PC. Dazu allgemein behoben: Zeiger-Prüfungen oberhalb von 2 GB (Weltwechsel, Pass ins Minental, Türen des Spinnenbaus, Loren, Truhen) und ein Absturz bei Pfeiltreffern mit Blutspritzern, wenn das Union-Toolkit dabei ist. Automatischer Testlauf mit neuem Spiel auf einem PC (Host und Client): mit u250 Host 57 OK, Client 53 OK, 0 Fehler; mit u252 zusätzlich ein nachgestellter Treffer aus dem Bogen bei Host und Client – kein Absturz, der Blutspritzer zeigt den echten Schaden. In den Läufen mit u252 schlugen zwei Schritte beim Betreten der Welt des Partners fehl, weil das gemeinsame Speichern davor übersprungen wurde (der PC war dabei stark ausgelastet); die Ursache ist noch offen. Die Geschichte ist noch nicht durchgespielt. Beide sollten im Menü dieselbe Schwierigkeit und Auto-Sicherung wählen. Ohne Coop gibt es die Fehlerbehebungen als eigenes Paket: [Xeres-Fixes](https://github.com/corshaegar/Xeres-Fixes). Mit u308 (0.14.0): voller automatischer Testlauf am 30.12.2026 ohne Absturz, Host 275 OK, Client 269 OK, 0 bzw. 3 Fehler. Zwei davon liegen am Test, nicht am Spiel: Ein neuer Prüfschritt zum Schnellplündern nahm dem Partner selbst einen Apfel vom Boden weg; er ist nachgebessert und lief mit der fertigen Fassung auf beiden Seiten ohne Fehler. Beim dritten hatte ein Skript der Mod auf einer Seite kurz zwei Stellen im Spiel umgeschaltet, während verglichen wurde. |
| **New Balance** (Gothic 2, Stand 08.10.2026, auch mit dem Hotfix vom 15.10.2026) | Neu in 0.13.0: eigenes Profil in der Gothic-2-DLL (erkannt an `Data\AB_Scripts.vdf`), derselbe Coop wie für Gothic 2, kein eigenes Paket. Vorher wurden alle Skripte der Mod gelesen und die schweren Befunde am Code geprüft. Voller automatischer Testlauf auf einem PC (Host und Client) mit u308 am 30.12.2026: Host 301 OK, Client 295 OK, 0 Fehler, kein Absturz (19 bzw. 25 Schritte übersprungen). Dazu liefen in den Fassungen davor (u300 bis u303) rund 1.600 Gespräche und Ereignisse in 14 Welten, deren Folgen auf beiden PCs verglichen wurden, und Bosskämpfe, die abwechselnd der Host und der Client führte. Noch nicht geprüft: Spielen von Hand auf zwei PCs, lange Questreihen, Arenakämpfe zu zweit und das ganze Ritual der Wassermagier. Bitte vor dem ersten gemeinsamen Spiel die Spielstände sichern. |
| **Andere Mods** | Gothic 1/2 mit anderen Mods lassen sich installieren; der Installer zeigt die Mods im Ordner an. Es läuft das Fundament des Coops; was eine Mod an Anpassungen braucht, kommt über eine Profil-Datei (siehe [Einstellungen](#einstellungen)). Nicht gezielt geprüft. |

Bekannte Grenzen:
- Der **Weltprozess** braucht ein NTFS-Laufwerk (Verknüpfungen statt Kopien), ein vorhandenes Speicherspiel und GD3D11 (ohne
  GD3D11 startet er nicht, u296 – der Installer bringt es mit).
- Zuschau-Fenster und 3D-Vorschau brauchen den **Coop-Renderer** (GD3D11 v17.9.7 + Coop-Patch) und einen Prozessor mit AVX2.
- „Über IP beitreten“ braucht beim Host einen offenen **UDP-Port 9955** (Router-Weiterleitung/Firewall) – oder Steam.
- **Archolos:** Coop über Steam geht dort nicht (die Mod bringt eine eigene Steam-Anbindung mit) – über IP verbinden.
- **New Balance:** Das alte Coop-Plugin der Mod (`Data\NB_CooperativePlugin.vdf`) muss aus sein, der Installer schaltet es ab. Der
  Schnellmodus der Mod (Zeitraffer) ist im Coop gesperrt.
- **Othello, Tore mit Hebel:** Wird ein Tor bewegt, während es noch fährt (Hebel ein zweites Mal umgelegt, beide zugleich am Hebel, ein Pfeil an seinem Auslöser), steht es im Testlauf danach auf den beiden PCs verschieden (`PSI_DOOR_TEMPLE_NYRAS_SECRECT_2`, 3 Schritte je Seite).
- **Gothic 2, alte Spielstände:** Stände aus Fassungen vor u140 können doppelte NPCs enthalten. Die bleiben; neue entstehen nicht mehr.
- **Skript-Ereignisse beim Client** (Teleport, Skript-Tod, Entfernen eines NPCs) gelten beim Host nur, wenn er in derselben Welt ist.
- **Gespräche mit Zwischenszene:** Der bekannte Hänger beim Mitspieler ist in 0.14.0 behoben, geprüft mit einer nachgestellten Szene. Bleibt doch einmal eins hängen, beendet Shift+F8 es. Bitte dann den Namen der Person melden.
- Bitte jeden Absturz und jede Abweichung melden: Protokoll `system\GothicCoop.log` beider PCs (unter Othello
  `system\GothicCoopOthello.log`).

## Installation

**Voraussetzungen:** Windows 10/11; Gothic 1 in Fassung 1.08k (Steam/GOG), Gothic 2 Die Nacht des Raben 2.6 (z. B. Gold-Edition
mit Patch 2.6) oder Gothic 1 mit Othello 4.x. Union 1.0m bringen Installer und ZIPs für Gothic 1/2 mit; Othello und New Balance haben Union
dabei.

### Mit dem Installer (empfohlen)

1. Unter [Releases](../../releases) `Gothic-I-II-Universal-Coop.Setup.u311.exe` laden und starten.
2. Den **Spielordner** wählen (den Ordner, in dem `system` liegt; Steam- und GOG-Ordner werden gesucht). Ein Spiel wählt man
   nicht: Der Installer erkennt am Inhalt Gothic 1, Othello, Gothic 2 und die Mods im Ordner (z. B. Legend of Ahssun, Archolos, New Balance) und zeigt,
   welche unterstützt sind. Er installiert den Coop der Engine mit den Skripten aller Varianten – wechselt die Mod später
   (GothicStarter, Othello dazu oder weg), stellt sich der Coop beim Start selbst um. In einen falschen Ordner installiert er nichts.
3. „Installieren“. Er schreibt den Coop, bringt GD3D11 v17.9.7 mit (falls es fehlt) und legt den Coop-Renderer darüber
   (abwählbar); fehlt Union bei Gothic 1/2, fragt er und installiert Union 1.0m mit.
4. Alles, was er ersetzt, sichert er vorher in `CoopBackup\<Zeit>\`. **„Letzte Installation rückgängig“** im selben Installer
   stellt den alten Stand wieder her (auch Union, falls er es installiert hat). Protokoll: `CoopLogs\Installer\`.

Ohne Fenster: `Setup.exe /still /ordner:"<Spielordner>" [/spiel:g1|g2|othello|loa als Prüfung] [/union] [/ohnerenderer] [/rueckgaengig]`.

### Mit der ZIP

1. `Gothic-I-II-Universal-Coop.0.17.0.zip` laden – eine ZIP für alle Spiele.
2. Den Inhalt **eines** ihrer Ordner in den Spielordner kopieren (dort, wo `system` liegt), vorhandene Dateien ersetzen:
   `Gothic 1 + Othello` für Gothic 1 (auch mit Othello), `Gothic 2 + Mods` für Gothic 2 (auch mit Legend of Ahssun, Archolos und
   anderen Mods).
3. `Union 1.0m (nur wenn Union fehlt)` nur, wenn im Spielordner noch kein Union ist (`system\Union.patch` fehlt) – nie bei Othello.
   Danach `system\dinput.dll` entfernen (Union lädt SystemPack selbst).
4. `Steam fuer Gothic 1 …` bzw. `Steam fuer Gothic 2 …` nur für „Coop über Steam“ und nur, wenn im Spielordner noch keine
   `system\steam_api.dll` liegt. Bringt das Spiel eine eigene mit (Archolos), **nicht ersetzen** – sonst startet es nicht mehr; der
   Coop läuft dann über IP.
5. Der Coop-Renderer in der ZIP wirkt nur, wenn GD3D11 v17.9.7 installiert ist (sonst bringt es der Installer mit).
6. **New Balance:** am besten den Installer nehmen. Von Hand: `system\Autorun\Gothic2Coop.dll` in `GothicCoop.dll` umbenennen (sonst startet
   die Mod nicht) und `Data\NB_CooperativePlugin.vdf` in `NB_CooperativePlugin.vdf.aus`. Der Ordner für Union wird nicht gebraucht.

### Aktualisieren

Neue Fassung einfach darüber installieren (Installer oder ZIP). Eigene Einstellungen (`GothicCoopConfig.json`, `Gothic.ini`)
behält der Installer.

## Spielen

1. Beide starten Gothic wie gewohnt; im Hauptmenü **COOP**.
2. Figur wählen (Name, Aussehen), dann „Weiter: Verbinden“.
3. Der Host: **„Spiel hosten“**. Der andere: **„Über IP beitreten“** (IP des Hosts, Port 9955) oder über **Steam** (beide mit Steam
   angemeldet; Einladung über die Freundesliste).
4. Spielstand laden oder **gemeinsames neues Spiel** – der Host wählt.

Tasten (Vorgaben – alle einstellbar unter Einstellungen › COOP › Coop-Tasten): **H** (bzw. F1) Hilfe · **Shift+K** Coop-Fenster ·
**I** Coop-Inventar · **Shift+T** Teleport-Rune in die Hand (fehlt sie, kommt sie ins Inventar; nochmal: weglegen) · **Shift+F5** Zuschau-Fenster beim Mitspieler ·
**Shift+F4** Mitspieler wiederbeleben (4 Sekunden) · **Shift+F8** Notfall (Dialog beenden, Held lösen) · **F6** Welt neu abgleichen. Ältere Stände: Esc › „Spielstand wählen“.

## Einstellungen

- Im Spiel unter **Einstellungen › COOP** (Abgleich, Weltwechsel gemeinsam/getrennt, Kamera, Schwierigkeit, Sprache, Maus in Menüs, Zahl der Sicherungen, SaveBoost); gespeichert in
  `Gothic.ini` Abschnitt `[GOTHICCOOP]`.
- Grundeinstellungen in `system\GothicCoopConfig.json` (Name, Adresse, Port, Tasten). **Ohne diese Datei startet der Coop nicht.**
  Einige Schalter dort: `coopSeparateWorlds` (getrennte Welten), `coopWorldProcessAuto` (Weltprozess vorstarten),
  `coopEnterTakeState` (beim Betreten einer Welt den Stand des Partners übernehmen).
- **Mod-Profil** (ab u194): Anpassungen für eine Mod ohne neue DLL in `system\GothicCoopMod-<Ini>.json` (`<Ini>` = Spiel-Ini
  der Mod ohne „.ini“, z. B. `GothicCoopMod-LoA.json` beim Start mit `-game:LoA.ini`; ohne `-game`: `system\GothicCoopMod.json`).
  Darin: `perPcVars` (Skript-Ganzzahlen, die je PC bleiben, `NAME_*` für eine Vorsilbe), `heroVars` (ab u197: Werte, die mit dem
  eigenen Helden reisen – beim Verbinden und Laden bleiben die eigenen, etwa Talente oder Rezepte einer Mod), `deltaVars` (ab u199:
  Zähler, die nur Spieler-Skripte hochzählen – abgeglichen als Änderung, zwei gleichzeitige Schritte zählen beide; nie für Zähler
  aus Schleifen, die auf beiden PCs laufen), `heroStates` (ab u199: KI-Zustände von NPCs, `ZS_…`, deren Skripte mit `HERO` „den
  Spieler dort“ meinen – währenddessen ist `HERO` der Spieler, gegen den der NPC kämpft, sonst der nächste), `worldVars` (ab u200:
  Wächter, die allein die Init einer Welt setzt, `{"NAME": "WELT"}` – sie gehören zur Weltdatei, wer mit der eigenen Datei eintritt,
  führt den Block selbst aus), `vobSync` (ab u201: Namen von Welt-Objekten, deren Sichtbarkeit, Kollision, Durchsichtigkeit und
  Aussehen Mod-Skripte direkt ändern – abgeglichen zwischen Spielern in derselben Welt), `configDefaults` (Vorgaben für die
  `coop…`-Schalter, solange `GothicCoopConfig.json` sie nicht setzt), `notes` (Hinweise im Log), `name`, `engine`. Kommentare sind
  erlaubt. Eine Vorlage mit Erklärung liegt jedem Paket bei (`system\GothicCoopMod.vorlage.json`). Beide PCs brauchen dieselbe
  Datei; das Log nennt beim Start, was gelesen wurde.

## Probleme lösen

| Problem | Lösung |
|---|---|
| Gothic beendet sich mit „No config file found“ | `system\GothicCoopConfig.json` fehlt – aus der ZIP/dem Installer neu einspielen |
| Coop-Menü fehlt | Union fehlt oder ist nicht aktiv (`system\Shw32.dll`, `system\Union.patch`, `Data\Union.vdf`); bei SystemPack `system\dinput.dll` entfernen |
| Verbinden scheitert | gleiche Coop-Fassung auf beiden PCs? UDP-Port 9955 beim Host offen? Sonst Steam nutzen |
| Kein Zuschau-Fenster / keine 3D-Vorschau | Coop-Renderer und GD3D11 v17.9.7 nötig (Installer), Prozessor mit AVX2 |
| Held bewegt sich nicht mehr / Dialog hängt | Notfall-Taste (Shift+F8) |
| Chat: „Weltprozess aus: er braucht GD3D11“ | GD3D11 v17.9.7 installieren (der Installer bringt es mit) |
| Meldung „Speicher fast voll“ | speichern und Gothic neu starten; ab 0.15.0 braucht der Coop-Renderer viel weniger Speicher (Installer) |
| Absturz oder Abweichung | `system\GothicCoop.log` beider PCs (ältere Läufe in `CoopLogs\`) mit Beschreibung melden |

## Wie es funktioniert

- **Union-Plugin:** `system\Autorun\Gothic1Coop.dll` bzw. `Gothic2Coop.dll` hängt sich in die Engine (Union-SDK, Haken auf
  Engine-Funktionen). Dazu Skripte (`COOP_MENU.D` für die Menüs, `COOP_ITEMS.D`, `PC_MULTIPLAYER_HERO.D`), die zParserExtender lädt.
  Dieselbe Quelle wird je Engine gebaut; Othello erkennt die Gothic-1-DLL selbst und schaltet ihre Othello-Anpassungen ein,
  ebenso die Gothic-2-DLL bei Legend of Ahssun, Archolos, Xeres' Rückkehr und New Balance. Andere Mods bekommen ihre Anpassungen über eine Profil-Datei – eine eigene DLL je Mod
  gibt es nicht. Die Skripte jeder Variante liegen unter `system\GothicCoop\Skripte\<g1|othello|g2>`; beim Start legt die DLL den
  passenden Satz nach `system\Autorun`, bevor zParserExtender ihn lädt (Skript-Weiche).
- **Netz:** ENet (UDP), Inhalte als JSON/BSON; Steam als Tunnel darunter. **Der Host führt:** Clients schicken Anfragen, der Host
  handelt und verteilt das Ergebnis mit dem Verursacher; NPCs werden über eindeutige Namen angesprochen. Ausnahme Kampf gegen einen
  Client (dessen PC rechnet) und Treffer auf den eigenen Helden.
- **Getrennte Welten:** jedes Paket trägt seine Welt; ohne Host führt ein Client die NPCs seiner Welt selbst. Der Weltprozess ist
  ein zweites Gothic aus einem verknüpften Spielordner, auf einem eigenen Windows-Desktop.
- **Spielstände:** jeder gemeinsame Stand hat eine Kennung, ein Manifest mit Prüfsummen und ein Archiv je Durchlauf
  (`Saves\coop_archiv\`, ab u307 höchstens 200 Stände, einstellbar); Partnerkopien als Sicherung.
- **Renderer:** GD3D11 v17.9.7 mit Coop-Patch (zweite Kamera für das Zuschau-Fenster, 3D-Vorschau, Bild des Weltprozesses, seit u309 viel weniger Speicher) –
  die Patches liegen in [`Renderer/`](Renderer).
- Mehr: [`docs/MOD-UEBERBLICK.md`](docs/MOD-UEBERBLICK.md) (technischer Überblick), [`docs/COOP-FIXES.md`](docs/COOP-FIXES.md)
  (alle Korrekturen mit Herleitung), [`docs/PLAN-ALLGEMEINES-COOP.md`](docs/PLAN-ALLGEMEINES-COOP.md) (Weg vom Othello-Coop zum
  allgemeinen Coop), [`docs/UNION-DATEIEN.md`](docs/UNION-DATEIEN.md).

## Was noch kommt

- Coop-Inventar, gemeinsame Missions-Gegenstände und Mechanismen im Spieltest mit zwei Personen über das echte Netz prüfen.
- Gothic 1 und Othello von Hand und über das echte Netz prüfen (der automatische Testlauf läuft dort jetzt).
- Weitere Mods mit Profil-Dateien aufnehmen und prüfen (eingebaut bisher: Othello, Legend of Ahssun, Archolos, Xeres' Rückkehr, New Balance).
- New Balance: von Hand zu zweit spielen, mit langen Questreihen, Arenakämpfen und dem Ritual der Wassermagier.
- Archolos: über Kapitel 1 hinaus spielen (längere automatische Läufe mit Komplettlösung).
- Xeres' Rückkehr: die Geschichte durchspielen (Szenen, in denen die Mod den Helden versetzt, Xeres' erster Angriff, Vinos Türen) und über das echte Netz prüfen.
- Union für Gothic 1 vollständig mitliefern (Unions Setup schreibt dort zusätzlich `binkw32.dll`/`Mss32.dll`).
- Weitere Abgleich-Feinheiten aus den langen Testläufen.

## Selbst bauen

Visual Studio 2019 Build Tools (C++, Win32), Python 3:

```
powershell -File Werkzeuge\bau.ps1 -Config "G2A MD Release" -Copy Bau\Gothic2Coop.dll
powershell -File Werkzeuge\bau.ps1 -Config "G1 MD Release"  -Copy Bau\Gothic1Coop.dll
```

Für ZIPs und Installer (`Werkzeuge\makezip_g1.py`, `makezip_g2.py`, daraus die Universal-ZIP mit `makezip_universal.py`;
`installer_bau.py`, Test `installer_test.py`) zusätzlich in
`Bau\eingaben\`: die Coop-Renderer (GD3D11 v17.9.7 mit den Patches aus `Renderer\`: Gothic 1 und Gothic 2 bis `coop14.patch`), `SaveBoost.dll` und `SaveBoostG1.dll` (Gothic 2 und Gothic 1, beide aus `SaveBoost\build.cmd`), `steam_api.dll` (Steamworks) und unter
`Bau\eingaben\Union\` die Dateien von Union 1.0m (geprüft gegen ihre Prüfsummen, siehe `docs\UNION-DATEIEN.md`); für den Installer
das Release-ZIP von GD3D11 v17.9.7. Die DLLs je Fassung liegen unter `Bau\uNN\`.

| Ordner | Inhalt |
|---|---|
| `Kern/` | gemeinsamer Quelltext aller Spiele (`GothicCoop.vcxproj`, Unity-Build über `Sources.h`), Union-SDK in `ZenGin/` |
| `Gothic I/`, `Gothic II/`, `Othello/` | Spielskripte (`Skripte/`), Steam-Kennung, Bilder, Anleitung je Spiel |
| `Installer/` | Quelltext und Texte des Installers |
| `Renderer/` | Coop-Patches für GD3D11 v17.9.7 |
| `SaveBoost/` | Quelltext von SaveBoost (schneller speichern und laden) |
| `Werkzeuge/` | Bauen, Pakete, Installer-Test |
| `Lizenzen/`, `docs/` | Lizenztexte und Herkunft, Dokumentation |

## Lizenz und Herkunft

GNU Affero General Public License 3.0 ([`LICENSE`](LICENSE)) wie das Original GothicCoop / Gothic Together – geänderte Fassung,
Änderungen seit 16.10.2026. Vorlage für die Anbindung an New Balance war der Quelltext des New-Balance-Coops von 2023
(postm1/gothiccoop, AGPL-3.0). Wer die Dateien weitergibt, gibt den Quelltext mit oder verweist auf dieses Repo. Fremdbibliotheken:
ENet (MIT), nlohmann/json (MIT). Der Coop-Renderer ist eine geänderte Fassung von GD3D11 (GPL-3.0). Gothic-, Othello- und
Union-Dateien gehören ihren Rechteinhabern; Union 1.0m (Gratt, WOG RU Community) liegt den Paketen bei, wie es Mods üblicherweise
tun. Keinerlei Gewährleistung.
