// plateau_white.cpp
//
// Plateau (Valley Audio, Dattorro plate reverb) on the DaisyWhite hardware.
// GPL-3.0-or-later, derived from https://github.com/ValleyAudio/ValleyRackFree
//
// Parameter mapping
//   KNOB_0  Dry/Wet (merged)        CV_0 (CV1)  Dry/Wet
//   KNOB_7  Pre-delay    (*)        CV_7 (CV8)  Pre-delay
//   KNOB_1  Size                    CV_1 (CV2)  Size
//   KNOB_2  Diffusion               CV_2 (CV3)  Diffusion
//   KNOB_3  Decay                   CV_3 (CV4)  Decay
//   KNOB_4  Mod speed               CV_4 (CV5)  Mod speed
//   KNOB_5  Mod shape               CV_5 (CV6)  Mod shape
//   KNOB_6  Mod depth               CV_6 (CV7)  Mod depth
//   KNOB_8  Input level (new)
//   KNOB_9  Input  low/high damp as one DJ filter   (no CV)
//   KNOB_10 Reverb low/high damp as one DJ filter   (no CV)
//
//   S1 / Gate In 1 : Freeze  (every S1 press / gate rising edge toggles freeze;
//                    optionally PLATEAU_FREEZE_GATE_HOLD = gate holds freeze)
//   S8 / Gate In 2 : Clear   (trigger on either)
//   S0B            : LFO mode. S0B active -> Mod speed/shape/depth drive an
//                    internal LFO on CV OUT 1 (tank modulation stays at the
//                    Plateau defaults). S0A / centre position = normal Plateau.
//   S4             : Tuned mode (toggle)
//   S5             : Diffuse input (toggle)
//
// (*) The task listed Pre-delay on KNOB_0 as well, which is already Dry/Wet.
//     KNOB_7 was free, so Pre-delay is on KNOB_7. Change POT_PREDELAY below.

#include "../../daisy_white.h"
#include "plateau_reverb.h"

using namespace daisy;
using namespace white;

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
static constexpr int POT_DRYWET        = DaisyWhite::KNOB_0;
static constexpr int POT_SIZE          = DaisyWhite::KNOB_1;
static constexpr int POT_DIFFUSION     = DaisyWhite::KNOB_2;
static constexpr int POT_DECAY         = DaisyWhite::KNOB_3;
static constexpr int POT_MOD_SPEED     = DaisyWhite::KNOB_4;
static constexpr int POT_MOD_SHAPE     = DaisyWhite::KNOB_5;
static constexpr int POT_MOD_DEPTH     = DaisyWhite::KNOB_6;
static constexpr int POT_PREDELAY      = DaisyWhite::KNOB_7; // see note (*)
static constexpr int POT_INPUT_LEVEL   = DaisyWhite::KNOB_8;
static constexpr int POT_INPUT_FILTER  = DaisyWhite::KNOB_9;
static constexpr int POT_REVERB_FILTER = DaisyWhite::KNOB_10;

static constexpr int CVIN_DRYWET    = DaisyWhite::CV_0;
static constexpr int CVIN_SIZE      = DaisyWhite::CV_1;
static constexpr int CVIN_DIFFUSION = DaisyWhite::CV_2;
static constexpr int CVIN_DECAY     = DaisyWhite::CV_3;
static constexpr int CVIN_MOD_SPEED = DaisyWhite::CV_4;
static constexpr int CVIN_MOD_SHAPE = DaisyWhite::CV_5;
static constexpr int CVIN_MOD_DEPTH = DaisyWhite::CV_6;
static constexpr int CVIN_PREDELAY  = DaisyWhite::CV_7;

/** CV -> parameter amount. 1.0: CV full scale (+1) sweeps the whole knob range.
 *  Use a negative value to invert, or e.g. 0.5 to halve the CV influence. */
static constexpr float kCvScale = 1.0f;

/** Set to 1 for RGB LED feedback of freeze / clear / tuned / diffuse */
#define PLATEAU_USE_LEDS 1

/** Startzustand "Diffuse Input" (S5 schaltet um). Plateau-Original: 1 = an */
#define PLATEAU_DIFFUSE_DEFAULT 1

/** S0A/S0B (ON-OFF-ON toggle): S0B active = LFO on CV OUT 1.
 *  0: contact closed reads as "not SwitchState()" (active-high, like the
 *     buttons on this board). 1: closed contact = SwitchState() true. */
#define PLATEAU_LFO_SW_ACTIVE_LOW 0

/** CV OUT 1 scaling: SetCvOut1() takes 0..4095 = 0..5 V (unipolar).
 *  The LFO swings around the centre: depth 100 % = 0..5 V, depth 0 = 2.5 V. */
static constexpr float kCvOutCenter = 2048.f;
static constexpr float kCvOutSpan   = 2047.f;

/** Gate polarity. DaisyWhite::GateIn1()/GateIn2() returned true at rest (no
 *  signal patched) on this hardware, so the logic level is inverted here.
 *  Set to 0 if your gate inputs behave as GateIn1()/GateIn2() describe. */
#define PLATEAU_GATE_INVERT 1

/** 0: Gate In 1 toggles freeze on each rising edge (like S1).
 *  1: Gate In 1 *holds* freeze while it is high (momentary, as in Plateau).
 *  Mode 1 shows freeze permanently if the gate input rests "high"! */
#define PLATEAU_FREEZE_GATE_HOLD 0

/** GREEN_LED_3 = LFO rising phase, GREEN_LED_4 = LFO falling phase.
 *  Mod depth sets the brightness.
 *  0: the lit LED fades with the LFO level (rising LED ramps up, falling LED
 *     ramps down), 1: plain on/off by phase. */
#define PLATEAU_SHAPE_LED_BINARY 0

/** 1: LEDs show inputs instead (RGB1 = Gate1 active, RGB2 = Gate2 active,
 *     RGB3 = SwitchState(S1), RGB4 = freeze toggle). For wiring/polarity checks. */
#define PLATEAU_DEBUG_INPUTS 0

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
DaisyWhite hw;

static plateau::PlateauReverb reverb;
// Delay memory (~0.83 MB) lives in the external SDRAM.
static float DSY_SDRAM_BSS reverb_mem[plateau::PlateauReverb::kRequiredFloats];

// UI state (written in the audio callback, read by the LED loop)
static volatile bool freezeToggle = false;
static volatile bool tunedMode    = false;
static volatile bool diffuseInput = (PLATEAU_DIFFUSE_DEFAULT != 0);
static volatile bool gateFreeze   = false;
static volatile bool clearing     = false;

static bool lfoMode        = false; // audio-thread only
static bool lfoModePrev    = false;
static bool prevGateFreeze = false;
static bool prevGateClear  = false;
static int  warmupBlocks   = 100; // ~100 ms: ignore edges while inputs settle

// ---------------------------------------------------------------------------
// Control handling (once per audio block)
// ---------------------------------------------------------------------------
static inline bool Gate1()
{
    return hw.GateIn1() != (PLATEAU_GATE_INVERT != 0);
}
static inline bool Gate2()
{
    return hw.GateIn2() != (PLATEAU_GATE_INVERT != 0);
}

static inline bool LfoSwitchActive()
{
    const bool s = hw.SwitchState(DaisyWhite::S0B);
#if PLATEAU_LFO_SW_ACTIVE_LOW
    return s;
#else
    return !s;
#endif
}

static inline uint16_t LfoToDac(float v) // v: -1..1
{
    float x = kCvOutCenter + v * kCvOutSpan;
    x       = x < 0.f ? 0.f : (x > 4095.f ? 4095.f : x);
    return static_cast<uint16_t>(x);
}

static inline float KnobCv(int knob, int cvIdx)
{
    // CVKnobCombo adds both and clamps to 0..1
    return hw.CVKnobCombo(hw.GetCvValue(cvIdx) * kCvScale,
                          hw.GetKnobValue(knob));
}

static void UpdateControls()
{
    // Inputs need a moment after boot (debounce history, floating gate pins).
    // During warm-up edges are ignored and the gate levels are just sampled.
    const bool gate1 = Gate1();
    const bool gate2 = Gate2();
    const bool armed = (warmupBlocks == 0);
    if(!armed)
        warmupBlocks--;

    if(armed)
    {
        // --- switches (SwitchRisingEdge == "just pressed") ---
        if(hw.SwitchRisingEdge(DaisyWhite::S1))
            freezeToggle = !freezeToggle;
        if(hw.SwitchRisingEdge(DaisyWhite::S4))
            tunedMode = !tunedMode;
        if(hw.SwitchRisingEdge(DaisyWhite::S5))
            diffuseInput = !diffuseInput;
        if(hw.SwitchRisingEdge(DaisyWhite::S8))
            reverb.Clear();

        // --- gates (edge detection on GateIn1()/GateIn2(), not TrigIn) ---
#if PLATEAU_FREEZE_GATE_HOLD
        gateFreeze = gate1;
#else
        if(gate1 && !prevGateFreeze)
            freezeToggle = !freezeToggle;
#endif
        if(gate2 && !prevGateClear)
            reverb.Clear();
    }
    prevGateFreeze = gate1;
    prevGateClear  = gate2;

    // --- knobs + CV ---
    plateau::PlateauReverb::Controls c;
    c.mix          = KnobCv(POT_DRYWET, CVIN_DRYWET);
    c.preDelay     = KnobCv(POT_PREDELAY, CVIN_PREDELAY);
    c.size         = KnobCv(POT_SIZE, CVIN_SIZE);
    c.diffusion    = KnobCv(POT_DIFFUSION, CVIN_DIFFUSION);
    c.decay        = KnobCv(POT_DECAY, CVIN_DECAY);
    c.modSpeed     = KnobCv(POT_MOD_SPEED, CVIN_MOD_SPEED);
    c.modShape     = KnobCv(POT_MOD_SHAPE, CVIN_MOD_SHAPE);
    c.modDepth     = KnobCv(POT_MOD_DEPTH, CVIN_MOD_DEPTH);
    c.inputLevel   = hw.GetKnobValue(POT_INPUT_LEVEL);
    c.inputFilter  = hw.GetKnobValue(POT_INPUT_FILTER);
    c.reverbFilter = hw.GetKnobValue(POT_REVERB_FILTER);
    c.tuned        = tunedMode;
    c.diffuseInput = diffuseInput;
    c.freeze       = freezeToggle || gateFreeze;
    lfoMode        = armed && LfoSwitchActive();
    c.lfoToCv      = lfoMode;
    reverb.SetControls(c);

    clearing = reverb.IsClearing();
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
#if defined(__FPU_PRESENT) && (__FPU_PRESENT == 1U)
    // Hardware flush-to-zero (FPSCR.FZ). Must be set inside the interrupt:
    // the FPU control register is reset to its default on exception entry.
    __set_FPSCR(__get_FPSCR() | (1u << 24));
#endif
    hw.ProcessAllControls();
    UpdateControls();
    reverb.Update(); // sliced buffer wipe during "clear"

    for(size_t i = 0; i < size; i++)
    {
        reverb.Process(in[0][i], in[1][i], out[0][i], out[1][i]);
        if(lfoMode)
            hw.SetCvOut1(LfoToDac(reverb.CvLfoValue()));
    }
    if(!lfoMode && lfoModePrev)
        hw.SetCvOut1(0); // leaving LFO mode: park CV OUT 1 at 0 V
    lfoModePrev = lfoMode;
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
int main(void)
{
    hw.Init(true); // 480 MHz
    hw.SetAudioBlockSize(48); // 1 kHz control / switch scan rate @ 48 kHz
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    reverb.Init(hw.AudioSampleRate(),
                reverb_mem,
                plateau::PlateauReverb::kRequiredFloats);

    hw.StartAdc(); // DaisyWhite::Init() does not start the ADC
    hw.StartAudio(AudioCallback);

    while(1)
    {
#if PLATEAU_USE_LEDS
#if PLATEAU_DEBUG_INPUTS
        hw.SetRGBColor(DaisyWhite::RGB_LED_1,
                       Gate1() ? DaisyWhite::YELLOW : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_2,
                       Gate2() ? DaisyWhite::YELLOW : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_3,
                       hw.SwitchState(DaisyWhite::S1) ? DaisyWhite::WHITE
                                                      : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_4,
                       freezeToggle ? DaisyWhite::CYAN : DaisyWhite::OFF);
#else
        // RGB1 freeze, RGB2 clear, RGB3 tuned, RGB4 diffuse input
        const bool frozen = freezeToggle || gateFreeze;
        hw.SetRGBColor(DaisyWhite::RGB_LED_1,
                       frozen ? DaisyWhite::CYAN : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_2,
                       clearing ? DaisyWhite::RED : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_3,
                       tunedMode ? DaisyWhite::PURPLE : DaisyWhite::OFF);
        hw.SetRGBColor(DaisyWhite::RGB_LED_4,
                       diffuseInput ? DaisyWhite::DARKGREEN : DaisyWhite::OFF);
#endif
        {
            // GREEN_LED_3 / 4: LFO rising / falling phase, depth = intensity
            const plateau::PlateauReverb::LfoDisplay d = reverb.GetLfoDisplay();
#if PLATEAU_SHAPE_LED_BINARY
            const float level = d.depth;
#else
            const float level = d.depth * 0.5f * (d.value + 1.f);
#endif
            hw.SetGreenLeds(DaisyWhite::GREEN_LED_3, d.rising ? level : 0.f);
            hw.SetGreenLeds(DaisyWhite::GREEN_LED_4, d.rising ? 0.f : level);
        }
        hw.UpdateLeds();
#endif
        hw.DelayMs(10);
    }
}