# DaisyWhite Granular Processor

A live granular processor for the **DaisyWhite** Eurorack module (Daisy Seed).
The feature set is modelled after the Qu-Bit Mojave 1.0.1 manual: clock-synced
or free-running grains, rhythmic and melodic randomisation, buffer lock and
freeze, feedback / reverb, and a Dune CV output.

| File | Purpose |
|---|---|
| `granular_engine.h` | Complete DSP engine (header-only, C++14, namespace `gran`). No dependencies besides the C++ standard library. |
| `main.cpp` | Hardware mapping, UI, LEDs and audio callback for DaisyWhite. All panel assignments are in the **PANEL MAPPING** block at the top. |

> **Note:** The panel assignment below is an assumption (the real front panel
> layout was not known). Change the tables in `main.cpp` to match your panel.

---

## Hardware reference

### Knobs

| Hardware | Function | Description |
|---|---|---|
| `KNOB_0` | **Rate** | Grain trigger rate. *Free:* smooth, 0.25 Hz (15 BPM) to 1 kHz. *Quantized:* clock division/multiplication (see table below). Also sets the maximum grain size (10 x grain period). |
| `KNOB_1` | **Distribute** | Rhythmic randomness. *Free:* grains deviate randomly from the rate, 100 % = fully random timing. *Quantized:* rests, off-beats and ratchets, still clock-synced. Also shapes the Dune CV (steppiness). |
| `KNOB_2` | **Structure** | Random pitch per grain (see Structure table below). |
| `KNOB_3` | **Drift** | Random read position in the buffer, relative to Zone. Also controls Dune ramp direction flips. |
| `KNOB_4` | **Whirl** | Random stereo position per grain (and/or random reverse grains, see switch 0). Also controls Dune speed. |
| `KNOB_5` | **Gust** | End-of-chain effect. Centre = off, left = feedback, right = reverb. |
| `KNOB_6` | **Size** | Grain length and direction. Centre = shortest (20 ms), right = longer forward (up to 4 s), left = longer reverse. Reverse grains also flip the window shape. |
| `KNOB_7` | **Zone** | Where in the buffer grains are taken from. Fully left = real-time audio, further right = older audio. With Lock active it becomes a buffer scrub. |
| `KNOB_8` | **Speed** | Grain pitch, -2 to +2 octaves, centre = original pitch. Quantized to the Sky Mode scale. |
| `KNOB_9` | **Window** | Grain envelope, cross-fades Hamming, Up Ramp, Triangle, Exp. Down Ramp, Square (left to right). |
| `KNOB_10` | **Mix** | Dry/wet, constant-power cross-fade. Fully left = dry, fully right = wet. |
| `KNOB_11` | **Input Level** | Input gain, 0 to 4x (unity at noon). |

### CV inputs

All CVs are **added** to the knob position. +-5 V covers the full range of
the parameter (assuming `kCvFullScaleVolts = 5.0` in `main.cpp`).

| Hardware | Target | Notes |
|---|---|---|
| `CV_0` | **Speed** | **1 V/Oct**, quantized to the Sky Mode scale. |
| `CV_1` | **Rate** | |
| `CV_2` | **Size** | |
| `CV_3` | **Zone** | Patch the Dune output here for a looping buffer scan. |
| `CV_4` | **Distribute** | |
| `CV_5` | **Structure** | |
| `CV_6` | **Drift** | |
| `CV_7` | **Mix** | |

Gust, Whirl, Window and Input Level have no CV input (the original has 11 CV
inputs, DaisyWhite has 8). Re-map via `kCvMap[]` in `main.cpp`.

### Buttons

| Hardware | Function | Description |
|---|---|---|
| `S1` | **Tap** | Tap tempo. Sets the internal clock (buffer length and Quantized rate). First tap restarts the clock; in Free mode it also resets the grain clock. |
| `S2` | **Gen** | Triggers a single grain immediately, independent of the clock. Rapid presses overlap grains. |
| `S3` | **Lock** | Toggle. Stops recording into the buffer; grain controls stay live. Zone becomes a scrub control. |
| `S4` | **Freeze** | Toggle. Latches all grain parameters and anchors the read position. Mix and Gust stay live. The buffer keeps recording, so frozen grains refresh with new audio once per buffer length. |
| `S5` | **Gen Mode** | Cycles Erode, Shear, Chisel. |
| `S6` | **Clock Mode** | Toggles Free / Quantized. |
| `S7` | **Sky Mode** | Cycles Dawn, Day, Dusk, Twilight. |
| `S8` | **Panic** | Clears the audio buffer (stops runaway feedback). Cleared in small chunks, so no audio glitch. |

### 3-position switches

Each switch has two contacts (A = up, B = down, none = centre).

| Hardware | Function | Up (A) | Centre | Down (B) |
|---|---|---|---|---|
| `S0A` / `S0B` | **Whirl behaviour** | Random reverse grains | Random stereo position (default) | Both |
| `S1A` / `S1B` | **Buffer length** | Fixed 6 s | 8 beats = 2 bars of the clock (default) | 4 beats = 1 bar |

### Gate / trigger inputs and outputs

| Hardware | Function | Description |
|---|---|---|
| **Gate In 1** | **Clock in** | Rising edge. Sets tempo (buffer length, Quantized rate grid); in Erode mode each pulse triggers a grain. Range 15 BPM to 60,000 BPM. |
| **Gate In 2** | **Gen in** | Rising edge triggers a grain (same as `S2`). |
| **Gate Out 1** | **Grain gate** | Short pulse (max 10 ms, at most half the grain period) at the start of every grain. |
| **Gate Out 2** | **Clock out** | Beat clock. Passes through external clock pulses, or outputs the internal beat (default 120 BPM) when no clock is patched. |
| **CV Out 1** | **Dune** | Morphing modulation, 0 to 5 V. Ramp wave. *Distribute* morphs it from smooth to stepped (then longer steps), *Drift* sets the chance of flipping ramp direction (0 = direction locked), *Whirl* sets the speed. |
| **CV Out 2** | **Random** | Sample & hold: a new random value (0 to 5 V) for each generated grain. |

### Audio

| Hardware | Function |
|---|---|
| **Audio In L / R** | Stereo input. There is no software normalling: for a mono source patch both inputs (or add a normalled jack). |
| **Audio Out L / R** | Stereo output. |

The onboard microphone and the Narwhal/USB settings of the original are not
implemented; the relevant settings are constants in `granular_engine.h`
(`cfg::`) or the two 3-position switches.

### LEDs

| Hardware | Function |
|---|---|
| **RGB LED 1** | Gen Mode: Erode = blue, Shear = green, Chisel = gold. |
| **RGB LED 2** | Clock Mode: Free = blue, Quantized = gold. |
| **RGB LED 3** | Sky Mode: Dawn = blue, Day = green, Dusk = gold, Twilight = purple. |
| **RGB LED 4** | Window shape (colour cross-fades with the knob: Hamming blue, Up Ramp cyan, Triangle green, Exp. Down Ramp gold, Square red). Flashes whiter when the Quantized Rate division changes. |
| **Green LEDs 1-4** (LED driver) | Bar graph showing the buffer position of the last generated grain (Zone + Drift). |
| **Direct LED 1** | Lock active. |
| **Direct LED 2** | Freeze active. |
| **Direct LED 3** | Beat / clock flash. |
| **Direct LED 4** | Grain generated. |
| **Direct LED 5** | Dune CV level. |
| **Direct LED 6** | Input level (shows signal presence / clipping). |

---

## Mode reference

### Gen Mode (`S5`)

| Mode | LED | Grains are generated by |
|---|---|---|
| **Erode** | Blue | Clock / Rate, plus Gen button and Gen gate. |
| **Shear** | Green | Audio onsets (input crosses a threshold, `cfg::kShearThreshold`), plus Gen. The Rate setting acts as a minimum spacing between triggered grains. |
| **Chisel** | Gold | Gen button and Gen gate only. |

### Clock Mode (`S6`)

| Mode | LED | Behaviour |
|---|---|---|
| **Free** | Blue | Rate is a smooth control. Distribute, Drift and Zone work in free time. Clock/Tap still set the buffer length and reset the grain clock. |
| **Quantized** | Gold | Rate selects a division/multiple of the clock (internal 120 BPM, Tap or Gate In 1). Distribute produces quantized rhythmic variations. Zone and Drift snap to eighth notes (unless Sky Mode is Twilight). |

Quantized Rate steps (knob left to right):

`/8`  `/4`  `/3`  `/2`  `/1.5`  `x1`  `x1.5`  `x2`  `x3`  `x4`  `x8`

### Sky Mode (`S7`)

| Mode | LED | Pitch quantization (default) |
|---|---|---|
| **Dawn** | Blue | Major scale |
| **Day** | Green | Minor scale |
| **Dusk** | Gold | Chromatic |
| **Twilight** | Purple | Unquantized (pitch and rhythm) |

The scale per Sky Mode can be changed in `kSkyScales[]` (Major, Minor, Major
Pentatonic, Minor Pentatonic, Chromatic, Harmonic Minor, Whole Tone,
Unquantized).

### Structure knob zones

| Knob position | Random pitch behaviour |
|---|---|
| 0 % | None |
| 1 - 33 % | Semitone shifts (range grows with the knob) |
| 33 - 45 % | Octaves are mixed in with the semitones |
| 45 - 55 % | Octave shifts only |
| 55 - 65 % | Any note of the Sky Mode scale |
| 65 - 100 % | Melodic events (arpeggios, trills), more frequent towards the right |

Speed acts as the base pitch for Structure, and the transposition is
diatonic, so Speed CV changes "chords" while staying in key.

---

## Signal path

```
Input -> Input gain -> Audio buffer -> Granular engine -> Compressor
      -> Mix (dry/wet) -> Reverb (Gust right) -> Output
          ^                    |
          +---- Feedback (Gust left) ----+
```

---

## Build notes

* Add `granular_engine.h` and `main.cpp` to your project (next to
  `daisy_white.h` / `daisy_white.cpp`). C++14 is sufficient.
* The audio buffers live in external SDRAM (2 x 6 MB, `DSY_SDRAM_BSS`); the
  engine object itself needs about 172 KB of RAM.
* Defaults: 48 kHz sample rate, block size 48, 480 MHz boost.
* If RAM or CPU is tight, reduce `cfg::kMaxGrains` or
  `cfg::kMaxBufferSamples` in `granular_engine.h`.

### Things to check on the hardware

1. `kCvFullScaleVolts` in `main.cpp` must match your CV input stage; verify
   1 V/Oct tracking on `CV_0`.
2. `kGateOutActiveHigh` in `main.cpp` must match your gate output stage.
3. Gate inputs are read with `GateIn1()` / `GateIn2()` and a custom edge
   detector, because `TrigIn1()` / `TrigIn2()` in `daisy_white.cpp` evaluate
   the raw pin (initialised with `invert = false`) and would likely fire on
   the falling edge.
4. `switches_state_` in `daisy_white.h` is not initialised; `main.cpp` ignores
   button input for the first 50 audio callbacks to avoid false triggers.

### Tunable constants (`granular_engine.h`, namespace `gran::cfg`)

| Constant | Default | Meaning |
|---|---|---|
| `kMaxGrains` | 32 | Maximum simultaneous grains. |
| `kMaxBufferSamples` | 48000 x 32 | Buffer capacity per channel (32 s at 48 kHz). |
| `kRateMinHz` / `kRateMaxHz` | 0.25 / 1000 | Free-mode Rate range. |
| `kMinGrainSec` / `kMaxGrainSec` | 0.02 / 4.0 | Grain size range. |
| `kDefaultBpm` | 120 | Internal clock before any Tap or external clock. |
| `kFixedBufferSec` | 6.0 | Buffer length for the "fixed" switch position. |
| `kShearThreshold` | 0.10 | Onset threshold for Shear mode (linear). |
| `kResetClockInFree` | true | Tap / clock pulse resets the grain clock in Free mode. |
| `kDottedNotes` | true | Include `/1.5` and `x1.5` on Rate in Quantized mode. |
| `kReverbSize` / `kReverbDamp` / `kReverbWidth` | 0.7 / 0.1 / 1.0 | Reverb of the Gust knob. |
| `kCompThreshold` / `kCompRatio` | 0.5 / 4 | Compressor on the granular output. |
| `kFeedbackMax` | 1.0 | Maximum feedback gain at Gust fully left. |

---

## Credits

Parameter names and behaviour follow the Qu-Bit Mojave manual (v1.0.1). This
is an independent implementation and is not affiliated with Qu-Bit
Electronix.