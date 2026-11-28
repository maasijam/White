# Multi-Tap Delay for the Daisy White

A stereo multi-tap delay with up to 20 taps and up to 4 s delay time, written for the
Electro-Smith Daisy Seed (here on the Daisy White hardware). All DSP lives in a single
header file, `MultiTapDelay.h`. `taps.cpp` maps the hardware controls to it.

## Features

- 1 to 20 taps, evenly spaced over the delay time, with adjustable distribution (Spread)
- Feedback from the end of the delay, with soft saturation in the loop
- Tap level slope, from all taps equal to each later tap quieter
- Lowpass "Diffusion" in front of the delay memory (cumulative in the feedback path)
- Random stereo placement of the taps (Pan Random)
- Tap tempo and external clock sync
- CV control for all eight parameters
- Tape-style time glide (no clicks when changing the delay time)

## Hardware controls

| Element | Name in code | Function | Range / notes |
|---|---|---|---|
| Knob 1 + CV 1 | `KNOB_0` / `CV_0` | **Time**: delay time, position of the last tap | 1 ms to 4 s, exponential |
| Knob 2 + CV 2 | `KNOB_1` / `CV_1` | **Taps**: number of taps | 1 to 20 (stepped, with hysteresis) |
| Knob 3 + CV 3 | `KNOB_2` / `CV_2` | **Feedback**: signal from the end of the delay (at Time) back to the input | 0 to 100 %. At 100 % the repeats do not decay |
| Knob 4 + CV 4 | `KNOB_3` / `CV_3` | **Tap Levels**: level slope across the taps | 0 = all taps equal, 1 = each later tap quieter (about -43 dB at the last tap) |
| Knob 5 + CV 5 | `KNOB_4` / `CV_4` | **Diffusion**: 2-pole lowpass in front of the delay memory | 0 = off (open), 1 = about 500 Hz. Gets darker with each feedback pass |
| Knob 6 + CV 6 | `KNOB_5` / `CV_5` | **Spread**: shifts the distribution of the taps | Center = even spacing. Up = taps move toward "now" (dry signal). Down = taps move toward the maximum delay time. The last tap always stays at Time |
| Knob 7 + CV 7 | `KNOB_6` / `CV_6` | **Dry/Wet**: equal-power mix | 0 = dry only, 1 = wet only |
| Knob 8 + CV 8 | `KNOB_7` / `CV_7` | **Pan Random**: random placement of the taps in the stereo field | 0 = all taps centered, 1 = full width. See below |
| Switch `S1` | `S1` | **Tap tempo**: tap to set the delay time | Valid from the second tap, see below |
| Switch `S0B` | `S0B` | **Sync**: use the external clock instead of the Time knob | On/off |
| Gate In 1 | `GateIn1()` | **Clock input**: one pulse per rising edge | Used when Sync is on |
| Audio In L / R | `in[0]` / `in[1]` | Stereo input | The delay is fed with (L+R)/2, the dry signal stays stereo |
| Audio Out L / R | `out[0]` / `out[1]` | Stereo output: dry plus wet, with randomly panned taps | |

Each CV input is added to its knob and the sum is limited to the range 0 to 1 (`CVKnobCombo()`).
CV `n` always belongs to knob `n`. CV on Time is ignored while a tapped tempo is active.

The knob and CV numbering above follows the hardware class (`KNOB_0` is the first knob,
`CV_0` the first CV input). The panel labels may be numbered differently.

Switch polarity depends on the wiring. The firmware uses `!hw.SwitchState(hw.S0B)` for Sync
and reacts to changes of `hw.SwitchState(hw.S1)` for tap tempo.

### Not used by this firmware

These elements are defined in `daisy_white.h` but have no function in this firmware:

| Element | Name in code |
|---|---|
| Knobs 9 to 12 (if present on your board) | `KNOB_8` to `KNOB_11` |
| Other switches | `S0A`, `S1A`, `S1B`, `S2` to `S8` |
| Gate In 2 | `GateIn2()` |
| Gate Out 1 / 2 | `gate_out[0]` / `gate_out[1]` |
| CV Out 1 / 2 | `SetCvOut1()` / `SetCvOut2()` |
| RGB and green LEDs | `SetRgbLeds()`, `SetGreenLeds()`, `SetGreenDirectLeds()` |

## Behavior in detail

### Time and taps

The taps are spread evenly over the delay time. The last tap sits exactly at Time, and the feedback
is taken from that point. With feedback up, the tap pattern therefore repeats every Time.

### Time glide

When the delay time changes, the taps glide like a tape echo. The read speed stays between 0.4x and 2x.
Big jumps in time take a few seconds to settle. The limits are the constants `kMaxGlideUp` and
`kMaxGlideDown` in `MultiTapDelay.h`.

### Pan Random

For any number of taps n, the stereo width is divided into n equal sections. Each tap gets one of them in
random order, so the image never leans to one side. The pattern stays fixed while you turn the knob.
`delay.Randomize()` rolls a new pattern. It is not mapped to a control yet. Panning is constant-power, and the
center position has the same level as without panning.

### Tap tempo (S1)

1. Tap `S1` at least twice. From the second tap on, the time is set from the interval.
2. Steady tapping is smoothed. Taps closer than 50 ms are ignored.
3. After 4 s without a tap, a new measurement starts.
4. Intervals longer than the maximum time are halved.
5. The Time knob is paused until you move it by more than 2 %.

Tap tempo sets the manual time, so it works when Sync is off.

### External clock sync (`S0B` and Gate In 1)

With Sync on, the delay time follows the period between clock pulses. The taps divide that period.
Until two pulses have arrived, the manual time is used. If the period is longer than the maximum
time, it is halved until it fits. Jittery clocks are smoothed, and tempo changes are taken over
immediately. A clock division factor exists in the code (`SetClockDivision()`) but is not mapped to a control.
The clock is measured per audio block, so the precision is the block length (0.33 ms at block size 16 and 48 kHz).

## Build notes

- `MultiTapDelay<4000>` allocates 4 s at 48 kHz (768 KB) and is placed in SDRAM with `DSY_SDRAM_BSS`.
  Always call `delay.Init(hw.AudioSampleRate())` first. The class has no constructor on purpose.
- Set `OPT = -O2` in the Makefile and use `hw.SetAudioBlockSize(16)` for enough CPU headroom.
- To change the maximum time, change the template parameter (in milliseconds),
  for example `MultiTapDelay<2000>` for 2 s.

## Files

| File | Purpose |
|---|---|
| `MultiTapDelay.h` | The delay (DSP, parameters, tap tempo, clock sync) |
| `taps.cpp` | Firmware: maps knobs, CV, switches and gate to the delay |
| `daisy_white.h`, `daisy_white.cpp` | Hardware abstraction of the Daisy White |
| `Makefile` | Build configuration |