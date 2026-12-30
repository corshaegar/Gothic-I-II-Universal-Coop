# SaveBoost

Faster saving and loading for Gothic II: Night of the Raven (`Gothic2.exe` 2.6 "fix"). The coop loads it by default
(Settings › COOP › SaveBoost); it also works on its own, with or without Union. With any other game version it stays inactive.

| Folder | Contents |
|---|---|
| `src/dll/` | the DLL: hooks (`saveboost.cpp`, `hook.cpp`), save files in memory (`saveio.cpp`), faster loading (`loadfast.cpp`, its header comment explains every part) |
| `src/launcher/` | starts the game with SaveBoost where Union is not installed |
| `src/menu/` | the menu entry under Settings › Union |
| `config/` | settings and the guide for players (German) |
| `tools/` | packs the release folders |

**Building:** Visual Studio 2022 Build Tools (C++, Win32), then `build.cmd`. The results are in `bin\` and `dist\`. For the coop packages
copy `bin\SaveBoost.dll` to `Bau\eingaben\` (see the main README).

License: GNU Affero General Public License 3.0, like the whole repository ([`LICENSE`](../LICENSE)).

---

**Deutsch:** Schnelleres Speichern und Laden für Gothic II: Die Nacht des Raben (`Gothic2.exe` 2.6 „fix“). Der Coop lädt es ab Werk mit
(Einstellungen › COOP › SaveBoost), es läuft aber auch allein, mit und ohne Union. Bauen mit den Visual Studio 2022 Build Tools über
`build.cmd`, die Ergebnisse liegen in `bin\` und `dist\`. Für die Coop-Pakete gehört `bin\SaveBoost.dll` nach `Bau\eingaben\`. Die
Anleitung für Spieler steht in `config\LIESMICH.txt`. Lizenz wie das ganze Repo: GNU AGPL 3.0.
