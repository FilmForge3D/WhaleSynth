# Lizenzen

Walsynth steht unter der **GNU Affero General Public License v3.0 oder neuer** (`AGPL-3.0-or-later`), Volltext in [`../LICENSE.md`](../LICENSE.md). Grund: JUCE wird unter AGPLv3 genutzt.

Alle Abhängigkeiten werden per FetchContent geladen, die Pins stehen in [`../cmake/Dependencies.cmake`](../cmake/Dependencies.cmake). Geprüft am 2026-12-01 an den Quellen im Build-Verzeichnis.

| Abhängigkeit | Version | Lizenz | Quelle der Lizenzangabe | Im Produkt? |
|---|---|---|---|---|
| JUCE | 8.0.17-security (`dabd5ad`) | AGPLv3 (alternativ kommerziell, nicht genutzt) | `LICENSE.md` im JUCE-Repo | ja |
| VST3 SDK (in JUCE enthalten) | 3.8.0 (`kVstVersionString` in `pluginterfaces/vst/vsttypes.h`) | MIT | `modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt` | ja |
| nlohmann/json | 3.12.0 (`55f9368`) | MIT | `LICENSE.MIT` im Repo | ja |
| Catch2 | 3.16.1 (`0809213`) | BSL-1.0 | `LICENSE.txt` im Repo | nein, nur Tests |

Das VST3 SDK steht seit Version 3.8 unter MIT. Damit entfällt die frühere Wahl zwischen GPLv3 und Steinberg-Lizenzvertrag.
