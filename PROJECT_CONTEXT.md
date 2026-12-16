# PROJECT_CONTEXT – lz-defeedback
Stand 2026-12-16 · erzeugt aus Issues, PRs, Doku, git log, Memory (keine Chats) · Verifikationsstatus je Punkt: getestet / nur gebaut / unklar

## Zweck, Zielgruppe, Reife, Version
- Rückkopplungsunterdrückung als Plugin (VST3, AU, Standalone; JUCE) für Live-Beschallung (Mikrofon, Monitor, PA): findet Rückkopplungen, setzt schmale Kerbfilter auf ihre Frequenz, ohne zusätzliche Latenz; im Ruhezustand bitgleicher Ausgang (README).
- Zielgruppe: Live-Ton, Mikrofon-/Monitor-/PA-Wege, Betrieb als Insert in DAW oder Live-Host (README "Hardware-Empfehlung"). Motivation laut Memory: Lars wollte "eine bessere Version" eines kommerziellen Defeedback-Plugins; Vorteil 0 ms Latenz und sichtbare Filter.
- Reife: Version 0.1.0 (Release vom 2026-11-17, "Latest"); ein weiteres Release v0.0.1 vom 2026-11-15 ist leer (Releases; Memory). Regelbasierte Erkennung, nur simuliert geprüft (docs/ROADMAP.md, docs/RELEASE_NOTES.md). Repo öffentlich, ohne LICENSE-Datei (gh repo view: keine Lizenz).
- Letzter Commit auf main: 2026-11-17 (8fabf90).

## Entscheidungen (Datum, Quelle, wer: Nutzer/KI)
- 2026-10-11: Notch-Bank mit bis zu 24 Biquads (doppelte Genauigkeit), Erkennung parallel auf dem Ausgang, Modi Live und Einmessen, feste Filter im Projekt gespeichert (be0688c; README).
- Erkennung nur bei schmalbandiger, deutlich überhöhter, nicht abklingender, frequenzstabiler Spitze, die keine Obertonreihe ist (README "Funktionsweise").
- Reaktion: neues Filter −9 dB, Vertiefung in 3-dB-Schritten bis zur maximalen Tiefe (README).
- JUCE 8.0.12 als Submodul, Build per CMake und Ninja (Memory; CMakeLists.txt).
- Grundsatz: komplett eigene Entwicklung, nichts aus dem kommerziellen Vorbild übernehmen (keine Gewichte, Architektur, kein dekompilierter Code); das Original wurde nur statisch untersucht, um "echte KI oder Fake" zu klären (docs/ROADMAP.md Abschnitt 3; Memory; Nutzer).
- Falls später ein neuronales Netz kommt: Notch-Bank bleibt im Signalweg, Netz ersetzt nur die handgesetzten Schwellen, kleines Modell (< 20k Parameter), handgeschriebene Inferenz (docs/ROADMAP.md, Vorschlag, KI-Entwurf).
- 2026-11-17: Release-Workflow per annotiertem v-Tag, macOS Universal (VST3, AU, App, ad-hoc signiert, auval) und Windows x64; ZIPs am Release (4dc129 genauer: 4db265e; Memory).
- 2026-11-17: `M_PI` durch `lzdf::kPi` ersetzt wegen MSVC (4a9df8a; Memory).
- Dokumentation auf Deutsch (README, docs).

## Abgelehnt oder verworfen (mit Grund)
- Übernahme von Gewichten, Architektur oder Code des kommerziellen Vorbilds: ausgeschlossen (docs/ROADMAP.md; Memory).
- Windows auf ARM wird nicht gebaut (README "Systemvoraussetzungen").
- Sonst keine geschlossenen Issues oder Ablehnungen: unbelegt.

## Bekannte Bugs und Grenzen
- Nichts an echtem Mikrofon und PA geprüft; höchste Priorität laut Roadmap (docs/ROADMAP.md Abschnitt 1; RELEASE_NOTES).
- Bekannte Grenze: lang gehaltener, obertonarmer Ton ohne Vibrato wird als Rückkopplung erkannt (docs/ROADMAP.md Abschnitt 4).
- CPU-Last an echter Hardware nicht gemessen (README).
- Binärdateien nicht notarisiert bzw. signiert; Gatekeeper-/SmartScreen-Umweg nötig (docs/INSTALL.md; RELEASE_NOTES).
- Nur Mono oder Stereo, Ein- gleich Ausgangskanäle (README).
- Lizenz: JUCE 8 ist AGPLv3 oder kommerziell; Klärung vor Weitergabe oder Verkauf der Binärdateien offen (docs/ROADMAP.md Abschnitt 6; Memory). Das Repo ist öffentlich und verteilt bereits Binärdateien (Releases).

## Verifikationsstand je Kernfunktion
| Funktion | Stand | Beleg |
| --- | --- | --- |
| Geschlossene Schleife (Simulation 11,025 / 48 / 96 / 192 kHz) | getestet (Simulation) | tests/sim_test.cpp; ROADMAP "Erledigt" |
| Fehlalarmtests Musik und Gesang | getestet (nur synthetisch) | tests/sim_test.cpp; Commit d6e5aa1 |
| ASan/UBSan | getestet laut Roadmap | docs/ROADMAP.md |
| AU-Validierung auval | getestet ohne Warnung (Roadmap); im Release-Workflow enthalten | ROADMAP; Memory |
| Echtes Mikrofon/PA, Einmessen, Live | nicht getestet | ROADMAP Abschnitt 1 |
| 0 ms Latenz, bitgleicher Ausgang im Ruhezustand | behauptet; Konstruktion und Simulation, nicht an Hardware | README |
| macOS-Universal- und Windows-x64-Builds | nur gebaut (Release-Workflow auf v0.1.0 grün; zuvor ein roter dispatch-Lauf) | gh run list |
| Bedienung in DAW/Live-Host | unklar | keine Tests |
| CI auf main | nur Release-Workflow (Tag/dispatch); kein Lauf bei Push | .github/workflows/release.yml |

## Abhängigkeiten zu anderen LZ-Repos
- Keine Code-Abhängigkeit. Gestaltung nach lzm-web (Hell-Modus und Public Sans noch offen, ROADMAP Abschnitt 5).
- #1 Standalone-Rack nimmt Anregung von einem fremden Live-Rack auf; Verwandtschaft zu anderen LZ-Audio-/Live-Werkzeugen unbelegt.

## Offene Punkte (Issues)
- #1 Standalone-Rack: Kette je Kanal, Schnappschüsse, Umschaltung per MIDI/OSC (Anregung 2026-10-27; Idee).
- Roadmap (keine Issues): Test an echter Anlage; Installer statt ZIP; Signieren/Notarisieren (Developer-ID nötig); eigener neuronaler Klassifikator; Gedächtnis für freigegebene Filter; Mehrkanal-Erkennung; Public Sans einbetten; Hell-Modus; Tooltips; JUCE-Lizenzklärung.
- Leeres Release v0.0.1 aufräumen (Memory; Beleg Releases).

## Widersprüche Doku/Code
- README verlinkt "docs/INSTALL.md"; RELEASE_NOTES verweist auf "LIESMICH.md im Archiv": prüfbar nur über das Release-ZIP, im Repo nicht vorhanden (docs/RELEASE_NOTES.md).
- Memory (2026-10-11) beschreibt das Repo als privat; inzwischen öffentlich (gh repo view).
- README (Funktionsweise) und ROADMAP gleichen sich; keine weiteren Abweichungen gefunden.
