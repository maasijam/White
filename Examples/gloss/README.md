# GenLoss for DaisyWhite

Tape / VHS degradation effect for the DaisyWhite Eurorack module, modelled on the feature set of the
Chase Bliss *Generation Loss MKII* (see its manual).

Files:

| File | Contents |
|---|---|
| `gen_loss_dsp.h` | Complete DSP engine (no libDaisy dependency) |
| `main.cpp` | Hardware integration, user interface logic, presets, audio callback |
| `Makefile` | Example Makefile (adjust the libDaisy path if needed) |

> **Assumptions you should verify on first boot:** switch polarity (`GL_SWITCH_ACTIVE_STATE`),
> assignment of the green LEDs to the buttons (`kGreenOfBtn`), order of the knobs/CVs
> (`kKnobMap`, `kCvMap`), and that S0A/S0B and S1A/S1B are two 3-position toggles.
> All of these are in the `USER CONFIG` block at the top of `main.cpp`.

---

## 1. Potentiometers (knobs)

All values run from 0 (fully counter-clockwise) to 1 (fully clockwise). In **Classic mode**, knobs 3–5 take on different roles (see the "Classic" column).

| # | Name | Function (MKII mode) | Classic mode | Behaviour / range |
|---|---|---|---|---|
| 0 | **WOW** | Depth of the slow, random pitch drift | same as MKII | Curve `x^1.6`; around 10 o'clock roughly ±10–20 cents, maximum about ±100 cents |
| 1 | **FLUTTER** | Intensity of the fast, twitchy modulation (pitch **and** amplitude) | pitch only, no amplitude modulation | Maximum about ±20 cents / up to 35 % amplitude |
| 2 | **VOLUME** | Output level of the wet signal | same as MKII | Noon = unity, fully clockwise = +6 dB, fully counter-clockwise = silent |
| 3 | **MODEL** | Selects 1 of 13 EQ profiles (table in section 8) | **LP**: resonant low-pass | MODEL: 13 steps, fully CCW = OFF. LP: 80 Hz … 20 kHz |
| 4 | **SATURATE** | Magnetic hysteresis saturation (Jiles-Atherton) | **GEN**: sample-rate reduction | SATURATE: subtle at the bottom, gnarly at the top. GEN: fully CW = full rate, fully CCW ≈ 500 Hz with aliasing |
| 5 | **FAILURE** | Drops, snags, crinkles and pops; creates the stereo image with SPREAD | **HP**: resonant high-pass | HP: 20 Hz … 8 kHz |
| 6 | **DRY** | Level of the dry signal | same as MKII | Squared curve: noon ≈ −12 dB ("small"), fully CW = unity |
| 7 | **HISS** | Level of the tape hiss | same as MKII | Fully CCW = off |
| 8 | **MECH** | Mechanical noise (pedal: "mechanical noise level") | same as MKII | Noon = off, CW = mains hum (50 Hz + harmonics), CCW = VCR noise |
| 9 | **CRINKLE** | Level of the audible crackle / pops produced by FAILURE (pedal: "crinkle/pop level") | same as MKII | Only has an effect when FAILURE > 0 |
| 10 | **AUX ONSET** | Onset time of the AUX effects | same as MKII | Fully CCW ≈ 10 ms (instant), fully CW ≈ 4 s (crawling) |
| 11 | **RAMP SPEED** | Speed of the ramping | same as MKII | Bounce: 0.05 … 8 Hz. Ramp: duration 20 s (CCW) … 0.2 s (CW) |

## 2. CV inputs

CV is **added bipolar to the knob** and the result is clamped to 0…1. With an active preset, the CV is added to the preset values as well.

| CV input | Destination |
|---|---|
| CV 0 | WOW |
| CV 1 | FLUTTER |
| CV 2 | MODEL / LP |
| CV 3 | SATURATE / GEN |
| CV 4 | FAILURE / HP |
| CV 5 | VOLUME |
| CV 6 | DRY |
| CV 7 | HISS |

## 3. Gate / CV inputs and outputs

| Jack | Function |
|---|---|
| **Gate In 1** | AUX (level): the AUX effect is active for as long as the gate is high (momentary) |
| **Gate In 2** | Toggles BYPASS (on rising edge, same as button S1) |
| **Gate Out 1** | DROP gate: high during a drop (dropout) |
| **Gate Out 2** | SNAG gate: high during a snag (pitch spike) |
| **CV Out 1** | WOW modulation signal (bipolar, centre of the DAC range = 0) |
| **CV Out 2** | Ramp / bounce value (0…1), 0 when ramping is off |
| **Audio In L/R** | Stereo input; with MISO, L is fed to both channels |
| **Audio Out L/R** | Stereo output |

## 4. Toggle switches

| Switch | Position | Function |
|---|---|---|
| **Toggle 0** (S0A/S0B) | up | AUX type **STOP** (tape stop) |
| | middle | AUX type **FILTER** (bypasses the tape model, or LP/HP in Classic mode) |
| | down | AUX type **FAIL** (FAILURE to maximum; in Classic mode with Drop Byp + Snag Byp = **FREEZE**) |
| **Toggle 1** (S1A/S1B) | up | **Preset LEFT** |
| | middle | **LIVE** (current knob positions) |
| | down | **Preset RIGHT** |

A preset stores the 12 knobs and the AUX type. While a stored preset is active, the knobs are ignored (as on the pedal). If a slot is empty, the effect stays in LIVE operation.

## 5. Buttons S1 – S8

### Always active

| Button | Function |
|---|---|
| **S1** | **BYPASS** on/off (click-free DSP bypass). Ramping restarts when the effect is re-engaged. |
| **S2** | **AUX**: short tap = latch (on/off); hold longer than 350 ms = active only while held |
| **S8** | Advance **BANK** (0 → 1 → 2 → 3 → 0) |

### S3 – S7 depending on bank ("dip switches")

| Bank | RGB 3 colour | S3 | S4 | S5 | S6 | S7 |
|---|---|---|---|---|---|---|
| **0 – System** | blue | **CLASSIC** mode on/off | **MISO** (mono in → stereo out) | **SPREAD** (stereo processing) | **DRY TYPE** (saturated blend) | **INPUT GAIN**: Line (×1) → Instrument (×2) → High gain (×4) |
| **1 – Failure / presets** | orange | **DROP BYP** (no drops) | **SNAG BYP** (no snags) | **HUM BYP** (no mechanical noise) | **Save preset LEFT** (hold 1.5 s) | **Save preset RIGHT** (hold 1.5 s) |
| **2 – Ramp targets** | green | WOW | FLUTTER | SAT / GEN | FAILURE / HP | MODEL / LP |
| **3 – Ramp mode** | purple | **RAMP MODE**: off → bounce → ramp | **RANDOM** (random wave instead of triangle) | **SWEEP**: bottom ↔ top | **Factory reset** (hold 3 s) | no function |

Details on the dip functions:

| Function | Effect |
|---|---|
| CLASSIC | Switches to Classic mode: wow/flutter → GEN → LP → HP (no saturate/model/failure). SPREAD produces panning modulated by WOW. |
| MISO | The left input is also fed to the right channel. |
| SPREAD | MKII: the left and right channels receive different failure events. Classic: panning in time with WOW. |
| DRY TYPE | Off: dry is the unprocessed signal. On: dry runs through all effects except wow/flutter (saturated blend, for chorus-like sounds). |
| INPUT GAIN | Matches the saturation to the input level. Higher settings distort more and can produce aliasing. |
| DROP BYP / SNAG BYP | Removes drops (volume dropouts) or snags (pitch spikes) from FAILURE. With both active, plus SPREAD and MISO, FAILURE acts as a random stereo splitter. |
| HUM BYP | Removes the mechanical noise (MECH); hiss remains. |
| RAMP MODE | **Bounce**: continuous movement of the selected targets. **Ramp**: a single movement after engaging, after which the value stays put. |
| SWEEP | **Bottom**: the knob sets the maximum (range 0 … knob). **Top**: the knob sets the minimum (range knob … 1). |
| RANDOM | Bounce uses a sample-and-hold random value instead of the triangle wave (e.g. "tape hopper" on MODEL, "maintenance phase" on FAILURE). |

## 6. LEDs

### RGB LEDs

| LED | Colour / state | Meaning |
|---|---|---|
| **RGB 1** | green | Effect active |
| | dark red | Bypassed |
| **RGB 2** | bright: red / blue / orange | AUX active: STOP / FILTER / FAIL |
| | dim: dark red / dark blue / dark orange | AUX inactive, shows the selected AUX type |
| | cyan / teal | FREEZE selected (Classic + FAIL + Drop Byp + Snag Byp), active / inactive |
| **RGB 3** | blue / orange / green / purple | Current bank 0 / 1 / 2 / 3 |
| **RGB 4** | off | MKII mode, LIVE |
| | yellow | Classic mode |
| | cyan / purple | Preset LEFT / RIGHT active |
| | red flash | Drop |
| | yellow flash | Snag |
| **all RGB** | white (0.4 s) | Preset saved (0.8 s on factory reset) |

### Green LEDs (assumed mapping: LED *n* belongs to button S*n*)

| LED | Indication |
|---|---|
| G1 (S1) | Effect active (off = bypassed) |
| G2 (S2) | AUX active via button (Gate In 1 is shown by RGB 2) |
| G3 – G7 (S3 – S7) | State of the dip functions of the current bank (bank 0, S7: brightness = input gain 1/3, 2/3, full; bank 1, S6/S7: dim = preset slot occupied; bank 3, S3: dim = bounce, full = ramp) |
| G8 (S8) | Faintly lit (bank button) |
| G9 | Classic mode active |
| G10 | Ramp / bounce value (brightness) |

## 7. AUX types

| Type | Effect |
|---|---|
| **STOP** | The wet signal slows to a halt (tape stop); on release it spins back up and returns to the live signal. Duration set by AUX ONSET. Retriggering during an unfinished release starts a new stop from the live signal. |
| **FILTER** | Bypasses the selected tape model (MKII) or LP/HP (Classic). |
| **FAIL** | Sets FAILURE to maximum, also with the AUX ONSET time. In Classic mode with Drop Byp + Snag Byp: **FREEZE** holds the last played sound (about 150 ms loop). |

## 8. Tape models (MODEL knob, 13 steps)

The profiles are **approximations** in the character of the devices described, not measurements. Your own measured data can be entered in `kModelDefs` (`gen_loss_dsp.h`).

| Step | Name | Type |
|---|---|---|
| 0 | OFF | Model bypassed |
| 1 | CPR-3300 Gen 1 | VHS (old video recorder) |
| 2 | CPR-3300 Gen 2 | VHS, copy of a copy (Gen 1 twice) |
| 3 | CPR-3300 Gen 3 | VHS, copy of a copy of a copy (Gen 1 three times) |
| 4 | Portamax-RT | Cassette, 4-track recorder |
| 5 | Portamax-HT | Cassette, played back at half speed |
| 6 | CAM-8 | Cassette, camcorder with built-in microphone |
| 7 | DICTATRON-EX | Cassette, dictation recorder with external microphone |
| 8 | DICTATRON-IN | Cassette, dictation recorder with internal microphone |
| 9 | FISHY 60 | Cassette, toy recorder |
| 10 | MS-WALKER | Cassette, portable player |
| 11 | AMU-2 | Fictional model: deteriorated tape, barely functioning machine |
| 12 | M-PEX | ¼" reel-to-reel, old brittle tape |

## 9. Storage (QSPI flash)

| What | When it is saved | Note |
|---|---|---|
| Preset LEFT / RIGHT (12 knobs + AUX type) | Hold bank 1, S6 / S7 for 1.5 s | Saves the **current knob positions**, not the preset that is currently playing |
| Dip state (Classic, MISO, Spread, input gain, ramp settings …) | Together with every preset save | Restored at power-up; changes made without saving are lost at power-off |
| Factory reset | Hold bank 3, S6 for 3 s | Erases presets and the dip state |

Flash is only written for the gestures listed above, to avoid wearing it out.

## 10. Signal flow

**MKII mode**

```
IN → [Freeze*] → Input gain → SATURATE (hysteresis) → + Noise → MODEL (EQ)
   → WOW/FLUTTER (delay + amplitude) → FAILURE (drops, snags, crinkles, pops)
   → [AUX STOP] → VOLUME ─┐
IN → DRY (raw or saturated blend) ───────────────────────┴→ Mix → Bypass crossfade → OUT
```

**Classic mode**

```
IN → [Freeze] → WOW/FLUTTER → GEN (sample rate) → LP → HP → [AUX STOP] → VOLUME → Mix → OUT
```

*Freeze is available in Classic mode only.

## 11. Building

| Item | Note |
|---|---|
| libDaisy | Tested with **v5.3.0** (your `daisy_white.cpp` uses the old `dsy_gpio` API, which is missing from current libDaisy versions) |
| Optimisation | `OPT = -O3` (set in the Makefile) |
| Flash | The program uses about 122 of 128 KB. For extensions, use the Daisy bootloader with `APP_TYPE = BOOT_SRAM`. `BOOT_QSPI` is not possible because the presets live in QSPI. |
| RAM | The ring buffers for stop/freeze live in SDRAM (about 1.1 MB) |
| Start-up | Initialisation (hysteresis calibration) takes a moment at boot before audio starts |