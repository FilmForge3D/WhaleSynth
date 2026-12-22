# Walsynth

Generativer Walgesang: Der **Walsynth Autoplayer** spielt ganze Szenen mit bis zu zwölf Walen, Robben und erfundenen Tieren, dazu Meer, Wind und Wetter. Alles wird beim Abspielen berechnet, es sind keine Aufnahmen enthalten. Kein Gesang wiederholt sich.

![Der Autoplayer mit der Szene „Ruhig“](docs/images/autoplayer.png)

Version 0.1.0 ist ein erster Build zum Ausprobieren. Ein Plugin mit derselben Klangerzeugung ist geplant.

## Benutzen

**Windows:** das ZIP von der [Release-Seite](https://github.com/FilmForge3D/WhaleSynth/releases) entpacken und `Walsynth Autoplayer.exe` starten.

**Linux (x64):** das `tar.gz` entpacken und `Walsynth Autoplayer` starten. Es braucht glibc 2.35 oder neuer, also etwa Ubuntu ab 22.04 oder Debian ab 12. Dieses Paket ist gebaut und automatisch getestet, aber noch nicht von Hand ausprobiert. Rückmeldungen sind willkommen.

Tiere aus dem Regal in die Szene ziehen; je weiter rechts, desto ferner klingen sie. Alles Weitere steht in der [Anleitung](docs/autoplayer-anleitung.md), die auch im Paket liegt.

| Szene | Wer singt |
|---|---|
| Ruhig, Aktiv, Ein einzelner Wal | freie Zusammenstellungen |
| Arktis | Grönlandwale, Narwale, Belugas, Robben |
| Antarktis | Buckelwal, Zwergwale, Orcas, Blauwal, Robben |
| Heringswinter in Norwegen | Orcas, Buckelwale, Finnwal |
| Azoren | Pottwale, Delfine, Grindwale, Finnwal |
| Hawaii im Winter | Buckelwale, Delfine, Grindwale |
| Bucht von Monterey | Grauwale, Buckelwale, Blauwal, Delfine |
| Herbststurm vor Maine | Glattwale, Finnwale, Zwergwal, Buckelwal |
| Tiefsee | Pottwale, Schnabelwale, Blauwal |
| Obere Atmosphäre, Traumgewässer, Albtraum | erfundene Tiere |

Die Naturszenen fassen Arten zusammen, die in diesen Gewässern vorkommen. Rufe und Abstände sind für das Hören gewählt, nicht als Bestandsaufnahme.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `engine/` | Klangerzeugung und Gesangsgrammatik in C++20, ohne Abhängigkeiten |
| `profiles/` | Arten (`data/`) und Szenen (`scenes/`) als JSON, dazu der Loader |
| `autoplayer/` | die App (JUCE) |
| `renderer/` | `whalerender`, schreibt Szenen und Gesänge als WAV |
| `design/` | Grafiken der App als SVG |

Kürzel wie „T9d“ und Verweise auf weitere Dokumente in den Kommentaren stammen aus der internen Entwicklung und sind hier nicht enthalten.

## Bauen und testen

- **Windows:** CMake ≥ 4.2 und Visual Studio Build Tools 2026.
- **Linux (Ubuntu):** `build-essential cmake ninja-build git pkg-config libasound2-dev libjack-jackd2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libglu1-mesa-dev mesa-common-dev`, CMake ebenfalls ≥ 4.2 und GCC ≥ 13.

Der erste Configure-Lauf lädt JUCE, Catch2 und nlohmann/json.

| | Windows | Linux |
|---|---|---|
| Configure | `cmake --preset windows-msvc` | `cmake --preset linux-gcc` |
| Build | `cmake --build --preset windows-msvc-release` | `cmake --build --preset linux-gcc-release` |
| Test | `ctest --preset windows-msvc-release` | `ctest --preset linux-gcc-release` |
| Paket | `cpack --preset windows-msvc` | `cpack --preset linux-gcc` |

Zwei Tests („… bit-identically to the start of the species block“) vergleichen den Klang bitgenau und bestehen nur mit den Compilern, mit denen die Prüfwerte aufgenommen wurden (MSVC 2026, GCC 15). Andere runden in den letzten Stellen anders, hörbar ist das nicht.

Die App liegt danach unter `build/<preset>/autoplayer/walsynth_autoplayer_artefacts/Release/`, das Paket unter `build/package/`. Ein selbst gebautes Linux-Archiv läuft nur auf Systemen, deren glibc mindestens so neu ist wie die des Baurechners.

## Renderer

```powershell
whalerender --list-scenes
whalerender --scene arctic --minutes 5 out.wav
whalerender --list-profiles
whalerender --profile humpback --seed 42 --minutes 5 --distance 0.3 out.wav
```

Gleicher Seed ergibt denselben Gesang. `--profile` nimmt auch den Pfad zu einer eigenen Profil-JSON.

## Lizenz

AGPL-3.0-or-later, Volltext in [LICENSE](LICENSE.md). Abhängigkeiten und ihre Lizenzen stehen in [docs/LICENSES.md](docs/LICENSES.md).
