// main.cpp - Morphagene-style Tape & Microsound effect for DaisyWhite
//
// Needs: daisy_white.h/.cpp (your board support) + morphagene_engine.h
//
// ---------------------------------------------------------------------------
// PANEL MAPPING  (my assumption - change the enums below to match your panel)
// ---------------------------------------------------------------------------
// Knobs   0..5   main controls : SOS, Gene-Size, Vari-Speed, Morph, Slide, Organize
// Knobs   6..11  attenuverters : one per main control above (12 o'clock = off)
// CV in   0..5   CV for the six controls (+-5 V = +-1.0)
// CV in   6      REC gate   (read as gate with threshold)
// CV in   7      SHIFT gate (read as gate with threshold)
// Gate in 1      CLK in     (gene shift / time stretch / clocked REC)
// Gate in 2      PLAY gate  (normalled HIGH until it sees its first edge)
// Gate out 1     EOSG       Gate out 2: "recording active"
// CV out 1       envelope follower   CV out 2: gene ramp  (swap with cvop)
// Buttons        S1 = REC, S2 = SPLICE, S3 = SHIFT
// Toggle 0 (S0A/S0B)  clock mode : mid = hybrid, A = gene shift, B = time stretch
// Toggle 1 (S1A/S1B)  play mode  : mid = classic, A = momentary, B = trigger loop
// RGB LEDs       1 = reel, 2 = splice, 3 = vari-speed, 4 = morph
// Green LEDs     1 = REC, 2 = SPLICE, 3 = SHIFT, 4 = CLK / input gain
// Direct LEDs    playhead bar graph across the splice
// ---------------------------------------------------------------------------

#include "../../daisy_white.h"
#include "morphagene_engine.h"

using namespace daisy;
using namespace white;

// ----------------------------- configuration -------------------------------
enum Knob : int
{
    K_SOS = 0, K_GENE, K_VARI, K_MORPH, K_SLIDE, K_ORGANIZE,
    A_SOS, A_GENE, A_VARI, A_MORPH, A_SLIDE, A_ORGANIZE
};
enum CvIn : int
{
    C_SOS = 5, C_GENE = 2, C_VARI = 0, C_MORPH = 3, C_SLIDE = 1, C_ORGANIZE = 4,
    C_REC_GATE = 6, C_SHIFT_GATE = 7,
    C_SPLICE_GATE = -1 // no free input; set to a CV index to enable (e.g. replace SOS CV)
};

constexpr float kCvVoltsFullScale = 5.f;  // CV value 1.0 == +5 V (calibrate!)
constexpr float kCvSign           = 1.f;  // -1 if your CV inputs are inverted
constexpr size_t kBlock           = 16;   // small blocks = tight gate timing
constexpr int kBtnRec = DaisyWhite::S1, kBtnSplice = DaisyWhite::S2,
              kBtnShift = DaisyWhite::S3;
constexpr bool kSwitchActiveLow = false; // SwitchState()==true while pressed (your driver)

// Set to 1 to find out which switch index / polarity your panel really uses:
// every switch is shown directly on an LED (no engine involved), see UpdateLeds().
#define MG_DEBUG_BUTTONS 0

// ------------------------------- globals -----------------------------------
static DaisyWhite hw;
static mg::Engine engine;
static mg::Frame DSY_SDRAM_BSS g_reel_mem[mg::kTotalFrames];

static mg::Options g_opt; // defaults = Morphagene options.txt all 0

// ------------------------------- helpers -----------------------------------
static inline float clamp01(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
static inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }

static float Knob01(int k) { return hw.GetKnobValue(k); }
static float Att(int k) // 0..1 knob -> -1..1, dead zone at noon
{
    const float a = (hw.GetKnobValue(k) - 0.5f) * 2.f;
    return std::fabs(a) < 0.05f ? 0.f : a;
}
static float Volts(int cv) { return kCvSign * hw.GetCvValue(cv) * kCvVoltsFullScale; }

static bool Down(int idx)
{
    const bool s = hw.SwitchState(idx);
    return kSwitchActiveLow ? s : !s;
}
static int Toggle3(int a, int b) { return Down(a) ? 1 : (Down(b) ? 2 : 0); }

struct Schmitt
{
    bool state = false;
    bool Process(float v, float hi, float lo)
    {
        if(!state && v > hi) state = true;
        else if(state && v < lo) state = false;
        return state;
    }
};

// ------------------------------ audio callback -----------------------------
static uint32_t g_blank = 0; // ignore buttons right after boot

static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
    hw.ProcessAllControls();

    // ---- continuous controls: knob + attenuverter * CV
    mg::Params p;
    p.sos      = clamp01(Knob01(K_SOS)  + Att(A_SOS)  * Volts(C_SOS)  / 8.f);
    p.gene     = clamp01(Knob01(K_GENE) + Att(A_GENE) * Volts(C_GENE) / 8.f);
    p.vari     = clampf(Knob01(K_VARI) * 2.f - 1.f
                            + Att(A_VARI) * Volts(C_VARI) / 4.f, -1.f, 1.f);
    p.morph    = clamp01(Knob01(K_MORPH)    + Att(A_MORPH) * Volts(C_MORPH) / 5.f);
    p.slide    = clamp01(Knob01(K_SLIDE)    + Att(A_SLIDE) * Volts(C_SLIDE) / 8.f);
    p.organize = clamp01(Knob01(K_ORGANIZE) + Att(A_ORGANIZE) * Volts(C_ORGANIZE) / 5.f);

    // ---- options from toggles
    mg::Options o = g_opt;
    o.ckop = (uint8_t)Toggle3(DaisyWhite::S0A, DaisyWhite::S0B);
    o.pmod = (uint8_t)Toggle3(DaisyWhite::S1A, DaisyWhite::S1B);
    engine.SetOptions(o);
    engine.SetParams(p);

    // ---- gates (own edge detection on the GateInX() levels)
    static bool   prev_clk = false;
    static Schmitt rec_g, shift_g, splice_g;
    const bool clk = hw.GateIn1();
    if(clk && !prev_clk) engine.ClockEdge();
    prev_clk = clk;
    engine.PlayGate(hw.GateIn2());

    static bool prev_rec = false, prev_shift = false, prev_splice = false;
    const bool  rg = rec_g.Process(Volts(C_REC_GATE), 2.5f, 1.5f);
    if(rg && !prev_rec) engine.RecGateEdge();
    prev_rec = rg;
    const bool sg = shift_g.Process(Volts(C_SHIFT_GATE), 2.5f, 1.5f);
    if(sg && !prev_shift) engine.ShiftEdge();
    prev_shift = sg;
    if(C_SPLICE_GATE >= 0)
    {
        const bool spg = splice_g.Process(Volts(C_SPLICE_GATE), 2.5f, 1.5f);
        if(spg && !prev_splice) engine.SpliceEdge();
        prev_splice = spg;
    }

    // ---- buttons
    const float dt = (float)size / hw.AudioSampleRate();
    if(g_blank < 200) { g_blank++; }
    else
        engine.Buttons(Down(kBtnRec), Down(kBtnSplice), Down(kBtnShift), dt);

    engine.Process(in, out, size);

    // ---- control outputs
    const mg::Status& st = engine.GetStatus();
    dsy_gpio_write(&hw.gate_out[0], st.eosg ? 1 : 0);
    dsy_gpio_write(&hw.gate_out[1], st.recording ? 1 : 0);
    const float a = clamp01(st.env * 1.5f), b = clamp01(st.ramp);
    const float c1 = g_opt.cvop ? b : a, c2 = g_opt.cvop ? a : b;
    hw.SetCvOut1((uint16_t)(c1 * 4095.f));
    hw.SetCvOut2((uint16_t)(c2 * 4095.f));
}

// --------------------------------- LEDs -----------------------------------
struct Rgb { float r, g, b; };
static const Rgb kPalette[8] = {{1, 0, 0}, {1, .3f, 0}, {1, .8f, 0}, {0, 1, 0},
                                {0, 1, 1}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}};

static void SetRgb(int idx, Rgb c, float k = 1.f)
{
    hw.SetRgbLeds(static_cast<DaisyWhite::LeddriverLeds>(idx), c.r * k, c.g * k, c.b * k);
}

static void UpdateLeds()
{
    const mg::Status& st  = engine.GetStatus();
    const uint32_t    now = System::GetNow();
    const bool slow = (now / 250) & 1, fast = (now / 60) & 1;

#if MG_DEBUG_BUTTONS
    // Direct LED 1..6 = S1..S6, Green 1..4 = S7, S8, S0A, S0B, RGB 1/2 = S1A, S1B (white)
    const int dbg[12] = {DaisyWhite::S1, DaisyWhite::S2, DaisyWhite::S3, DaisyWhite::S4,
                         DaisyWhite::S5, DaisyWhite::S6, DaisyWhite::S7, DaisyWhite::S8,
                         DaisyWhite::S0A, DaisyWhite::S0B, DaisyWhite::S1A, DaisyWhite::S1B};
    for(int i = 0; i < 6; i++)
        hw.SetGreenDirectLeds(static_cast<DaisyWhite::DirectLeds>(i), Down(dbg[i]) ? 1.f : 0.f);
    for(int i = 0; i < 4; i++)
        hw.SetGreenLeds(DaisyWhite::GREEN_LED_1 + i, Down(dbg[6 + i]) ? 1.f : 0.f);
    SetRgb(0, {1, 1, 1}, Down(dbg[10]) ? 1.f : 0.f);
    SetRgb(1, {1, 1, 1}, Down(dbg[11]) ? 1.f : 0.f);
    SetRgb(2, {0, 0, 0});
    SetRgb(3, {0, 0, 0});
    hw.led_driver_.SwapBuffersAndTransmit();
    return;
#endif

    // 1: reel (flashes in reel mode)
    SetRgb(0, kPalette[st.reel & 7], st.reel_mode ? (slow ? 1.f : 0.1f) : 0.5f);
    // 2: splice (colour = index, flashes on erase / pending change)
    Rgb sc = st.n_splices ? kPalette[st.splice & 7] : Rgb{0, 0, 0};
    if(st.erase_flash) sc = {1, 1, 1};
    float sk = st.pending_splice != st.splice ? (fast ? 1.f : 0.2f) : 0.6f;
    SetRgb(1, sc, st.erase_flash ? (fast ? 1.f : 0.f) : sk);
    // 3: vari-speed activity window
    Rgb vc;
    switch(st.speed_state)
    {
        case mg::SPEED_STOP:     vc = {1, 0, 0}; break;
        case mg::SPEED_UNITY:    vc = {0, 1, 0}; break;
        case mg::SPEED_OCT_UP:   vc = {.4f, .7f, 1}; break;
        case mg::SPEED_OCT_DOWN: vc = {1, .5f, .3f}; break;
        case mg::SPEED_REV:      vc = {.6f, 0, .6f}; break;
        default:                 vc = {.6f, .6f, .6f}; break;
    }
    SetRgb(2, vc, 0.6f);
    // 4: morph activity window
    Rgb mc;
    switch(st.morph_led)
    {
        case mg::MORPH_UNITY:   mc = {1, .6f, 0}; break; // amber
        case mg::MORPH_STRETCH: mc = {0, 0, 1}; break;   // blue
        default:                mc = {1, 0, 0}; break;   // red
    }
    SetRgb(3, mc, 0.6f);

    // green LEDs on the driver
    float rec = st.recording ? 1.f : 0.f;
    if(st.rec_waiting) rec = fast ? 1.f : 0.f;
    hw.SetGreenLeds(DaisyWhite::GREEN_LED_1, rec);
    hw.SetGreenLeds(DaisyWhite::GREEN_LED_2, st.eosg ? 1.f : 0.15f);
    hw.SetGreenLeds(DaisyWhite::GREEN_LED_3, st.busy ? (fast ? 1.f : 0.f) : 0.15f);
    // 4: CLK activity; shows input gain step while blinking slowly (1..4 = -3/0/+6/+12 dB)
    hw.SetGreenLeds(DaisyWhite::GREEN_LED_4,
                    st.clk_flash ? 1.f : (0.1f + 0.2f * (float)st.gain_step));

    // direct LEDs: playhead bar
    const float pos = st.play_pos * 6.f;
    for(int i = 0; i < 6; i++)
    {
        const float d = 1.f - std::fabs(pos - (float)i - 0.5f);
        hw.SetGreenDirectLeds(static_cast<DaisyWhite::DirectLeds>(i), d > 0.f ? d : 0.f);
    }
    hw.led_driver_.SwapBuffersAndTransmit(); // direct LEDs are updated at 1 kHz in main()
}

// ---------------------------------- main -----------------------------------
int main(void)
{
    hw.Init(true); // 480 MHz
    hw.SetAudioBlockSize(kBlock);
    engine.Init(g_reel_mem, mg::kTotalFrames, hw.AudioSampleRate());
    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    uint32_t last_ui = 0;
    while(1)
    {
        engine.ServiceMain(); // heavy edits (delete splice audio) run here

        // The direct LEDs use software PWM (libDaisy Led::Update) that is designed for
        // ~1 kHz calls. Calling it slower makes them visibly flicker.
        for(int i = 0; i < 6; i++)
            hw.green_direct_leds[i].Update();

        const uint32_t now = System::GetNow();
        if(now - last_ui >= 10) // LED driver + colours at 100 Hz
        {
            last_ui = now;
            UpdateLeds();
        }
        hw.DelayMs(1);
    }
}