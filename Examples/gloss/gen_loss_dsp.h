// ============================================================================
//  gen_loss_dsp.h  -  "Generation Loss"-style tape/VHS degradation engine
//  Pure C++ (no libDaisy dependency) -> can be unit-tested on the host.
//
//  Signal flow (MKII mode):
//    IN -> [Freeze*] -> input gain -> SATURATE (Jiles-Atherton hysteresis)
//       -> +NOISE -> MODEL (EQ profile) -> WOW/FLUTTER (modulated delay + AM)
//       -> FAILURE (drops / snags / crinkles / pops) -> [AUX STOP] -> VOLUME
//    DRY path: raw, or "saturated blend" (same chain without wow/flutter)
//  Signal flow (CLASSIC mode):
//    IN -> [Freeze] -> WOW/FLUTTER (no AM) -> GEN (sample-rate reduction)
//       -> LP (resonant) -> HP (resonant) -> VOLUME
// ============================================================================
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#ifndef GL_BIGMEM
#define GL_BIGMEM
#endif

namespace genloss
{
constexpr float kPi = 3.14159265358979f;

inline float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth01(float t)
{
    t = clampf(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
inline float softClip(float x)
{
    const float th = 0.9f;
    float       a  = fabsf(x);
    if(a <= th)
        return x;
    float y = th + (1.f - th) * tanhf((a - th) / (1.f - th));
    return x < 0.f ? -y : y;
}

// ---------------------------------------------------------------------------
//  Public parameter block (everything normalised 0..1 unless noted)
// ---------------------------------------------------------------------------
struct Params
{
    // knobs (MODEL/SATURATE/FAILURE double as LP/GEN/HP in classic mode)
    float wow      = 0.f;
    float flutter  = 0.f;
    float volume   = 0.5f; // 0.5 = unity, 1.0 = +6 dB
    float model    = 0.f;  // 13 steps (0 = OFF)
    float saturate = 0.f;
    float failure  = 0.f;
    float dry      = 0.f;
    float hiss     = 0.f;
    float mech     = 0.5f; // 0.5 = none, >0.5 hum, <0.5 VCR noise
    float crinkle  = 0.5f; // level of crinkle/pop *sound*
    float auxOnset = 0.f;
    // switches
    uint8_t inputGain = 0; // 0 line, 1 instrument, 2 high gain
    uint8_t auxType   = 1; // 0 STOP, 1 FILTER, 2 FAIL
    bool    auxActive = false;
    bool    bypass    = false;
    bool    classic   = false;
    bool    miso      = false;
    bool    spread    = false;
    bool    dryType   = false; // false = standard, true = saturated blend
    bool    dropByp   = false;
    bool    snagByp   = false;
    bool    humByp    = false;
};

// ---------------------------------------------------------------------------
//  Small helpers
// ---------------------------------------------------------------------------
struct Rng
{
    uint32_t s = 2463534242u;
    void     seed(uint32_t v) { s = v ? v : 1u; }
    inline uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    inline float uni() { return (next() >> 8) * (1.0f / 16777216.0f); } // [0,1)
    inline float bi() { return uni() * 2.f - 1.f; }                    // [-1,1)
};

struct Smooth
{
    float y = 0.f, a = 0.01f;
    void  setTime(float sec, float sr) { a = 1.f - expf(-1.f / (sec * sr)); }
    void  reset(float v) { y = v; }
    inline float process(float x)
    {
        y += a * (x - y);
        return y;
    }
};

struct DcBlock
{
    float x1 = 0.f, y1 = 0.f;
    inline float process(float x)
    {
        float y = x - x1 + 0.9985f * y1;
        x1      = x;
        y1      = y;
        return y;
    }
};

// ---------------------------------------------------------------------------
//  Biquads (RBJ cookbook)
// ---------------------------------------------------------------------------
struct BiquadCoef
{
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
};

struct Biquad
{
    BiquadCoef c;
    float      z1 = 0.f, z2 = 0.f;
    inline float process(float x)
    {
        float y = c.b0 * x + z1;
        z1      = c.b1 * x - c.a1 * y + z2;
        z2      = c.b2 * x - c.a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0.f; }
};

namespace biq
{
inline BiquadCoef norm(float b0, float b1, float b2, float a0, float a1, float a2)
{
    BiquadCoef c;
    float      i = 1.f / a0;
    c.b0 = b0 * i; c.b1 = b1 * i; c.b2 = b2 * i; c.a1 = a1 * i; c.a2 = a2 * i;
    return c;
}
inline float lim(float f, float sr) { return clampf(f, 5.f, 0.45f * sr); }
inline BiquadCoef lowpass(float f, float q, float sr)
{
    float w = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), al = sinf(w) / (2.f * q);
    return norm((1 - cs) * .5f, 1 - cs, (1 - cs) * .5f, 1 + al, -2 * cs, 1 - al);
}
inline BiquadCoef highpass(float f, float q, float sr)
{
    float w = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), al = sinf(w) / (2.f * q);
    return norm((1 + cs) * .5f, -(1 + cs), (1 + cs) * .5f, 1 + al, -2 * cs, 1 - al);
}
inline BiquadCoef bandpass(float f, float q, float sr)
{
    float w = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), al = sinf(w) / (2.f * q);
    return norm(al, 0.f, -al, 1 + al, -2 * cs, 1 - al);
}
inline BiquadCoef peak(float f, float db, float q, float sr)
{
    float A = powf(10.f, db / 40.f);
    float w = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), al = sinf(w) / (2.f * q);
    return norm(1 + al * A, -2 * cs, 1 - al * A, 1 + al / A, -2 * cs, 1 - al / A);
}
inline BiquadCoef lowShelf(float f, float db, float sr)
{
    float A  = powf(10.f, db / 40.f);
    float w  = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), sn = sinf(w);
    float be = 2.f * sqrtf(A) * (sn / 1.41421356f);
    return norm(A * ((A + 1) - (A - 1) * cs + be),
                2 * A * ((A - 1) - (A + 1) * cs),
                A * ((A + 1) - (A - 1) * cs - be),
                (A + 1) + (A - 1) * cs + be,
                -2 * ((A - 1) + (A + 1) * cs),
                (A + 1) + (A - 1) * cs - be);
}
inline BiquadCoef highShelf(float f, float db, float sr)
{
    float A  = powf(10.f, db / 40.f);
    float w  = 2.f * kPi * lim(f, sr) / sr, cs = cosf(w), sn = sinf(w);
    float be = 2.f * sqrtf(A) * (sn / 1.41421356f);
    return norm(A * ((A + 1) + (A - 1) * cs + be),
                -2 * A * ((A - 1) + (A + 1) * cs),
                A * ((A + 1) + (A - 1) * cs - be),
                (A + 1) - (A - 1) * cs + be,
                2 * ((A - 1) - (A + 1) * cs),
                (A + 1) - (A - 1) * cs - be);
}
// |H(e^jw)|^2
inline float mag2(const BiquadCoef& c, float f, float sr)
{
    float w = 2.f * kPi * f / sr, c1 = cosf(w), c2 = cosf(2.f * w);
    float num = c.b0 * c.b0 + c.b1 * c.b1 + c.b2 * c.b2
                + 2.f * (c.b0 * c.b1 + c.b1 * c.b2) * c1 + 2.f * c.b0 * c.b2 * c2;
    float den = 1.f + c.a1 * c.a1 + c.a2 * c.a2 + 2.f * (c.a1 + c.a1 * c.a2) * c1
                + 2.f * c.a2 * c2;
    return num / den;
}
} // namespace biq

// TPT state-variable filter (Zavalishin)
struct Svf
{
    float ic1 = 0.f, ic2 = 0.f, a1 = 0.f, a2 = 0.f, a3 = 0.f, k = 1.f;
    void  set(float f, float q, float sr)
    {
        float g = tanf(kPi * clampf(f, 5.f, 0.45f * sr) / sr);
        k       = 1.f / q;
        a1      = 1.f / (1.f + g * (g + k));
        a2      = g * a1;
        a3      = g * a2;
    }
    inline void process(float v0, float& lp, float& hp)
    {
        float v3 = v0 - ic2;
        float v1 = a1 * ic1 + a2 * v3;
        float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1      = 2.f * v1 - ic1;
        ic2      = 2.f * v2 - ic2;
        lp       = v2;
        hp       = v0 - k * v1 - v2;
    }
};

// 4-point Hermite read from a power-of-two ring. w = index of newest sample,
// d = distance behind it in samples (valid for 1 <= d <= N-4).
inline float readHermite(const float* buf, uint32_t mask, uint32_t w, float d)
{
    float   r  = (float)w - d;
    float   fl = floorf(r);
    float   t  = r - fl;
    int32_t i0 = (int32_t)fl;
    float   ym = buf[(uint32_t)(i0 - 1) & mask];
    float   y0 = buf[(uint32_t)(i0) & mask];
    float   y1 = buf[(uint32_t)(i0 + 1) & mask];
    float   y2 = buf[(uint32_t)(i0 + 2) & mask];
    float   c1 = 0.5f * (y1 - ym);
    float   c2 = ym - 2.5f * y0 + 2.f * y1 - 0.5f * y2;
    float   c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + y0;
}

template <uint32_t N>
struct DelayLine
{
    float    buf[N];
    uint32_t w = 0;
    DelayLine() { memset(buf, 0, sizeof(buf)); }
    // write x, read d samples back (d clamped to [1, N-4])
    inline float process(float x, float d)
    {
        buf[w] = x;
        d      = d < 1.f ? 1.f : (d > (float)(N - 4) ? (float)(N - 4) : d);
        float y = readHermite(buf, N - 1, w, d);
        w       = (w + 1) & (N - 1);
        return y;
    }
};

// ---------------------------------------------------------------------------
//  Magnetic hysteresis (Jiles-Atherton, RK2) - after Chowdhury's "ChowTape"
// ---------------------------------------------------------------------------
// Langevin function L(x)=coth(x)-1/x and its derivative as lookup tables
// (tanhf() is far too slow to call ~30x per sample on a Cortex-M7).
struct LangevinTable
{
    static constexpr int   N    = 2048;
    static constexpr float XMAX = 16.f;
    float                  L[N + 2], D[N + 2];
    void                   init()
    {
        for(int i = 0; i <= N + 1; ++i)
        {
            double x = (double)i * XMAX / N;
            if(x < 1e-3)
            {
                L[i] = (float)(x / 3.0);
                D[i] = 1.f / 3.f;
            }
            else
            {
                double c = 1.0 / tanh(x);
                L[i]     = (float)(c - 1.0 / x);
                D[i]     = (float)(1.0 / (x * x) - c * c + 1.0);
            }
        }
    }
    inline void eval(float x, float& l, float& d) const
    {
        float ax = fabsf(x);
        if(ax >= XMAX - 0.01f)
        {
            l = 1.f - 1.f / ax;
            d = 1.f / (ax * ax);
        }
        else
        {
            float p = ax * ((float)N / XMAX);
            int   i = (int)p;
            float f = p - (float)i;
            l       = L[i] + f * (L[i + 1] - L[i]);
            d       = D[i] + f * (D[i + 1] - D[i]);
        }
        if(x < 0.f) l = -l;
    }
};

class Hysteresis
{
  public:
    static constexpr int kOS = 2; // oversampling factor

    void init(float sr, const LangevinTable* lt)
    {
        lt_ = lt;
        T_  = 1.f / (sr * (float)kOS);
        reset();
        setDrive(0.f);
    }
    void reset() { M_ = Hn1_ = Hdn1_ = xPrev_ = 0.f; }
    void setDrive(float d) // 0..~2
    {
        Ms_    = 1.25f;
        a_     = Ms_ / (0.01f + 6.f * d);
        invA_  = 1.f / a_;
        c_     = sqrtf(0.5f) - 0.01f;
        nc_    = 1.f - c_;
        k_     = 0.47875f;
        alpha_ = 1.6e-3f;
    }
    inline float process(float x)
    {
        if(!(fabsf(x) < 1000.f))
            x = 0.f;
        float mid = 0.5f * (xPrev_ + x);
        float y0  = step(mid);
        float y1  = step(x);
        xPrev_    = x;
        return 0.5f * (y0 + y1);
    }

  private:
    inline float func(float M, float H, float Hd) const
    {
        float Q = clampf((H + alpha_ * M) * invA_, -30.f, 30.f);
        float Lq, Dq;
        lt_->eval(Q, Lq, Dq);
        float Mdiff = Ms_ * Lq - M;
        float delta = Hd > 0.f ? 1.f : (Hd < 0.f ? -1.f : 0.f);
        bool  dm    = (delta > 0.f && Mdiff > 0.f) || (delta < 0.f && Mdiff < 0.f);
        float f1    = dm ? nc_ * Mdiff / (nc_ * delta * k_ - alpha_ * Mdiff) : 0.f;
        float f2    = Dq * Ms_ * invA_;
        float f3    = 1.f - alpha_ * f2;
        return Hd * (f1 + f2) / f3;
    }
    inline float step(float H)
    {
        float Hd = (1.75f / T_) * (H - Hn1_) - 0.75f * Hdn1_;
        float k1 = T_ * func(M_, Hn1_, Hdn1_);
        float k2 = T_ * func(M_ + 0.5f * k1, 0.5f * (H + Hn1_), 0.5f * (Hd + Hdn1_));
        float Mn = M_ + k2;
        if(!(fabsf(Mn) < 20.f)) // also catches NaN
        {
            Mn = 0.f;
            Hd = 0.f;
        }
        M_    = Mn;
        Hn1_  = H;
        Hdn1_ = Hd;
        return M_;
    }
    const LangevinTable* lt_ = nullptr;
    float M_ = 0, Hn1_ = 0, Hdn1_ = 0, xPrev_ = 0;
    float T_ = 1.f / 96000.f, Ms_ = 1.25f, a_ = 1.f, invA_ = 1.f, c_ = 0.7f, nc_ = 0.3f,
          k_ = 0.47875f, alpha_ = 1.6e-3f;
};

// ---------------------------------------------------------------------------
//  Tape model EQ bank (13 profiles).  NOTE: these are *approximations* in
//  character of the described devices, not measured responses.
// ---------------------------------------------------------------------------
struct PeakDef { float f, db, q; };
struct ModelDef
{
    const char* name;
    float       hpF, hpQ, lpF, lpQ, lsF, lsDb, hsF, hsDb;
    PeakDef     pk[3];
    uint8_t     reps; // cascade count (Gen2/Gen3 = re-recorded copies)
};

static const ModelDef kModelDefs[13] = {
    {"OFF",           0, 0, 0, 0, 0, 0, 0, 0, {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 0},
    {"CPR-3300 Gen1", 60, 0.7f, 8500, 0.8f, 150, 1.5f, 0, 0, {{2400, -2.5f, 0.9f}, {5200, 1.5f, 1.2f}, {0, 0, 0}}, 1},
    {"CPR-3300 Gen2", 60, 0.7f, 8500, 0.8f, 150, 1.5f, 0, 0, {{2400, -2.5f, 0.9f}, {5200, 1.5f, 1.2f}, {0, 0, 0}}, 2},
    {"CPR-3300 Gen3", 60, 0.7f, 8500, 0.8f, 150, 1.5f, 0, 0, {{2400, -2.5f, 0.9f}, {5200, 1.5f, 1.2f}, {0, 0, 0}}, 3},
    {"Portamax-RT",   45, 0.7f, 11000, 0.7f, 90, 3.0f, 0, 0, {{6500, 1.5f, 0.9f}, {0, 0, 0}, {0, 0, 0}}, 1},
    {"Portamax-HT",   30, 0.7f, 5200, 0.8f, 50, 3.0f, 0, 0, {{3200, 1.5f, 0.9f}, {0, 0, 0}, {0, 0, 0}}, 1},
    {"CAM-8",         280, 0.8f, 7500, 0.9f, 0, 0, 0, 0, {{3200, 4.0f, 1.0f}, {1100, -3.f, 1.0f}, {0, 0, 0}}, 1},
    {"DICTATRON-EX",  380, 0.9f, 4800, 1.0f, 0, 0, 0, 0, {{1600, 5.0f, 2.0f}, {3300, -3.f, 1.5f}, {0, 0, 0}}, 1},
    {"DICTATRON-IN",  480, 0.9f, 3900, 1.1f, 0, 0, 0, 0, {{1150, 6.0f, 3.0f}, {2500, 3.5f, 2.5f}, {0, 0, 0}}, 1},
    {"FISHY 60",      650, 1.0f, 3100, 1.2f, 0, 0, 0, 0, {{1300, 8.0f, 3.5f}, {2300, 4.0f, 3.0f}, {500, -4.f, 1.5f}}, 1},
    {"MS-WALKER",     35, 0.7f, 14000, 0.7f, 110, 2.5f, 8000, -1.5f, {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, 1},
    {"AMU-2",         140, 0.9f, 3400, 1.8f, 0, 0, 0, 0, {{900, -9.f, 2.5f}, {2000, 5.0f, 3.0f}, {450, 3.0f, 2.0f}}, 1},
    {"M-PEX",         32, 0.7f, 9500, 0.9f, 60, 3.0f, 6000, -4.0f, {{110, 1.5f, 2.0f}, {2600, -1.f, 0.8f}, {0, 0, 0}}, 1},
};

class ModelBank
{
  public:
    static constexpr int kNum         = 13;
    static constexpr int kMaxSections = 24;
    struct Chain
    {
        BiquadCoef c[kMaxSections];
        int        n    = 0;
        float      gain = 1.f;
    };
    void init(float sr)
    {
        for(int i = 0; i < kNum; ++i)
            build(i, sr);
    }
    const Chain& get(int i) const { return chains_[i]; }

  private:
    void build(int idx, float sr)
    {
        Chain&          ch = chains_[idx];
        const ModelDef& d  = kModelDefs[idx];
        ch.n               = 0;
        ch.gain            = 1.f;
        for(int r = 0; r < d.reps; ++r)
        {
            if(d.hpF > 0.f) ch.c[ch.n++] = biq::highpass(d.hpF, d.hpQ, sr);
            if(d.lpF > 0.f) ch.c[ch.n++] = biq::lowpass(d.lpF, d.lpQ, sr);
            if(d.lsDb != 0.f) ch.c[ch.n++] = biq::lowShelf(d.lsF, d.lsDb, sr);
            if(d.hsDb != 0.f) ch.c[ch.n++] = biq::highShelf(d.hsF, d.hsDb, sr);
            for(int p = 0; p < 3; ++p)
                if(d.pk[p].db != 0.f)
                    ch.c[ch.n++] = biq::peak(d.pk[p].f, d.pk[p].db, d.pk[p].q, sr);
        }
        if(ch.n == 0)
            return;
        // normalise the 300 Hz .. 2.5 kHz band power to unity
        const int N   = 32;
        float     acc = 0.f;
        for(int i = 0; i < N; ++i)
        {
            float f  = 300.f * powf(2500.f / 300.f, (float)i / (N - 1));
            float m2 = 1.f;
            for(int s = 0; s < ch.n; ++s)
                m2 *= biq::mag2(ch.c[s], f, sr);
            acc += m2;
        }
        ch.gain = clampf(1.f / sqrtf(acc / N), 0.25f, 4.f);
    }
    Chain chains_[kNum];
};

// per-channel EQ with click-free model switching (cross-fade between 2 chains)
class ModelEq
{
  public:
    void init(float sr) { fadeLen_ = (int)(0.02f * sr); }
    void set(const ModelBank::Chain& c)
    {
        int nx = 1 - cur_;
        for(int i = 0; i < c.n; ++i)
        {
            s_[nx][i].c = c.c[i];
            s_[nx][i].reset();
        }
        n_[nx]    = c.n;
        g_[nx]    = c.gain;
        cur_      = nx;
        fadeLeft_ = fadeLen_;
    }
    inline float process(float x)
    {
        float yn = run(cur_, x);
        if(fadeLeft_ > 0)
        {
            float yo = run(1 - cur_, x);
            float t  = 1.f - (float)fadeLeft_ / (float)fadeLen_;
            --fadeLeft_;
            return yo + (yn - yo) * t;
        }
        return yn;
    }

  private:
    inline float run(int k, float x)
    {
        for(int i = 0; i < n_[k]; ++i)
            x = s_[k][i].process(x);
        return x * g_[k];
    }
    Biquad s_[2][ModelBank::kMaxSections];
    int    n_[2] = {0, 0};
    float  g_[2] = {1.f, 1.f};
    int    cur_ = 0, fadeLeft_ = 0, fadeLen_ = 960;
};

// ---------------------------------------------------------------------------
//  Modulation sources
// ---------------------------------------------------------------------------
struct SmoothRandom
{
    Rng   rng;
    float cur = 0, nxt = 0, ph = 0, inc = 0, rate = 1, sr = 48000.f;
    void  init(float sr_, float ratePerSec, uint32_t seed)
    {
        sr = sr_; rate = ratePerSec; rng.seed(seed);
        cur = rng.bi(); nxt = rng.bi(); ph = rng.uni(); newInc();
    }
    void newInc() { inc = rate * (0.6f + 0.8f * rng.uni()) / sr; }
    inline float process()
    {
        ph += inc;
        if(ph >= 1.f)
        {
            ph -= 1.f; cur = nxt; nxt = rng.bi(); newInc();
        }
        float t = ph * ph * (3.f - 2.f * ph);
        return cur + (nxt - cur) * t;
    }
};

// Ramp / bounce generator (block-rate)
class RampGen
{
  public:
    void init(uint32_t seed) { rng_.seed(seed); }
    void configure(uint8_t mode, bool random, float speed)
    {
        if(mode != mode_ && mode == 2)
            retrigger();
        mode_ = mode; random_ = random; speed_ = clampf(speed, 0.f, 1.f);
    }
    void retrigger() { phase_ = 0.f; ramp_ = 0.f; held_ = rng_.uni(); }
    // dt = seconds since last call; returns m in 0..1
    float tick(float dt)
    {
        if(mode_ == 1) // bounce
        {
            float f = 0.05f * powf(160.f, speed_);
            phase_ += f * dt;
            if(phase_ >= 1.f)
            {
                phase_ -= floorf(phase_);
                held_ = rng_.uni();
            }
            m_ = random_ ? held_ : 1.f - fabsf(2.f * phase_ - 1.f);
        }
        else if(mode_ == 2) // ramp (one shot)
        {
            float dur = 0.2f * powf(100.f, 1.f - speed_);
            ramp_     = clampf(ramp_ + dt / dur, 0.f, 1.f);
            m_        = ramp_;
        }
        else
            m_ = 1.f;
        return m_;
    }
    uint8_t mode() const { return mode_; }
    float   value() const { return m_; }

  private:
    Rng     rng_;
    uint8_t mode_ = 0;
    bool    random_ = false;
    float   speed_ = 0.5f, phase_ = 0.f, ramp_ = 0.f, held_ = 0.f, m_ = 1.f;
};

// ---------------------------------------------------------------------------
//  FAILURE: drops, snags, crinkles & pops (one instance per channel)
// ---------------------------------------------------------------------------
struct FailureOut
{
    float gain = 1.f, delay = 0.f, sound = 0.f;
    bool  drop = false, snag = false;
};

class FailureChan
{
  public:
    void init(float sr, uint32_t seed)
    {
        sr_ = sr; rng_.seed(seed);
        aAtk_ = 1.f - expf(-1.f / (0.0008f * sr));
        aRel_ = 1.f - expf(-1.f / (0.003f * sr));
        popDecay_ = expf(-1.f / (0.003f * sr));
        crackle_.c = biq::bandpass(3200.f, 0.8f, sr);
        pop_.c     = biq::lowpass(1400.f, 0.7f, sr);
    }
    FailureOut process(float F, bool dropByp, bool snagByp, float lvl)
    {
        FailureOut o;
        const float inv = 1.f / sr_;
        const float f2  = F * F;
        const float on  = clampf(F * 20.f, 0.f, 1.f);

        // --- drops (playhead loses contact) ---
        if(!dropByp)
        {
            if(dropLeft_ <= 0)
            {
                if(rng_.uni() < (0.05f + 7.f * f2) * on * inv)
                {
                    dropLeft_ = (int)((0.004f + (0.01f + 0.08f * F) * rng_.uni()) * sr_);
                    float dep = clampf(0.5f + 0.5f * F + 0.3f * rng_.bi(), 0.3f, 1.f);
                    dropTarget_ = 1.f - dep;
                }
            }
            else if(--dropLeft_ <= 0)
                dropTarget_ = 1.f;
        }
        else
        {
            dropTarget_ = 1.f; dropLeft_ = 0;
        }
        dropGain_ += (dropTarget_ - dropGain_) * (dropTarget_ < dropGain_ ? aAtk_ : aRel_);
        o.drop = dropGain_ < 0.9f;

        // --- snags (tape briefly sticks -> pitch spike) ---
        float off = 0.f;
        if(snagByp)
            snagLen_ = 0;
        else if(snagLen_ <= 0)
        {
            if(rng_.uni() < (0.04f + 2.5f * f2) * on * inv)
            {
                snagLen_  = (int)((0.03f + 0.06f * rng_.uni()) * sr_);
                snagPos_  = 0;
                snagAmp_  = (0.0004f + 0.0016f * F) * (0.5f + 0.5f * rng_.uni()) * sr_;
                snagRise_ = rng_.uni() > 0.5f;
            }
        }
        if(snagLen_ > 0)
        {
            float p = (float)snagPos_ / (float)snagLen_;
            if(!snagRise_) p = 1.f - p;
            float sh = p < 0.2f ? sm(p / 0.2f) : 1.f - sm((p - 0.2f) / 0.8f);
            off      = snagAmp_ * sh;
            o.snag   = true;
            if(++snagPos_ >= snagLen_) snagLen_ = 0;
        }

        // --- crinkle (effect): fast amplitude + micro-delay jitter ---
        nCr_ += 0.115f * (rng_.bi() - nCr_);
        float cr = clampf(4.f * nCr_, -1.5f, 1.5f);
        o.gain   = dropGain_ * clampf(1.f + 0.3f * F * cr, 0.f, 2.f);
        o.delay  = off + 0.00006f * sr_ * F * (1.5f + cr);

        // --- pops (effect + sound) ---
        float popImp = 0.f;
        if(rng_.uni() < (0.2f + 12.f * f2) * on * inv)
        {
            popEnv_ = 0.3f + 0.7f * rng_.uni();
            popImp  = (rng_.uni() > 0.5f ? 1.f : -1.f) * popEnv_;
        }
        popEnv_ *= popDecay_;
        o.gain *= (1.f - 0.5f * popEnv_);

        // --- crackle (sound) ---
        float imp = 0.f;
        if(rng_.uni() < (25.f + 500.f * f2) * on * inv)
        {
            float a = rng_.bi();
            imp     = a * a * a * 2.f;
        }
        o.sound = (crackle_.process(imp) * 0.6f + pop_.process(popImp) * 1.2f) * lvl * on;
        return o;
    }

  private:
    static inline float sm(float t) { return t * t * (3.f - 2.f * t); }
    Rng    rng_;
    float  sr_ = 48000.f, aAtk_ = 0.1f, aRel_ = 0.05f, popDecay_ = 0.99f;
    int    dropLeft_ = 0, snagLen_ = 0, snagPos_ = 0;
    float  dropTarget_ = 1.f, dropGain_ = 1.f, snagAmp_ = 0.f, nCr_ = 0.f, popEnv_ = 0.f;
    bool   snagRise_ = true;
    Biquad crackle_, pop_;
};

// ---------------------------------------------------------------------------
//  Noise: hiss + mechanical (hum / VCR)
// ---------------------------------------------------------------------------
struct NoiseGen
{
    Rng    rng[2];
    float  hissLp[2] = {0, 0};
    float  humPh = 0, vcrPh = 0, rumble = 0, humInc = 0, vcrInc = 0;
    Biquad buzz;
    void   init(float sr, float mainsHz)
    {
        rng[0].seed(0x1234567u); rng[1].seed(0x9e3779b9u);
        humInc = mainsHz / sr; vcrInc = 29.97f / sr;
        buzz.c = biq::bandpass(900.f, 2.f, sr);
    }
    inline float hiss(int ch)
    {
        float w = rng[ch].bi();
        hissLp[ch] += 0.18f * (w - hissLp[ch]);
        return (w - hissLp[ch]) * 0.9f;
    }
    // hum in [-1,1]-ish, vcr in [-1,1]-ish (shared by both channels)
    inline void mech(bool wantHum, bool wantVcr, float& hum, float& vcr)
    {
        hum = vcr = 0.f;
        if(wantHum)
        {
            humPh += humInc; if(humPh >= 1.f) humPh -= 1.f;
            float s1 = sinf(2.f * kPi * humPh), c1 = cosf(2.f * kPi * humPh);
            float s2 = 2.f * s1 * c1, c2 = 1.f - 2.f * s1 * s1;
            float s3 = 3.f * s1 - 4.f * s1 * s1 * s1, s4 = 2.f * s2 * c2;
            hum = 0.6f * s1 + 0.35f * s2 + 0.2f * s3 + 0.1f * s4;
        }
        if(wantVcr)
        {
            vcrPh += vcrInc;
            float imp = 0.f;
            if(vcrPh >= 1.f) { vcrPh -= 1.f; imp = 1.f; }
            rumble += 0.02f * (rng[0].bi() - rumble);
            vcr = buzz.process(imp) * 2.5f + rumble * 6.f;
        }
    }
};

// ---------------------------------------------------------------------------
//  Freeze (classic mode, AUX=FAIL + DROP BYP + SNAG BYP) and tape stop
// ---------------------------------------------------------------------------
struct Freezer
{
    static constexpr uint32_t N = 1u << 14, MASK = N - 1;
    float*   buf = nullptr;
    uint32_t w = 0, start = 0, p = 0, L = 7200, X = 1536;
    bool     frozen = false;
    float    amt = 0.f, a = 0.002f;
    void     init(float sr)
    {
        L = (uint32_t)(0.15f * sr); X = (uint32_t)(0.032f * sr);
        if(L > N - X - 64) L = N - X - 64;
        a = 1.f - expf(-1.f / (0.01f * sr));
    }
    inline float process(float x, bool on)
    {
        if(!buf) return x;
        if(on && !frozen) { frozen = true; start = (w - L) & MASK; p = 0; }
        if(!on && frozen) frozen = false;
        amt += ((on ? 1.f : 0.f) - amt) * a;
        if(!frozen) { buf[w] = x; w = (w + 1) & MASK; }
        if(amt < 0.0005f) return x;
        float v = buf[(start + p) & MASK];
        if(p >= L - X)
        {
            float wg = (float)(p - (L - X)) / (float)X;
            v        = v + (buf[(start + p - L) & MASK] - v) * wg;
        }
        if(++p >= L) p = 0;
        return x + (v - x) * amt;
    }
};

// Tape stop: the wet signal is read back from a ring buffer at a variable speed.
//  - while active the speed ramps 1 -> 0 (pitch falls, signal fades to a halt)
//  - after release it ramps 0 -> 1 (spin-up) while cross-fading back to the live signal
//  - a new gate during an unfinished release starts a *new* stop from the live
//    signal; the old, still lagging signal is faded out within 10 ms (retrigger-safe)
struct TapeStop
{
    static constexpr uint32_t N = 1u << 17, MASK = N - 1;
    float*   buf = nullptr;
    uint32_t w = 0;
    float    speed = 1.f, lag = 0.f, m = 1.f; // m = weight of the live signal
    float    lagB = 0.f, mB = 1.f, fadeB = 0.f;
    float    mStep = 0.002f, fStep = 0.002f;
    bool     wasActive = false;
    void     init(float sr)
    {
        mStep = 1.f / (0.01f * sr);
        fStep = 1.f / (0.01f * sr);
    }
    inline float readLag(float d, float live) const
    {
        if(d < 1.f)
            return live + (readHermite(buf, MASK, w, 1.f) - live) * d;
        return readHermite(buf, MASK, w, d);
    }
    // step = speed change per sample (1 / (ramp time * sr))
    inline float process(float x, bool active, float step)
    {
        if(!buf) return x;
        buf[w] = x;

        if(active) { speed -= step; if(speed < 0.f) speed = 0.f; }
        else       { speed += step; if(speed > 1.f) speed = 1.f; }

        // gate while an earlier stop is still lagging -> start over from live
        if(active && !wasActive && lag > 1.f)
        {
            lagB  = lag; mB = m; fadeB = 1.f;
            lag   = 0.f; m = 0.f;
        }
        wasActive = active;

        lag += 1.f - speed; // read pointer advances at 'speed'
        if(lag > (float)(N - 8)) lag = (float)(N - 8);

        float mt = active ? 0.f : clampf((speed - 0.3f) / 0.7f, 0.f, 1.f);
        float dm = mt - m;
        m += dm > mStep ? mStep : (dm < -mStep ? -mStep : dm);
        if(!active && speed >= 1.f && m >= 0.999f) lag = 0.f;

        float out = x;
        if(lag > 0.f || m < 1.f)
        {
            float a = readLag(lag, x) * clampf(speed * 10.f, 0.f, 1.f);
            out     = a + (x - a) * m;
        }
        if(fadeB > 0.f)
        {
            float a  = readLag(lagB, x);
            float ob = a + (x - a) * mB;
            out      = out + (ob - out) * fadeB;
            fadeB -= fStep;
        }
        w = (w + 1) & MASK;
        return out;
    }
};

// ---------------------------------------------------------------------------
//  Engine
// ---------------------------------------------------------------------------
class GenLossEngine
{
  public:
    struct Memory
    {
        float stop[2][TapeStop::N];
        float freeze[2][Freezer::N];
    };

    void Init(float sr, Memory* mem, float mainsHz = 50.f)
    {
        sr_ = sr;
        if(mem) memset(mem, 0, sizeof(Memory));
        models_.init(sr);
        lang_.init();
        for(int c = 0; c < 2; ++c)
        {
            wet_[c].init(sr, &lang_);
            dry_[c].init(sr, &lang_);
            if(mem)
            {
                wet_[c].fz.buf = mem->freeze[c];
                wet_[c].ts.buf = mem->stop[c];
            }
            wet_[c].eq.set(models_.get(0));
            dry_[c].eq.set(models_.get(0));
            fail_[c].init(sr, 0xA341316Cu + 7919u * (uint32_t)c);
        }
        noise_.init(sr, mainsHz);
        wow1_.init(sr, 0.9f, 11u);
        wow2_.init(sr, 3.1f, 22u);
        fl1_.init(sr, 22.f, 33u);
        fl2_.init(sr, 0.7f, 44u);
        calibrate();
        sVol_.setTime(0.02f, sr);   sDry_.setTime(0.02f, sr);
        sWow_.setTime(0.03f, sr);   sFlut_.setTime(0.03f, sr);  sFlutAmp_.setTime(0.03f, sr);
        sFail_.setTime(0.03f, sr);  sHiss_.setTime(0.03f, sr);
        sHum_.setTime(0.03f, sr);   sVcr_.setTime(0.03f, sr);
        sByp_.setTime(0.012f, sr);
        sVol_.reset(1.f); sByp_.reset(0.f);
    }

    void SetParams(const Params& p) { p_ = p; }

    // Gate/CV style outputs for the Eurorack side (valid after Process())
    bool  DropGate() const { return dropGate_; }
    bool  SnagGate() const { return snagGate_; }
    float WowOut() const { return wowOut_; }         // -1..1
    bool  FreezeActive() const { return freezeOn_; }
    int   ModelIndex() const { return modelIdx_; }

    void Process(const float* inL, const float* inR, float* outL, float* outR, size_t n)
    {
        const Params& p       = p_;
        const bool    classic = p.classic;

        // ----- model selection (13 steps with hysteresis) -----
        if(!classic)
        {
            float v   = clampf(p.model, 0.f, 1.f) * 13.f;
            int   idx = (int)v;
            if(idx > 12) idx = 12;
            if(idx != modelIdx_ && fabsf(v - ((float)modelIdx_ + 0.5f)) > 0.58f)
            {
                modelIdx_ = idx;
                for(int c = 0; c < 2; ++c)
                {
                    wet_[c].eq.set(models_.get(idx));
                    dry_[c].eq.set(models_.get(idx));
                }
            }
        }

        // ----- saturation -----
        const float sat    = clampf(p.saturate, 0.f, 1.f);
        const float drive  = 0.03f + 1.97f * sat * sat;
        const float inGain = inGainFor(p.inputGain);
        if(fabsf(drive - lastDrive_) > 1e-4f)
        {
            lastDrive_ = drive;
            for(int c = 0; c < 2; ++c) { wet_[c].hyst.setDrive(drive); dry_[c].hyst.setDrive(drive); }
        }
        StageCtx ctx;
        ctx.classic  = classic;
        ctx.inGain   = inGain;
        ctx.satScale = 1.f / (satGain(drive) * sqrtf(inGain));
        ctx.satMix   = classic ? 0.f : smooth01(sat / 0.15f);

        // ----- classic: GEN / LP / HP -----
        if(classic)
        {
            float g   = clampf(p.saturate / 0.97f, 0.f, 1.f);
            ctx.srrRatio = exp2f(-6.5f * (1.f - g));
            float lpF = 80.f * powf(250.f, clampf(p.model, 0.f, 1.f));
            float hpF = 20.f * powf(400.f, clampf(p.failure, 0.f, 1.f));
            for(int c = 0; c < 2; ++c)
            {
                wet_[c].lp.set(lpF, 1.1f, sr_); wet_[c].hp.set(hpF, 1.1f, sr_);
                dry_[c].lp.set(lpF, 1.1f, sr_); dry_[c].hp.set(hpF, 1.1f, sr_);
            }
        }

        // ----- aux -----
        const bool  fzCombo = classic && p.auxType == 2 && p.dropByp && p.snagByp;
        freezeOn_           = fzCombo && p.auxActive;
        ctx.freeze          = freezeOn_;
        const float auxStep = 1.f / ((0.01f + 4.0f * p.auxOnset * p.auxOnset) * sr_);
        const bool  stopActive = p.auxActive && p.auxType == 0;

        // ----- targets -----
        const float vK     = clampf(p.volume, 0.f, 1.f);
        const float volT   = vK < 0.5f ? (2.f * vK) * (2.f * vK) : 1.f + (vK - 0.5f) * 2.f;
        const float dryT   = p.dry * p.dry;
        const float wowT   = 0.014f * powf(clampf(p.wow, 0.f, 1.f), 1.6f);
        const float flT    = 0.0003f * powf(clampf(p.flutter, 0.f, 1.f), 1.3f);
        const float ampT   = classic ? 0.f : 0.35f * powf(clampf(p.flutter, 0.f, 1.f), 1.5f);
        const float hissT  = 0.05f * p.hiss * p.hiss;
        float       m      = (p.mech - 0.5f) * 2.f;
        float       mAbs   = fabsf(m) < 0.04f ? 0.f : (fabsf(m) - 0.04f) / 0.96f;
        const bool  wantHum = !p.humByp && m > 0.f && mAbs > 0.f;
        const bool  wantVcr = !p.humByp && m < 0.f && mAbs > 0.f;
        const float humT   = wantHum ? 0.08f * mAbs * mAbs : 0.f;
        const float vcrT   = wantVcr ? 0.12f * mAbs * mAbs : 0.f;
        const float panDepth = clampf(0.3f + 1.2f * p.wow, 0.f, 1.f);
        const float fBase  = classic ? 0.f : clampf(p.failure, 0.f, 1.f);

        const float scale = 1.f / sr_;
        (void)scale;

        for(size_t i = 0; i < n; ++i)
        {
            // aux amounts
            for(int t = 0; t < 3; ++t)
            {
                float tg = (p.auxActive && p.auxType == t) ? 1.f : 0.f;
                if(auxAmt_[t] < tg) auxAmt_[t] = fminf(tg, auxAmt_[t] + auxStep);
                else if(auxAmt_[t] > tg) auxAmt_[t] = fmaxf(tg, auxAmt_[t] - auxStep);
            }
            ctx.filterBypass = auxAmt_[1];
            const float failMax = fzCombo ? 0.f : auxAmt_[2];

            float vol   = sVol_.process(volT);
            float dryG  = sDry_.process(dryT);
            float wowD  = sWow_.process(wowT) * sr_;
            float flD   = sFlut_.process(flT) * sr_;
            float ampD  = sFlutAmp_.process(ampT);
            float F     = sFail_.process(lerpf(fBase, 1.f, failMax));
            float hissA = sHiss_.process(hissT);
            float humA  = sHum_.process(humT);
            float vcrA  = sVcr_.process(vcrT);
            float byp   = sByp_.process(p.bypass ? 1.f : 0.f);

            // modulators
            float wowM = 0.65f * wow1_.process() + 0.35f * wow2_.process();
            flPh_ += (9.f + 3.f * fl2_.process()) * scale;
            if(flPh_ >= 1.f) flPh_ -= 1.f;
            float flM = 0.55f * sinf(2.f * kPi * flPh_) + 0.45f * fl1_.process();
            float modDelay = wowD * (1.f + wowM) + flD * (1.f + flM);
            float ampG     = 1.f + ampD * flM;

            // failure
            FailureOut fo[2];
            fo[0] = fail_[0].process(F, p.dropByp, p.snagByp, p.crinkle);
            fo[1] = p.spread ? fail_[1].process(F, p.dropByp, p.snagByp, p.crinkle) : fo[0];
            dropGate_ = fo[0].drop;
            snagGate_ = fo[0].snag;

            // noise (mech shared, hiss per channel)
            float hum, vcr;
            noise_.mech(wantHum && humA > 1e-5f, wantVcr && vcrA > 1e-5f, hum, vcr);
            float mechN = hum * humA + vcr * vcrA;

            float xin[2];
            xin[0] = inL[i];
            xin[1] = p.miso ? inL[i] : inR[i];

            float y[2];
            for(int c = 0; c < 2; ++c)
            {
                float nz = (hissA > 1e-6f ? noise_.hiss(c) * hissA : 0.f) + mechN;
                // wet
                float w = wet_[c].pre(xin[c], nz, ctx);
                w       = wet_[c].dl.process(w, modDelay + fo[c].delay + 1.f);
                w *= ampG * fo[c].gain;
                w = wet_[c].post(w, ctx);
                w = wet_[c].ts.process(w, stopActive, auxStep);
                w = w * vol + fo[c].sound;
                // dry
                float d;
                if(p.dryType && dryG > 1e-4f)
                {
                    d = dry_[c].pre(xin[c], 0.f, ctx);
                    d = dry_[c].dl.process(d, fo[c].delay + 1.f);
                    d *= fo[c].gain;
                    d = dry_[c].post(d, ctx);
                }
                else
                {
                    d = dry_[c].dz;
                    dry_[c].dz = xin[c];
                }
                y[c] = w + d * dryG;
            }

            // classic stereo spread = pan driven by WOW
            if(classic && p.spread)
            {
                float pos = clampf(0.5f + 0.5f * wowM * panDepth, 0.f, 1.f);
                y[0] *= cosf(pos * 0.5f * kPi) * 1.41421356f;
                y[1] *= sinf(pos * 0.5f * kPi) * 1.41421356f;
            }

            outL[i] = softClip(lerpf(y[0], xin[0], byp));
            outR[i] = softClip(lerpf(y[1], xin[1], byp));
            wowOut_ = wowM * (0.25f + 0.75f * p.wow);
        }
    }

  private:
    static inline float inGainFor(int i) { return i <= 0 ? 1.f : (i == 1 ? 2.f : 4.f); }

    struct StageCtx
    {
        bool  classic = false, freeze = false;
        float satMix = 0.f, satScale = 1.f, inGain = 1.f, filterBypass = 0.f, srrRatio = 1.f;
    };

    struct Channel
    {
        Hysteresis      hyst;
        DcBlock         dc;
        ModelEq         eq;
        DelayLine<4096> dl;
        Svf             lp, hp;
        float           srrPhase = 0.f, srrHold = 0.f, dz = 0.f;
        Freezer         fz;
        TapeStop        ts;
        void            init(float sr, const LangevinTable* lt)
        {
            hyst.init(sr, lt); eq.init(sr); fz.init(sr); ts.init(sr);
        }
        inline float pre(float x, float noise, const StageCtx& c)
        {
            x = fz.process(x, c.freeze);
            if(c.classic) return x + noise;
            if(c.satMix > 0.f)
            {
                float y = dc.process(hyst.process(x * c.inGain) * c.satScale);
                x       = lerpf(x, y, c.satMix);
            }
            x += noise;
            float m = eq.process(x);
            return lerpf(m, x, c.filterBypass);
        }
        inline float post(float x, const StageCtx& c)
        {
            if(!c.classic) return x;
            float s = x;
            if(c.srrRatio < 0.995f)
            {
                srrPhase += c.srrRatio;
                if(srrPhase >= 1.f) { srrPhase -= 1.f; srrHold = s; }
                s = srrHold;
            }
            float l, h, t;
            lp.process(s, l, t);
            hp.process(l, t, h);
            return lerpf(h, s, c.filterBypass);
        }
    };

    // measure the small-signal gain of the hysteresis model for level matching
    void calibrate()
    {
        for(int i = 0; i <= kTab; ++i)
        {
            Hysteresis h;
            h.init(sr_, &lang_);
            h.setDrive(kTabMax * (float)i / (float)kTab);
            const float f = 250.f, amp = 0.25f;
            int per = (int)(sr_ / f);
            double sIn = 0, sOut = 0;
            for(int k = 0; k < per * 11; ++k)
            {
                float x = amp * sinf(2.f * kPi * f * (float)k / sr_);
                float o = h.process(x);
                if(k >= per * 6) { sIn += x * x; sOut += o * o; }
            }
            float g = sIn > 0 ? sqrtf((float)(sOut / sIn)) : 1.f;
            gainTab_[i] = g < 1e-4f ? 1e-4f : g;
        }
    }
    float satGain(float d) const
    {
        float x = clampf(d, 0.f, kTabMax) * ((float)kTab / kTabMax);
        int   i = (int)x;
        if(i >= kTab) return gainTab_[kTab];
        return lerpf(gainTab_[i], gainTab_[i + 1], x - (float)i);
    }

    float     sr_ = 48000.f;
    Params    p_;
    ModelBank models_;
    LangevinTable lang_;
    Channel   wet_[2], dry_[2];
    FailureChan fail_[2];
    NoiseGen  noise_;
    SmoothRandom wow1_, wow2_, fl1_, fl2_;
    static constexpr int   kTab    = 20;
    static constexpr float kTabMax = 2.f;
    float     flPh_ = 0.f, lastDrive_ = -1.f, gainTab_[kTab + 1];
    float     auxAmt_[3] = {0, 0, 0};
    int       modelIdx_  = 0;
    bool      dropGate_ = false, snagGate_ = false, freezeOn_ = false;
    float     wowOut_ = 0.f;
    Smooth    sVol_, sDry_, sWow_, sFlut_, sFlutAmp_, sFail_, sHiss_, sHum_, sVcr_, sByp_;
};

} // namespace genloss