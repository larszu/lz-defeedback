Neu in dieser Ausgabe: **LZ Defeedback Rack** – ein eigenständiges Rack für Live-Ton mit einer Kette je Kanal, Schnappschüssen über alle Kanäle und Umschaltung per MIDI-Programmwechsel oder OSC. Damit läuft der Rückkopplungsunterdrücker ohne fremdes Wirtsprogramm; weitere VST3/AU lassen sich in jede Kette hängen. Bedienung: `RACK.md` im Archiv.

| Datei | Inhalt |
|---|---|
| `LZ-Defeedback-*-mac-universal.zip` | VST3, AU, Standalone-App und Rack (arm64 + x86_64), ab macOS 11 |
| `LZ-Defeedback-*-mac-VST3.zip` | nur das VST3 für macOS |
| `LZ-Defeedback-*-win-x64.zip` | VST3, Standalone-EXE und Rack für Windows 10/11 64 Bit |
| `LZ-Defeedback-*-win-x64-VST3.zip` | nur das VST3 für Windows |

- 0 ms Latenz: bis zu 24 schmale Kerbfilter, im Ruhezustand bitgleicher Ausgang
- Modi Live und Einmessen, feste Filter werden im Projekt gespeichert
- Mono und Stereo
- Rack: Pegelanzeige mit Übersteuerungsmarke je Zug, sichtbare Gesamtlatenz, überblendbare Schnappschüsse, Rack-Datei als lesbarer Text

Installation und Mindestanforderungen: `LIESMICH.md` im Archiv bzw. README.

**Stand:** in einer simulierten Rückkopplungsschleife geprüft (11,025–192 kHz), AU besteht `auval`, die Rack-Logik ist durch `tests/rack_test.cpp` abgedeckt. An echter Anlage mit Mikrofon, Interface und PA ist weder Plugin noch Rack getestet. Die Mac-Dateien sind mit Developer ID signiert und von Apple notarisiert, die Windows-Dateien sind unsigniert.
