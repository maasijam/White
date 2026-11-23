# Morphagene-style Tape & Microsound Effect for DaisyWhite

A Reel / Splice / Gene engine modelled after the Make Noise / Soundhack Morphagene,
running on the DaisyWhite Eurorack module (Daisy Seed).

| File | Purpose |
|------|---------|
| `morphagene_engine.h` | Hardware-independent DSP engine (reel, splices, genes, recording, clock logic) |
| `main.cpp` | DaisyWhite glue: control mapping, gates, buttons, LEDs, CV outputs |
| `test_engine.cpp` | PC unit test for the engine (`g++ -std=c++17 -O2 test_engine.cpp -o test && ./test`) |
| `Makefile` | libDaisy build file (adjust `LIBDAISY_DIR`) |

> **Status:** The engine is tested on a PC. `main.cpp` is only syntax-checked against `daisy_white.h`
> and has **not** been run on hardware. The mapping below is an assumption about the panel; all
> assignments live at the top of `main.cpp` (`enum Knob`, `enum CvIn`, `kBtn*`, ...).

---

## 1. Audio I/O

| Element | Function |
|---------|----------|
| Audio In L | Stereo input. Also feeds R when R is silent (mono normalling is detected from the signal, not from the jack). |
| Audio In R | Right input. |
| Audio Out L / R | Stereo output: mix of live input and reel playback, set by **S.O.S.** |

Input gain has four steps (cycle with **REC + SHIFT**): −3 dB, 0 dB (default), +6 dB, +12 dB.

---

## 2. Knobs

Knobs 0–5 are the main controls, knobs 6–11 are attenuverters for the matching CV input
(centre = CV off, left = inverted, right = positive).
Final value = `main knob + attenuverter × CV`, clamped.

| Knob index | Name | Function |
|:----------:|------|----------|
| 0 | **S.O.S.** | Mix of live input (CCW) and recorded loop (CW). Also sets what gets recorded: the audible mix. |
| 1 | **Gene-Size** | CCW = whole splice loops. Turning up shrinks the playback window (gene) exponentially down to ~0.7 ms. Gene length is a *time*, independent of Vari-Speed. |
| 2 | **Vari-Speed** | Bipolar speed/direction. Centre = stop, ±50 % travel = original speed, full CW = +1 octave, reverse to the left. Slows down to about −26 semitones before stopping. Affects playback only, never recording. |
| 3 | **Morph** | Low: gaps between genes. About 1/1: seamless loop. Higher: 2, 3, 4 overlapping genes, then panning (≈ 60 %) and random pitch-up (> 75 %, ratios ×2/×3/×4). |
| 4 | **Slide** | Start point of the gene inside the splice (scrubbing, non-linear traversal). Applied at the start of each gene. |
| 5 | **Organize** | Selects the splice (evenly distributed over the travel). Takes effect at the end of the current gene/splice. In Reel mode it selects the reel. |
| 6 | S.O.S. attenuverter | Scales/inverts CV 5 |
| 7 | Gene-Size attenuverter | Scales/inverts CV 2 |
| 8 | Vari-Speed attenuverter | Scales/inverts CV 0 |
| 9 | Morph attenuverter | Scales/inverts CV 3 |
| 10 | Slide attenuverter | Scales/inverts CV 1 |
| 11 | Organize attenuverter | Scales/inverts CV 4 |

---

## 3. CV Inputs (bipolar ADC, ±5 V = ±1.0)

| CV index | Function | Full-scale used for scaling |
|:--------:|----------|-----------------------------|
| 0 | Vari-Speed CV | ±4 V |
| 1 | Slide CV | 8 V |
| 2 | Gene-Size CV | 8 V |
| 3 | Morph CV | 5 V |
| 4 | Organize CV | 5 V |
| 5 | S.O.S. CV | 8 V |
| 6 | **REC gate** (threshold 2.5 V / 1.5 V) – toggles recording like a REC press | – |
| 7 | **SHIFT gate** (threshold 2.5 V / 1.5 V) – next splice; ignored while the SHIFT button is held | – |

There is no free input for a Splice gate. Set `C_SPLICE_GATE` in `main.cpp` to a CV index
(e.g. replace the S.O.S. CV) to place a splice marker from a gate.
Calibrate `kCvVoltsFullScale` and `kCvSign` if your input range or polarity differs.

---

## 4. Gate / Trigger Inputs

| Input | Function |
|-------|----------|
| **Gate In 1 – CLK** | Clock. Synchronises REC start/stop (button and gate wait for the next clock). With Gene-Size < full splice: **Gene Shift** (steps through genes in order) when Morph ≤ 2/1, **Time Stretch** when Morph > 2/1 (selectable with Toggle 0). Needs a clock at least every 3.5 s; time compression saturates at ≈ 18 Hz. |
| **Gate In 2 – PLAY** | Classic: gate HIGH loops, LOW stops at the end of the gene/splice, rising edge retriggers. **Normalled HIGH until the first edge is seen.** Behaviour changes with Toggle 1. Slide sets the restart point. |
| CV 6 – REC gate | see CV table |
| CV 7 – SHIFT gate | see CV table |

---

## 5. Gate / CV Outputs

| Output | Function |
|--------|----------|
| **Gate Out 1 – EOSG** | ~8 ms pulse at the end of every gene/splice. Fires more often with smaller Gene-Size and higher Morph. |
| **Gate Out 2** | HIGH while recording (extra, not on the original). |
| **CV Out 1** | Envelope follower of the output (0–5 V DAC range, not 0–8 V). |
| **CV Out 2** | Gene ramp (phase of the newest gene, 0–5 V). `g_opt.cvop = 1` swaps the two outputs. |

---

## 6. Buttons

| Button | Single press (acts on release) | Combos |
|--------|--------------------------------|--------|
| **S1 – REC** | Record into the current splice (Time Lag Accumulation / overdub). Starts at the playhead and keeps looping until pressed again. With an empty reel: records the first splice. **Pressing while recording stops immediately.** | `REC` then `SPLICE`: record into a **new splice** at the end of the reel.  `SPLICE` held, press `REC`: enter/exit **Reel mode**.  `SHIFT` held, press `REC`: **delete splice audio**.  `SHIFT` held, hold `REC` 3 s: **clear reel**.  `REC` held, press `SHIFT`: cycle **input gain**. |
| **S2 – SPLICE** | Drop a splice marker at the playhead (while recording: at the record position). | `SHIFT` held, press `SPLICE`: delete the next marker (merge with next splice).  `SHIFT` held, hold `SPLICE` 3 s: delete **all** markers. |
| **S3 – SHIFT** | Select next splice (wraps). Organize has priority when moved. | Modifier for the combos above. |
| S4 – S8 | Unused | – |

In Reel mode, `SHIFT + REC` deletes (clears) the selected reel.
Limits: 300 splices per reel, ~2.9 min total (`MG_TOTAL_SECONDS`).
Deleting splice audio moves up to 66 MB of data and runs in the main loop; output is muted for a moment and the SHIFT LED flashes ("busy").

---

## 7. Toggle Switches

| Switch | Position | Function |
|--------|----------|----------|
| **Toggle 0** (S0A / S0B) | Middle | Clock mode: hybrid (Gene Shift ↔ Time Stretch by Morph) |
| | A | Gene Shift only |
| | B | Time Stretch only |
| **Toggle 1** (S1A / S1B) | Middle | Play: classic (check gate at end of gene/splice) |
| | A | Momentary (plays only while gate is HIGH) |
| | B | Trigger loop (rising edge jumps to start, never stops) |

---

## 8. LEDs

| LED | Meaning |
|-----|---------|
| **RGB 1 – Reel** | Colour = current reel; flashes in Reel mode |
| **RGB 2 – Splice** | Colour = current splice (cycles through 8 colours); blinks fast while a new splice is pending; flashes white on erase |
| **RGB 3 – Vari-Speed** | Red = stopped, green = 1:1, light blue = +1 octave, peach = −1 octave, purple = reverse, grey = other |
| **RGB 4 – Morph** | Amber = integer overlap (1/1, 2/1, 3/1), red = gaps or fractional overlap, blue = Time Stretch active |
| **Green 1 – REC** | On while recording, blinks while waiting for a clock |
| **Green 2 – SPLICE** | Flashes with every EOSG |
| **Green 3 – SHIFT** | Blinks while the engine is busy; do not rely on the module until it stops |
| **Green 4 – CLK / gain** | Flashes on each clock; otherwise brightness shows the input gain step (dim → bright = −3 / 0 / +6 / +12 dB) |
| **Direct LEDs 1–6** | Playhead bar graph across the current splice |

---

## 9. Options (replacement for the Morphagene `options.txt`)

Set in `g_opt` (`mg::Options`) in `main.cpp`. `ckop` and `pmod` are overridden by the toggles.

| Option | 0 (default) | 1 / 2 |
|--------|-------------|-------|
| `inop` | Record the S.O.S. mix | 1: record input only |
| `omod` | Organize/Shift at end of gene | 1: immediately |
| `gnsm` | Classic gene window | 1: smooth, longer window |
| `rsop` | REC = same splice, REC+SPLICE = new | 1: swapped |
| `pmod` | Classic play gate | 1: momentary, 2: trigger loop |
| `ckop` | Hybrid | 1: gene shift, 2: time stretch |
| `cvop` | CV Out 1 = envelope | 1: gene ramp |
| `mcr[3]` | 2.0 / 3.0 / 4.0 | Morph chord ratios; negative = reverse gene |

---

## 10. Known limitations

- No SD card: the reel lives in SDRAM and is lost at power-off. `MG_NUM_REELS` splits the memory into several RAM reels so Reel mode becomes usable (shorter reels).
- Not implemented: `vsop` (1 V/Oct Vari-Speed), `pmin` (phase modulation via R input), legacy auto-leveling.
- Play-gate patching cannot be detected electrically, hence the "HIGH until first edge" heuristic.

## 11. Build

```
make -C ../../libDaisy
make            # in this directory
make program-dfu
```

Put `daisy_white.cpp/.h`, `main.cpp`, `morphagene_engine.h` and the `Makefile` in the same folder.