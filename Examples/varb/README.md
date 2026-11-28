# Plateau for DaisyWhite

Port of **Plateau** (Valley Audio Soft, Dale Johnson), a plate reverb based on
Jon Dattorro's 1997 design, to the **DaisyWhite** hardware (Daisy Seed).

* Original: <https://github.com/ValleyAudio/ValleyRackFree/tree/main/src/Plateau>
* License: **GPL-3.0-or-later**. This is a derived work, so the firmware must be released under the GPL as well.

## Files

| File | Purpose |
|------|---------|
| `plateau_reverb.h` | Header-only DSP: Dattorro tank, input section, parameter mapping, clear/freeze logic, CV LFO. No hardware dependencies. |
| `plateau_white.cpp` | `main()`, audio callback and the mapping of all DaisyWhite controls, LEDs and CV outputs. |
| `daisy_white.h` / `.cpp` | Existing DaisyWhite hardware class (not modified). |

Add `plateau_white.cpp` to `CPP_SOURCES` together with `daisy_white.cpp`.

## Audio

| Jack | Function |
|------|----------|
| Audio In L / R | Stereo input. Both channels are summed into the reverb send. The dry signal stays stereo. |
| Audio Out L / R | Dry + wet mix, followed by a soft limiter (transparent up to about 0.75, hard ceiling at 1.0). |

## Knobs and CV inputs

Every CV input is **added to its knob** and the sum is clamped to 0..1.
`kCvScale` (default `1.0`) sets how far full-scale CV sweeps the parameter.

| Knob | CV In | Parameter | Behaviour |
|------|-------|-----------|-----------|
| `KNOB_0` | `CV_0` (CV1) | **Dry/Wet** | Merged control. Left: dry only. Noon: dry 100 % / wet 50 % (Plateau default). Right: wet only. Dry = `min(1, 2·(1−m))`, wet = `m`. |
| `KNOB_1` | `CV_1` (CV2) | **Size** | Scales all delay lengths. Normal mode: 0.01x to 4x, squared curve. Tuned mode: 0.0025 · 2^(5·n), about 5 octaves of resonance pitch. |
| `KNOB_2` | `CV_2` (CV3) | **Diffusion** | Allpass gain in the tank, 0 to 0.7 (Plateau 0 to 10). |
| `KNOB_3` | `CV_3` (CV4) | **Decay** | Plateau curve `1 − (1−p)²` with p = 0.1 to 0.9999. Frozen: decay = 1. |
| `KNOB_4` | `CV_4` (CV5) | **Mod Speed** | Tank LFOs (base 0.10 / 0.15 / 0.12 / 0.18 Hz) times 1 to 100, quadratic curve. |
| `KNOB_5` | `CV_5` (CV6) | **Mod Shape** | LFO reverse point: falling saw, triangle (centre), rising saw. |
| `KNOB_6` | `CV_6` (CV7) | **Mod Depth** | Allpass delay-time excursion, up to about ±410 samples at 48 kHz. Also sets the brightness of the shape LEDs. |
| `KNOB_7` | `CV_7` (CV8) | **Pre-delay** | 0 to 0.5 s, quadratic curve (finer resolution at short times). |
| `KNOB_8` | none | **Input Level** | New (not in Plateau). Reverb send gain `4·n²`: 0 = silent, 0.5 = 0 dB, 1.0 = about +12 dB. Does not affect the dry signal. |
| `KNOB_9` | none | **Input Damp (DJ filter)** | Merged input low/high damp. Centre = open (±4 % dead zone). Left: low-pass closes. Right: high-pass closes. |
| `KNOB_10` | none | **Reverb Damp (DJ filter)** | Merged low/high damp in the tank feedback path. Same behaviour as `KNOB_9`. |
| `KNOB_11` | none | unused | |

The DJ filters span about 14 Hz to 14 kHz (Plateau pitch 0 to 10, 440 Hz · 2^(pitch−5)).

## Switches

All switches are treated as momentary inputs that **toggle** on a press
(`SwitchRisingEdge`), except `S0A`/`S0B`, which are read as levels.

| Switch | Function | Notes |
|--------|----------|-------|
| `S1` | **Freeze** toggle | Decay becomes 1, damping filters fade out over 1 s. LED: RGB 1 (cyan). |
| `S4` | **Tuned mode** toggle | Size becomes a 5-octave pitch control for the resonances. LED: RGB 3 (purple). |
| `S5` | **Diffuse Input** toggle | Routes the input through the four input allpasses. Default on (see `PLATEAU_DIFFUSE_DEFAULT`). LED: RGB 4 (dark green). |
| `S8` | **Clear** | Fades the wet signal out (4 ms), wipes the buffers in slices, fades back in. LED: RGB 2 (red) while clearing. |
| `S0A` / centre | **Normal Plateau** | Mod Speed/Shape/Depth control the tank modulation as usual. |
| `S0B` | **LFO to CV OUT 1** | Mod Speed/Shape/Depth drive a separate LFO on CV OUT 1. The tank modulation is fixed to Plateau defaults (depth about 3 %, speed 0, triangle). |
| `S2`, `S3`, `S6`, `S7` | unused | |

## Gates and CV outputs

| Jack | Function | Notes |
|------|----------|-------|
| Gate In 1 | **Freeze** | Rising edge toggles freeze, same as `S1`. With `PLATEAU_FREEZE_GATE_HOLD 1` the gate holds freeze while high instead. |
| Gate In 2 | **Clear** | Rising edge triggers a clear, same as `S8`. |
| CV Out 1 | **LFO** (only with `S0B`) | Unipolar 0 to 5 V, centred on 2.5 V. Mod Depth is the amplitude (0 % = constant 2.5 V, 100 % = 0 to 5 V). Speed: 0.1 Hz to about 10 Hz. Parked at 0 V in normal mode. |
| CV Out 2 | unused | |
| Gate Out 1 / 2 | unused | |

The gate inputs read active at rest on this hardware, so the logic level is
inverted in firmware (`PLATEAU_GATE_INVERT 1`).

## LEDs

| LED | Function |
|-----|----------|
| `RGB_LED_1` | Freeze active (cyan). |
| `RGB_LED_2` | Clearing in progress (red). |
| `RGB_LED_3` | Tuned mode (purple). |
| `RGB_LED_4` | Diffuse Input on (dark green). |
| `GREEN_LED_3` | LFO **rising** phase. Brightens with the LFO level. |
| `GREEN_LED_4` | LFO **falling** phase. Dims with the LFO level. |
| `GREEN_LED_1`, `GREEN_LED_2`, direct LEDs | unused |

* The brightness of `GREEN_LED_3`/`4` is scaled by Mod Depth, so at the default of about 3 % they are very dim.
* The shape LEDs show LFO 1 of the tank in normal mode and the CV LFO in `S0B` mode.
* `PLATEAU_SHAPE_LED_BINARY 1` switches them to plain on/off by phase.

## Configuration

Compile-time options at the top of `plateau_white.cpp` and `plateau_reverb.h`:

| Option | Default | Meaning |
|--------|---------|---------|
| `PLATEAU_USE_LEDS` | `1` | LED feedback on or off. |
| `PLATEAU_DIFFUSE_DEFAULT` | `1` | Start state of Diffuse Input. |
| `PLATEAU_GATE_INVERT` | `1` | Gate polarity. Set to `0` if your gates behave as `GateIn1()`/`GateIn2()` describe. |
| `PLATEAU_FREEZE_GATE_HOLD` | `0` | `0`: gate toggles freeze. `1`: gate holds freeze. |
| `PLATEAU_LFO_SW_ACTIVE_LOW` | `0` | Polarity of `S0B`. |
| `PLATEAU_SHAPE_LED_BINARY` | `0` | Shape LEDs fade with the LFO (`0`) or switch on/off (`1`). |
| `PLATEAU_DEBUG_INPUTS` | `0` | LEDs show raw inputs for wiring checks: RGB 1 = Gate 1, RGB 2 = Gate 2, RGB 3 = `SwitchState(S1)`, RGB 4 = freeze toggle. |
| `kCvScale` | `1.0` | CV amount (negative values invert). |
| `kCvOutCenter` / `kCvOutSpan` | `2048` / `2047` | CV OUT 1 scaling (0..4095 = 0..5 V). |
| `POT_PREDELAY` and other `POT_*` / `CVIN_*` | see file | Remap any knob or CV input. |
| `kDuckOnTunedSwitch` | `true` | Fade the wet signal around the tuned/normal switch and jump the size instead of gliding. |
| `kMaxSampleRate` | `48000` | Largest supported sample rate (static buffer size). |

## Resources

* Delay memory: about 0.83 MB of float samples, placed in SDRAM (`DSY_SDRAM_BSS`).
* Block size 48 at 48 kHz: controls and switches are scanned at 1 kHz.
* Denormal protection: values below -360 dB are flushed to zero, and FPSCR.FZ is set in the audio callback. This prevents CPU spikes during a long Freeze.

## Differences from the original Plateau

* float instead of double, no heap; delay buffers are static.
* One merged Dry/Wet and two merged DJ filters instead of separate dry, wet and four damp controls.
* New Input Level control.
* Size and pre-delay are smoothed per sample (the original applies them unsmoothed).
* Tuned switch fades the wet signal around the jump (`kDuckOnTunedSwitch`).
* The LFOs and tank filters run at the real sample rate (the original keeps them at 44.1 kHz).
* The LFO rising/falling state is derived from the phase every sample, so changing Mod Shape mid-cycle cannot push the LFO beyond ±1.
* Output soft limiter (off by default in the original).
* Clear wipes the buffers over several audio blocks instead of in one sample.

## Verification

The DSP core was compared with the original Plateau on a host PC (impulse and noise,
same parameters at 44.1 kHz): the difference is -61 to -76 dB, which is float versus
double rounding. Freeze behaviour matches the original. The hardware layer
(`plateau_white.cpp`) was only syntax-checked against stub headers.