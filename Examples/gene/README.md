# Morphagene-style Tape & Microsound Effect for DaisyWhite

A Reel / Splice / Gene engine modelled after the Make Noise / Soundhack Morphagene,
running on the DaisyWhite Eurorack module (Daisy Seed).

| File | Purpose |
|------|---------|
| `morphagene_engine.h` | Hardware-independent DSP engine (reel, splices, genes, recording, clock logic) |
| `options_parser.h` | `options.txt` parser (Morphagene-compatible format) and default file text |
| `wav_reel.h` | Reel files: 32-bit float WAV reader/writer, splice markers as cue points |
| `main.cpp` | DaisyWhite glue: control mapping, gates, buttons, LEDs, CV outputs, microSD (options, reels) |
| `test_engine.cpp`, `test_wav.cpp` | PC tests for engine and WAV reel files (`g++ -std=c++17 -O2 test_wav.cpp -o t && ./t`) |
| `test_glue.cpp` | PC test of the SD logic with a FatFS stand-in (needs the stubs, see section 12) |
| `Makefile` | libDaisy build file (adjust `LIBDAISY_DIR`) |

> **Status:** Engine, WAV files and the SD logic (with a FatFS stand-in) are tested on a PC. The hardware layer
> in `main.cpp` (SDMMC driver, real FatFS, LEDs, timing) is only syntax-checked and has **not** been run on the module. The mapping below is an assumption about the panel; all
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
| 3 | **Morph** | Low: gaps between genes. About 1/1: seamless loop. Higher: 2, 3, 4 overlapping genes, then panning (≈ 60 %) and, beyond ≈ 75 %, detuning of genes 2–4 by the ratios `mcr1`–`mcr3` (see section 9a). |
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
| **CV Out 2** | Gene ramp (phase of the newest gene, 0–5 V). `cvop 1` in `options.txt` swaps the two outputs. |

---

## 6. Buttons

| Button | Single press (acts on release) | Combos |
|--------|--------------------------------|--------|
| **S1 – REC** | Record into the current splice (Time Lag Accumulation / overdub). Starts at the playhead and keeps looping until pressed again. With an empty reel: records the first splice. **Pressing while recording stops immediately.** | `REC` then `SPLICE`: record into a **new splice** at the end of the reel.  `SPLICE` held, press `REC`: enter/exit **Reel mode**.  `SHIFT` held, press `REC`: **delete splice audio**.  `SHIFT` held, hold `REC` 3 s: **clear reel**.  `REC` held, press `SHIFT`: cycle **input gain**. |
| **S2 – SPLICE** | Drop a splice marker at the playhead (while recording: at the record position). | `SHIFT` held, press `SPLICE`: delete the next marker (merge with next splice).  `SHIFT` held, hold `SPLICE` 3 s: delete **all** markers. |
| **S3 – SHIFT** | Select next splice (wraps). Organize has priority when moved. | Modifier for the combos above. |
| S4 – S8 | Unused | – |

In Reel mode, `SHIFT + REC` deletes the highlighted reel from the card (see section 8b).
If the card is not mounted (no card at power-up), a single `SHIFT` press mounts it.
Limits: 300 splices per reel, ~2.9 min total (`MG_TOTAL_SECONDS`).
Deleting splice audio moves up to 66 MB of data and runs in the main loop; output is muted for a moment and the SHIFT LED flashes ("busy").
While the card is busy (SHIFT LED blinking) recording, deleting audio, clearing the reel and entering Reel mode are ignored.

---

## 7. Toggle Switches

| Switch | Position | Function |
|--------|----------|----------|
| **Toggle 0** (S0A / S0B) | Middle | Clock mode from `options.txt` (`ckop`, default: hybrid, Gene Shift ↔ Time Stretch by Morph) |
| | A | Gene Shift only |
| | B | Time Stretch only |
| **Toggle 1** (S1A / S1B) | Middle | Play mode from `options.txt` (`pmod`, default: classic, check gate at end of gene/splice) |
| | A | Momentary (plays only while gate is HIGH) |
| | B | Trigger loop (rising edge jumps to start, never stops) |

---

## 8. LEDs

| LED | Meaning |
|-----|---------|
| **RGB 1 – Reel** | Colour = current reel (slot 1…32, 8 colours repeating). In Reel mode it flashes and shows the highlighted reel; the "new reel" entry pulses pink/white |
| **RGB 2 – Splice** | Colour = current splice (cycles through 8 colours); blinks fast while a new splice is pending; flashes white on erase |
| **RGB 3 – Vari-Speed** | Red = stopped, green = 1:1, light blue = +1 octave, peach = −1 octave, purple = reverse, grey = other |
| **RGB 4 – Morph** | Amber = integer overlap (1/1, 2/1, 3/1), red = gaps or fractional overlap, blue = Time Stretch active |
| **Green 1 – REC** | On while recording, blinks while waiting for a clock |
| **Green 2 – SPLICE** | Flashes with every EOSG |
| **Green 3 – SHIFT** | Dimly lit = microSD mounted (almost off = no card). **Blinks while the card is busy** (saving/loading) or a delete runs |
| **Green 4 – CLK / gain** | Flashes on each clock; otherwise brightness shows the input gain step (dim → bright = −3 / 0 / +6 / +12 dB) |
| **Direct LEDs 1–6** | Playhead bar graph across the current splice |

---

## 8b. Reels on the microSD card

Reels are stored in the card root as **`mg1.wav` … `mg9.wav`, `mga.wav` … `mgw.wav`** (up to 32 reels), exactly like
the Morphagene: 32-bit float, 48 kHz, stereo. Splice markers are standard WAV cue points, so the files can be edited
in Audacity, Reaper & co., and reels from a real Morphagene card can be used. Other formats (mono, 16/24/32-bit PCM) are
read too and converted; they are written back as 32-bit float stereo. Reels longer than the buffer (2.9 min) are truncated.

| What | Behaviour |
|------|-----------|
| **Power-up** | Card is mounted, `options.txt` read, the last used reel (stored in `mgstate.txt` together with the input gain) is loaded. A full reel takes several seconds; the module is silent while it loads. Without a card the module works as before with a reel in RAM. |
| **Saving** | Automatic, 1.5 s after the last change and never while recording. Only what changed is written: new audio is appended, a punch-in/TLA rewrites only that splice, marker changes only touch the end of the file. Deleting audio or clearing the reel rewrites the whole file. |
| **While saving** | SHIFT LED blinks. Do not remove the card. Recording, deleting audio, clearing and Reel mode are ignored until it stops; playback and all controls keep working. |
| **Reel mode** | Hold `SPLICE`, press `REC`. ORGANIZE (knob + CV) highlights a reel, the last entry is **new reel**. Exit with the same combination: the highlighted reel is loaded (the current one is saved first) or a new empty one is started (it gets the first free slot and is written when you record). `SHIFT + REC` deletes the highlighted reel's file. There is no audio preview. |
| **No card at power-up** | You can record anyway. Insert the card and press `SHIFT`: the card is mounted and the current reel is **copied** into the first free slot. |
| **Card errors** | If a write fails, the module marks the card as lost (SHIFT LED nearly off), keeps the changes in RAM and retries after you press `SHIFT` (the reel is then copied into a free slot, existing files are never overwritten with it). |
| **Power loss while saving** | A reel file that was being written can be damaged (like on the original). |

---

## 9. Options (`options.txt` on the microSD card)

The card must be **FAT32**. At power-up the firmware mounts it and reads `options.txt` from the
root directory. If the file does not exist, a commented default file is created.
The file is read **once at power-up**: edit it on a computer, insert the card, power-cycle the module.

Format (identical to the Morphagene, one option per line: name, value, optional `//` comment):

```
omod 1 //Organize option: 0 organize at end of gene, 1 organize immediately
```

Only change the number. A `options.txt` from a real Morphagene can be used as is
(the header line and unknown options are ignored). Invalid or out-of-range values are ignored
and the default (0) stays active. Only the first 8 KB of the file are read.

| Option | 0 (default) | Other values |
|--------|-------------|--------------|
| `inop` | Record the S.O.S. mix | 1: record input only |
| `omod` | Organize/Shift at end of gene | 1: immediately |
| `gnsm` | Classic gene window | 1: smooth, longer window |
| `rsop` | REC = same splice, REC+SPLICE = new | 1: swapped |
| `pmod` | Classic play gate | 1: momentary, 2: trigger loop (Toggle 1 overrides when not in the middle) |
| `ckop` | Hybrid | 1: gene shift, 2: time stretch (Toggle 0 overrides when not in the middle) |
| `cvop` | CV Out 1 = envelope, CV Out 2 = ramp | 1: swapped |
| `mcrm` | 0: fixed – 2nd/3rd/4th gene = `mcr1`/`mcr2`/`mcr3` | 1: random – every gene picks one of `mcr1`…`mcr3` (section 9a) |
| `mcr1` `mcr2` `mcr3` | 2.0 / 3.0 / 4.0 | Morph chord ratios of genes 2–4, −16 … 16 (negative = reverse, min. magnitude 0.0625), see section 9a |
| `vsop`, `pmin` | – | Accepted but **not implemented** (ignored) |

If `options.txt` is missing, empty or unreadable (no valid option found), it is replaced by the commented default file.
If no card is inserted, or mounting fails, all options stay at their defaults
(`g_opt` in `main.cpp`).

---

### 9a. Morph chord ratios (`mcr1`, `mcr2`, `mcr3`)

With Morph at its highest settings the genes are stacked four deep (the 4th gene appears beyond about 2:30).
`mcrm` selects how the ratios are assigned. **`mcrm 0` (default):** each of the four overlapping genes gets its own
playback-speed ratio:

| Gene in the stack | Ratio |
|-------------------|-------|
| 1st | always 1.0 (unison) |
| 2nd | `mcr1` |
| 3rd | `mcr2` |
| 4th | `mcr3` |

**`mcrm 1` (random):** there is no fixed assignment. Every new gene picks one of `mcr1`, `mcr2`, `mcr3` at random, so the
stack changes constantly and, at the end of the Morph travel, no gene stays at unison (below that, genes are detuned with
a probability that rises from 0 at ≈ 75 % to 100 %, the rest play at unison). This gives a more shimmering, unpredictable
texture than the fixed chord.

- A ratio multiplies the playback speed of that gene, i.e. it detunes it by `12 · log2(ratio)` semitones:
  2.0 = +1 octave, 3.0 = +1 octave and a fifth, 4.0 = +2 octaves (defaults), 1.0 = no detuning, 0.5 = −1 octave.
- Range 0.0625 (−4 octaves) to 16.0 (+4 octaves). A **negative** value plays that gene in reverse (−2.0 = reverse and +1 octave).
  Values outside the range are ignored and the previous value is kept.
- It only takes effect at the highest Morph settings: the detuning fades in from about 75 % of the Morph travel
  (a gene is detuned with a probability that rises to 100 % at the end of the travel), below that all genes play at
  unison. In fixed mode the 1st gene of the stack is never detuned.
- The ratio is relative to the current Vari-Speed, so pitch and playback speed of those genes change together.
- Because it is part of the audible output, it is also recorded: with Time Lag Accumulation the detuning accumulates.

Useful values (semitones up): 1 = 1.05946, 2 = 1.12246, 3 = 1.18921 (minor third), 4 = 1.25992 (major third),
5 = 1.33484 (fourth), 6 = 1.41421, 7 = 1.49831 (fifth), 8 = 1.58740, 9 = 1.68179, 10 = 1.78180, 11 = 1.88775,
12 = 2.0 (octave). Octave down = 0.5, fifth down = 0.66742.

| Chord | mcr1 | mcr2 | mcr3 |
|-------|------|------|------|
| Major triad + octave | 1.25992 | 1.49831 | 2.00000 |
| Minor triad + octave | 1.18921 | 1.49831 | 2.00000 |
| Fifths stack | 1.49831 | 2.00000 | 2.99661 |
| Octaves (up and down) | 2.00000 | 0.50000 | 4.00000 |
| Chorus (+10, −10, +20 cents) | 1.00579 | 0.99425 | 1.01162 |

---

## 10. Known limitations

- Reels: no audio preview in Reel mode; `options.txt` is read at mount time only (power-up or SHIFT).
- Not implemented: `vsop` (1 V/Oct Vari-Speed), `pmin` (phase modulation via R input), legacy auto-leveling / "rolling listen".
- Play-gate patching cannot be detected electrically, hence the "HIGH until first edge" heuristic.
- A reel file is rewritten completely after deleting audio or clearing the reel; with a full 2.9 min reel this takes several seconds.
- The reel in RAM is limited to `MG_TOTAL_SECONDS` (174 s).

---

## 11. Build

```
make -C ../../libDaisy
make            # in this directory
make program-dfu
```

Put `daisy_white.cpp/.h`, `main.cpp`, `morphagene_engine.h`, `options_parser.h`, `wav_reel.h` and the `Makefile` in the same folder.
The `Makefile` sets `USE_FATFS = 1`, which is required for the SD card. The SD pins are the Daisy Seed defaults (SDMMC1: D1–D6, i.e. PC8–PC12 and PD2).

---

## 12. Tests on a PC

```
g++ -std=c++17 -O2 test_engine.cpp -o test_engine && ./test_engine   # DSP / buttons / clock logic
g++ -std=c++17 -O2 test_wav.cpp    -o test_wav    && ./test_wav      # WAV files, partial updates, round trip
```

`test_glue.cpp` runs the SD logic of `main.cpp` (mount, save, load, reel mode, delete, card loss) on the PC.
It needs host stand-ins for `daisy_seed.h` and `fatfs.h` (a few lines each, FatFS functions mapped to `stdio`
files in `/tmp/sdroot`); it is mainly a development aid.

---

## 13. Troubleshooting: card is not recognised

`SdmmcHandler::Init()` only stores the settings. The card itself is initialised by `f_mount()`, so that is where
problems show up. Set `#define MG_DEBUG_SD 1` in `main.cpp`: while no card is mounted, the six direct LEDs show an error
code in binary (LED 1 = bit 0, LED 6 = bit 5):

| Code | LEDs lit | Meaning |
|-----:|----------|---------|
| 1 | 1 | SDMMC handler init failed |
| 2 | 2 | FatFS could not be linked |
| 17 | 1, 5 | `FR_DISK_ERR` – read/write error during mount |
| 19 | 1, 2, 5 | `FR_NOT_READY` – card does not answer: wiring, power, card, or bus settings |
| 29 | 1, 3, 4, 5 | `FR_NO_FILESYSTEM` – card is not FAT32 (exFAT/NTFS/no partition) |
| 32 + n | 6 plus bits of n | A later read/write failed with FatFS error n, e.g. 39 = card full, 33 = disk error, 63 = unknown. The card is then marked as lost; press `SHIFT` to mount again |

Things to try, in this order: format the card as **FAT32** (≤ 32 GB recommended); set `kSdFast = false`; set
`kSd4Bit = false` (only DAT0 wired); check the slot wiring on the Daisy Seed SDMMC pins D1–D6
(D1 = DAT3, D2 = DAT2, D3 = DAT1, D4 = DAT0, D5 = CMD, D6 = CLK) and the 3.3 V supply.
After inserting a card later, press `SHIFT` to mount it.

### Error 17 (`FR_DISK_ERR`) with `APP_TYPE = BOOT_SRAM`

This is a memory problem, not a card problem: the card initialises, but the first data transfer fails.
libDaisy's `STM32H750IB_sram.lds` places `.bss` and `.data` into **DTCM RAM**, and the SDMMC DMA cannot access DTCM.
All buffers that the SD driver uses (FatFS window, file buffers, my transfer buffer) are in `.bss`, so every
read fails. (`BOOT_NONE` and `BOOT_QSPI` place them in AXI SRAM, where it works.)

**Fix 1 (recommended): `APP_TYPE = BOOT_QSPI`** in the `Makefile` (already the default there), rebuild, and
`make program-dfu`. The same bootloader is used; the code simply runs from the QSPI flash.

**Fix 2: stay with `BOOT_SRAM`.** Copy `libDaisy/core/STM32H750IB_sram.lds` into the project folder and add this
section right after the `.bss` section (top level, same indentation as the others):

```
	.axi_dma_bss (NOLOAD) :
	{
		. = ALIGN(32);
		*(.axi_dma_bss)
		*(.axi_dma_bss*)
		. = ALIGN(32);
	} > SRAM
```

Then enable the two commented lines in the `Makefile` (they must stay above the `include` line) (`LDSCRIPT = ./STM32H750IB_sram.lds` and
`C_DEFS += -DMG_AXI_SECTION`). `main.cpp` then places the SD buffers in that section.

### REC LED blinks / reel is not saved

The REC LED (Green 1) blinks while a REC request is *waiting for the next clock pulse*. This only applies when a
clock has been seen on Gate In 1 within the last 3.5 s. If the LED blinks without a patched clock, the CLK input is
picking up noise or sits at a level that counts as a pulse (Green 4 flashes on every clock pulse it sees: if it
flashes by itself, that is the cause). While a request is waiting, no automatic save starts. The firmware now
carries out a waiting request when the clock disappears for more than 3.5 s, and ignores all gate inputs and buttons
for the first 0.2 s after power-up while the inputs settle.

### `options.txt` looks like binary garbage

Versions before this fix wrote the default text from a string literal in flash, which the SD card DMA cannot read
correctly (BOOT_QSPI). The text is now copied into an AXI SRAM buffer first. A garbled file is detected at the next
power-up (no valid option found) and replaced by the default file; you can also simply delete it.

### Silence at the end of a recording / loop

The recording itself ends right at the stop press (only a 4 ms fade-out). A short dip at the loop point used to
occur when Morph is at 1/1 because the end of one gene faded out before the next one faded in; the genes now overlap
by one fade so the loop is seamless. Longer silence comes from the **Morph** control: below the 1/1 position (about
9 o'clock, amber LED) the genes are separated by gaps of up to the length of the splice, and an attenuverter that is not
centred, or a CV on the Morph input, shifts the position. RGB 4 shows red in the gap zone.