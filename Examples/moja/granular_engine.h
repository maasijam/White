#pragma once
// ============================================================================
//  granular_engine.h
//  Live granular processor engine (C++14, header-only) for DaisyWhite.
//  Feature set follows the Qu-Bit Mojave 1.0.1 manual:
//    Mix, Clock/Tap, Gen, Rate, Distribute, Structure, Drift, Whirl, Gust,
//    Size, Zone, Speed, Window, Lock, Freeze, Gen Mode (Erode/Shear/Chisel),
//    Clock Mode (Free/Quantized), Sky Mode (Dawn/Day/Dusk/Twilight), Dune CV.
//
//  Signal path: Input -> Audio buffer -> Granular engine -> Compressor
//               -> Mix -> Reverb (Gust right)  ;  Feedback (Gust left) -> buffer
// ============================================================================
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#ifndef DSY_SDRAM_BSS
#define DSY_SDRAM_BSS
#endif

namespace gran
{
// ------------------------------------------------------------------ tunables
namespace cfg
{
constexpr size_t kMaxBufferSamples = 48000u * 32u; // 32 s per channel @ 48k
constexpr int    kMaxGrains        = 32;
constexpr int    kMaxPending       = 48;

constexpr float kRateMinHz     = 0.25f;   // 15 BPM
constexpr float kRateMaxHz     = 1000.f;  // 1 ms ("audio rate")
constexpr float kMinGrainSec   = 0.020f;
constexpr float kMaxGrainSec   = 4.0f;
constexpr float kSizeToPeriod  = 10.f;    // max size = 10 x grain period
constexpr float kDefaultBpm    = 120.f;
constexpr float kFixedBufferSec = 6.f;    // "Fixed Buffer Time" option

constexpr float kShearThreshold = 0.10f;  // linear, ~ -20 dBFS
constexpr bool  kResetClockInFree = true; // tap / clock resets grain clock
constexpr bool  kDottedNotes      = true; // x1.5 and /1.5 on Rate

constexpr float kReverbSize  = 0.7f; // like the Narwhal defaults
constexpr float kReverbDamp  = 0.1f;
constexpr float kReverbWidth = 1.0f;

constexpr float kCompThreshold = 0.5f;
constexpr float kCompRatio     = 4.f;
constexpr float kGrainGain     = 1.0f;
constexpr float kFeedbackMax   = 1.0f;
} // namespace cfg

enum class GenMode : uint8_t { Erode, Shear, Chisel };
enum class ClockMode : uint8_t { Free, Quantized };
enum class SkyMode : uint8_t { Dawn, Day, Dusk, Twilight };
enum class WhirlMode : uint8_t { Stereo, Reverse, Both };
enum class BufferMode : uint8_t { Beats8, Beats4, Fixed };

// ------------------------------------------------------------------- scales
struct Scale
{
    int    n;
    int8_t semi[12];
};
enum ScaleId : uint8_t
{
    Major, Minor, MajorPent, MinorPent, Chromatic, HarmonicMinor, WholeTone,
    Unquantized
};
static const Scale kScaleTable[7] = {
    {7, {0, 2, 4, 5, 7, 9, 11}},
    {7, {0, 2, 3, 5, 7, 8, 10}},
    {5, {0, 2, 4, 7, 9}},
    {5, {0, 3, 5, 7, 10}},
    {12, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    {7, {0, 2, 3, 5, 7, 8, 11}},
    {6, {0, 2, 4, 6, 8, 10}},
};
// Default quantisation per Sky Mode (like the Narwhal defaults)
static const ScaleId kSkyScales[4] = {Major, Minor, Chromatic, Unquantized};

inline int FloorDiv(int a, int b)
{
    int q = a / b;
    if((a % b != 0) && ((a < 0) != (b < 0)))
        --q;
    return q;
}
inline float Clamp(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}
inline float Clamp01(float x) { return Clamp(x, 0.f, 1.f); }

inline float DegToSemi(const Scale& s, int deg)
{
    int oct = FloorDiv(deg, s.n);
    int idx = deg - oct * s.n;
    return (float)(s.semi[idx] + 12 * oct);
}
inline int SemiToNearestDeg(const Scale& s, float st)
{
    int   oct  = (int)floorf(st / 12.f);
    float r    = st - 12.f * oct;
    int   best = 0;
    float bd   = 1e9f;
    for(int i = 0; i < s.n; ++i)
    {
        float d = fabsf(r - s.semi[i]);
        if(d < bd)
        {
            bd   = d;
            best = i;
        }
    }
    if(fabsf(r - 12.f) < bd)
        return (oct + 1) * s.n;
    return oct * s.n + best;
}

// ------------------------------------------------------------------ reverb
/** Small stereo Freeverb-style reverb (8 combs + 4 allpasses per channel). */
class Reverb
{
  public:
    void Init(float sr, float size, float damp, float width)
    {
        static const int   combTune[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        static const int   apTune[4]   = {556, 441, 341, 225};
        const float        k           = sr / 44100.f;
        const int          spread      = (int)(23 * k);
        for(int i = 0; i < 8; ++i)
        {
            comb_[0][i].Setup((int)(combTune[i] * k));
            comb_[1][i].Setup((int)(combTune[i] * k) + spread);
        }
        for(int i = 0; i < 4; ++i)
        {
            ap_[0][i].Setup((int)(apTune[i] * k));
            ap_[1][i].Setup((int)(apTune[i] * k) + spread);
        }
        feedback_ = size * 0.28f + 0.7f;
        damp_     = damp * 0.4f;
        wet1_     = width * 0.5f + 0.5f;
        wet2_     = (1.f - width) * 0.5f;
    }
    void Process(float inL, float inR, float* oL, float* oR)
    {
        float in = (inL + inR) * 0.015f;
        float l = 0.f, r = 0.f;
        for(int i = 0; i < 8; ++i)
        {
            l += comb_[0][i].Process(in, feedback_, damp_);
            r += comb_[1][i].Process(in, feedback_, damp_);
        }
        for(int i = 0; i < 4; ++i)
        {
            l = ap_[0][i].Process(l);
            r = ap_[1][i].Process(r);
        }
        *oL = (l * wet1_ + r * wet2_) * 3.f;
        *oR = (r * wet1_ + l * wet2_) * 3.f;
    }

  private:
    struct Comb
    {
        float   buf[2048] = {};
        int     len = 1, idx = 0;
        float   store = 0.f;
        void Setup(int n) { len = std::min(2047, std::max(1, n)); idx = 0; }
        inline float Process(float in, float fb, float damp)
        {
            float out = buf[idx];
            store     = out * (1.f - damp) + store * damp;
            buf[idx]  = in + store * fb;
            if(++idx >= len)
                idx = 0;
            return out;
        }
    };
    struct Allpass
    {
        float buf[1024] = {};
        int   len = 1, idx = 0;
        void Setup(int n) { len = std::min(1023, std::max(1, n)); idx = 0; }
        inline float Process(float in)
        {
            float b   = buf[idx];
            float out = b - in;
            buf[idx]  = in + b * 0.5f;
            if(++idx >= len)
                idx = 0;
            return out;
        }
    };
    Comb    comb_[2][8];
    Allpass ap_[2][4];
    float   feedback_ = 0.9f, damp_ = 0.04f, wet1_ = 1.f, wet2_ = 0.f;
};

// ---------------------------------------------------------------- the engine
class Engine
{
  public:
    /** Normalised (0..1) control values, CV already added by the caller. */
    struct Params
    {
        float rate = 0.5f, distribute = 0.f, structure = 0.f, drift = 0.f;
        float whirl = 0.f, gust = 0.5f, size = 0.5f, zone = 0.f;
        float speed = 0.5f, window = 0.5f, mix = 0.5f, inputLevel = 0.5f;
        float speedCvOct = 0.f; // 1V/Oct, in octaves
    };

    void Init(float sr, float* bufL, float* bufR, size_t capacity, uint32_t seed)
    {
        sr_    = sr;
        invSr_ = 1.f / sr;
        bufL_  = bufL;
        bufR_  = bufR;
        cap_   = capacity;
        rng_   = seed ? seed : 0x2545F491u;
        BuildTables();
        BuildRatios();

        std::memset(bufL_, 0, cap_ * sizeof(float));
        std::memset(bufR_, 0, cap_ * sizeof(float));
        for(auto& g : grains_)
            g.active = false;
        for(auto& p : pending_)
            p = 0;

        verb_.Init(sr, cfg::kReverbSize, cfg::kReverbDamp, cfg::kReverbWidth);

        beatSamples_ = 60.0 / cfg::kDefaultBpm * sr;
        invBeat_     = 1.0 / beatSamples_;
        UpdateBufferLength();
        bufLen_ = targetBufLen_;
        wpos_   = 0;

        compAtk_    = 1.f - expf(-1.f / (0.003f * sr));
        compRel_    = 1.f - expf(-1.f / (0.120f * sr));
        shearDecay_ = expf(-1.f / (0.020f * sr));
    }

    // ---- mode / state setters --------------------------------------------
    void SetGenMode(GenMode m) { genMode_ = m; }
    void SetClockMode(ClockMode m)
    {
        if(m != clockMode_)
        {
            clockMode_ = m;
            ratioIdx_  = -1; // force re-evaluation
        }
    }
    void SetSkyMode(SkyMode m) { sky_ = m; }
    void SetWhirlMode(WhirlMode m) { whirlMode_ = m; }
    void SetBufferMode(BufferMode m)
    {
        if(m != bufMode_)
        {
            bufMode_ = m;
            UpdateBufferLength();
        }
    }
    void SetLock(bool b)
    {
        lock_ = b;
        UpdateAnchor();
    }
    void SetFreeze(bool b)
    {
        if(b && !freeze_)
            grain_ = live_; // latch
        freeze_ = b;
        if(!b)
            grain_ = live_;
        UpdateAnchor();
    }
    bool Locked() const { return lock_; }
    bool Frozen() const { return freeze_; }
    GenMode  GetGenMode() const { return genMode_; }
    ClockMode GetClockMode() const { return clockMode_; }
    SkyMode  GetSkyMode() const { return sky_; }

    /** Clear buffer in small chunks (safe to call from the audio thread). */
    void ClearBuffer() { clearLeft_ = bufLen_; clearPos_ = 0; }

    // ---- events ----------------------------------------------------------
    void ClockPulse() { HandleClockEdge(true); }
    void Tap() { HandleClockEdge(false); }
    void Gen() { Spawn(); }

    // ---- per block ---------------------------------------------------------
    void SetParams(const Params& p)
    {
        live_ = p;
        if(!freeze_)
            grain_ = p;

        // input gain: 0..4, unity at noon
        inGain_ = 4.f * live_.inputLevel * live_.inputLevel;

        // mix (constant power)
        float a  = Clamp01(live_.mix) * 1.5707963f;
        dryGain_ = cosf(a);
        wetGain_ = sinf(a);

        // gust: <centre feedback, >centre reverb
        const float dz = 0.03f;
        float       g  = Clamp01(live_.gust);
        fb_ = verbAmt_ = 0.f;
        if(g < 0.5f - dz)
            fb_ = cfg::kFeedbackMax * (0.5f - dz - g) / (0.5f - dz);
        else if(g > 0.5f + dz)
            verbAmt_ = (g - 0.5f - dz) / (0.5f - dz);

        // buffer length changes only while not anchored
        if(!anchored_ && targetBufLen_ != bufLen_)
        {
            float diff = fabsf((float)targetBufLen_ - (float)bufLen_);
            if(diff > std::max(8.f, 0.003f * bufLen_))
            {
                bufLen_ = targetBufLen_;
                if(wpos_ >= bufLen_)
                    wpos_ = 0;
            }
        }

        UpdateRate();
        UpdatePitchBase();
        UpdateDune();
    }

    // ---- per sample --------------------------------------------------------
    void Process(float inL, float inR, float& outL, float& outR)
    {
        ++sampleCount_;
        ChunkClear();

        const float dryL = inL * inGain_;
        const float dryR = inR * inGain_;
        const float lv   = std::max(fabsf(dryL), fabsf(dryR));
        inPeak_          = lv > inPeak_ ? lv : inPeak_ * 0.9997f;

        AdvanceClock();
        if(genMode_ == GenMode::Shear)
            DetectOnset(lv);
        ServicePending();

        float wl = 0.f, wr = 0.f;
        RenderGrains(wl, wr);
        wl *= cfg::kGrainGain;
        wr *= cfg::kGrainGain;
        Compress(wl, wr);

        // feedback + write to buffer
        if(!lock_)
        {
            float fl = 0.f, fr = 0.f;
            if(fb_ > 0.f)
            {
                fl = SoftClip(wl * fb_);
                fr = SoftClip(wr * fb_);
            }
            bufL_[wpos_] = dryL + fl;
            bufR_[wpos_] = dryR + fr;
            if(++wpos_ >= bufLen_)
                wpos_ = 0;
        }

        // mix
        float mL = dryL * dryGain_ + wl * wetGain_;
        float mR = dryR * dryGain_ + wr * wetGain_;

        // reverb (always running so the tail is there when Gust is turned up)
        float vL, vR;
        verb_.Process(mL, mR, &vL, &vR);
        float dry = 1.f - 0.5f * verbAmt_;
        outL      = SoftClip(mL * dry + vL * verbAmt_);
        outR      = SoftClip(mR * dry + vR * verbAmt_);

        // outputs / ui
        StepDune();
        if(grainGate_ > 0)
            --grainGate_;
        if(clockOut_ > 0)
            --clockOut_;
        flash_ *= 0.9995f;
        rateBlip_ *= 0.9998f;
    }

    // ---- outputs & UI feedback ----------------------------------------------
    bool  GrainGate() const { return grainGate_ > 0; }
    bool  ClockOut() const { return clockOut_ > 0; }
    float DuneCv() const { return duneOut_; }     // 0..1
    float RandomCv() const { return cv2_; }       // 0..1 (S&H per grain)
    float GrainFlash() const { return flash_; }
    float GrainPos() const { return lastPos_; }   // 0..1 within buffer
    float InputPeak() const { return inPeak_; }
    bool  SpeedOnOctave() const { return speedOnOct_; }
    float RateBlip() const { return rateBlip_; }
    bool  FeedbackActive() const { return fb_ > 0.f; }
    bool  ReverbActive() const { return verbAmt_ > 0.f; }
    float BeatFlash() const { return beatFlash_; }
    float BufferSeconds() const { return bufLen_ * invSr_; }
    float BeatSeconds() const { return (float)(beatSamples_ * invSr_); }
    int   ActiveGrains() const { return activeCount_; }

  private:
    // ============================================================= types
    struct Grain
    {
        bool     active = false;
        bool     reversed = false;
        double   pos = 0;
        float    inc = 1.f;
        float    phase = 0.f, phaseInc = 0.f;
        float    gL = 1.f, gR = 1.f;
        float    winMix = 0.f, eps = 0.1f;
        uint8_t  winA = 0, winB = 0;
    };
    static constexpr int kWinTab = 512;

    // ============================================================== rng
    inline uint32_t Xs()
    {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return rng_;
    }
    inline float Rnd() { return (Xs() >> 8) * (1.f / 16777216.f); }
    inline int RandInt(int lo, int hi)
    {
        int v = lo + (int)(Rnd() * (float)(hi - lo + 1));
        return v > hi ? hi : v;
    }
    static inline float SoftClip(float x)
    {
        const float t = 0.9f;
        if(x > t)
            return t + (1.f - t) * tanhf((x - t) / (1.f - t));
        if(x < -t)
            return -t - (1.f - t) * tanhf((-x - t) / (1.f - t));
        return x;
    }

    // ============================================================ tables
    void BuildTables()
    {
        for(int i = 0; i <= kWinTab; ++i)
        {
            float t = (float)i / (float)kWinTab;
            win_[0][i] = 0.54f - 0.46f * cosf(6.2831853f * t); // Hamming
            win_[1][i] = t;                                    // Up ramp
            win_[2][i] = 1.f - fabsf(2.f * t - 1.f);           // Triangle
            win_[3][i]
                = (expf(-6.f * t) - expf(-6.f)) / (1.f - expf(-6.f)); // Exp down
            win_[4][i] = 1.f;                                  // Square
        }
    }
    void BuildRatios()
    {
        static const float all[11]
            = {1.f / 8, 1.f / 4, 1.f / 3, 1.f / 2, 1.f / 1.5f, 1.f,
               1.5f,    2.f,     3.f,     4.f,     8.f};
        nRatios_ = 0;
        for(int i = 0; i < 11; ++i)
        {
            if(!cfg::kDottedNotes && (i == 4 || i == 6))
                continue;
            ratios_[nRatios_++] = all[i];
        }
    }

    // ===================================================== buffer handling
    void UpdateBufferLength()
    {
        double len;
        switch(bufMode_)
        {
            case BufferMode::Beats8: len = 8.0 * beatSamples_; break;
            case BufferMode::Beats4: len = 4.0 * beatSamples_; break;
            default: len = cfg::kFixedBufferSec * sr_; break;
        }
        len = std::min(std::max(len, 0.25 * sr_), (double)cap_ - 32.0);
        targetBufLen_ = (uint32_t)len;
    }
    void UpdateAnchor()
    {
        bool need = lock_ || freeze_;
        if(need && !anchored_)
        {
            anchored_  = true;
            anchorPos_ = wpos_;
        }
        else if(!need)
            anchored_ = false;
    }
    void ChunkClear()
    {
        if(clearLeft_ == 0)
            return;
        uint32_t n = std::min<uint32_t>(64, clearLeft_);
        for(uint32_t i = 0; i < n; ++i)
        {
            bufL_[clearPos_] = 0.f;
            bufR_[clearPos_] = 0.f;
            if(++clearPos_ >= bufLen_)
                clearPos_ = 0;
        }
        clearLeft_ -= n;
    }

    // ================================================================ clock
    void HandleClockEdge(bool external)
    {
        uint64_t& last    = external ? lastExt_ : lastTap_;
        bool      havePrev = last != 0;
        double    per      = (double)(sampleCount_ - last);
        bool      valid = havePrev && per >= 48.0 && per <= 4.0 * sr_;
        last            = sampleCount_;
        if(external)
            extSeen_ = sampleCount_;

        if(valid)
        {
            double rel = fabs(per - beatSamples_) / beatSamples_;
            if(rel < 0.08)
                beatSamples_ += 0.35 * (per - beatSamples_);
            else
                beatSamples_ = per;
            invBeat_ = 1.0 / beatSamples_;
            UpdateBufferLength();
            double r = floor(beatPos_ + 0.5);
            if(r >= 24.0)
                r -= 24.0;
            beatPos_ = r;
        }
        else
        {
            beatPos_ = 0.0;
            lastIdx_ = -1; // forces a grain on the next sample (Quantized)
        }
        lastBeat_  = (int)beatPos_;
        clockOut_  = (int)(0.005f * sr_);
        beatFlash_ = 1.f;

        if(cfg::kResetClockInFree && clockMode_ == ClockMode::Free)
        {
            genPhase_ = 0.f;
            if(genMode_ == GenMode::Erode)
                OnTick();
        }
    }

    void UpdateRate()
    {
        if(clockMode_ == ClockMode::Free)
        {
            genFreq_ = cfg::kRateMinHz
                       * powf(cfg::kRateMaxHz / cfg::kRateMinHz,
                              Clamp01(grain_.rate));
            grainPeriod_ = sr_ / genFreq_;
        }
        else
        {
            float pos = Clamp01(grain_.rate) * nRatios_;
            int   idx = Clamp((float)(int)pos, 0.f, (float)(nRatios_ - 1));
            if(ratioIdx_ >= 0 && pos > ratioIdx_ - 0.15f
               && pos < ratioIdx_ + 1.15f)
                idx = ratioIdx_; // hysteresis
            if(idx != ratioIdx_)
            {
                ratioIdx_  = idx;
                ratio_     = ratios_[idx];
                rateBlip_  = 1.f;
                lastIdx_   = (int)floor(beatPos_ * ratio_ + 1e-9);
            }
            grainPeriod_ = (float)(beatSamples_ / ratio_);
        }
    }

    void AdvanceClock()
    {
        beatPos_ += invBeat_;
        if(beatPos_ >= 24.0)
            beatPos_ -= 24.0;
        int bi = (int)beatPos_;
        if(bi != lastBeat_)
        {
            lastBeat_ = bi;
            bool extActive
                = extSeen_ != 0 && (double)(sampleCount_ - extSeen_) < 2.5 * beatSamples_;
            if(!extActive)
            {
                clockOut_  = (int)(0.005f * sr_);
                beatFlash_ = 1.f;
            }
        }
        beatFlash_ *= 0.9993f;

        if(clockMode_ == ClockMode::Quantized)
        {
            int idx = (int)floor(beatPos_ * ratio_ + 1e-9);
            if(idx != lastIdx_)
            {
                lastIdx_ = idx;
                if(genMode_ == GenMode::Erode)
                    OnTick();
            }
        }
        else
        {
            genPhase_ += genFreq_ * invSr_;
            if(genPhase_ >= 1.f)
            {
                genPhase_ -= 1.f;
                if(genPhase_ >= 1.f)
                    genPhase_ = 0.f;
                if(genMode_ == GenMode::Erode)
                    OnTick();
            }
        }
    }

    void DetectOnset(float lvl)
    {
        shearEnv_ = lvl > shearEnv_ ? lvl : shearEnv_ * shearDecay_;
        if(shearHold_ > 0)
            --shearHold_;
        if(shearArmed_ && shearEnv_ > cfg::kShearThreshold && shearHold_ == 0)
        {
            shearArmed_ = false;
            shearHold_  = (int)std::max(0.005f * sr_, grainPeriod_);
            OnTick();
        }
        else if(!shearArmed_ && shearEnv_ < 0.5f * cfg::kShearThreshold)
            shearArmed_ = true;
    }

    // ========================================================== distribute
    bool RhythmQuantized() const
    {
        return clockMode_ == ClockMode::Quantized
               && kSkyScales[(int)sky_] != Unquantized;
    }
    void Schedule(float delay)
    {
        if(delay < 1.f)
        {
            Spawn();
            return;
        }
        for(int i = 0; i < cfg::kMaxPending; ++i)
            if(pending_[i] == 0)
            {
                pending_[i] = (int32_t)delay;
                ++pendingCount_;
                return;
            }
    }
    void ServicePending()
    {
        if(pendingCount_ == 0)
            return;
        for(int i = 0; i < cfg::kMaxPending; ++i)
            if(pending_[i] > 0 && --pending_[i] == 0)
            {
                --pendingCount_;
                Spawn();
            }
    }
    void OnTick()
    {
        const float p = grain_.distribute;
        if(p < 0.01f || Rnd() >= p)
        {
            Spawn();
            return;
        }
        const float per = grainPeriod_;
        if(!RhythmQuantized())
        {
            Schedule(Rnd() * per * p); // free: random deviation
            return;
        }
        // quantised rhythmic variations: rest, off-beat, ratchets 2/3/4
        int n = 1 + (int)ceilf(p * 4.f);
        int v = std::min(n - 1, (int)(Rnd() * n));
        switch(v)
        {
            case 0: break; // rest
            case 1: Schedule(per * 0.5f); break;
            default:
            {
                int r = v; // 2,3,4
                Spawn();
                for(int k = 1; k < r; ++k)
                    Schedule(per * (float)k / (float)r);
            }
        }
    }

    // ============================================================= pitch
    const Scale& ActiveScale() const
    {
        ScaleId id = kSkyScales[(int)sky_];
        return id == Unquantized ? kScaleTable[Chromatic] : kScaleTable[id];
    }
    bool PitchQuantized() const { return kSkyScales[(int)sky_] != Unquantized; }

    void UpdatePitchBase()
    {
        float x = (grain_.speed - 0.5f) * 2.f;
        float ax = fabsf(x);
        x = ax < 0.02f ? 0.f : (x < 0 ? -1.f : 1.f) * (ax - 0.02f) / 0.98f;
        float st = x * 24.f + grain_.speedCvOct * 12.f;
        st       = Clamp(st, -36.f, 36.f);
        if(PitchQuantized())
        {
            speedDeg_  = SemiToNearestDeg(ActiveScale(), st);
            speedSemi_ = DegToSemi(ActiveScale(), speedDeg_);
        }
        else
        {
            speedDeg_  = 0;
            speedSemi_ = st;
        }
        speedKnobSemi_ = st;
        speedOnOct_    = fabsf(remainderf(speedSemi_, 12.f)) < 0.05f;
    }

    void MelodicOffset(float q, int& degOff)
    {
        const int n = ActiveScale().n;
        if(!melActive_)
        {
            if(Rnd() < q)
            {
                melActive_   = true;
                melType_     = Rnd() < 0.6f ? 0 : 1;
                melLen_      = 3 + (int)(Rnd() * 6.f);
                melStep_     = 0;
                melDir_      = std::min(2, (int)(Rnd() * 3.f));
                melBase_     = RandInt(-n, n / 2);
                melTrillInt_ = 1 + (Rnd() < 0.5f ? 0 : 1);
            }
            else
            {
                degOff = RandInt(-n, n);
                return;
            }
        }
        if(melType_ == 0)
        {
            static const int8_t ud[6]  = {0, 1, 2, 3, 2, 1};
            static const float  fr[4]  = {0.f, 0.286f, 0.571f, 1.f};
            int                 k      = melStep_;
            int idx = melDir_ == 0 ? k % 4 : (melDir_ == 1 ? 3 - (k % 4) : ud[k % 6]);
            degOff  = melBase_ + (int)lroundf(fr[idx] * n);
        }
        else
            degOff = melBase_ + ((melStep_ & 1) ? melTrillInt_ : 0);
        if(++melStep_ >= melLen_)
            melActive_ = false;
    }

    float ComputePitchSemis()
    {
        const float s = grain_.structure;
        int         degOff  = 0;
        float       semiOff = 0.f;
        const int   n       = ActiveScale().n;
        const bool  quant   = PitchQuantized();

        if(s >= 0.01f)
        {
            if(s < 0.33f) // semitone shifts
            {
                int r   = 1 + (int)(((s - 0.01f) / 0.32f) * 2.99f);
                semiOff = (float)RandInt(-r, r);
            }
            else if(s < 0.45f) // octaves join in
            {
                float pOct = (s - 0.33f) / 0.12f;
                if(Rnd() < pOct)
                    semiOff = 12.f * (float)(Rnd() < 0.5f ? RandInt(-2, -1) : RandInt(1, 2));
                else
                    semiOff = (float)RandInt(-3, 3);
            }
            else if(s < 0.55f) // octaves only
                semiOff = 12.f * (float)RandInt(-2, 2);
            else if(s < 0.65f) // any note of the sky scale
            {
                if(quant)
                    degOff = RandInt(-2 * n, 2 * n);
                else
                    semiOff = (Rnd() * 2.f - 1.f) * 24.f;
            }
            else // melodic events
                MelodicOffset((s - 0.65f) / 0.35f, degOff);
        }
        if(s < 0.65f)
            melActive_ = false;

        float st;
        if(quant)
            st = DegToSemi(ActiveScale(), speedDeg_ + degOff) + semiOff;
        else
            st = speedSemi_ + (float)degOff + semiOff;
        return Clamp(st, -36.f, 36.f);
    }

    // ============================================================== grains
    void Spawn()
    {
        const Params& P = grain_;

        // --- length / direction
        float dev  = P.size - 0.5f;
        float adev = fabsf(dev);
        const float dead = 0.015f;
        float t = adev < dead ? 0.f : std::min(1.f, (adev - dead) / (0.5f - dead));
        bool  reversed = dev < 0.f;
        float periodSec = grainPeriod_ * invSr_;
        float sMax = std::min(cfg::kMaxGrainSec, cfg::kSizeToPeriod * periodSec);
        float sMin = std::min(cfg::kMinGrainSec, sMax);
        float lenSec = sMin * powf(sMax / sMin, t);
        float L      = std::max(32.f, lenSec * sr_);
        if(whirlMode_ != WhirlMode::Stereo && Rnd() < P.whirl)
            reversed = !reversed;

        // --- pitch
        float st    = ComputePitchSemis();
        float ratio = exp2f(st * (1.f / 12.f));

        // --- position (distance behind the reference point, in samples)
        const float maxAvail = (float)bufLen_ - 16.f;
        const float margin   = 4.f;
        float aMin, aMax;
        if(!anchored_)
        {
            if(!reversed)
            {
                aMin = std::max(0.f, ratio - 1.f);
                aMax = std::max(0.f, 1.f - ratio);
            }
            else
            {
                aMin = 0.f;
                aMax = 1.f + ratio;
            }
        }
        else
        {
            aMin = reversed ? 0.f : ratio;
            aMax = reversed ? ratio : 0.f;
        }
        float aSum = aMin + aMax;
        if(aSum > 0.f)
            L = std::max(32.f, std::min(L, (maxAvail - margin) / aSum));
        float minD = margin + aMin * L;
        float maxD = std::max(minD, maxAvail - aMax * L);

        float zoneS  = Clamp01(P.zone) * maxAvail;
        float driftS = (Rnd() * 2.f - 1.f) * P.drift * maxAvail;
        if(RhythmQuantized())
        {
            float grid = (float)(beatSamples_ * 0.5);
            zoneS      = floorf(zoneS / grid + 0.5f) * grid;
            driftS     = floorf(driftS / grid + 0.5f) * grid;
        }
        float d0 = fabsf(zoneS + driftS); // reflect at "now"
        if(d0 > maxAvail)
            d0 = std::max(0.f, 2.f * maxAvail - d0);
        d0 = Clamp(d0, minD, maxD);

        double ref = anchored_ ? (double)anchorPos_ : (double)wpos_;
        double pos = ref - (double)d0;
        double N   = (double)bufLen_;
        pos        = fmod(fmod(pos, N) + N, N);

        // --- stereo / gain
        float pan = 0.f;
        if(whirlMode_ != WhirlMode::Reverse && P.whirl > 0.001f)
            pan = (Rnd() * 2.f - 1.f) * P.whirl;
        float gL = pan > 0.f ? cosf(pan * 1.5707963f) : 1.f;
        float gR = pan < 0.f ? cosf(-pan * 1.5707963f) : 1.f;
        float overlap = std::max(1.f, lenSec / std::max(periodSec, 1e-6f));
        float norm    = 1.f / sqrtf(overlap);

        // --- window
        float wx = Clamp01(P.window) * 4.f;
        int   wa = std::min(4, (int)wx);

        Grain* g = nullptr;
        for(auto& c : grains_)
            if(!c.active)
            {
                g = &c;
                break;
            }
        if(!g) // steal the oldest
        {
            float best = -1.f;
            for(auto& c : grains_)
                if(c.phase > best)
                {
                    best = c.phase;
                    g    = &c;
                }
            --activeCount_;
        }
        g->active   = true;
        g->reversed = reversed;
        g->pos      = pos;
        g->inc      = reversed ? -ratio : ratio;
        g->phase    = 0.f;
        g->phaseInc = 1.f / L;
        g->gL       = gL * norm;
        g->gR       = gR * norm;
        g->winA     = (uint8_t)wa;
        g->winB     = (uint8_t)std::min(4, wa + 1);
        g->winMix   = wx - (float)wa;
        g->eps      = std::min(0.25f, 0.002f * sr_ / L);
        ++activeCount_;

        flash_     = 1.f;
        lastPos_   = Clamp01(d0 / maxAvail);
        cv2_       = Rnd();
        grainGate_ = (int)std::max(
            1.f, std::min(std::min(0.5f * L, 0.010f * sr_), 0.5f * grainPeriod_));
    }

    inline void ReadH2(double pos, float& l, float& r) const
    {
        const int32_t n  = (int32_t)bufLen_;
        int32_t       i  = (int32_t)pos;
        float         f  = (float)(pos - (double)i);
        int32_t       im = i - 1 < 0 ? i - 1 + n : i - 1;
        int32_t       i1 = i + 1 >= n ? i + 1 - n : i + 1;
        int32_t       i2 = i + 2 >= n ? i + 2 - n : i + 2;
        l = Hermite(bufL_[im], bufL_[i], bufL_[i1], bufL_[i2], f);
        r = Hermite(bufR_[im], bufR_[i], bufR_[i1], bufR_[i2], f);
    }
    static inline float Hermite(float xm1, float x0, float x1, float x2, float f)
    {
        float c = (x1 - xm1) * 0.5f;
        float v = x0 - x1;
        float w = c + v;
        float a = w + v + (x2 - x0) * 0.5f;
        float b = w + a;
        return ((a * f - b) * f + c) * f + x0;
    }
    inline float WinAt(const Grain& g, float t) const
    {
        float   fi = t * kWinTab;
        int     i  = (int)fi;
        float   f  = fi - (float)i;
        if(i >= kWinTab)
        {
            i = kWinTab - 1;
            f = 1.f;
        }
        const float* a  = win_[g.winA];
        const float* b  = win_[g.winB];
        float        wa = a[i] + (a[i + 1] - a[i]) * f;
        float        wb = b[i] + (b[i + 1] - b[i]) * f;
        return wa + (wb - wa) * g.winMix;
    }

    void RenderGrains(float& l, float& r)
    {
        const double N = (double)bufLen_;
        for(auto& g : grains_)
        {
            if(!g.active)
                continue;
            float t  = g.phase;
            float w  = WinAt(g, g.reversed ? 1.f - t : t);
            w *= std::min(1.f, t / g.eps) * std::min(1.f, (1.f - t) / g.eps);
            float sl, sr;
            ReadH2(g.pos, sl, sr);
            l += sl * w * g.gL;
            r += sr * w * g.gR;

            g.pos += g.inc;
            if(g.pos >= N || g.pos < 0.0)
            {
                g.pos = fmod(g.pos, N);
                if(g.pos < 0.0)
                    g.pos += N;
            }
            g.phase += g.phaseInc;
            if(g.phase >= 1.f)
            {
                g.active = false;
                --activeCount_;
            }
        }
    }

    void Compress(float& l, float& r)
    {
        float det  = std::max(fabsf(l), fabsf(r));
        float coef = det > compEnv_ ? compAtk_ : compRel_;
        compEnv_ += coef * (det - compEnv_);
        if(compEnv_ > cfg::kCompThreshold)
        {
            float gain = (cfg::kCompThreshold
                          + (compEnv_ - cfg::kCompThreshold) / cfg::kCompRatio)
                         / compEnv_;
            l *= gain;
            r *= gain;
        }
    }

    // ================================================================ dune
    void UpdateDune()
    {
        // Whirl = speed, Distribute = steppiness, Drift = direction flips
        duneFreq_ = 0.03f * powf(600.f, Clamp01(live_.whirl));
        float d   = Clamp01(live_.distribute);
        duneMorph_ = std::min(1.f, d / 0.2f);
        duneSteps_ = d <= 0.2f
                         ? 32
                         : std::max(2, (int)lroundf(32.f * powf(3.f / 32.f, (d - 0.2f) / 0.8f)));
        duneDriftP_ = Clamp01(live_.drift);
    }
    void StepDune()
    {
        dunePhase_ += duneFreq_ * invSr_;
        if(dunePhase_ >= 1.f)
        {
            dunePhase_ -= 1.f;
            if(Rnd() < duneDriftP_)
                duneDown_ = !duneDown_;
        }
        float ramp    = duneDown_ ? 1.f - dunePhase_ : dunePhase_;
        float stepped = floorf(ramp * duneSteps_) / (float)(duneSteps_ - 1);
        stepped       = std::min(1.f, stepped);
        duneOut_      = ramp + (stepped - ramp) * duneMorph_;
    }

    // ============================================================= members
    float  sr_ = 48000.f, invSr_ = 1.f / 48000.f;
    float *bufL_ = nullptr, *bufR_ = nullptr;
    size_t cap_ = 0;
    uint32_t bufLen_ = 48000, targetBufLen_ = 48000, wpos_ = 0;
    uint32_t anchorPos_ = 0;
    bool     anchored_ = false, lock_ = false, freeze_ = false;
    uint32_t clearLeft_ = 0, clearPos_ = 0;

    Params live_, grain_;
    GenMode    genMode_   = GenMode::Erode;
    ClockMode  clockMode_ = ClockMode::Free;
    SkyMode    sky_       = SkyMode::Dawn;
    WhirlMode  whirlMode_ = WhirlMode::Stereo;
    BufferMode bufMode_   = BufferMode::Beats8;

    // clock
    uint64_t sampleCount_ = 0, lastExt_ = 0, lastTap_ = 0, extSeen_ = 0;
    double   beatSamples_ = 24000.0, invBeat_ = 1.0 / 24000.0, beatPos_ = 0.0;
    int      lastBeat_ = 0, lastIdx_ = -1, ratioIdx_ = -1, nRatios_ = 11;
    float    ratios_[11], ratio_ = 1.f;
    float    genPhase_ = 0.f, genFreq_ = 4.f, grainPeriod_ = 12000.f;

    // scheduling
    int32_t pending_[cfg::kMaxPending];
    int     pendingCount_ = 0;
    float   shearEnv_ = 0.f, shearDecay_ = 0.999f;
    int     shearHold_ = 0;
    bool    shearArmed_ = true;

    // pitch state
    int   speedDeg_ = 0;
    float speedSemi_ = 0.f, speedKnobSemi_ = 0.f;
    bool  speedOnOct_ = true;
    bool  melActive_ = false;
    int   melType_ = 0, melLen_ = 0, melStep_ = 0, melDir_ = 0, melBase_ = 0,
          melTrillInt_ = 1;

    Grain grains_[cfg::kMaxGrains];
    int   activeCount_ = 0;
    float win_[5][kWinTab + 1];

    // gains / fx
    float inGain_ = 1.f, dryGain_ = 1.f, wetGain_ = 0.f;
    float fb_ = 0.f, verbAmt_ = 0.f;
    float compEnv_ = 0.f, compAtk_ = 0.01f, compRel_ = 0.001f;
    Reverb verb_;

    // dune / ui
    float dunePhase_ = 0.f, duneFreq_ = 0.1f, duneMorph_ = 0.f, duneDriftP_ = 0.f;
    float duneOut_ = 0.f;
    int   duneSteps_ = 32;
    bool  duneDown_ = false;
    float cv2_ = 0.f, flash_ = 0.f, lastPos_ = 0.f, inPeak_ = 0.f;
    float rateBlip_ = 0.f, beatFlash_ = 0.f;
    int   grainGate_ = 0, clockOut_ = 0;

    uint32_t rng_ = 1;
};

} // namespace gran