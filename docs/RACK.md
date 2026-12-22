# LZ Defeedback Rack

Eigenständiges Rack für Live-Ton: **eine Kette je Kanal**, Schnappschüsse für alle Werte,
Umschalten per MIDI-Programmwechsel oder OSC. Damit läuft der Rückkopplungsunterdrücker ohne
fremdes Wirtsprogramm – Eingang und Ausgang kommen direkt vom Audiointerface.

> Stand: an echter Hardware noch nicht geprüft. Geprüft sind nur die geschlossene
> Rückkopplungsschleife in der Simulation und die Rack-Logik in `tests/rack_test.cpp`
> (Kette, Pegel, Stummschaltung, Schnappschüsse mit Überblendung, MIDI/OSC, Rack-Datei).

## Fenster

| Bereich | Inhalt |
|---|---|
| Kopfzeile | Audiogerät, Abtastrate, Puffer, Gesamtlatenz; Knöpfe für Audio, Plugins, Laden, Sichern, neuer Kanal; Umschalter **Auto · Hell · Dunkel** |
| Kanalzüge | je Zug: Name, Pegelanzeige mit Übersteuerungsmarke, Ausgangspegel, Stumm, Kette, Ein-/Ausgang |
| Schnappschüsse | Liste zum Aufrufen, Übernehmen und Löschen, Überblendzeit, MIDI-Kanal, OSC-Port, Panik |

Ab 760 px Fensterbreite steht die Schnappschussliste rechts, darunter liegt sie unter dem Knopf
„Schnappschüsse“ über den Kanälen. Die Kanalzüge lassen sich waagerecht schieben.

## Einrichten

1. **Audio…** öffnet die Geräteauswahl (Core Audio bzw. ASIO), dort Ein- und Ausgänge freigeben
   und den Puffer wählen. Die Einstellung wird gespeichert.
2. **+ Kanal** legt einen Zug an. Er beginnt mit LZ Defeedback als erstem Glied.
3. Unten im Zug den **Eingang** und den **Ausgang** wählen. Mehrere Züge dürfen auf denselben
   Ausgang gehen – sie werden addiert.
4. **+ Glied** hängt ein weiteres Plugin in die Kette: einen zweiten LZ Defeedback oder ein
   VST3/AU aus der Liste. **Plugins…** sucht installierte Plugins (die Liste wird gespeichert).
5. Der Knopf **…** am Glied öffnet seine Werte: beim Plugin die eigene Oberfläche, bei
   LZ Defeedback die Regler samt Spektrum, Filteranzeige, „Alle fixieren“ und „Zurücksetzen“.
   Glieder lassen sich mit **B** überbrücken und mit **×** aus der Kette nehmen.

Beim Umbauen der Kette gibt der Audioweg einen Block lang Stille aus – also nicht mitten in der
Veranstaltung ein Plugin einhängen.

## Pegel

Die Anzeige je Zug zeigt den Pegel **nach** der Kette, von −60 bis +6 dBFS, mit Marken bei
−20 und −6 dBFS. Bei Vollaussteuerung bleibt die rote Übersteuerungsmarke zwei Sekunden stehen;
ein Klick auf die Anzeige löscht sie sofort. Der Regler darunter ist der Ausgangspegel des Zuges
(−40 bis +12 dB), „Stumm“ blendet weich auf null.

## Schnappschüsse

Ein Schnappschuss hält **alle Werte aller Kanäle**: Ein- und Ausgangspegel, Stummschaltung,
jeden Parameter jedes Glieds und dessen Überbrückung.

- **+ Schnappschuss** sichert den aktuellen Stand unter einem Namen.
- **↓** übernimmt die aktuellen Werte in einen vorhandenen Schnappschuss.
- Ein Klick auf den Namen ruft ihn auf. Der aufgerufene Schnappschuss ist hervorgehoben;
  sobald danach etwas verstellt wird, steht „Werte weichen vom Schnappschuss ab“.

Beim Aufrufen wird über die eingestellte **Überblendzeit** (0 bis 10 s) geblendet:

| Wert | Verhalten beim Umschalten |
|---|---|
| Pegel, Stummschaltung | laufen über die ganze Überblendzeit, klickfrei |
| Parameter der Glieder | werden über die Überblendzeit interpoliert (etwa 25 Schritte je Sekunde) |
| Überbrückung (B) | springt am Ende der Blende – ein Bypass lässt sich nicht überblenden |
| Kanalnamen | bleiben, wie sie sind; ein Schnappschuss ändert keine Namen |

Passt ein Schnappschuss nicht mehr zum Rack, weil ein Glied getauscht wurde, werden nur die
Stellen übernommen, die noch zusammenpassen; der Rest bleibt unangetastet.

## Umschalten vom Pult oder von Companion

**MIDI:** Jeder Programmwechsel auf dem eingestellten Kanal (oder auf allen, wenn „MIDI: alle“
gewählt ist) ruft einen Schnappschuss auf. Programm 0 ist der erste Schnappschuss, Programm 1
der zweite und so weiter – Pulte, die ab 1 zählen, zeigen damit dieselbe Nummer wie die Liste.
Die MIDI-Eingänge werden unter **Audio…** freigegeben.

**OSC:** Der Port steht neben dem MIDI-Kanal (Voreinstellung 9000, Eingabe mit Enter
übernehmen). Zahlen in der Adresse zählen ab 1, wie die Anzeige.

| Adresse | Argument | Wirkung |
|---|---|---|
| `/lzdf/snapshot/3` | – oder ≠ 0 | Schnappschuss 3 aufrufen (Argument 0 = Taste losgelassen, passiert nichts) |
| `/lzdf/snapshot` | Nummer | Schnappschuss nach Nummer aufrufen |
| `/lzdf/panic` | – | alle Filter aller Kanäle zurücksetzen |
| `/lzdf/channel/2/mute` | 0 oder 1 | Kanal 2 stumm |
| `/lzdf/channel/2/gain` | dB | Ausgangspegel von Kanal 2 |
| `/lzdf/channel/2/slot/1/bypass` | 0 oder 1 | Glied 1 überbrücken |
| `/lzdf/channel/2/slot/1/param/4` | 0…1 | Parameter 4 des Glieds, normiert |
| `/lzdf/channel/2/slot/1/reset` | – | Glied zurücksetzen |
| `/lzdf/channel/2/defeedback/reset` | – | Kurzform für Glied 1 |
| `/lzdf/channel/2/defeedback/fixAll` | – | aktuelle Filter als feste übernehmen |

Die Parameter von LZ Defeedback in dieser Reihenfolge: 1 Empfindlichkeit, 2 Max. Tiefe,
3 Breite, 4 Filter, 5 Modus (0 Live, 1 Einmessen), 6 Halten, 7 Rückkehr.

In der Fußzeile der Schnappschussliste steht, ob der OSC-Port offen ist, und welche Nachricht
zuletzt kam – damit lässt sich die Verbindung vom Pult aus prüfen.

## Rack-Datei

**Sichern…** schreibt alles in eine `.lzrack`-Datei: Kanäle mit Namen und Verdrahtung, die Ketten
mit allen Werten, bei Plugins zusätzlich deren eigenen Zustand, alle Schnappschüsse sowie
Überblendzeit, MIDI-Kanal und OSC-Port. Die Datei ist Text (Tabulator getrennt, Zahlen immer mit
Punkt), also versionierbar und von Hand lesbar.

Beim Start kommt die zuletzt benutzte Datei automatisch zurück. Fehlt ein Plugin auf dem
Rechner, bleibt sein Platz in der Kette erhalten und reicht das Signal durch; Bezeichnung,
Zustand und die Schnappschusswerte dieses Glieds gehen nicht verloren. Ein Hinweis beim Laden
sagt, wie viele Glieder fehlen.

## Latenz

LZ Defeedback selbst fügt nichts hinzu. Angezeigt wird die Summe aus Wandler- und Pufferlatenz
des Geräts und der gemeldeten Latenz der eingehängten Plugins – ein Plugin mit Linearphasen-EQ
oder Look-ahead-Kompressor hebt sie also deutlich an. Überbrückte Glieder zählen nicht mit.

## Noch offen

- Praxistest an Interface, Mikrofon und PA (Pegel, Treiberstabilität, Umschalten im Betrieb)
- Stereo-Züge sind vorbereitet (zwei Kanäle je Zug), die Oberfläche legt bisher nur Mono an
- Glieder lassen sich noch nicht per Maus umsortieren (die Reihenfolge entsteht beim Einhängen)
- Latenzausgleich zwischen Zügen mit unterschiedlich langen Ketten
