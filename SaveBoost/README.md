# SaveBoost

Faster saving and loading for Gothic II: Night of the Raven (`Gothic2.exe` 2.6 "fix") and for Gothic I (`GothicMod.exe` 1.08k_mod, also
with Othello). The coop loads it by default (Settings › COOP › SaveBoost). The version for Gothic II also works on its own, with or
without Union. With any other game version it stays inactive.

| Folder | Contents |
|---|---|
| `src/dll/` | the DLL: hooks (`saveboost.cpp`, `hook.cpp`), save files in memory (`saveio.cpp`), faster loading (`loadfast.cpp` for Gothic II, `loadfast_g1.cpp` for Gothic I; their header comments explain every part), addresses in the game (`engine.h`, `engine_g1.h`) |
| `src/launcher/` | starts the game with SaveBoost where Union is not installed |
| `src/menu/` | the menu entry under Settings › Union |
| `config/` | settings and the guide for players (German) |
| `tools/` | packs the release folders |

**Building:** Visual Studio 2022 Build Tools (C++, Win32), then `build.cmd`. The results are in `bin\` and `dist\`. For the coop packages
copy `bin\SaveBoost.dll` (Gothic II) and `bin\SaveBoostG1.dll` (Gothic I and Othello) to `Bau\eingaben\` (see the main README).

License: GNU Affero General Public License 3.0, like the whole repository ([`LICENSE`](../LICENSE)).

---

**Deutsch:** Schnelleres Speichern und Laden für Gothic II: Die Nacht des Raben (`Gothic2.exe` 2.6 „fix“) und für Gothic I (`GothicMod.exe`
1.08k_mod, auch mit Othello). Der Coop lädt es ab Werk mit (Einstellungen › COOP › SaveBoost), die Fassung für Gothic II läuft auch
allein, mit und ohne Union. Bauen mit den Visual Studio 2022 Build Tools über `build.cmd`, die Ergebnisse liegen in `bin\` und `dist\`.
Für die Coop-Pakete gehören `bin\SaveBoost.dll` (Gothic II) und `bin\SaveBoostG1.dll` (Gothic I und Othello) nach `Bau\eingaben\`. Die
Anleitung für Spieler steht in `config\LIESMICH.txt`. Lizenz wie das ganze Repo: GNU AGPL 3.0.
