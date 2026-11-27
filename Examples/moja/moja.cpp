// ============================================================================
//  main.cpp - Granular processor for DaisyWhite
//  (feature set modelled after the Qu-Bit Mojave 1.0.1 manual)
//
//  >>> ALL PANEL ASSIGNMENTS ARE IN THE "PANEL MAPPING" BLOCK BELOW <<<
//  I do not know your front panel layout, so adapt the tables to it.
// ============================================================================
#include "../../daisy_white.h"
#include "granular_engine.h"

using namespace daisy;
using namespace white;

// ------------------------------------------------------------ PANEL MAPPING
enum PanelParam
{
    P_RATE, P_DISTRIBUTE, P_STRUCTURE, P_DRIFT, P_WHIRL, P_GUST, P_SIZE,
    P_ZONE, P_SPEED, P_WINDOW, P_MIX, P_INPUT, P_COUNT
};

// 12 knobs (KNOB_0 .. KNOB_11) -> parameter
static const PanelParam kKnobMap[DaisyWhite::KNOB_LAST] = {
    P_RATE, P_DISTRIBUTE, P_STRUCTURE, P_DRIFT, P_WHIRL, P_GUST,
    P_SIZE, P_ZONE,       P_SPEED,     P_WINDOW, P_MIX,  P_INPUT};

// 8 CV inputs (CV_0 .. CV_7) -> parameter. P_SPEED is 1V/Oct.
// (Mojave has 11 CV inputs, DaisyWhite has 8: pick the 8 you need most.)
static const PanelParam kCvMap[DaisyWhite::CV_LAST] = {
    P_SPEED, P_RATE, P_SIZE, P_ZONE, P_DISTRIBUTE, P_STRUCTURE, P_DRIFT, P_MIX};

// GetCvValue() == +-1.0 corresponds to +-kCvFullScaleVolts at the jack.
// Adjust to your input stage (and check 1V/Oct tracking of Speed!).
static constexpr float kCvFullScaleVolts = 5.0f;

// Buttons (S1..S8 of your Switches enum)
static constexpr size_t BTN_TAP        = DaisyWhite::S1; // tap tempo
static constexpr size_t BTN_GEN        = DaisyWhite::S2; // trigger a grain
static constexpr size_t BTN_LOCK       = DaisyWhite::S3; // lock buffer (toggle)
static constexpr size_t BTN_FREEZE     = DaisyWhite::S4; // freeze grains (toggle)
static constexpr size_t BTN_GENMODE    = DaisyWhite::S5; // Erode/Shear/Chisel
static constexpr size_t BTN_CLOCKMODE  = DaisyWhite::S6; // Free/Quantized
static constexpr size_t BTN_SKYMODE    = DaisyWhite::S7; // Dawn/Day/Dusk/Twilight
static constexpr size_t BTN_PANIC      = DaisyWhite::S8; // clear buffer / feedback

// 3-position switches (two contacts each: A = up, B = down, none = centre)
//   switch 0 -> Whirl behaviour : centre Stereo | up Reverse | down Both
//   switch 1 -> Buffer length   : centre 8 beats | up fixed 6 s | down 4 beats
static constexpr size_t SW0_A = DaisyWhite::S0A, SW0_B = DaisyWhite::S0B;
static constexpr size_t SW1_A = DaisyWhite::S1A, SW1_B = DaisyWhite::S1B;

// Gates: Gate In 1 = Clock, Gate In 2 = Gen
// Gate Out 1 = grain gate, Gate Out 2 = clock pass-through / beat clock
// CV Out 1 = Dune (morphing CV), CV Out 2 = random value per grain (S&H)
static constexpr bool kGateOutActiveHigh = true; // set false if your stage inverts

// ------------------------------------------------------------------- globals
static DaisyWhite hw;
static gran::Engine engine;
// 2 x 6 MB in external SDRAM (not zero-initialised by the startup code,
// Engine::Init() clears it)
static float DSY_SDRAM_BSS g_bufL[gran::cfg::kMaxBufferSamples];
static float DSY_SDRAM_BSS g_bufR[gran::cfg::kMaxBufferSamples];

static bool lockOn = false, freezeOn = false;
static int  genModeIdx = 0, clockModeIdx = 0, skyIdx = 0;

// ------------------------------------------------------------------- helpers
struct PanelButton
{
    bool prev = false;
    bool Edge(size_t idx)
    {
        bool now = hw.SwitchState(idx); // debounced: 8 consecutive "pressed"
        bool e   = now && !prev;
        prev     = now;
        return e;
    }
    void Sync(size_t idx) { prev = hw.SwitchState(idx); }
};
static PanelButton bTap, bGen, bLock, bFreeze, bGenMode, bClockMode, bSky, bPanic;

static int ThreePosState(size_t a, size_t b) // 1 = A (up), -1 = B (down), 0 = centre
{
    bool sa = hw.SwitchState(a), sb = hw.SwitchState(b);
    return (sa && !sb) ? 1 : ((sb && !sa) ? -1 : 0);
}

// ------------------------------------------------------------- control read
static void ReadControls()
{
    // ---- knobs + CV -> normalised parameters
    float v[P_COUNT] = {};
    for(int k = 0; k < DaisyWhite::KNOB_LAST; ++k)
        v[kKnobMap[k]] = hw.GetKnobValue(k);

    float speedOct = 0.f;
    for(int c = 0; c < DaisyWhite::CV_LAST; ++c)
    {
        float volts = hw.GetCvValue(c) * kCvFullScaleVolts;
        if(kCvMap[c] == P_SPEED)
            speedOct = volts; // 1 V = 1 octave
        else
            v[kCvMap[c]] += volts * (1.f / 5.f); // +-5 V = full range
    }
    gran::Engine::Params p;
    p.rate       = gran::Clamp01(v[P_RATE]);
    p.distribute = gran::Clamp01(v[P_DISTRIBUTE]);
    p.structure  = gran::Clamp01(v[P_STRUCTURE]);
    p.drift      = gran::Clamp01(v[P_DRIFT]);
    p.whirl      = gran::Clamp01(v[P_WHIRL]);
    p.gust       = gran::Clamp01(v[P_GUST]);
    p.size       = gran::Clamp01(v[P_SIZE]);
    p.zone       = gran::Clamp01(v[P_ZONE]);
    p.speed      = gran::Clamp01(v[P_SPEED]);
    p.window     = gran::Clamp01(v[P_WINDOW]);
    p.mix        = gran::Clamp01(v[P_MIX]);
    p.inputLevel = gran::Clamp01(v[P_INPUT]);
    p.speedCvOct = speedOct;

    // ---- buttons (ignore the first callbacks: state history is not valid yet)
    static int warmup = 0;
    if(warmup < 50)
    {
        ++warmup;
        bTap.Sync(BTN_TAP);
        bGen.Sync(BTN_GEN);
        bLock.Sync(BTN_LOCK);
        bFreeze.Sync(BTN_FREEZE);
        bGenMode.Sync(BTN_GENMODE);
        bClockMode.Sync(BTN_CLOCKMODE);
        bSky.Sync(BTN_SKYMODE);
        bPanic.Sync(BTN_PANIC);
    }
    else
    {
        if(bTap.Edge(BTN_TAP))
            engine.Tap();
        if(bGen.Edge(BTN_GEN))
            engine.Gen();
        if(bLock.Edge(BTN_LOCK))
        {
            lockOn = !lockOn;
            engine.SetLock(lockOn);
        }
        if(bFreeze.Edge(BTN_FREEZE))
        {
            freezeOn = !freezeOn;
            engine.SetFreeze(freezeOn);
        }
        if(bGenMode.Edge(BTN_GENMODE))
            genModeIdx = (genModeIdx + 1) % 3;
        if(bClockMode.Edge(BTN_CLOCKMODE))
            clockModeIdx = (clockModeIdx + 1) % 2;
        if(bSky.Edge(BTN_SKYMODE))
            skyIdx = (skyIdx + 1) % 4;
        if(bPanic.Edge(BTN_PANIC))
            engine.ClearBuffer();
    }
    engine.SetGenMode((gran::GenMode)genModeIdx);
    engine.SetClockMode((gran::ClockMode)clockModeIdx);
    engine.SetSkyMode((gran::SkyMode)skyIdx);

    int s0 = ThreePosState(SW0_A, SW0_B);
    engine.SetWhirlMode(s0 > 0 ? gran::WhirlMode::Reverse
                               : (s0 < 0 ? gran::WhirlMode::Both
                                         : gran::WhirlMode::Stereo));
    int s1 = ThreePosState(SW1_A, SW1_B);
    engine.SetBufferMode(s1 > 0 ? gran::BufferMode::Fixed
                                : (s1 < 0 ? gran::BufferMode::Beats4
                                          : gran::BufferMode::Beats8));

    engine.SetParams(p);
}

// ------------------------------------------------------------ audio callback
static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
    static bool prevClk = false, prevGen = false;

    hw.ProcessAllControls();
    ReadControls();

    for(size_t i = 0; i < size; ++i)
    {
        // Gate inputs. GateIn1()/GateIn2() are "true while gate is high";
        // I do my own edge detection (GateIn::Trig() works on the raw pin).
        bool clk = hw.GateIn1();
        if(clk && !prevClk)
            engine.ClockPulse();
        prevClk = clk;
        bool gen = hw.GateIn2();
        if(gen && !prevGen)
            engine.Gen();
        prevGen = gen;

        float l, r;
        engine.Process(in[0][i], in[1][i], l, r);
        out[0][i] = l;
        out[1][i] = r;

        // Dune / gate outputs
        hw.SetCvOut1((uint16_t)(gran::Clamp01(engine.DuneCv()) * 4095.f));
        hw.SetCvOut2((uint16_t)(gran::Clamp01(engine.RandomCv()) * 4095.f));
        dsy_gpio_write(&hw.gate_out[0], engine.GrainGate() == kGateOutActiveHigh);
        dsy_gpio_write(&hw.gate_out[1], engine.ClockOut() == kGateOutActiveHigh);
    }
}

// ----------------------------------------------------------------------- LEDs
struct LedColor
{
    float r, g, b;
};
static const LedColor kBlue = {0.f, 0.f, 1.f}, kGreen = {0.f, 0.7f, 0.f},
                 kGold = {1.f, 0.7f, 0.f}, kPurple = {1.f, 0.f, 1.f};
static const LedColor kGenColors[3]   = {kBlue, kGreen, kGold};     // Erode/Shear/Chisel
static const LedColor kClockColors[2] = {kBlue, kGold};             // Free/Quantized
static const LedColor kSkyColors[4]   = {kBlue, kGreen, kGold, kPurple};
// window shape colours (Hamming, Up ramp, Triangle, Exp down, Square)
static const LedColor kWinColors[5] = {{0.f, 0.2f, 1.f},
                                  {0.f, 1.f, 1.f},
                                  {0.f, 0.8f, 0.f},
                                  {1.f, 0.7f, 0.f},
                                  {1.f, 0.f, 0.f}};

static int KnobOf(PanelParam p) // index of the knob that controls parameter p
{
    for(int k = 0; k < DaisyWhite::KNOB_LAST; ++k)
        if(kKnobMap[k] == p)
            return k;
    return 0;
}

static void SetRgb(DaisyWhite::LeddriverLeds idx, const LedColor& c, float k = 1.f)
{
    hw.SetRgbLeds(idx, c.r * k, c.g * k, c.b * k);
}

static void UpdateUi()
{
    static float zoneUi = 0.f, flashUi = 0.f;

    SetRgb(DaisyWhite::RGB_LED_1, kGenColors[genModeIdx]);
    SetRgb(DaisyWhite::RGB_LED_2, kClockColors[clockModeIdx]);
    SetRgb(DaisyWhite::RGB_LED_3, kSkyColors[skyIdx]);

    // RGB 4: window shape (cross-faded like the knob), white blip on Rate change
    float wx = gran::Clamp01(hw.GetKnobValue(KnobOf(P_WINDOW))) * 4.f;
    int   wa = (int)wx > 3 ? 3 : (int)wx;
    float wf = wx - (float)wa;
    LedColor   wc = {kWinColors[wa].r + (kWinColors[wa + 1].r - kWinColors[wa].r) * wf,
                kWinColors[wa].g + (kWinColors[wa + 1].g - kWinColors[wa].g) * wf,
                kWinColors[wa].b + (kWinColors[wa + 1].b - kWinColors[wa].b) * wf};
    float blip = engine.RateBlip();
    hw.SetRgbLeds(DaisyWhite::RGB_LED_4,
                  wc.r * 0.6f + blip, wc.g * 0.6f + blip, wc.b * 0.6f + blip);

    // 4 green driver LEDs: position of the last grain in the buffer (Zone/Drift)
    zoneUi += 0.3f * (engine.GrainPos() - zoneUi);
    for(int i = 0; i < 4; ++i)
    {
        float b = 1.f - fabsf(zoneUi * 3.f - (float)i);
        hw.SetGreenLeds(DaisyWhite::GREEN_LED_1 + i, b > 0.f ? b : 0.f);
    }

    // 6 direct LEDs
    flashUi += 0.5f * (engine.GrainFlash() - flashUi);
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_1, lockOn ? 1.f : 0.f);
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_2, freezeOn ? 1.f : 0.f);
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_3, engine.BeatFlash());
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_4, flashUi);
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_5, engine.DuneCv());
    hw.SetGreenDirectLeds(DaisyWhite::GREEN_D_LED_6,
                          sqrtf(gran::Clamp01(engine.InputPeak())));
}

// ---------------------------------------------------------------------- main
int main(void)
{
    hw.Init(true); // 480 MHz boost
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    hw.SetAudioBlockSize(48);

    engine.Init(hw.AudioSampleRate(),
                g_bufL,
                g_bufR,
                gran::cfg::kMaxBufferSamples,
                hw.GetRandomValue());

    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    uint32_t tick = 0;
    while(1)
    {
        hw.DelayMs(1);
        if(++tick >= 16) // UI logic at ~60 Hz
        {
            tick = 0;
            UpdateUi();
        }
        // Led::Update() (software PWM) expects ~1 kHz calls
        hw.UpdateLeds();
    }
}