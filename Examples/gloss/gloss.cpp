// ============================================================================
//  GenLoss  -  tape / VHS degradation effect for the DaisyWhite Eurorack module
//  Feature set modelled after the Chase Bliss "Generation Loss MKII" manual.
//
//  Hardware mapping (see "USER CONFIG" below to adapt it to your panel):
//    Knobs   0..11 : WOW  FLUTTER  VOLUME  MODEL/LP  SATURATE/GEN  FAILURE/HP
//                    DRY  HISS  MECH-NOISE  CRINKLE-LEVEL  AUX-ONSET  RAMP-SPEED
//    CV in   0..7  : WOW FLUTTER MODEL SATURATE FAILURE VOLUME DRY HISS (added to knob)
//    Gate in 1     : AUX (level = momentary)       Gate in 2 : BYPASS toggle (rising edge)
//    Gate out 1    : DROP gate                      Gate out 2: SNAG gate
//    CV out 1      : WOW modulation                 CV out 2  : ramp / bounce value
//    Toggle 0      : AUX type   (up STOP / middle FILTER / down FAIL)
//    Toggle 1      : PRESET     (up LEFT / middle LIVE / down RIGHT)
//    Buttons S1..S8: S1 BYPASS, S2 AUX (tap = latch, hold = momentary),
//                    S8 = BANK select, S3..S7 = "dip switches" of the current bank:
//      Bank 0 (blue)  : S3 CLASSIC  S4 MISO  S5 SPREAD  S6 DRY TYPE  S7 INPUT GAIN
//      Bank 1 (orange): S3 DROP BYP S4 SNAG BYP S5 HUM BYP  S6 save LEFT  S7 save RIGHT (hold 1.5 s)
//      Bank 2 (green) : ramp targets  S3 WOW  S4 FLUTTER  S5 SAT/GEN  S6 FAIL/HP  S7 MODEL/LP
//      Bank 3 (purple): S3 RAMP MODE (off/bounce/ramp)  S4 RANDOM  S5 SWEEP top/bottom
//                       S6 factory reset (hold 3 s)
// ============================================================================
#include "../../daisy_white.h"
#include "gen_loss_dsp.h"
#include <cmath>
#include <cstring>

using namespace daisy;
using namespace white;

// ============================================================================
//  USER CONFIG  -  everything that depends on how your panel is wired
// ============================================================================
// The switch driver reports "pressed" via DaisyWhite::SwitchState().
// If all buttons seem permanently pressed / inverted, flip this.
#define GL_SWITCH_ACTIVE_STATE false

// Mains frequency for the HUM noise (Germany: 50 Hz)
static constexpr float kMainsHz = 50.f;

enum Ctl
{
    C_WOW, C_FLUTTER, C_VOLUME, C_MODEL, C_SATURATE, C_FAILURE,
    C_DRY, C_HISS, C_MECH, C_CRINKLE, C_ONSET, C_RAMPSPEED,
    C_COUNT
};
// logical control -> physical knob index (DaisyWhite::KNOB_x)
static const int kKnobMap[C_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
// logical control -> CV input (DaisyWhite::CV_x), -1 = none
static const int kCvMap[C_COUNT] = {0, 1, 5, 2, 3, 4, 6, 7, -1, -1, -1, -1};

// logical button 0..7 (S1..S8) -> DaisyWhite switch index
static const size_t kBtn[8] = {DaisyWhite::S1, DaisyWhite::S2, DaisyWhite::S3, DaisyWhite::S4,
                               DaisyWhite::S5, DaisyWhite::S6, DaisyWhite::S7, DaisyWhite::S8};
// logical green LED 0..9 (0-3 = PCA9685 greens, 4-9 = direct greens). LED i belongs to
// button S(i+1) for i < 8; 8 = CLASSIC indicator, 9 = ramp value
static const int kGreenOfBtn[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};

// ============================================================================
//  Persistent settings (QSPI flash)
// ============================================================================
static constexpr uint32_t kMagic = 0x474C3032; // 'GL02'

struct Dips
{
    uint8_t classic, miso, spread, dryType, dropByp, snagByp, humByp;
    uint8_t inputGain;   // 0 line / 1 instrument / 2 high gain
    uint8_t rampMode;    // 0 off / 1 bounce / 2 ramp
    uint8_t rampRandom;
    uint8_t sweepTop;    // 0 bottom / 1 top
    uint8_t rampTargets; // bit0 WOW, bit1 FLUTTER, bit2 SAT/GEN, bit3 FAIL/HP, bit4 MODEL/LP
};
struct Preset
{
    float   knob[C_COUNT];
    uint8_t auxType;
    uint8_t pad[3];
};
struct Settings
{
    uint32_t magic;
    Dips     dips;
    Preset   slot[2];
    uint8_t  valid[2];
    uint8_t  pad[2];
    bool     operator==(const Settings& o) const { return memcmp(this, &o, sizeof(Settings)) == 0; }
    bool     operator!=(const Settings& o) const { return !(*this == o); }
};

static Settings MakeDefaults()
{
    Settings s;
    memset(&s, 0, sizeof(s));
    s.magic = kMagic;
    for(int k = 0; k < 2; ++k)
    {
        for(int c = 0; c < C_COUNT; ++c)
            s.slot[k].knob[c] = 0.5f;
        s.slot[k].auxType = 1;
    }
    return s;
}

// ============================================================================
//  Globals
// ============================================================================
static DaisyWhite hw;
static PersistentStorage<Settings> storage(hw.seed.qspi);

static genloss::GenLossEngine::Memory DSY_SDRAM_BSS gMem; // ~1.1 MB of ring buffers
static genloss::GenLossEngine                       engine;
static genloss::RampGen                             ramp;

// ---- state shared between main loop (UI) and audio callback ----
static volatile bool    gBypass         = false;
static volatile bool    gBypassToggleRq = false; // set by audio (gate in 2), consumed by UI
static volatile bool    gRetrigger      = true;
static volatile bool    gAuxLatch       = false;
static volatile bool    gAuxHeld        = false;
static volatile uint8_t gSlot           = 0; // 0 live, 1 left, 2 right
static volatile uint8_t gAuxTypeLive    = 1;
static volatile uint8_t gBank           = 0;
static Dips             gDips;

// ---- meters for the LEDs (written by audio callback) ----
static volatile bool  gDrop = false, gSnag = false, gGateAux = false;
static volatile float gRampValue = 0.f;

static const int kRampCtl[5] = {C_WOW, C_FLUTTER, C_SATURATE, C_FAILURE, C_MODEL};

// ============================================================================
//  Audio
// ============================================================================
static inline float Knob(int c) { return hw.GetKnobValue(kKnobMap[c]); }

static inline float ApplyRamp(float k, float m, uint8_t mode, bool top)
{
    if(mode == 1) // bounce
        return top ? k + (1.f - k) * m : k * m;
    // ramp: bottom = rises from 0 to knob, top = falls from 1 to knob
    return top ? 1.f - (1.f - k) * m : k * m;
}

static void AudioCallback(AudioHandle::InputBuffer  in,
                          AudioHandle::OutputBuffer out,
                          size_t                    size)
{
    hw.ProcessAnalogControls();

    // gate inputs
    if(hw.TrigIn2())
        gBypassToggleRq = true;
    const bool gateAux = hw.GateIn1();
    gGateAux           = gateAux;

    // ---- raw knob values (live or preset) ----
    Settings&     st   = storage.GetSettings();
    const uint8_t slot = gSlot;
    const bool    usePreset = slot > 0 && st.valid[slot - 1];
    float         k[C_COUNT];
    for(int c = 0; c < C_COUNT; ++c)
        k[c] = usePreset ? st.slot[slot - 1].knob[c] : Knob(c);
    const uint8_t auxType = usePreset ? st.slot[slot - 1].auxType : gAuxTypeLive;

    // ---- CV (additive, bipolar) ----
    for(int c = 0; c < C_COUNT; ++c)
        if(kCvMap[c] >= 0)
            k[c] = hw.CVKnobCombo(hw.GetCvValue(kCvMap[c]), k[c]);

    // ---- ramp / bounce ----
    const Dips d = gDips;
    if(gRetrigger || gBypass)
    {
        ramp.retrigger();
        gRetrigger = false;
    }
    ramp.configure(d.rampMode, d.rampRandom != 0, k[C_RAMPSPEED]);
    float m = ramp.tick((float)size / hw.AudioSampleRate());
    gRampValue = ramp.mode() ? m : 0.f;
    if(d.rampMode != 0)
        for(int t = 0; t < 5; ++t)
            if(d.rampTargets & (1 << t))
                k[kRampCtl[t]] = ApplyRamp(k[kRampCtl[t]], m, d.rampMode, d.sweepTop != 0);

    // ---- build engine parameters ----
    genloss::Params p;
    p.wow       = k[C_WOW];
    p.flutter   = k[C_FLUTTER];
    p.volume    = k[C_VOLUME];
    p.model     = k[C_MODEL];
    p.saturate  = k[C_SATURATE];
    p.failure   = k[C_FAILURE];
    p.dry       = k[C_DRY];
    p.hiss      = k[C_HISS];
    p.mech      = k[C_MECH];
    p.crinkle   = k[C_CRINKLE];
    p.auxOnset  = k[C_ONSET];
    p.inputGain = d.inputGain;
    p.auxType   = auxType;
    p.auxActive = gAuxLatch || gAuxHeld || gateAux;
    p.bypass    = gBypass;
    p.classic   = d.classic != 0;
    p.miso      = d.miso != 0;
    p.spread    = d.spread != 0;
    p.dryType   = d.dryType != 0;
    p.dropByp   = d.dropByp != 0;
    p.snagByp   = d.snagByp != 0;
    p.humByp    = d.humByp != 0;

    engine.SetParams(p);
    engine.Process(in[0], in[1], out[0], out[1], size);

    // ---- Eurorack extras ----
    gDrop = engine.DropGate();
    gSnag = engine.SnagGate();
    dsy_gpio_write(&hw.gate_out[0], gDrop);
    dsy_gpio_write(&hw.gate_out[1], gSnag);
    hw.SetCvOut1((uint16_t)(genloss::clampf(0.5f + 0.5f * engine.WowOut(), 0.f, 1.f) * 4095.f));
    hw.SetCvOut2((uint16_t)(genloss::clampf(gRampValue, 0.f, 1.f) * 4095.f));
}

// ============================================================================
//  UI (main loop, ~1 kHz)
// ============================================================================
struct Btn
{
    bool     now = false, prev = false, longFired = false;
    uint32_t tDown = 0;
    void     update(bool v, uint32_t t)
    {
        prev = now;
        now  = v;
        if(now && !prev)
        {
            tDown     = t;
            longFired = false;
        }
    }
    bool     pressed() const { return now && !prev; }
    bool     released() const { return !now && prev; }
    uint32_t held(uint32_t t) const { return now ? t - tDown : 0; }
    // true exactly once when held for >= ms
    bool longPress(uint32_t t, uint32_t ms)
    {
        if(now && !longFired && t - tDown >= ms)
        {
            longFired = true;
            return true;
        }
        return false;
    }
};

static Btn      gBtn[8];
static uint32_t gSaveFlashUntil = 0;

static inline bool Raw(size_t idx) { return hw.SwitchState(idx) == GL_SWITCH_ACTIVE_STATE; }
static inline int  Toggle(size_t a, size_t b) { return Raw(a) ? 1 : (Raw(b) ? 2 : 0); }

static void SaveToFlash(uint32_t now)
{
    storage.GetSettings().dips = gDips;
    storage.Save();
    gSaveFlashUntil = now + 400;
}

static void SavePreset(int slot, uint32_t now)
{
    Settings& s = storage.GetSettings();
    for(int c = 0; c < C_COUNT; ++c)
        s.slot[slot].knob[c] = Knob(c);
    s.slot[slot].auxType = gAuxTypeLive;
    s.valid[slot]        = 1;
    SaveToFlash(now);
}

static void UiTick(uint32_t now)
{
    hw.ProcessDigitalControls();
    for(int i = 0; i < 8; ++i)
        gBtn[i].update(Raw(kBtn[i]), now);

    // toggles
    const int t0 = Toggle(DaisyWhite::S0A, DaisyWhite::S0B);
    const int t1 = Toggle(DaisyWhite::S1A, DaisyWhite::S1B);
    gAuxTypeLive = t0 == 1 ? 0 : (t0 == 2 ? 2 : 1); // up STOP, mid FILTER, down FAIL
    gSlot        = (uint8_t)t1;                      // 0 live, 1 left, 2 right

    // S1: bypass (also toggled by gate in 2)
    if(gBtn[0].pressed() || gBypassToggleRq)
    {
        gBypassToggleRq = false;
        gBypass         = !gBypass;
        if(!gBypass)
            gRetrigger = true;
    }

    // S2: AUX  (tap = latch, hold >350 ms = momentary)
    if(gBtn[1].pressed())
        gAuxHeld = true;
    if(gBtn[1].released())
    {
        gAuxHeld = false;
        if(now - gBtn[1].tDown < 350)
            gAuxLatch = !gAuxLatch;
    }

    // S8: bank select
    if(gBtn[7].pressed())
        gBank = (gBank + 1) & 3;

    Dips d = gDips;
    switch(gBank)
    {
        case 0:
            if(gBtn[2].pressed()) d.classic = !d.classic;
            if(gBtn[3].pressed()) d.miso = !d.miso;
            if(gBtn[4].pressed()) d.spread = !d.spread;
            if(gBtn[5].pressed()) d.dryType = !d.dryType;
            if(gBtn[6].pressed()) d.inputGain = (d.inputGain + 1) % 3;
            break;
        case 1:
            if(gBtn[2].pressed()) d.dropByp = !d.dropByp;
            if(gBtn[3].pressed()) d.snagByp = !d.snagByp;
            if(gBtn[4].pressed()) d.humByp = !d.humByp;
            gDips = d; // make sure dips are current before a save
            if(gBtn[5].longPress(now, 1500)) SavePreset(0, now);
            if(gBtn[6].longPress(now, 1500)) SavePreset(1, now);
            break;
        case 2:
            for(int t = 0; t < 5; ++t)
                if(gBtn[2 + t].pressed())
                    d.rampTargets ^= (1 << t);
            break;
        case 3:
            if(gBtn[2].pressed())
            {
                d.rampMode = (d.rampMode + 1) % 3;
                if(d.rampMode == 2) gRetrigger = true;
            }
            if(gBtn[3].pressed()) d.rampRandom = !d.rampRandom;
            if(gBtn[4].pressed()) d.sweepTop = !d.sweepTop;
            if(gBtn[5].longPress(now, 3000))
            {
                storage.RestoreDefaults();
                d               = storage.GetSettings().dips;
                gSaveFlashUntil = now + 800;
            }
            break;
    }
    gDips = d;
}

// ---- LEDs ----
static void SetGreen(int i, float v)
{
    if(i < 4)
        hw.SetGreenLeds(12 + i, v);
    else if(i < 10)
        hw.SetGreenDirectLeds((DaisyWhite::DirectLeds)(i - 4), v);
}
static void BtnLed(int btn, float v) { SetGreen(kGreenOfBtn[btn], v); }

static void UpdateLeds(uint32_t now)
{
    hw.ClearLeds();
    const Dips    d     = gDips;
    const uint8_t bank  = gBank;
    const bool    flash = now < gSaveFlashUntil;
    const uint8_t aux   = gSlot ? storage.GetSettings().slot[gSlot - 1].auxType : gAuxTypeLive;
    const bool    auxOn = gAuxLatch || gAuxHeld;

    BtnLed(0, gBypass ? 0.f : 1.f);
    BtnLed(1, auxOn ? 1.f : 0.f);
    BtnLed(7, 0.12f);
    switch(bank)
    {
        case 0:
            BtnLed(2, d.classic);
            BtnLed(3, d.miso);
            BtnLed(4, d.spread);
            BtnLed(5, d.dryType);
            BtnLed(6, (d.inputGain + 1) / 3.f);
            break;
        case 1:
            BtnLed(2, d.dropByp);
            BtnLed(3, d.snagByp);
            BtnLed(4, d.humByp);
            BtnLed(5, storage.GetSettings().valid[0] ? 0.4f : 0.f);
            BtnLed(6, storage.GetSettings().valid[1] ? 0.4f : 0.f);
            break;
        case 2:
            for(int t = 0; t < 5; ++t)
                BtnLed(2 + t, (d.rampTargets >> t) & 1);
            break;
        case 3:
            BtnLed(2, d.rampMode == 0 ? 0.f : (d.rampMode == 1 ? 0.4f : 1.f));
            BtnLed(3, d.rampRandom);
            BtnLed(4, d.sweepTop);
            break;
    }
    SetGreen(8, d.classic ? 1.f : 0.f);
    SetGreen(9, gRampValue);

    // RGB 1: effect state
    hw.SetRGBColor(DaisyWhite::RGB_LED_1, gBypass ? DaisyWhite::DARKRED : DaisyWhite::GREEN);
    // RGB 2: AUX type
    const bool fz = d.classic && aux == 2 && d.dropByp && d.snagByp;
    DaisyWhite::Colors on[3]  = {DaisyWhite::RED, DaisyWhite::BLUE, DaisyWhite::ORANGE};
    DaisyWhite::Colors off[3] = {DaisyWhite::DARKRED, DaisyWhite::DARKBLUE, DaisyWhite::DARKORANGE};
    if(fz) { on[2] = DaisyWhite::CYAN; off[2] = DaisyWhite::TURQ; }
    hw.SetRGBColor(DaisyWhite::RGB_LED_2, (auxOn || gGateAux) ? on[aux] : off[aux]);
    // RGB 3: bank
    const DaisyWhite::Colors bankCol[4] = {DaisyWhite::BLUE, DaisyWhite::ORANGE, DaisyWhite::GREEN, DaisyWhite::PURPLE};
    hw.SetRGBColor(DaisyWhite::RGB_LED_3, bankCol[bank]);
    // RGB 4: mode / preset / failure activity
    DaisyWhite::Colors c4 = d.classic ? DaisyWhite::YELLOW : DaisyWhite::OFF;
    if(gSlot == 1) c4 = DaisyWhite::CYAN;
    if(gSlot == 2) c4 = DaisyWhite::PURPLE;
    if(gDrop) c4 = DaisyWhite::RED;
    else if(gSnag) c4 = DaisyWhite::YELLOW;
    hw.SetRGBColor(DaisyWhite::RGB_LED_4, c4);

    if(flash)
        for(int i = 0; i < 4; ++i)
            hw.SetRGBColor((DaisyWhite::LeddriverLeds)i, DaisyWhite::WHITE);
    hw.UpdateLeds();
}

// ============================================================================
int main(void)
{
    hw.Init();
    const float sr = hw.AudioSampleRate();

    // ---- settings ----
    storage.Init(MakeDefaults());
    if(storage.GetSettings().magic != kMagic)
        storage.RestoreDefaults();
    gDips = storage.GetSettings().dips;

    // ---- DSP ----
    engine.Init(sr, &gMem, kMainsHz);
    ramp.init(0xC0FFEEu);

    // let the switch debouncer settle (SwitchState needs 8 consecutive reads)
    for(int i = 0; i < 30; ++i)
    {
        hw.ProcessDigitalControls();
        hw.DelayMs(1);
    }
    for(int i = 0; i < 8; ++i)
    {
        gBtn[i].now = gBtn[i].prev = Raw(kBtn[i]);
        gBtn[i].tDown               = System::GetNow();
        gBtn[i].longFired           = true; // ignore a button that is held during boot
    }

    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    uint32_t lastLed = 0;
    while(1)
    {
        const uint32_t now = System::GetNow();
        UiTick(now);
        if(now - lastLed >= 10)
        {
            lastLed = now;
            UpdateLeds(now);
        }
        hw.DelayMs(1);
    }
}