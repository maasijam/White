// plateau_reverb.h
//
// Float / Daisy port of "Plateau" by Valley Audio Soft (Dale Johnson),
// which is based on Jon Dattorro's 1997 plate reverb.
//   Original: https://github.com/ValleyAudio/ValleyRackFree/tree/main/src/Plateau
//   License : GPL-3.0-or-later (derived work -> the firmware must be GPL as well)
//
// Differences to the original
//  * float instead of double, int32 instead of int64
//  * no std::vector / no heap: all delay memory is handed in by the caller
//    (put it in SDRAM, see PlateauReverb::kRequiredFloats)
//  * fixed maximum sample rate (kMaxSampleRate) because buffers are static
//  * "Clear" wipes the buffers in small slices over several audio blocks
//    instead of one big memset inside a single sample (would underrun on SDRAM)
//  * LFO sample rate is really set to the engine sample rate
//    (the original tank kept the LFOs at 44.1 kHz)
//  * all controls are normalized 0..1 (knob + CV already summed) and are mapped
//    to the original Plateau ranges inside PlateauReverb::SetControls()
#pragma once

#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>

namespace plateau
{
// ---------------------------------------------------------------------------
// Constants / static memory layout
// ---------------------------------------------------------------------------
constexpr float kTwoPi              = 6.28318530717958647692f;
constexpr float kMaxSampleRate      = 48000.f;
constexpr float kDattorroSampleRate = 29761.f;
constexpr float kMaxTimeScale       = 4.f;   // "sizeMax" of Plateau
constexpr float kMaxModDepth        = 16.f;
constexpr float kLfoMaxExcursion    = 16.f;
constexpr float kMaxPreDelaySec     = 0.5f;
constexpr float kDefaultModDepth    = 0.03125f; // Plateau default (0.5 of 16)
constexpr float kCvLfoBaseHz        = 0.1f;     // x speed multiplier 1..100
/** true: fade the wet signal out/in around the tuned<->normal switch and jump
 *  the size instantly. false: size glides (smoothed) like any other change. */
constexpr bool  kDuckOnTunedSwitch  = true;
constexpr float kMaxScale           = kMaxSampleRate / kDattorroSampleRate;

constexpr int32_t kMaxTap = static_cast<int32_t>(2974.f * kMaxScale) + 2;
constexpr int32_t kModPad
    = static_cast<int32_t>(kLfoMaxExcursion * kMaxModDepth * kMaxScale) + 4;

constexpr int32_t TankLen(float base)
{
    return static_cast<int32_t>(kMaxScale * base * kMaxTimeScale) + kMaxTap
           + kModPad;
}
constexpr int32_t InApfLen(float base)
{
    return static_cast<int32_t>(8.f * base * kMaxScale) + 2;
}

constexpr int32_t kLenLApf1 = TankLen(672.f);
constexpr int32_t kLenLDel1 = TankLen(4453.f);
constexpr int32_t kLenLApf2 = TankLen(1800.f);
constexpr int32_t kLenLDel2 = TankLen(3720.f);
constexpr int32_t kLenRApf1 = TankLen(908.f);
constexpr int32_t kLenRDel1 = TankLen(4217.f);
constexpr int32_t kLenRApf2 = TankLen(2656.f);
constexpr int32_t kLenRDel2 = TankLen(3163.f);

constexpr size_t kTankFloats = kLenLApf1 + kLenLDel1 + kLenLApf2 + kLenLDel2
                               + kLenRApf1 + kLenRDel1 + kLenRApf2 + kLenRDel2;

constexpr int32_t kLenIn1 = InApfLen(141.f);
constexpr int32_t kLenIn2 = InApfLen(107.f);
constexpr int32_t kLenIn3 = InApfLen(379.f);
constexpr int32_t kLenIn4 = InApfLen(277.f);
constexpr int32_t kLenPre
    = static_cast<int32_t>(kMaxPreDelaySec * kMaxSampleRate) + 2;

constexpr int32_t kOutputTaps[7] = {266, 2974, 1913, 1996, 1990, 187, 1066};

constexpr size_t kRequiredFloats
    = kTankFloats + kLenIn1 + kLenIn2 + kLenIn3 + kLenIn4 + kLenPre;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
inline float Clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

/** Anti-denormal: values below -360 dB are set to exactly 0.
 *  Without it a frozen tank (decay = 1) keeps circulating denormal numbers
 *  forever, which makes the FPU extremely slow (-> audio dropouts). */
inline float Flush(float x)
{
    return fabsf(x) < 1e-18f ? 0.f : x;
}

/** One-pole smoothing that snaps onto the target (no endless denormal tail) */
inline void Slew(float& x, float target, float coef)
{
    x += coef * (target - x);
    if(fabsf(target - x) < 1e-7f)
        x = target;
}

/** Pitch (0..10, 5 = 440 Hz) -> frequency, same as Plateau */
inline float PitchToFreq(float pitch)
{
    return 440.f * powf(2.f, pitch - 5.f);
}

/** Piecewise tanh approximation from Plateau (NonLinear.hpp), drive = 1 */
inline float SoftClip(float x)
{
    if(x < -1.25f)
        return -1.f;
    if(x < -0.75f)
        return -(x * (2.5f + x) + 0.5625f);
    if(x > 1.25f)
        return 1.f;
    if(x > 0.75f)
        return x * (2.5f - x) - 0.5625f;
    return x;
}

// ---------------------------------------------------------------------------
// Delay line (linear interpolation) on external memory
// ---------------------------------------------------------------------------
class DelayLine
{
  public:
    void Init(float* buffer, int32_t length)
    {
        buf_ = buffer;
        len_ = length;
        w_   = 0;
        t_   = 0;
        f_   = 0.f;
        input = output = 0.f;
    }

    inline void SetDelayTime(float d)
    {
        if(d >= static_cast<float>(len_))
            d = static_cast<float>(len_ - 1);
        if(d < 0.f)
            d = 0.f;
        t_ = static_cast<int32_t>(d);
        f_ = d - static_cast<float>(t_);
    }

    inline void Process()
    {
        buf_[w_] = Flush(input);
        int32_t r = w_ - t_;
        if(r < 0)
            r += len_;
        if(++w_ == len_)
            w_ = 0;
        int32_t u = r - 1;
        if(u < 0)
            u += len_;
        const float a = buf_[r];
        output        = a + f_ * (buf_[u] - a);
    }

    inline float Tap(int32_t i) const
    {
        int32_t j = w_ - i;
        if(j < 0)
            j += len_;
        return buf_[j];
    }

    void ResetState() { input = output = 0.f; }

    float input  = 0.f;
    float output = 0.f;

  private:
    float*  buf_ = nullptr;
    int32_t len_ = 1;
    int32_t w_   = 0;
    int32_t t_   = 0;
    float   f_   = 0.f;
};

class AllpassFilter
{
  public:
    void Init(float* buf, int32_t len, float initDelay = 0.f, float gain = 0.f)
    {
        delay.Init(buf, len);
        delay.SetDelayTime(initDelay);
        gain_ = gain;
        ResetState();
    }
    inline float Process(float in)
    {
        inSum_       = in + delay.output * gain_;
        output       = delay.output - inSum_ * gain_;
        delay.input  = inSum_;
        delay.Process();
        return output;
    }
    void  SetGain(float g) { gain_ = Clampf(g, -1.f, 1.f); }
    void  ResetState()
    {
        output = inSum_ = 0.f;
        delay.ResetState();
    }

    float     output = 0.f;
    DelayLine delay;

  private:
    float gain_  = 0.f;
    float inSum_ = 0.f;
};

// ---------------------------------------------------------------------------
// One pole filters
// ---------------------------------------------------------------------------
class OnePoleLP
{
  public:
    void Init(float sr, float fc)
    {
        sr_ = sr;
        fc_ = -1.f;
        SetCutoff(fc);
        ResetState();
    }
    void SetCutoff(float fc)
    {
        fc = Clampf(fc, 1.f, 0.49f * sr_);
        if(fc == fc_)
            return;
        fc_ = fc;
        b_  = expf(-kTwoPi * fc_ / sr_);
        a_  = 1.f - b_;
    }
    void SetSampleRate(float sr)
    {
        const float fc = fc_ > 0.f ? fc_ : 1000.f;
        sr_            = sr;
        fc_            = -1.f;
        SetCutoff(fc);
    }
    inline float Process(float in)
    {
        z_ = Flush(a_ * in + b_ * z_);
        return z_;
    }
    void ResetState() { z_ = 0.f; }

  private:
    float sr_ = 48000.f, fc_ = -1.f, a_ = 1.f, b_ = 0.f, z_ = 0.f;
};

class OnePoleHP
{
  public:
    void Init(float sr, float fc)
    {
        sr_ = sr;
        fc_ = -1.f;
        SetCutoff(fc);
        ResetState();
    }
    void SetCutoff(float fc)
    {
        fc = Clampf(fc, 1.f, 0.49f * sr_);
        if(fc == fc_)
            return;
        fc_ = fc;
        b1_ = expf(-kTwoPi * fc_ / sr_);
        a0_ = 0.5f * (1.f + b1_);
    }
    void SetSampleRate(float sr)
    {
        const float fc = fc_ > 0.f ? fc_ : 20.f;
        sr_            = sr;
        fc_            = -1.f;
        SetCutoff(fc);
        ResetState();
    }
    inline float Process(float in)
    {
        const float y = Flush(a0_ * (in - x1_) + b1_ * y1_);
        x1_           = in;
        y1_           = y;
        return y;
    }
    void ResetState() { x1_ = y1_ = 0.f; }

  private:
    float sr_ = 48000.f, fc_ = -1.f, a0_ = 1.f, b1_ = 0.f, x1_ = 0.f, y1_ = 0.f;
};

// ---------------------------------------------------------------------------
// Tri/Saw LFO with variable reverse point (Plateau "mod shape")
// ---------------------------------------------------------------------------
class TriSawLFO
{
  public:
    void Init(float sr, float freq, float startPhase)
    {
        sr_     = sr;
        step_   = startPhase;
        rising_ = true;
        last_   = 0.f;
        SetRevPoint(0.5f);
        SetFrequency(freq);
    }
    void SetSampleRate(float sr)
    {
        sr_       = sr;
        stepSize_ = freq_ / sr_;
    }
    void SetFrequency(float f)
    {
        freq_     = f;
        stepSize_ = freq_ / sr_;
    }
    void SetRevPoint(float r)
    {
        rev_      = Clampf(r, 0.0001f, 0.999f);
        riseRate_ = 1.f / rev_;
        fallRate_ = -1.f / (1.f - rev_);
    }
    inline float Process()
    {
        if(step_ > 1.0)
            step_ -= 1.0;
        // Derived from the phase every sample (stateless): stays within -1..1
        // even if the shape (reverse point) is changed in the middle of a cycle.
        rising_ = step_ < rev_;

        const float s = static_cast<float>(step_);
        float       o = rising_ ? s * riseRate_ : s * fallRate_ - fallRate_;
        step_ += stepSize_;
        last_ = o * 2.f - 1.f;
        return last_;
    }

    /** Last output (-1..1) and whether the LFO is in its rising phase */
    float Value() const { return last_; }
    bool  Rising() const { return rising_; }

  private:
    double step_     = 0.0; // double: tiny increments (0.1 Hz / 48 kHz)
    double stepSize_ = 0.0;
    float  sr_ = 48000.f, freq_ = 1.f, rev_ = 0.5f;
    float  riseRate_ = 2.f, fallRate_ = -2.f;
    bool   rising_ = true;
    float  last_   = 0.f;
};

// ---------------------------------------------------------------------------
// Dattorro tank
// ---------------------------------------------------------------------------
class Dattorro1997Tank
{
  public:
    static constexpr size_t kFloats = kTankFloats;

    void Init(float sampleRate, float* mem)
    {
        float* p = mem;
        auto   take = [&](int32_t n) {
            float* r = p;
            p += n;
            return r;
        };
        leftApf1_.Init(take(kLenLApf1), kLenLApf1);
        leftDelay1_.Init(take(kLenLDel1), kLenLDel1);
        leftApf2_.Init(take(kLenLApf2), kLenLApf2);
        leftDelay2_.Init(take(kLenLDel2), kLenLDel2);
        rightApf1_.Init(take(kLenRApf1), kLenRApf1);
        rightDelay1_.Init(take(kLenRDel1), kLenRDel1);
        rightApf2_.Init(take(kLenRApf2), kLenRApf2);
        rightDelay2_.Init(take(kLenRDel2), kLenRDel2);

        leftHighCut_.Init(sampleRate, 10000.f);
        rightHighCut_.Init(sampleRate, 10000.f);
        leftLowCut_.Init(sampleRate, 20.f);
        rightLowCut_.Init(sampleRate, 20.f);
        leftOutDc_.Init(sampleRate, 20.f);
        rightOutDc_.Init(sampleRate, 20.f);

        lfo1_.Init(sampleRate, kLfo1Freq, 0.f);
        lfo2_.Init(sampleRate, kLfo2Freq, 0.25f);
        lfo3_.Init(sampleRate, kLfo3Freq, 0.5f);
        lfo4_.Init(sampleRate, kLfo4Freq, 0.75f);

        SetSampleRate(sampleRate);
        SetDiffusion(10.f);
        SetDecay(0.5f);
        SetModDepth(0.f);
    }

    void SetSampleRate(float sr)
    {
        if(sr > kMaxSampleRate)
            sr = kMaxSampleRate;
        if(sr < 8000.f)
            sr = 8000.f;
        sampleRate_      = sr;
        sampleRateScale_ = sr / kDattorroSampleRate;
        fadeStep_        = 1.f / sr; // as in the original: 1 s cross fade

        leftOutDc_.SetSampleRate(sr);
        rightOutDc_.SetSampleRate(sr);
        leftHighCut_.SetSampleRate(sr);
        rightHighCut_.SetSampleRate(sr);
        leftLowCut_.SetSampleRate(sr);
        rightLowCut_.SetSampleRate(sr);
        lfo1_.SetSampleRate(sr);
        lfo2_.SetSampleRate(sr);
        lfo3_.SetSampleRate(sr);
        lfo4_.SetSampleRate(sr);

        for(size_t i = 0; i < 7; ++i)
            taps_[i] = static_cast<int32_t>(
                static_cast<float>(kOutputTaps[i]) * sampleRateScale_);
        SetTimeScale(timeScale_);
        SetModDepth(modDepth_);
    }

    inline void Process(float leftIn, float rightIn, float& outL, float& outR)
    {
        TickModulation();
        decay_ = frozen_ ? 1.f : decayParam_;

        leftSum_ += leftIn;
        rightSum_ += rightIn;

        // left half
        leftDelay1_.input = leftApf1_.Process(leftSum_);
        leftDelay1_.Process();
        const float lLow
            = leftLowCut_.Process(leftHighCut_.Process(leftDelay1_.output));
        leftDelay2_.input = leftApf2_.Process(
            (leftDelay1_.output * (1.f - fade_) + lLow * fade_) * decay_);
        leftDelay2_.Process();

        // right half
        rightDelay1_.input = rightApf1_.Process(rightSum_);
        rightDelay1_.Process();
        const float rLow
            = rightLowCut_.Process(rightHighCut_.Process(rightDelay1_.output));
        rightDelay2_.input = rightApf2_.Process(
            (rightDelay1_.output * (1.f - fade_) + rLow * fade_) * decay_);
        rightDelay2_.Process();

        rightSum_ = leftDelay2_.output * decay_;
        leftSum_  = rightDelay2_.output * decay_;

        float l = leftApf1_.output;
        l += leftDelay1_.Tap(taps_[L_DELAY_1_L_TAP_1]);
        l += leftDelay1_.Tap(taps_[L_DELAY_1_L_TAP_2]);
        l -= leftApf2_.delay.Tap(taps_[L_APF_2_L_TAP]);
        l += leftDelay2_.Tap(taps_[L_DELAY_2_L_TAP]);
        l -= rightDelay1_.Tap(taps_[R_DELAY_1_L_TAP]);
        l -= rightApf2_.delay.Tap(taps_[R_APF_2_L_TAP]);
        l -= rightDelay2_.Tap(taps_[R_DELAY_2_L_TAP]);

        float r = rightApf1_.output;
        r += rightDelay1_.Tap(taps_[R_DELAY_1_R_TAP_1]);
        r += rightDelay1_.Tap(taps_[R_DELAY_1_R_TAP_2]);
        r -= rightApf2_.delay.Tap(taps_[R_APF_2_R_TAP]);
        r += rightDelay2_.Tap(taps_[R_DELAY_2_R_TAP]);
        r -= leftDelay1_.Tap(taps_[L_DELAY_1_R_TAP]);
        r -= leftApf2_.delay.Tap(taps_[L_APF_2_R_TAP]);
        r -= leftDelay2_.Tap(taps_[L_DELAY_2_R_TAP]);

        outL = leftOutDc_.Process(l) * 0.5f;
        outR = rightOutDc_.Process(r) * 0.5f;

        fade_ += fadeStep_ * fadeDir_;
        fade_ = Clampf(fade_, 0.f, 1.f);
    }

    void Freeze(bool f)
    {
        frozen_  = f;
        fadeDir_ = f ? -1.f : 1.f;
        decay_   = f ? 1.f : decayParam_;
    }

    void SetTimeScale(float ts)
    {
        timeScale_ = Clampf(ts, kMinTimeScale, kMaxTimeScale);
        const float k = timeScale_ * sampleRateScale_;
        lApf1Time_    = 672.f * k;
        lApf2Time_    = 1800.f * k;
        rApf1Time_    = 908.f * k;
        rApf2Time_    = 2656.f * k;
        leftDelay1_.SetDelayTime(4453.f * k);
        leftDelay2_.SetDelayTime(3720.f * k);
        rightDelay1_.SetDelayTime(4217.f * k);
        rightDelay2_.SetDelayTime(3163.f * k);
    }

    void SetDecay(float d) { decayParam_ = Clampf(d, 0.f, 1.f); }

    void SetModSpeed(float s)
    {
        lfo1_.SetFrequency(kLfo1Freq * s);
        lfo2_.SetFrequency(kLfo2Freq * s);
        lfo3_.SetFrequency(kLfo3Freq * s);
        lfo4_.SetFrequency(kLfo4Freq * s);
    }
    void SetModDepth(float d)
    {
        modDepth_     = d;
        lfoExcursion_ = d * kLfoMaxExcursion * sampleRateScale_;
    }
    void SetModShape(float s)
    {
        lfo1_.SetRevPoint(s);
        lfo2_.SetRevPoint(s);
        lfo3_.SetRevPoint(s);
        lfo4_.SetRevPoint(s);
    }
    void SetHighCutFrequency(float f)
    {
        leftHighCut_.SetCutoff(f);
        rightHighCut_.SetCutoff(f);
    }
    void SetLowCutFrequency(float f)
    {
        leftLowCut_.SetCutoff(f);
        rightLowCut_.SetCutoff(f);
    }
    /** diffusion 0..10 */
    void SetDiffusion(float diffusion)
    {
        const float g = Clampf(diffusion, 0.f, 10.f) * (kMaxDiffusion / 10.f);
        leftApf1_.SetGain(-g);
        leftApf2_.SetGain(g);
        rightApf1_.SetGain(-g);
        rightApf2_.SetGain(g);
    }

    /** LFO 1 as seen by the LEDs */
    float TankLfoValue() const { return lfo1_.Value(); }
    bool  TankLfoRising() const { return lfo1_.Rising(); }

    /** Resets filter/feedback state; the delay memory is wiped by the owner */
    void ResetState()
    {
        leftApf1_.ResetState();
        leftApf2_.ResetState();
        rightApf1_.ResetState();
        rightApf2_.ResetState();
        leftDelay1_.ResetState();
        leftDelay2_.ResetState();
        rightDelay1_.ResetState();
        rightDelay2_.ResetState();
        leftHighCut_.ResetState();
        rightHighCut_.ResetState();
        leftLowCut_.ResetState();
        rightLowCut_.ResetState();
        leftOutDc_.ResetState();
        rightOutDc_.ResetState();
        leftSum_ = rightSum_ = 0.f;
    }

  private:
    enum Taps
    {
        L_DELAY_1_L_TAP_1,
        L_DELAY_1_L_TAP_2,
        L_APF_2_L_TAP,
        L_DELAY_2_L_TAP,
        R_DELAY_1_L_TAP,
        R_APF_2_L_TAP,
        R_DELAY_2_L_TAP
    };
    enum RightTaps // same table, different names (as in the original)
    {
        R_DELAY_1_R_TAP_1,
        R_DELAY_1_R_TAP_2,
        R_APF_2_R_TAP,
        R_DELAY_2_R_TAP,
        L_DELAY_1_R_TAP,
        L_APF_2_R_TAP,
        L_DELAY_2_R_TAP
    };

    static constexpr float kMaxDiffusion = 0.7f;
    static constexpr float kMinTimeScale = 0.0001f;
    static constexpr float kLfo1Freq = 0.10f, kLfo2Freq = 0.15f,
                           kLfo3Freq = 0.12f, kLfo4Freq = 0.18f;

    inline void TickModulation()
    {
        leftApf1_.delay.SetDelayTime(lfo1_.Process() * lfoExcursion_ + lApf1Time_);
        leftApf2_.delay.SetDelayTime(lfo2_.Process() * lfoExcursion_ + lApf2Time_);
        rightApf1_.delay.SetDelayTime(lfo3_.Process() * lfoExcursion_ + rApf1Time_);
        rightApf2_.delay.SetDelayTime(lfo4_.Process() * lfoExcursion_ + rApf2Time_);
    }

    float sampleRate_ = 48000.f, sampleRateScale_ = 48000.f / 29761.f;
    float timeScale_ = 1.f, modDepth_ = 0.f, lfoExcursion_ = 0.f;
    float lApf1Time_ = 672.f, lApf2Time_ = 1800.f, rApf1Time_ = 908.f,
          rApf2Time_ = 2656.f;
    float decayParam_ = 0.5f, decay_ = 0.5f;
    bool  frozen_ = false;
    float fade_ = 1.f, fadeStep_ = 1.f / 48000.f, fadeDir_ = 1.f;
    float leftSum_ = 0.f, rightSum_ = 0.f;
    int32_t taps_[7] = {0, 0, 0, 0, 0, 0, 0};

    TriSawLFO lfo1_, lfo2_, lfo3_, lfo4_;

    AllpassFilter leftApf1_, leftApf2_, rightApf1_, rightApf2_;
    DelayLine     leftDelay1_, leftDelay2_, rightDelay1_, rightDelay2_;
    OnePoleLP     leftHighCut_, rightHighCut_;
    OnePoleHP     leftLowCut_, rightLowCut_;
    OnePoleHP     leftOutDc_, rightOutDc_;
};

// ---------------------------------------------------------------------------
// Dattorro (input section + tank)
// ---------------------------------------------------------------------------
class Dattorro
{
  public:
    /** mem must hold kRequiredFloats floats. Returns false if memFloats too small. */
    bool Init(float sampleRate, float* mem, size_t memFloats)
    {
        if(mem == nullptr || memFloats < kRequiredFloats)
            return false;
        mem_  = mem;
        used_ = kRequiredFloats;
        memset(mem_, 0, used_ * sizeof(float));

        if(sampleRate > kMaxSampleRate)
            sampleRate = kMaxSampleRate;
        sampleRate_ = sampleRate;
        scale_      = sampleRate_ / kDattorroSampleRate;

        tank_.Init(sampleRate_, mem_);
        float* p = mem_ + kTankFloats;
        inApf1_.Init(p, kLenIn1, kInApf1 * scale_, kDiffusion1);
        p += kLenIn1;
        inApf2_.Init(p, kLenIn2, kInApf2 * scale_, kDiffusion1);
        p += kLenIn2;
        inApf3_.Init(p, kLenIn3, kInApf3 * scale_, kDiffusion2);
        p += kLenIn3;
        inApf4_.Init(p, kLenIn4, kInApf4 * scale_, kDiffusion2);
        p += kLenIn4;
        preDelay_.Init(p, kLenPre);

        leftInDc_.Init(sampleRate_, 20.f);
        rightInDc_.Init(sampleRate_, 20.f);
        inputLpf_.Init(sampleRate_, 22000.f);
        inputHpf_.Init(sampleRate_, 10.f);
        return true;
    }

    inline void Process(float inL, float inR)
    {
        const float in  = leftInDc_.Process(inL) + rightInDc_.Process(inR);
        const float lp  = inputLpf_.Process(in);
        const float hp  = inputHpf_.Process(lp);
        preDelay_.input = hp;
        preDelay_.Process();
        const float pd = preDelay_.output;
        const float d  = inApf4_.Process(
            inApf3_.Process(inApf2_.Process(inApf1_.Process(pd))));
        const float feed = pd * (1.f - diffuseInput_) + d * diffuseInput_;
        tank_.Process(feed, feed, leftOut_, rightOut_);
    }

    float GetLeftOutput() const { return leftOut_; }
    float GetRightOutput() const { return rightOut_; }

    // --- clearing, split into slices ------------------------------------
    void BeginClear()
    {
        tank_.ResetState();
        inApf1_.ResetState();
        inApf2_.ResetState();
        inApf3_.ResetState();
        inApf4_.ResetState();
        preDelay_.ResetState();
        leftInDc_.ResetState();
        rightInDc_.ResetState();
        inputLpf_.ResetState();
        inputHpf_.ResetState();
        leftOut_ = rightOut_ = 0.f;
        clearPos_            = 0;
    }
    /** Wipes up to n floats. Returns true when the whole memory is clean. */
    bool ClearStep(size_t n)
    {
        size_t left = used_ - clearPos_;
        if(n > left)
            n = left;
        memset(mem_ + clearPos_, 0, n * sizeof(float));
        clearPos_ += n;
        return clearPos_ >= used_;
    }

    // --- parameters -----------------------------------------------------
    void SetTimeScale(float ts) { tank_.SetTimeScale(ts); }
    void SetPreDelay(float seconds)
    {
        preDelay_.SetDelayTime(seconds * sampleRate_);
    }
    void Freeze(bool f) { tank_.Freeze(f); }
    void SetInputFilterLowCutoffPitch(float p) { inputHpf_.SetCutoff(PitchToFreq(p)); }
    void SetInputFilterHighCutoffPitch(float p) { inputLpf_.SetCutoff(PitchToFreq(p)); }
    void EnableInputDiffusion(bool e) { diffuseInput_ = e ? 1.f : 0.f; }
    void SetDecay(float d) { tank_.SetDecay(d); }
    void SetTankDiffusion(float d) { tank_.SetDiffusion(d); }
    void SetTankFilterHighCutPitch(float p) { tank_.SetHighCutFrequency(PitchToFreq(p)); }
    void SetTankFilterLowCutPitch(float p) { tank_.SetLowCutFrequency(PitchToFreq(p)); }
    void SetTankModSpeed(float s) { tank_.SetModSpeed(s); }
    void SetTankModDepth(float d) { tank_.SetModDepth(d); }
    void SetTankModShape(float s) { tank_.SetModShape(s); }
    float TankLfoValue() const { return tank_.TankLfoValue(); }
    bool  TankLfoRising() const { return tank_.TankLfoRising(); }

  private:
    static constexpr float kInApf1 = 141.f, kInApf2 = 107.f, kInApf3 = 379.f,
                           kInApf4 = 277.f;
    static constexpr float kDiffusion1 = 0.75f, kDiffusion2 = 0.625f;

    float*  mem_       = nullptr;
    size_t  used_      = 0;
    size_t  clearPos_  = 0;
    float   sampleRate_ = 48000.f, scale_ = 48000.f / 29761.f;
    float   diffuseInput_ = 1.f;
    float   leftOut_ = 0.f, rightOut_ = 0.f;

    OnePoleHP     leftInDc_, rightInDc_, inputHpf_;
    OnePoleLP     inputLpf_;
    DelayLine     preDelay_;
    AllpassFilter inApf1_, inApf2_, inApf3_, inApf4_;
    Dattorro1997Tank tank_;
};

// ---------------------------------------------------------------------------
// PlateauReverb: the module-level class (Plateau.cpp equivalent)
// ---------------------------------------------------------------------------
class PlateauReverb
{
  public:
    static constexpr size_t kRequiredFloats = plateau::kRequiredFloats;

    /** All values normalized 0..1 and already include CV. */
    struct Controls
    {
        float mix          = 0.5f;  // 0 = dry, 0.5 = dry 1.0 / wet 0.5, 1 = wet only
        float preDelay     = 0.f;
        float inputLevel   = 0.5f;  // 0.5 = unity (0 dB), 1.0 = +12 dB
        float inputFilter  = 0.5f;  // DJ filter: <0.5 low-pass, >0.5 high-pass
        float reverbFilter = 0.5f;  // DJ filter in the tank feedback path
        float size         = 0.5f;
        float diffusion    = 1.f;
        float decay        = 0.5f;
        float modSpeed     = 0.f;
        float modShape     = 0.5f;
        float modDepth     = 0.03f;
        bool  tuned        = false;
        bool  diffuseInput = true;
        bool  freeze       = false;
        /** true: mod speed/shape/depth drive a separate LFO for a CV output,
         *  the tank modulation then stays at the Plateau defaults. */
        bool  lfoToCv      = false;
    };

    bool Init(float sampleRate, float* mem, size_t memFloats)
    {
        sampleRate_ = sampleRate > kMaxSampleRate ? kMaxSampleRate : sampleRate;
        ready_      = dattorro_.Init(sampleRate_, mem, memFloats);
        clearStep_  = 1.f / (0.004f * sampleRate_); // 4 ms fades like Plateau
        cvLfo_.Init(sampleRate_, kCvLfoBaseHz, 0.f);
        duckDownStep_ = 1.f / (kDuckDownSec * sampleRate_);
        duckUpStep_   = 1.f / (kDuckUpSec * sampleRate_);
        duck_         = DuckState::Idle;
        duckGain_     = 1.f;
        tuned_        = false;
        state_      = ClearState::Idle;
        clearGain_  = 1.f;
        SetControls(Controls());
        // jump smoothers to their targets
        dry_ = dryT_;
        wet_ = wetT_;
        level_ = levelT_;
        timeScale_ = timeScaleT_;
        preDelay_ = preDelayT_;
        dattorro_.SetTimeScale(timeScale_);
        dattorro_.SetPreDelay(preDelay_);
        appliedTimeScale_ = timeScale_;
        appliedPreDelay_  = preDelay_;
        return ready_;
    }

    /** Call once per audio block (control rate). */
    void SetControls(const Controls& c)
    {
        // Dry / wet: dry = 1 up to the middle, then fades out; wet = linear.
        dryT_ = Clampf(2.f * (1.f - c.mix), 0.f, 1.f);
        wetT_ = Clampf(c.mix, 0.f, 1.f);

        const float lv = Clampf(c.inputLevel, 0.f, 1.f);
        levelT_        = 4.f * lv * lv;

        const float pd = Clampf(c.preDelay, 0.f, 1.f);
        preDelayT_     = kMaxPreDelaySec * pd * pd;

        // Size: plain mode = squared 0.01..4, tuned mode = 5 octaves
        const float n = c.size < 0.f ? 0.f : c.size;
        if(c.tuned)
        {
            timeScaleT_ = Clampf(kSizeMin * powf(2.f, n * 5.f), kSizeMin, 2.5f);
        }
        else
        {
            const float nn = Clampf(n, 0.f, 1.f);
            timeScaleT_    = Clampf(0.01f + nn * nn * (kMaxTimeScale - 0.01f),
                                 0.01f,
                                 kMaxTimeScale);
        }

        dattorro_.SetTankDiffusion(10.f * Clampf(c.diffusion, 0.f, 1.f));

        const float p = 0.1f + Clampf(c.decay, 0.f, 1.f) * (0.9999f - 0.1f);
        const float d = 1.f - p;
        dattorro_.SetDecay(1.f - d * d);

        float lo, hi;
        DjFilter(c.inputFilter, lo, hi);
        dattorro_.SetInputFilterLowCutoffPitch(lo);
        dattorro_.SetInputFilterHighCutoffPitch(hi);
        DjFilter(c.reverbFilter, lo, hi);
        dattorro_.SetTankFilterLowCutPitch(lo);
        dattorro_.SetTankFilterHighCutPitch(hi);

        const float ms        = Clampf(c.modSpeed, 0.f, 1.f);
        const float speedMul  = ms * ms * 99.f + 1.f;
        const float shape     = 0.001f + Clampf(c.modShape, 0.f, 1.f) * 0.998f;
        const float depthNorm = Clampf(c.modDepth, 0.f, 1.f);
        lfoToCv_              = c.lfoToCv;
        ledDepth_             = depthNorm;
        if(lfoToCv_)
        {
            // tank: fixed Plateau default modulation
            dattorro_.SetTankModSpeed(1.f);
            dattorro_.SetTankModShape(0.5f);
            dattorro_.SetTankModDepth(kMaxModDepth * kDefaultModDepth);
            // knobs drive the CV LFO instead
            cvLfo_.SetFrequency(kCvLfoBaseHz * speedMul);
            cvLfo_.SetRevPoint(shape);
            cvLfoAmpT_ = depthNorm;
        }
        else
        {
            dattorro_.SetTankModSpeed(speedMul);
            dattorro_.SetTankModShape(shape);
            dattorro_.SetTankModDepth(kMaxModDepth * depthNorm);
            cvLfoAmpT_ = 0.f;
        }

        // Tuned <-> normal changes the delay lengths by a factor of ~70.
        // Duck the wet signal around the jump instead of sweeping the delays.
        if(c.tuned != tuned_)
        {
            tuned_ = c.tuned;
            if(kDuckOnTunedSwitch)
                duck_ = DuckState::Down;
        }

        dattorro_.EnableInputDiffusion(c.diffuseInput);
        if(c.freeze != frozen_)
        {
            frozen_ = c.freeze;
            dattorro_.Freeze(frozen_);
        }
    }

    /** Start the "clear" sequence (fade out -> wipe -> fade in). */
    void Clear()
    {
        if(state_ == ClearState::Idle)
            state_ = ClearState::FadeOut;
    }
    bool IsClearing() const { return state_ != ClearState::Idle; }
    bool IsFrozen() const { return frozen_; }
    bool IsLfoToCv() const { return lfoToCv_; }

    /** State of the LFO the user is currently shaping (for LEDs):
     *  tank LFO 1 normally, the CV LFO in LFO-to-CV mode. */
    struct LfoDisplay
    {
        float value;   // -1..1
        bool  rising;  // true while the waveform rises
        float depth;   // mod depth 0..1 (knob + CV)
    };
    LfoDisplay GetLfoDisplay() const
    {
        LfoDisplay d;
        d.depth = ledDepth_;
        if(lfoToCv_)
        {
            d.value  = cvLfo_.Value();
            d.rising = cvLfo_.Rising();
        }
        else
        {
            d.value  = dattorro_.TankLfoValue();
            d.rising = dattorro_.TankLfoRising();
        }
        return d;
    }
    /** CV LFO output, -1..1 (0 unless lfoToCv). Valid after Process(). */
    float CvLfoValue() const { return cvLfoValue_; }

    /** Call once per audio block: does the sliced buffer wipe. */
    void Update()
    {
        if(state_ == ClearState::Wipe && dattorro_.ClearStep(kClearSliceFloats))
            state_ = ClearState::FadeIn;
    }

    inline void Process(float inL, float inR, float& outL, float& outR)
    {
        Slew(dry_, dryT_, kSlew);
        Slew(wet_, wetT_, kSlew);
        Slew(level_, levelT_, kSlew);

        if(duck_ != DuckState::Down)
            Slew(timeScale_, timeScaleT_, kSizeSlew);
        if(timeScale_ != appliedTimeScale_)
        {
            appliedTimeScale_ = timeScale_;
            dattorro_.SetTimeScale(timeScale_);
        }
        Slew(preDelay_, preDelayT_, kSizeSlew);
        if(preDelay_ != appliedPreDelay_)
        {
            appliedPreDelay_ = preDelay_;
            dattorro_.SetPreDelay(preDelay_);
        }

        float wetL = 0.f, wetR = 0.f;
        if(ready_ && state_ != ClearState::Wipe)
        {
            const float g = clearGain_ * level_;
            dattorro_.Process(inL * g, inR * g);
            const float wg = wet_ * clearGain_ * duckGain_;
            wetL           = dattorro_.GetLeftOutput() * wg;
            wetR           = dattorro_.GetRightOutput() * wg;
        }

        StepClearEnvelope();
        StepDuck();

        if(lfoToCv_)
        {
            Slew(cvLfoAmp_, cvLfoAmpT_, kSlew);
            cvLfoValue_ = cvLfo_.Process() * cvLfoAmp_;
        }
        else
        {
            cvLfoAmp_   = 0.f;
            cvLfoValue_ = 0.f;
        }

        outL = SoftClip(inL * dry_ + wetL);
        outR = SoftClip(inR * dry_ + wetR);
    }

  private:
    enum class DuckState
    {
        Idle,
        Down,
        Up
    };
    enum class ClearState
    {
        Idle,
        FadeOut,
        Wipe,
        FadeIn
    };

    static constexpr float  kSizeMin = 0.0025f;
    static constexpr float  kSlew = 0.002f;      // dry/wet/level smoothing
    static constexpr float  kSizeSlew = 0.002f;  // size/pre-delay smoothing
    static constexpr float  kDuckDownSec = 0.005f; // wet fade out before tuned switch
    static constexpr float  kDuckUpSec   = 0.030f; // wet fade in after the jump
    static constexpr size_t kClearSliceFloats = 8192; // per audio block

    /** DJ style filter: 0.5 = open, left = low-pass closes, right = high-pass
     *  closes. Outputs pitches (0..10) for the low-cut and high-cut filter. */
    static void DjFilter(float x, float& lowPitch, float& highPitch)
    {
        constexpr float kDead = 0.04f; // dead zone around the centre detent
        constexpr float lo = 0.5f - kDead, hi = 0.5f + kDead;
        x = Clampf(x, 0.f, 1.f);
        if(x < lo)
        {
            lowPitch  = 0.f;
            highPitch = 10.f * x / lo;
        }
        else if(x > hi)
        {
            lowPitch  = 10.f * (x - hi) / (1.f - hi);
            highPitch = 10.f;
        }
        else
        {
            lowPitch  = 0.f;
            highPitch = 10.f;
        }
    }

    inline void StepDuck()
    {
        if(duck_ == DuckState::Down)
        {
            duckGain_ -= duckDownStep_;
            if(duckGain_ <= 0.f)
            {
                // wet is silent now: jump to the new size, then fade back in
                duckGain_         = 0.f;
                timeScale_        = timeScaleT_;
                appliedTimeScale_ = timeScale_;
                dattorro_.SetTimeScale(timeScale_);
                duck_ = DuckState::Up;
            }
        }
        else if(duck_ == DuckState::Up)
        {
            duckGain_ += duckUpStep_;
            if(duckGain_ >= 1.f)
            {
                duckGain_ = 1.f;
                duck_     = DuckState::Idle;
            }
        }
    }

    inline void StepClearEnvelope()
    {
        switch(state_)
        {
            case ClearState::FadeOut:
                clearGain_ -= clearStep_;
                if(clearGain_ <= 0.f)
                {
                    clearGain_ = 0.f;
                    dattorro_.BeginClear();
                    state_ = ClearState::Wipe;
                }
                break;
            case ClearState::FadeIn:
                clearGain_ += clearStep_;
                if(clearGain_ >= 1.f)
                {
                    clearGain_ = 1.f;
                    state_     = ClearState::Idle;
                }
                break;
            default: break;
        }
    }

    Dattorro   dattorro_;
    bool       ready_      = false;
    bool       frozen_     = false;
    float      sampleRate_ = 48000.f;
    ClearState state_      = ClearState::Idle;
    float      clearGain_  = 1.f, clearStep_ = 1.f / 192.f;

    DuckState duck_ = DuckState::Idle;
    float     duckGain_ = 1.f, duckDownStep_ = 0.01f, duckUpStep_ = 0.001f;
    bool      tuned_ = false;

    TriSawLFO cvLfo_;
    bool      lfoToCv_ = false;
    float     ledDepth_ = 0.f;
    float     cvLfoAmp_ = 0.f, cvLfoAmpT_ = 0.f, cvLfoValue_ = 0.f;

    float dry_ = 1.f, wet_ = 0.5f, level_ = 1.f;
    float dryT_ = 1.f, wetT_ = 0.5f, levelT_ = 1.f;
    float timeScale_ = 1.f, timeScaleT_ = 1.f, appliedTimeScale_ = -1.f;
    float preDelay_ = 0.f, preDelayT_ = 0.f, appliedPreDelay_ = -1.f;
};

} // namespace plateau