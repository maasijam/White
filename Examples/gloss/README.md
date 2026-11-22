# GenLoss für DaisyWhite

Tape-/VHS-Degradationseffekt für das DaisyWhite-Eurorackmodul, nachempfunden dem Funktionsumfang des
Chase Bliss *Generation Loss MKII* (siehe dessen Manual).

Dateien:

| Datei | Inhalt |
|---|---|
| `gen_loss_dsp.h` | Komplette DSP-Engine (ohne libDaisy-Abhängigkeit) |
| `main.cpp` | Hardware-Anbindung, Bedienlogik, Presets, Audio-Callback |
| `Makefile` | Beispiel-Makefile (libDaisy-Pfad ggf. anpassen) |

> **Annahmen, die du beim ersten Start prüfen solltest:** Schalterpolarität (`GL_SWITCH_ACTIVE_STATE`),
> Zuordnung der grünen LEDs zu den Tastern (`kGreenOfBtn`), Reihenfolge der Potis/CVs
> (`kKnobMap`, `kCvMap`) und dass S0A/S0B bzw. S1A/S1B zwei 3-Stufen-Toggles sind.
> Alles steht im Block `USER CONFIG` oben in `main.cpp`.

---

## 1. Potentiometer (Knobs)

Alle Werte laufen von 0 (links) bis 1 (rechts). Im **Classic Mode** übernehmen die Regler 4–6 andere Aufgaben (Spalte „Classic“).

| # | Name | Funktion (MKII-Modus) | Classic Mode | Verhalten / Bereich |
|---|---|---|---|---|
| 0 | **WOW** | Tiefe der langsamen, zufälligen Tonhöhenschwankung | wie MKII | Kurve `x^1.6`; bei ca. 10 Uhr ±10–20 Cent, Maximum ca. ±100 Cent |
| 1 | **FLUTTER** | Intensität der schnellen, zuckenden Modulation (Tonhöhe **und** Amplitude) | nur Tonhöhe, keine Amplitudenmodulation | Maximum ca. ±20 Cent / bis 35 % Amplitude |
| 2 | **VOLUME** | Ausgangspegel des Wet-Signals | wie MKII | Mitte = Unity, Rechtsanschlag = +6 dB, Linksanschlag = stumm |
| 3 | **MODEL** | Wählt 1 von 13 EQ-Profilen (Tabelle in Abschnitt 8) | **LP**: resonanter Tiefpass | MODEL: 13 Stufen, ganz links = OFF. LP: 80 Hz … 20 kHz |
| 4 | **SATURATE** | Magnetische Hysterese-Sättigung (Jiles-Atherton) | **GEN**: Sample-Rate-Reduktion | SATURATE: unten dezent, oben „gnarly“. GEN: rechts = voll, links ≈ 500 Hz mit Aliasing |
| 5 | **FAILURE** | Drops, Snags, Crinkles und Pops; erzeugt mit SPREAD das Stereobild | **HP**: resonanter Hochpass | HP: 20 Hz … 8 kHz |
| 6 | **DRY** | Lautstärke des Dry-Signals | wie MKII | Quadratische Kurve: Mitte ≈ −12 dB („Small“), rechts = Unity |
| 7 | **HISS** | Pegel des Bandrauschens | wie MKII | Links = aus |
| 8 | **MECH** | Mechanisches Geräusch (Pedal: „Mechanical Noise Level“) | wie MKII | Mitte = aus, rechts = Netzbrummen (50 Hz + Obertöne), links = VCR-Geräusch |
| 9 | **CRINKLE** | Lautstärke des hörbaren Knisterns/Plops von FAILURE (Pedal: „Crinkle/Pop Level“) | wie MKII | Wirkt nur, wenn FAILURE > 0 |
| 10 | **AUX ONSET** | Einsatzzeit der AUX-Effekte | wie MKII | Links ≈ 10 ms (sofort), rechts ≈ 4 s (kriechend) |
| 11 | **RAMP SPEED** | Geschwindigkeit des Ramping | wie MKII | Bounce: 0,05 … 8 Hz. Ramp: Dauer 20 s (links) … 0,2 s (rechts) |

## 2. CV-Eingänge

CV wird **bipolar zum Poti addiert** und auf 0…1 begrenzt. Bei aktivem Preset wird die CV ebenfalls auf die Preset-Werte addiert.

| CV-Eingang | Ziel |
|---|---|
| CV 0 | WOW |
| CV 1 | FLUTTER |
| CV 2 | MODEL / LP |
| CV 3 | SATURATE / GEN |
| CV 4 | FAILURE / HP |
| CV 5 | VOLUME |
| CV 6 | DRY |
| CV 7 | HISS |

## 3. Gate-/CV-Ein- und -Ausgänge

| Anschluss | Funktion |
|---|---|
| **Gate In 1** | AUX (Pegel): solange das Gate high ist, ist der AUX-Effekt aktiv (momentary) |
| **Gate In 2** | BYPASS umschalten (bei steigender Flanke, wie Taster S1) |
| **Gate Out 1** | DROP-Gate: high während eines Drops (Aussetzer) |
| **Gate Out 2** | SNAG-Gate: high während eines Snags (Tonhöhenspike) |
| **CV Out 1** | WOW-Modulationssignal (bipolar, Mitte des DAC-Bereichs = 0) |
| **CV Out 2** | Ramp-/Bounce-Wert (0…1), 0 wenn Ramping aus ist |
| **Audio In L/R** | Stereo-Eingang; mit MISO wird L auf beide Kanäle gelegt |
| **Audio Out L/R** | Stereo-Ausgang |

## 4. Toggle-Schalter

| Schalter | Stellung | Funktion |
|---|---|---|
| **Toggle 0** (S0A/S0B) | oben | AUX-Typ **STOP** (Tape-Stop) |
| | Mitte | AUX-Typ **FILTER** (umgeht das Tape-Modell bzw. im Classic Mode LP/HP) |
| | unten | AUX-Typ **FAIL** (FAILURE auf Maximum; im Classic Mode mit Drop Byp + Snag Byp = **FREEZE**) |
| **Toggle 1** (S1A/S1B) | oben | **Preset LEFT** |
| | Mitte | **LIVE** (aktuelle Reglerstellungen) |
| | unten | **Preset RIGHT** |

Ein Preset speichert die 12 Potis und den AUX-Typ. Solange ein gespeichertes Preset aktiv ist, werden die Potis ignoriert (wie beim Pedal). Ist ein Slot leer, bleibt der Effekt im LIVE-Betrieb.

## 5. Taster S1 – S8

### Immer aktiv

| Taster | Funktion |
|---|---|
| **S1** | **BYPASS** ein/aus (klickfreier DSP-Bypass). Beim Wiedereinschalten startet das Ramping neu. |
| **S2** | **AUX**: kurz tippen = rasten (an/aus), länger als 350 ms halten = nur solange gedrückt |
| **S8** | **BANK** weiterschalten (0 → 1 → 2 → 3 → 0) |

### S3 – S7 je nach Bank („Dip-Switches“)

| Bank | Farbe RGB 3 | S3 | S4 | S5 | S6 | S7 |
|---|---|---|---|---|---|---|
| **0 – System** | blau | **CLASSIC** Mode an/aus | **MISO** (Mono In → Stereo Out) | **SPREAD** (Stereo-Verarbeitung) | **DRY TYPE** (Saturated Blend) | **INPUT GAIN**: Line (×1) → Instrument (×2) → High Gain (×4) |
| **1 – Failure / Presets** | orange | **DROP BYP** (keine Drops) | **SNAG BYP** (keine Snags) | **HUM BYP** (kein mechanisches Geräusch) | **Preset LEFT speichern** (1,5 s halten) | **Preset RIGHT speichern** (1,5 s halten) |
| **2 – Ramp-Ziele** | grün | WOW | FLUTTER | SAT / GEN | FAILURE / HP | MODEL / LP |
| **3 – Ramp-Modus** | violett | **RAMP MODE**: Off → Bounce → Ramp | **RANDOM** (Zufallswelle statt Dreieck) | **SWEEP**: Bottom ↔ Top | **Werksreset** (3 s halten) | ohne Funktion |

Erläuterungen zu den Dip-Funktionen:

| Funktion | Wirkung |
|---|---|
| CLASSIC | Schaltet auf den Classic Mode: Wow/Flutter → GEN → LP → HP (kein Saturate/Model/Failure). SPREAD erzeugt hier ein Panning, das mit WOW moduliert wird. |
| MISO | Linkes Eingangssignal wird auch auf den rechten Kanal gelegt. |
| SPREAD | MKII: linker und rechter Kanal bekommen unterschiedliche Failure-Ereignisse. Classic: Panning im Takt von WOW. |
| DRY TYPE | Aus: Dry ist das unbearbeitete Signal. An: Dry läuft durch alle Effekte außer Wow/Flutter (Saturated Blend, für Chorus-Sounds). |
| INPUT GAIN | Passt die Sättigung an den Eingangspegel an. Höhere Stufen verzerren stärker und können Aliasing erzeugen. |
| DROP BYP / SNAG BYP | Entfernt Drops (Lautstärkeaussetzer) bzw. Snags (Tonhöhenspikes) aus FAILURE. Mit beiden aktiv, SPREAD und MISO ergibt FAILURE einen zufälligen Stereo-Splitter. |
| HUM BYP | Entfernt das mechanische Geräusch (MECH), Hiss bleibt. |
| RAMP MODE | **Bounce**: Dauerbewegung der gewählten Ziele. **Ramp**: einmalige Bewegung nach dem Einschalten, danach bleibt der Wert stehen. |
| SWEEP | **Bottom**: Poti legt das Maximum fest (Bereich 0 … Poti). **Top**: Poti legt das Minimum fest (Bereich Poti … 1). |
| RANDOM | Bounce nutzt statt der Dreieckwelle einen Sample-and-Hold-Zufallswert (z. B. „Tape Hopper“ bei MODEL, „Maintenance Phase“ bei FAILURE). |

## 6. LEDs

### RGB-LEDs

| LED | Farbe / Zustand | Bedeutung |
|---|---|---|
| **RGB 1** | grün | Effekt aktiv |
| | dunkelrot | Bypass |
| **RGB 2** | hell: rot / blau / orange | AUX aktiv: STOP / FILTER / FAIL |
| | dunkel: dunkelrot / dunkelblau / dunkelorange | AUX inaktiv, zeigt den gewählten AUX-Typ |
| | cyan / türkis | FREEZE ist angewählt (Classic + FAIL + Drop Byp + Snag Byp), aktiv / inaktiv |
| **RGB 3** | blau / orange / grün / violett | Aktuelle Bank 0 / 1 / 2 / 3 |
| **RGB 4** | aus | MKII-Modus, LIVE |
| | gelb | Classic Mode |
| | cyan / violett | Preset LEFT / RIGHT aktiv |
| | rotes Blitzen | Drop |
| | gelbes Blitzen | Snag |
| **alle RGB** | weiß (0,4 s) | Preset gespeichert (0,8 s bei Werksreset) |

### Grüne LEDs (angenommene Zuordnung: LED *n* gehört zu Taster S*n*)

| LED | Anzeige |
|---|---|
| G1 (S1) | Effekt aktiv (aus = Bypass) |
| G2 (S2) | AUX durch Taster aktiv (Gate In 1 zeigt RGB 2) |
| G3 – G7 (S3 – S7) | Zustand der Dip-Funktionen der aktuellen Bank (Bank 0, S7: Helligkeit = Input Gain 1/3, 2/3, voll; Bank 1, S6/S7: gedimmt = Preset-Slot belegt; Bank 3, S3: gedimmt = Bounce, voll = Ramp) |
| G8 (S8) | schwach leuchtend (Bank-Taster) |
| G9 | Classic Mode aktiv |
| G10 | Ramp-/Bounce-Wert (Helligkeit) |

## 7. Aufgaben der AUX-Typen

| Typ | Wirkung |
|---|---|
| **STOP** | Wet-Signal läuft langsam bis zum Stillstand ab (Tape-Stop), beim Loslassen Wiederanlauf zurück zum Live-Signal. Dauer über AUX ONSET. |
| **FILTER** | Umgeht das gewählte Tape-Modell (MKII) bzw. LP/HP (Classic). |
| **FAIL** | Setzt FAILURE auf Maximum, ebenfalls mit AUX-ONSET-Zeit. Im Classic Mode mit Drop Byp + Snag Byp: **FREEZE** hält den zuletzt gespielten Klang (ca. 150 ms Loop) fest. |

## 8. Tape-Modelle (MODEL-Poti, 13 Stufen)

Die Profile sind **Annäherungen** im Charakter der beschriebenen Geräte, keine Messungen. Eigene Messdaten lassen sich in `kModelDefs` (`gen_loss_dsp.h`) eintragen.

| Stufe | Name | Typ |
|---|---|---|
| 0 | OFF | Modell umgangen |
| 1 | CPR-3300 Gen 1 | VHS (alter Videorecorder) |
| 2 | CPR-3300 Gen 2 | VHS, Kopie der Kopie (Gen 1 zweimal) |
| 3 | CPR-3300 Gen 3 | VHS, Kopie der Kopie der Kopie (Gen 1 dreimal) |
| 4 | Portamax-RT | Kassette, 4-Spur-Recorder |
| 5 | Portamax-HT | Kassette, mit halber Geschwindigkeit abgespielt |
| 6 | CAM-8 | Kassette, Camcorder mit eingebautem Mikro |
| 7 | DICTATRON-EX | Kassette, Diktiergerät mit externem Mikro |
| 8 | DICTATRON-IN | Kassette, Diktiergerät mit internem Mikro |
| 9 | FISHY 60 | Kassette, Spielzeugrecorder |
| 10 | MS-WALKER | Kassette, tragbarer Player |
| 11 | AMU-2 | Fiktives Modell: verfallenes Band, kaum funktionsfähiges Gerät |
| 12 | M-PEX | ¼"-Tonband, altes brüchiges Band |

## 9. Speicherung (QSPI-Flash)

| Was | Wann gespeichert | Hinweis |
|---|---|---|
| Preset LEFT / RIGHT (12 Potis + AUX-Typ) | Bank 1, S6 / S7 für 1,5 s halten | Speichert die **aktuellen Potistellungen**, nicht das gerade gespielte Preset |
| Dip-Zustand (Classic, MISO, Spread, Input Gain, Ramp-Einstellungen …) | gleichzeitig mit jedem Preset-Speichern | Wird beim Einschalten wiederhergestellt; Änderungen ohne Speichern gehen beim Ausschalten verloren |
| Werksreset | Bank 3, S6 für 3 s halten | Löscht Presets und Dip-Zustand |

Zum Speichern wird nur bei den genannten Gesten in den Flash geschrieben, damit sich der Flash nicht abnutzt.

## 10. Signalfluss

**MKII-Modus**

```
IN → [Freeze*] → Input Gain → SATURATE (Hysterese) → + Noise → MODEL (EQ)
   → WOW/FLUTTER (Delay + Amplitude) → FAILURE (Drops, Snags, Crinkles, Pops)
   → [AUX STOP] → VOLUME ─┐
IN → DRY (roh oder Saturated Blend) ─────────────────────┴→ Mix → Bypass-Crossfade → OUT
```

**Classic-Modus**

```
IN → [Freeze] → WOW/FLUTTER → GEN (Sample-Rate) → LP → HP → [AUX STOP] → VOLUME → Mix → OUT
```

*Freeze nur im Classic-Modus.

## 11. Bauen

| Punkt | Hinweis |
|---|---|
| libDaisy | Getestet mit **v5.3.0** (deine `daisy_white.cpp` nutzt die alte `dsy_gpio`-API, die in aktuellen libDaisy-Versionen fehlt) |
| Optimierung | `OPT = -O3` (im Makefile gesetzt) |
| Flash | Programm belegt ca. 121 von 128 KB. Bei Erweiterungen Daisy-Bootloader mit `APP_TYPE = BOOT_SRAM` nutzen. `BOOT_QSPI` ist nicht möglich, da die Presets im QSPI liegen. |
| RAM | Ringpuffer für Stop/Freeze liegen im SDRAM (ca. 1,1 MB) |
| Start | Beim Booten dauert die Initialisierung (Kalibrierung der Hysterese) einen Moment, bevor Audio startet |