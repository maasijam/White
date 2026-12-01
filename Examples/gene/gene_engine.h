// morphagene_engine.h
// Tape + microsound (Reels / Splices / Genes) engine modelled after the
// Make Noise / Soundhack Morphagene.  Hardware independent: no libDaisy needed,
// so it can be unit-tested on a PC.  All real-time code is allocation free.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mg
{
struct Frame
{
    float l, r;
};

// ---- Memory layout ---------------------------------------------------------
// The current reel lives in SDRAM (64 MB on the Daisy Seed).  2.9 min stereo
// float @48k is 66.8 MB, which just fits.  Further reels live on the SD card.
#ifndef MG_TOTAL_SECONDS
#define MG_TOTAL_SECONDS 174 // 2.9 minutes
#endif

constexpr size_t kMaxSplices  = 300;
constexpr size_t kMaxVoices   = 8;
constexpr int    kMaxReelSlots = 32; // mg1.wav ... mgw.wav
constexpr size_t kTotalFrames = 48000u * MG_TOTAL_SECONDS;
// The SDRAM block holds the reel and, at its end, the buffer for the reel preview (reel mode):
// 169 s reel + 5 s preview = 174 s.
constexpr uint32_t kPreviewSeconds = 5;
constexpr size_t   kPreviewFrames  = 48000u * kPreviewSeconds;
constexpr size_t   kReelFrames     = kTotalFrames - kPreviewFrames;
static_assert(kTotalFrames * sizeof(Frame) <= 67000000u,
              "Reel memory does not fit into the 64 MB SDRAM");

// ---- User options (the Morphagene's options.txt) ---------------------------
struct Options
{
    uint8_t inop = 0; // 0 record SOS mix, 1 record input only
    uint8_t omod = 0; // 0 organize at end of gene, 1 organize immediately
    uint8_t gnsm = 0; // 0 classic gene window, 1 smooth gene window
    uint8_t rsop = 0; // 0 REC = same splice / REC+SPLICE = new, 1 swapped
    uint8_t pmod = 0; // 0 classic, 1 momentary, 2 trigger loop
    uint8_t ckop = 0; // 0 hybrid, 1 gene shift only, 2 time stretch only
    uint8_t cvop = 0; // CV out 1: 0 envelope follower, 1 gene ramp
    uint8_t mcrm = 0; // morph chord ratios: 0 fixed (gene 2..4 = mcr1..3), 1 random per gene
    float   mcr[3] = {2.f, 3.f, 4.f}; // morph chord ratios (negative = reverse)
};

// ---- Per-block control values (already combined knob + CV) -----------------
struct Params
{
    float sos      = 1.f;   // 0..1   0 = live only, 1 = loop only
    float gene     = 0.f;   // 0..1   0 = whole splice
    float vari     = 0.5f;  // -1..1  0 = stop, +-0.5 = 1:1 speed
    float morph    = 0.15f; // 0..1   ~0.15 = seamless 1/1
    float slide    = 0.f;   // 0..1
    float organize = 0.f;   // 0..1
};

enum SpeedState : uint8_t
{
    SPEED_STOP,
    SPEED_FWD,
    SPEED_REV,
    SPEED_UNITY,
    SPEED_OCT_UP,
    SPEED_OCT_DOWN
};
enum MorphLed : uint8_t
{
    MORPH_GAPS,
    MORPH_UNITY,
    MORPH_OVERLAP,
    MORPH_STRETCH
};

struct Status
{
    bool    recording   = false;
    bool    rec_waiting = false; // waiting for clock
    bool    busy        = false; // heavy edit running ("SD busy")
    bool    reel_mode   = false;
    bool    clk_active  = false;
    bool    eosg        = false;
    bool    erase_flash = false;
    bool    clk_flash   = false;
    int     reel = 0, splice = 0, pending_splice = 0, n_splices = 0;
    int     gain_step = 1;
    int     speed_state = SPEED_FWD;
    int     morph_led   = MORPH_UNITY;
    int     clock_mode  = 0; // 0 none, 1 gene shift, 2 time stretch
    float   speed = 0.f, morph_n = 1.f;
    float   play_pos = 0.f; // 0..1 in splice
    float   ramp = 0.f;     // 0..1 gene ramp
    float   env  = 0.f;     // output envelope
    float   reel_fill = 0.f;
    bool    sd_present = false;
    bool    sd_busy    = false; // saving / loading a reel
    int     reel_hi    = -1;    // reel mode: highlighted slot, -1 = "new reel"
    int     reel_count = 0;     // number of reels on the card
};

struct ReelRequest
{
    enum Type : uint8_t
    {
        NONE,
        LOAD,       // load reel in slot
        NEW,        // start an empty new reel
        DELETE_REEL // delete reel file in slot
    };
    Type type = NONE;
    int  slot = -1;
};

// Snapshot handed to the storage layer by Engine::BeginSave().
struct SaveJob
{
    bool     full = false;      // rewrite everything
    uint32_t lo = 0, hi = 0;    // dirty audio range [lo,hi) in frames (if !full)
    uint32_t len = 0, n = 0;    // reel length, number of splices
    uint32_t marker[kMaxSplices + 1] = {0};
};

class Engine
{
  public:
    enum class RecType : uint8_t
    {
        None,
        New,
        Same
    };

    // ------------------------------------------------------------------ init
    void Init(Frame* mem, size_t totalFrames, float sr)
    {
        sr_ = sr;
        reel_.data = mem;
        reel_.cap  = (uint32_t)totalFrames;
        reel_.len  = 0;
        reel_.n    = 0;
        kill_step_       = 1.f / (0.0015f * sr);
        fade_min_        = 0.002f * sr;
        min_gene_        = 32.f;
        clk_timeout_     = (uint32_t)(3.5f * sr);
        min_clk_period_  = sr / 18.f;
        rec_ramp_        = 1.f / (0.004f * sr);
        resize_min_      = (uint32_t)(0.1f * sr);
        rem_min_         = 0.25f * sr;
        eosg_len_        = (uint32_t)(0.008f * sr);
        samples_since_clk_ = clk_timeout_ + 1;
        speed_  = 1.f;
        mi_     = computeMorph(tgt_.morph);
        full_   = true;
    }

    void SetOptions(const Options& o) { opt_ = o; }
    const Options& GetOptions() const { return opt_; }

    // --------------------------------------------------------------- control
    void SetParams(const Params& p)
    {
        tgt_  = p;
        mi_   = computeMorph(p.morph);
        full_ = p.gene < kFullThresh;

        if(reel_mode_)
        {
            // Organize highlights a reel; the last entry is "new reel"
            reel_org_idx_ = quantIdx(p.organize, reelEntries(), reel_org_idx_);
            if(reel_org_idx_ != reel_hi_)
                prev_active_ = false; // another reel is highlighted: the old preview is wrong now
            reel_hi_ = reel_org_idx_;
            return;
        }
        Reel& R = reel();
        if(R.n == 0)
            return;
        const int n   = (int)R.n;
        const int idx = quantIdx(p.organize, n, org_idx_);
        if(n != org_n_)
        {
            org_n_   = n;
            org_idx_ = idx; // table size changed: resync silently
        }
        else if(idx != org_idx_)
        {
            org_idx_ = idx;
            pending_sel_ = (uint32_t)idx; // Organize has priority over Shift
            if(opt_.omod)
                applyPending(true);
        }
    }

    // gate / clock inputs (call once per block with the *edge*)
    void ClockEdge()
    {
        if(samples_since_clk_ < clk_timeout_)
        {
            const float p = (float)samples_since_clk_;
            clk_period_   = clk_period_ > 0.f ? 0.5f * (clk_period_ + p) : p;
        }
        else
            clk_period_ = 0.f;
        samples_since_clk_ = 0;
        clk_flash_cnt_     = (uint32_t)(0.03f * sr_);

        if(rec_wait_)
        {
            rec_wait_ = false;
            toggleRec(rec_wait_type_);
        }
        Reel& R = reel();
        if(R.n == 0 || full_)
            return;
        const ClockMode m = clockMode();
        const float     L = (float)spliceLen(R, sel_);
        if(L < 16.f)
            return;
        const float D = geneDur(L);
        if(m == CLK_GENE_SHIFT && playing_)
        {
            ptr_ = wrapd(ptr_ + std::max(1.0, (double)D * std::fabs(speed_)), L);
            retrigger();
        }
        else if(m == CLK_STRETCH)
        {
            ts_base_  = wrapd(ts_base_ + D, L);
            ts_phase_ = 0.f;
        }
    }

    void PlayGate(bool level)
    {
        if(level != play_raw_)
            play_seen_edge_ = true; // patched (or at least active)
        const bool rising  = level && !play_raw_;
        const bool falling = !level && play_raw_;
        play_raw_          = level;
        if(opt_.pmod == 0)
        {
            if(rising)
            {
                playing_ = true;
                retrigger();
            }
        }
        else if(opt_.pmod == 1)
        {
            if(rising)
            {
                playing_ = true;
                retrigger();
            }
            if(falling)
            {
                playing_ = false;
                killAll();
            }
        }
        else if(rising)
        {
            playing_ = true;
            retrigger();
        }
    }
    void RecGateEdge() { requestRec(opt_.rsop ? RecType::New : RecType::Same); }
    void ShiftEdge()
    {
        if(!b_sh_.down)
            incrementSplice();
    }
    void SpliceEdge() { addMarker(); }

    // Button handling: pass the current (debounced) button levels once per block.
    void Buttons(bool rec, bool splice, bool shift, float dt)
    {
        const bool recP = rec && !b_rec_.down, recR = !rec && b_rec_.down;
        const bool splP = splice && !b_spl_.down, splR = !splice && b_spl_.down;
        const bool shP = shift && !b_sh_.down, shR = !shift && b_sh_.down;
        b_rec_.down = rec;
        b_spl_.down = splice;
        b_sh_.down  = shift;

        if(shP)
        {
            if(b_rec_.down && b_rec_.pend == P_SINGLE)
            {
                gain_step_ = (gain_step_ + 1) & 3; // hold REC + press SHIFT
                b_rec_.pend = b_sh_.pend = P_DONE;
            }
            else
                b_sh_.pend = P_SINGLE;
        }
        if(splP)
        {
            b_spl_.held = 0.f;
            if(b_rec_.down && b_rec_.pend == P_SINGLE)
            {
                startRecord(RecType::New); // hold REC + press SPLICE
                b_rec_.pend = b_spl_.pend = P_DONE;
            }
            else if(b_sh_.down)
            {
                b_spl_.pend = P_COMBO;
                b_sh_.pend  = P_DONE;
            }
            else
                b_spl_.pend = P_SINGLE;
        }
        if(recP)
        {
            b_rec_.held = 0.f;
            if(rec_.active && !rec_.stopping)
            {
                requestRec(RecType::Same); // stop
                b_rec_.pend = P_DONE;
            }
            else if(b_spl_.down && b_spl_.pend == P_SINGLE)
            {
                toggleReelMode(); // hold SPLICE + press REC
                b_rec_.pend = b_spl_.pend = P_DONE;
            }
            else if(b_sh_.down)
            {
                b_rec_.pend = P_COMBO;
                b_sh_.pend  = P_DONE;
            }
            else
                b_rec_.pend = P_SINGLE;
        }

        // 3 s holds with SHIFT
        if(b_rec_.down && b_rec_.pend == P_COMBO)
        {
            b_rec_.held += dt;
            if(b_rec_.held >= 3.f)
            {
                if(reel_mode_)
                    deleteHighlightedReel();
                else
                    clearReel();
                b_rec_.pend = P_DONE;
            }
        }
        if(b_spl_.down && b_spl_.pend == P_COMBO)
        {
            b_spl_.held += dt;
            if(b_spl_.held >= 3.f)
            {
                deleteAllMarkers();
                b_spl_.pend = P_DONE;
            }
        }

        // releases = single press actions
        if(recR)
        {
            if(b_rec_.pend == P_SINGLE && !reel_mode_)
                requestRec(opt_.rsop ? RecType::New : RecType::Same);
            else if(b_rec_.pend == P_COMBO)
            {
                if(reel_mode_)
                    deleteHighlightedReel();
                else
                    deleteSpliceAudio();
            }
            b_rec_.pend = P_NONE;
        }
        if(splR)
        {
            if(!reel_mode_)
            {
                if(b_spl_.pend == P_SINGLE)
                    addMarker();
                else if(b_spl_.pend == P_COMBO)
                    deleteNextMarker();
            }
            b_spl_.pend = P_NONE;
        }
        if(shR)
        {
            if(b_sh_.pend == P_SINGLE && !reel_mode_)
                incrementSplice();
            b_sh_.pend = P_NONE;
        }
    }

    // --------------------------------------------------------------- audio
    void Process(const float* const* in, float** out, size_t n)
    {
        if(edit_lock_)
        {
            for(size_t i = 0; i < n; i++)
                out[0][i] = out[1][i] = 0.f;
            return;
        }
        Reel&      R    = reel_;
        const bool have = R.n > 0 && sel_ < R.n;

        // ---- block setup
        const float spd_tgt = mapVari(tgt_.vari);
        const float gc_tgt  = 1.f / std::sqrt(mi_.N);
        const float in_gain = kGainSteps[gain_step_];
        cm_ = (clkActive() && !full_ && have) ? clockMode() : CLK_NONE;
        if(cm_ != cm_prev_)
        {
            ptr_      = 0.0;
            ts_base_  = 0.0;
            ts_phase_ = 0.f;
            cm_prev_  = cm_;
        }
        // reel mode: while another reel (or "new reel") is highlighted the current reel is muted
        const bool  muteMain = reel_mode_ && slotOfEntry(reel_hi_) != reel_slot_;
        const float mainTgt  = muteMain ? 0.f : 1.f;
        const float prevTgt  = (prev_buf_ && prev_active_ && muteMain && prev_len_ >= 256) ? 1.f : 0.f;
        const float Lcur = have ? (float)spliceLen(R, sel_) : 0.f;
        const float Dcur = have ? geneDur(Lcur) : 0.f;
        if(have && Lcur >= 16.f)
        {
            float gt, gf, hint = 0.f, hu = 1e30f;
            for(const Voice& hv : voices_)
                if(hv.active && !hv.killing && hv.full && hv.traveled < hu)
                {
                    hu   = (float)hv.traveled;
                    hint = hv.total;
                }
            geneParams(Lcur, Dcur, hint, gt, gf, cur_spacing_, cur_gap_);
            if(resize_age_ < 0xFFFF0000u)
                resize_age_ += (uint32_t)n;
            checkGeneResize(gt);
        }
        else
        {
            cur_spacing_ = 0.f;
            cur_gap_     = 0.f;
        }

        for(size_t i = 0; i < n; i++)
        {
            // smoothing
            speed_ += 0.002f * (spd_tgt - speed_);
            sos_ += 0.004f * (tgt_.sos - sos_);
            gc_ += 0.0005f * (gc_tgt - gc_);
            if(samples_since_clk_ < 0xFFFFFFF0u)
                samples_since_clk_++;
            if(change_age_ < 0xFFFFFFF0u)
                change_age_++;
            // A REC request waits for the next clock edge. If the clock disappears (stopped,
            // unpatched, noise) it must not wait forever: carry it out now.
            if(rec_wait_ && samples_since_clk_ >= clk_timeout_)
            {
                rec_wait_ = false;
                toggleRec(rec_wait_type_);
            }

            // input (+ right normalled to left when nothing patched)
            const float rawL = in[0][i], rawR = in[1][i];
            r_env_       = std::max(std::fabs(rawR), r_env_ * 0.99998f);
            const float inL = rawL * in_gain;
            const float inR = (r_env_ < 5e-4f ? rawL : rawR) * in_gain;

            // time stretch pointer
            if(cm_ == CLK_STRETCH && have)
            {
                if(clk_period_ > 0.f)
                    ts_phase_ = std::min(
                        1.f,
                        ts_phase_ + 1.f / std::max(clk_period_, min_clk_period_));
                ptr_ = ts_base_ + (double)ts_phase_ * Dcur;
            }

            // gene scheduler
            if(have && playing_)
            {
                acc_ += full_ ? std::fabs(speed_) : 1.f;
                // Silence is only allowed for the length of the gap: if no gene is sounding and the
                // gap is over (e.g. because the schedule was stretched by a new Gene-Size) the next
                // gene starts at once.
                if(n_active_ == 0)
                    silent_acc_ += full_ ? std::fabs(speed_) : 1.f;
                else
                    silent_acc_ = 0.f;
                if(force_spawn_ || acc_ >= cur_spacing_ || (n_active_ == 0 && silent_acc_ >= cur_gap_))
                {
                    silent_acc_ = 0.f;
                    // (spacing is re-evaluated every block, so it follows Gene-Size/Morph live)
                    acc_ = (force_spawn_ || acc_ >= 2.f * cur_spacing_) ? 0.f
                                                                         : std::max(0.f, acc_ - cur_spacing_);
                    force_spawn_ = false;
                    doSpawn(R);
                }
            }

            // voices
            float  plL = 0.f, plR = 0.f;
            Voice* lead   = nullptr;
            float  lead_u = 1e30f;
            int    na     = 0;
            for(Voice& v : voices_)
            {
                if(!v.active)
                    continue;
                if(!v.killing)
                    na++;
                const float u   = v.full ? (float)v.traveled : v.t;
                float       e   = 1.f;
                if(u < v.fade)
                    e = u / v.fade;
                const float rem = v.total - u;
                if(rem < v.fade)
                    e = std::min(e, std::max(rem, 0.f) / v.fade);
                // never run into the end (or start) of the splice: fade out before it
                const float remB = (float)(v.maxTravel - v.traveled);
                if(remB < v.fade)
                    e = std::min(e, std::max(remB, 0.f) / v.fade);
                e = e * e * (3.f - 2.f * e);
                if(v.killing)
                {
                    v.kg -= kill_step_;
                    if(v.kg <= 0.f)
                    {
                        v.active = false;
                        continue;
                    }
                    e *= v.kg;
                }
                const Frame s  = hermite(R.data + v.start, v.len, v.rel);
                const float gl = v.pan > 0.5f ? 2.f * (1.f - v.pan) : 1.f;
                const float gr = v.pan < 0.5f ? 2.f * v.pan : 1.f;
                plL += s.l * e * gl;
                plR += s.r * e * gr;
                if(!v.killing && u < lead_u)
                {
                    lead_u = u;
                    lead   = &v;
                }
                const double step = (double)speed_ * v.ratio;
                const double Ld   = (double)v.len;
                v.rel += step;
                while(v.rel >= Ld)
                    v.rel -= Ld;
                while(v.rel < 0.0)
                    v.rel += Ld;
                v.traveled += std::fabs(step);
                v.t += 1.f;
                const bool done = v.traveled >= v.maxTravel || (!v.full && v.t >= v.total);
                if(done)
                {
                    v.active = false;
                    if(!v.killing)
                        eosg_cnt_ = eosg_len_;
                }
            }
            n_active_ = na;
            if(lead)
            {
                head_valid_ = true;
                head_abs_   = lead->start + (uint32_t)lead->rel;
                head_frac_  = (float)(lead->rel / (double)lead->len);
                ramp_       = lead->full ? (float)(lead->traveled / lead->total)
                                         : lead->t / lead->total;
            }
            else
                head_valid_ = false;

            const float sg = std::min(1.f, std::fabs(speed_) * 40.f); // stop fade
            plL *= gc_ * sg;
            plR *= gc_ * sg;

            const float mixL = sos_ * plL + (1.f - sos_) * inL;
            const float mixR = sos_ * plR + (1.f - sos_) * inR;
            main_gain_ += 0.004f * (mainTgt - main_gain_);
            prev_gain_ += 0.004f * (prevTgt - prev_gain_);
            float oL = mixL * main_gain_, oR = mixR * main_gain_;
            if(prev_gain_ > 0.0005f && prev_len_ >= 256) // preview loop, 2 ms fades at the ends
            {
                uint32_t pp = prev_pos_;
                if(pp >= prev_len_)
                    pp = 0;
                float edge = 1.f;
                if(pp < 96)
                    edge = (float)pp / 96.f;
                else if(pp + 96 > prev_len_)
                    edge = (float)(prev_len_ - pp) / 96.f;
                oL += prev_buf_[pp].l * prev_gain_ * edge;
                oR += prev_buf_[pp].r * prev_gain_ * edge;
                prev_pos_ = pp + 1 >= prev_len_ ? 0 : pp + 1;
            }
            out[0][i] = oL;
            out[1][i] = oR;

            if(rec_.active)
                writeRecord(R, inL, inR, mixL, mixR);

            const float a = std::max(std::fabs(mixL), std::fabs(mixR));
            env_ += (a > env_ ? 0.02f : 0.0008f) * (a - env_);
            if(eosg_cnt_)
                eosg_cnt_--;
            if(clk_flash_cnt_)
                clk_flash_cnt_--;
            if(erase_cnt_)
                erase_cnt_--;
        }
        updateStatus(R);
    }

    // Heavy, non real-time edits.  Call from the main loop.
    void ServiceMain()
    {
        const uint8_t c = edit_cmd_;
        if(!c)
            return;
        edit_lock_ = true;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        Reel& R = reel();
        if(c == CMD_DEL_SPLICE && R.n > 0 && sel_ < R.n && !rec_.active)
        {
            const uint32_t s   = R.marker[sel_];
            const uint32_t e   = spliceEnd(R, sel_);
            const uint32_t len = e - s;
            if(e < R.len)
                std::memmove(R.data + s, R.data + e, (R.len - e) * sizeof(Frame));
            R.len -= len;
            for(uint32_t j = sel_; j + 1 < R.n; j++)
                R.marker[j] = R.marker[j + 1] - len;
            R.n--;
            if(R.n == 0)
                R.len = 0;
            if(sel_ >= R.n && R.n > 0)
                sel_ = R.n - 1;
            pending_sel_ = sel_;
            markFull();
            markMarkers();
        }
        for(Voice& v : voices_)
            v.active = false;
        force_spawn_ = true;
        org_n_       = -1;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        edit_cmd_  = 0;
        edit_lock_ = false;
    }

    // ---------------------------------------------------------- storage API
    // All of these are called from the main loop by the SD card layer.
    void SetSdPresent(bool p)
    {
        sd_present_ = p;
        if(!p)
        {
            reel_mode_   = false;
            prev_active_ = false;
        }
    }
    // exists_mask: bit n set = reel file in slot n exists; cur: slot of loaded reel
    void SetReelSlots(uint32_t exists_mask, int cur)
    {
        reel_exists_ = exists_mask;
        reel_slot_   = cur < 0 ? 0 : (cur >= kMaxReelSlots ? kMaxReelSlots - 1 : cur);
        if(reel_hi_ >= reelEntries())
            reel_hi_ = reelEntries() - 1;
    }
    int  CurrentSlot() const { return reel_slot_; }
    // ---- reel preview.  The buffer (kPreviewFrames) is filled by the SD layer with the start of
    // the highlighted reel; the engine plays it in a loop while a reel other than the current one
    // (or "new reel") is highlighted in reel mode, and mutes the current reel meanwhile.
    void InitPreview(Frame* mem, uint32_t frames)
    {
        prev_buf_ = mem;
        prev_cap_ = frames;
    }
    Frame*   PreviewBuffer() { return prev_buf_; }
    uint32_t PreviewCapacity() const { return prev_cap_; }
    void     PreviewStart(uint32_t len) // buffer is filled, play it (from the start)
    {
        prev_len_    = len > prev_cap_ ? prev_cap_ : len;
        prev_pos_    = 0;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        prev_active_ = true;
    }
    void PreviewStop() { prev_active_ = false; }
    bool TakeReelRequest(ReelRequest& r)
    {
        const uint8_t t = req_type_;
        if(!t)
            return false;
        r.type    = (ReelRequest::Type)t;
        r.slot    = req_slot_;
        req_type_ = 0;
        return true;
    }
    int  GetGainStep() const { return gain_step_; }
    void SetGainStep(int g) { gain_step_ = g & 3; }

    bool SaveDue(uint32_t idle_ms) const
    {
        return dirtyAny() && !rec_.active && !rec_wait_ && !sd_busy_ && !edit_cmd_
               && !edit_lock_ && change_age_ >= (uint32_t)((float)idle_ms * sr_ * 0.001f);
    }
    // Takes a consistent snapshot of what has to be written. Returns false if nothing to
    // do or if it is not safe right now (recording, delete running ...).  Audio-changing
    // operations are blocked until EndSave().
    bool BeginSave(SaveJob& j)
    {
        if(edit_cmd_ || edit_lock_ || sd_busy_)
            return false;
        sd_busy_ = true; // set first: the audio side then refuses to start a recording
        std::atomic_signal_fence(std::memory_order_seq_cst);
        if(rec_.active || rec_wait_ || !dirtyAny())
        {
            sd_busy_ = false;
            return false;
        }
        j.full         = dirty_full_;
        j.lo           = dirty_lo_;
        j.hi           = dirty_hi_;
        dirty_full_    = false;
        dirty_lo_      = 0xFFFFFFFFu;
        dirty_hi_      = 0;
        dirty_markers_ = false; // cleared before the snapshot: later edits set it again
        Reel&    R     = reel_;
        uint32_t v;
        do
        {
            v   = marker_ver_;
            j.n = std::min<uint32_t>(R.n, kMaxSplices);
            j.len = R.len;
            for(uint32_t i = 0; i < j.n; i++)
                j.marker[i] = R.marker[i];
            std::atomic_signal_fence(std::memory_order_seq_cst);
        } while(v != marker_ver_);
        if(!j.full && j.hi > j.len)
            j.hi = j.len;
        return true;
    }
    void RequeueSave(const SaveJob& j) // writing failed: remember it is still dirty
    {
        if(j.full)
            dirty_full_ = true;
        else if(j.hi > j.lo)
        {
            dirty_lo_ = std::min(dirty_lo_, j.lo);
            dirty_hi_ = std::max(dirty_hi_, j.hi);
        }
        dirty_markers_ = true;
        change_age_    = 0;
    }
    void EndSave() { sd_busy_ = false; }

    // Loading: BeginLoad() mutes the audio, the caller fills ReelData() (up to
    // ReelCapacity() frames), EndLoad() installs length + splice markers (sorted).
    void BeginLoad()
    {
        sd_busy_   = true;
        edit_lock_ = true;
        st_.sd_busy = true;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        rec_.active = false;
        rec_wait_   = false;
    }
    void EndLoad(uint32_t len, const uint32_t* markers, uint32_t n)
    {
        Reel& R = reel_;
        R.len   = std::min(len, R.cap);
        R.n     = 0;
        if(R.len >= 16)
        {
            R.marker[0] = 0;
            R.n         = 1;
            for(uint32_t i = 0; markers && i < n && R.n < kMaxSplices; i++)
            {
                const uint32_t m = markers[i];
                if(m < R.marker[R.n - 1] + 16 || m + 16 > R.len)
                    continue;
                R.marker[R.n++] = m;
            }
        }
        else
            R.len = 0;
        sel_ = pending_sel_ = 0;
        org_n_              = -1;
        ptr_ = ts_base_ = 0.0;
        ts_phase_       = 0.f;
        for(Voice& v : voices_)
            v.active = false;
        force_spawn_   = true;
        dirty_full_    = false;
        dirty_lo_      = 0xFFFFFFFFu;
        dirty_hi_      = 0;
        dirty_markers_ = false;
        marker_ver_++;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        edit_lock_  = false;
        sd_busy_    = false;
        st_.sd_busy = false;
    }
    uint32_t ReelCapacity() { return reel_.cap; }
    bool     IsDirty() const { return dirtyAny(); }
    // e.g. a reel that was recorded without a card gets written when a card is mounted
    void MarkAllDirty()
    {
        markFull();
        markMarkers();
    }

    const Status& GetStatus() const { return st_; }

    // direct access for tests
    // pitch ratios of the currently sounding genes (for tests / debugging)
    int ActiveRatios(float* r, int maxn) const
    {
        int n = 0;
        for(const Voice& v : voices_)
            if(v.active && !v.killing && n < maxn)
                r[n++] = v.ratio;
        return n;
    }
    // length of the newest gene (units: samples, or frames for a whole-splice gene); 0 = none
    float LeadTotal() const
    {
        const Voice* best = nullptr;
        float        bu   = 1e30f;
        for(const Voice& v : voices_)
        {
            const float u = v.full ? (float)v.traveled : v.t;
            if(v.active && !v.killing && u < bu)
            {
                bu   = u;
                best = &v;
            }
        }
        return best ? best->total : 0.f;
    }
    uint32_t NumSplices() { return reel().n; }
    uint32_t ReelLength() { return reel().len; }
    uint32_t Selected() const { return sel_; }
    Frame*   ReelData() { return reel().data; }

  private:
    // --------------------------------------------------------------- types
    static constexpr float kFullThresh = 0.02f;
    static constexpr float kMaxGap     = 1.f;
    static constexpr float kGainSteps[4] = {0.7079f, 1.f, 1.9953f, 3.9811f};
    enum Cmd : uint8_t
    {
        CMD_NONE = 0,
        CMD_DEL_SPLICE
    };
    enum ClockMode : uint8_t
    {
        CLK_NONE,
        CLK_GENE_SHIFT,
        CLK_STRETCH
    };
    enum Pend : uint8_t
    {
        P_NONE,
        P_SINGLE,
        P_COMBO,
        P_DONE
    };
    struct Btn
    {
        bool  down = false;
        Pend  pend = P_NONE;
        float held = 0.f;
    };
    struct Voice
    {
        bool     active = false, killing = false, full = false;
        uint32_t start = 0, len = 0;
        double   rel = 0, traveled = 0, maxTravel = 1e30;
        float    t = 0, total = 1, fade = 1, ratio = 1, pan = 0.5f, kg = 1.f;
    };
    struct Reel
    {
        Frame*   data = nullptr;
        uint32_t cap = 0, len = 0, n = 0;
        uint32_t marker[kMaxSplices + 1] = {0};
    };
    struct RecCtx
    {
        bool     active = false, stopping = false;
        RecType  type = RecType::None;
        uint32_t pos = 0, start = 0, end = 0, splice = 0;
        float    amt = 0.f;
    };
    struct MorphInfo
    {
        float N = 1.f, gap = 0.f, pan = 0.f, pitch = 0.f;
        int   led = MORPH_UNITY;
    };

    // -------------------------------------------------------------- helpers
    Reel& reel() { return reel_; }
    bool  dirtyAny() const { return dirty_full_ || dirty_hi_ > dirty_lo_ || dirty_markers_; }
    void  markFull()
    {
        dirty_full_ = true;
        change_age_ = 0;
    }
    void markMarkers()
    {
        dirty_markers_ = true;
        marker_ver_++;
        change_age_ = 0;
    }
    static int popcount32(uint32_t x)
    {
        int c = 0;
        while(x)
        {
            c += (int)(x & 1u);
            x >>= 1;
        }
        return c;
    }
    int reelEntries() const { return popcount32(reel_exists_) + 1; } // + "new reel"
    int slotOfEntry(int e) const // -1 = new reel
    {
        int k = 0;
        for(int sl = 0; sl < kMaxReelSlots; sl++)
            if(reel_exists_ & (1u << sl))
            {
                if(k == e)
                    return sl;
                k++;
            }
        return -1;
    }
    int entryOfSlot(int slot) const // -1 = slot has no file
    {
        int k = 0;
        for(int sl = 0; sl < kMaxReelSlots; sl++)
            if(reel_exists_ & (1u << sl))
            {
                if(sl == slot)
                    return k;
                k++;
            }
        return -1;
    }
    void postRequest(ReelRequest::Type t, int slot)
    {
        req_slot_ = slot;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        req_type_ = (uint8_t)t;
    }
    static uint32_t spliceEnd(const Reel& R, uint32_t i)
    {
        return (i + 1 < R.n) ? R.marker[i + 1] : R.len;
    }
    static uint32_t spliceLen(const Reel& R, uint32_t i)
    {
        const uint32_t e = spliceEnd(R, i);
        return e > R.marker[i] ? e - R.marker[i] : 0;
    }
    static double wrapd(double x, double L)
    {
        if(L <= 0.0)
            return 0.0;
        x = std::fmod(x, L);
        return x < 0.0 ? x + L : x;
    }
    float rnd01()
    {
        rng_ = rng_ * 1664525u + 1013904223u;
        return (float)(rng_ >> 8) * (1.f / 16777216.f);
    }
    static int quantIdx(float v, int n, int last)
    {
        const float pos = v * (float)n;
        int         idx = (int)pos;
        idx             = idx < 0 ? 0 : (idx >= n ? n - 1 : idx);
        if(last >= 0 && last < n && idx != last)
        {
            const float d = idx > last ? pos - (float)(last + 1) : (float)last - pos;
            if(d < 0.08f)
                return last; // hysteresis against CV noise
        }
        return idx;
    }
    static Frame hermite(const Frame* b, uint32_t len, double pos)
    {
        uint32_t i1 = (uint32_t)pos;
        const float f = (float)(pos - (double)i1);
        if(i1 >= len)
            i1 = len - 1;
        const uint32_t i0 = i1 ? i1 - 1 : len - 1;
        const uint32_t i2 = i1 + 1 < len ? i1 + 1 : 0;
        const uint32_t i3 = i2 + 1 < len ? i2 + 1 : 0;
        Frame          o;
        const float    y0l = b[i0].l, y1l = b[i1].l, y2l = b[i2].l, y3l = b[i3].l;
        const float    y0r = b[i0].r, y1r = b[i1].r, y2r = b[i2].r, y3r = b[i3].r;
        o.l = ((((y3l - y0l) * 0.5f + (y1l - y2l) * 1.5f) * f
                + (y0l - 2.5f * y1l + 2.f * y2l - 0.5f * y3l))
                   * f
               + (y2l - y0l) * 0.5f)
                  * f
              + y1l;
        o.r = ((((y3r - y0r) * 0.5f + (y1r - y2r) * 1.5f) * f
                + (y0r - 2.5f * y1r + 2.f * y2r - 0.5f * y3r))
                   * f
               + (y2r - y0r) * 0.5f)
                  * f
              + y1r;
        return o;
    }

    // Vari-Speed: 0 = stop, +-0.5 = 1x, +-1 = 2x (+12 st); slows to ~ -26 st
    static float mapVari(float x)
    {
        const float a = std::fabs(x);
        if(a < 0.015f)
            return 0.f;
        float s;
        if(a >= 0.5f)
            s = std::exp2(2.f * (a - 0.5f));
        else
        {
            const float f = a * 2.f;
            s             = std::exp2(-(26.f / 12.f) * (1.f - f));
            float t       = std::min(1.f, (a - 0.015f) / 0.06f);
            s *= t * t * (3.f - 2.f * t);
        }
        if(std::fabs(a - 0.5f) < 0.012f)
            s = 1.f; // 1:1 detent
        return x < 0.f ? -s : s;
    }

    MorphInfo computeMorph(float m) const
    {
        MorphInfo r;
        if(m < 0.13f)
            r.gap = (1.f - m / 0.13f) * kMaxGap;
        else if(m < 0.17f)
            r.N = 1.f;
        else if(m < 0.40f)
            r.N = 1.f + (m - 0.17f) / 0.23f;
        else if(m < 0.60f)
            r.N = 2.f + (m - 0.40f) / 0.20f;
        else if(m < 0.75f)
            r.N = 3.f;
        else
            r.N = 3.f + std::min(1.f, (m - 0.75f) / 0.05f);
        r.pan   = std::min(1.f, std::max(0.f, (m - 0.60f) / 0.15f));
        r.pitch = std::min(1.f, std::max(0.f, (m - 0.75f) / 0.25f));
        if(r.gap > 0.f)
            r.led = MORPH_GAPS;
        else if(std::fabs(r.N - std::round(r.N)) < 0.04f)
            r.led = MORPH_UNITY;
        else
            r.led = MORPH_OVERLAP;
        return r;
    }

    // gene length in *time* (samples at 1x), independent of Vari-Speed
    float geneDur(float L) const
    {
        if(full_)
            return L;
        const float x    = (tgt_.gene - kFullThresh) / (1.f - kFullThresh);
        const float minD = std::min(min_gene_, L);
        return L * std::pow(minD / L, x);
    }
    // Start of a gene window of W frames inside a splice of L frames. Slide moves it over all
    // positions at which the window fits, so a gene never runs over the end of the splice and
    // wraps to its start (that would be a jump in the signal = click). ptr_ (gene shift / time
    // stretch) steps through the same range circularly.
    double windowStart(double L, double W) const
    {
        const double range = L - W;
        if(range < 1.0)
            return 0.0;
        const double x = (double)tgt_.slide * range + ptr_;
        return ptr_ == 0.0 ? x : wrapd(x, range);
    }
    float fadeFor(float total) const
    {
        float fade = fade_min_;
        if(opt_.gnsm)
            fade = std::max(fade, total * 0.4f);
        return std::min(fade, total * 0.5f);
    }
    bool clkActive() const { return samples_since_clk_ < clk_timeout_; }
    bool playLevel() const { return play_seen_edge_ ? play_raw_ : true; }
    ClockMode clockMode() const
    {
        if(opt_.ckop == 1)
            return CLK_GENE_SHIFT;
        if(opt_.ckop == 2)
            return CLK_STRETCH;
        return mi_.N <= 2.001f ? CLK_GENE_SHIFT : CLK_STRETCH;
    }

    // ------------------------------------------------------- voice handling
    void retrigger()
    {
        for(Voice& v : voices_)
            if(v.active)
                v.killing = true;
        force_spawn_ = true;
        gene_seq_    = 0;
    }
    void killAll()
    {
        for(Voice& v : voices_)
            if(v.active)
                v.killing = true;
    }
    Voice* allocVoice()
    {
        Voice* oldest = &voices_[0];
        float  ou     = -1.f;
        for(Voice& v : voices_)
        {
            if(!v.active)
                return &v;
            const float u = v.full ? (float)v.traveled : v.t;
            if(u > ou)
            {
                ou     = u;
                oldest = &v;
            }
        }
        return oldest;
    }
    void applyPending(bool retrig)
    {
        Reel& R = reel();
        if(R.n == 0)
            return;
        if(pending_sel_ >= R.n)
            pending_sel_ = R.n - 1;
        if(pending_sel_ != sel_)
        {
            sel_ = pending_sel_;
            if(retrig)
                retrigger();
        }
    }
    // Length (units: samples; frames for a whole-splice gene), fade length and the distance to
    // the next gene for the current control settings.  Used for spawning and, every block, to
    // react to Gene-Size/Morph changes immediately.
    // hint: total length of the whole-splice gene that is running now (its length depends on
    // Slide at the time it was started); 0 = none.
    void geneParams(float L, float D, float hint, float& total, float& fade, float& spacing,
                    float& gap) const
    {
        total = std::max(8.f, full_ ? (hint > 0.f ? hint : L) : D);
        fade  = fadeFor(total);
        // Gaps (Morph below 1/1) are a "short gap of silence": as long as the gene, but never
        // more than half a second, otherwise a whole-splice gene would be followed by silence
        // of the same length.
        const float gapU = std::min(total * mi_.gap, 0.5f * sr_);
        gap              = gapU;
        float       sp   = (total + gapU) / mi_.N;
        // Seamless loop (no gaps requested): start the next gene one fade early so that the
        // fade-out of this gene and the fade-in of the next one overlap and add up to 1.
        if(mi_.gap <= 0.f)
            sp = std::min(sp, total - fade);
        spacing = std::max(4.f, sp);
    }
    // A gene that was started with an old Gene-Size would keep playing (and the next one would
    // be scheduled) with the old length, which can be minutes for a whole-splice gene.  If the
    // running gene differs clearly from the current setting and would run for a long time,
    // cut it (short fade) and start a new one.
    void checkGeneResize(float total_now)
    {
        if(resize_age_ < resize_min_)
            return;
        for(const Voice& v : voices_)
        {
            if(!v.active || v.killing)
                continue;
            const bool modeDiff = v.full != full_;
            const bool sizeDiff = !modeDiff && !full_ && (total_now > v.total * 1.5f || total_now < v.total / 1.5f);
            if(!modeDiff && !sizeDiff)
                continue;
            float rem;
            if(v.full)
            {
                const float a = std::fabs(speed_);
                rem           = a > 1e-3f ? (float)((v.total - v.traveled) / a) : 1e9f;
            }
            else
                rem = v.total - v.t;
            if(rem > rem_min_)
            {
                // Remember where the newest gene is playing: the replacement continues from
                // there instead of jumping back to the window start (Slide position).
                const Voice* nv = nullptr;
                float        bu = 1e30f;
                for(const Voice& w : voices_)
                {
                    const float u = w.full ? (float)w.traveled : w.t;
                    if(w.active && !w.killing && u < bu)
                    {
                        bu = u;
                        nv = &w;
                    }
                }
                if(nv)
                {
                    resume_valid_ = true;
                    resume_rel_   = nv->rel;
                    resume_start_ = nv->start;
                }
                retrigger();
                resize_age_ = 0;
                return;
            }
        }
    }
    void doSpawn(Reel& R)
    {
        const bool want_resume = resume_valid_; // one-shot: only for the gene that replaces a cut one
        resume_valid_          = false;
        applyPending(false);
        if(R.n == 0 || sel_ >= R.n)
            return;
        if(opt_.pmod == 0 && !playLevel())
        {
            playing_ = false; // classic Play: stop at end of gene/splice
            return;
        }
        const uint32_t S = R.marker[sel_];
        const uint32_t E = spliceEnd(R, sel_);
        if(E < S + 16)
            return;
        if(rec_.active && rec_.type == RecType::New && sel_ == rec_.splice)
            return; // do not play the splice that is being created
        const uint32_t L  = E - S;
        const float    Lf = (float)L;
        const float    D  = geneDur(Lf);

        // Morph chord ratios (only with Morph at its highest settings, the closer to the end of
        // the travel the more likely a gene is detuned).
        //  mcrm 0: genes come in a repeating stack of four: the 1st stays at unison, the 2nd..4th
        //          are detuned by mcr1..mcr3 (like the Morphagene).
        //  mcrm 1: every gene picks one of mcr1..mcr3 at random.
        float ratio = 1.f;
        const int inst = (int)(gene_seq_++ & 3u);
        if(mi_.pitch > 0.f)
        {
            if(opt_.mcrm)
            {
                if(rnd01() < mi_.pitch)
                    ratio = opt_.mcr[std::min(2, (int)(rnd01() * 3.f))];
            }
            else if(inst > 0 && rnd01() < mi_.pitch)
                ratio = opt_.mcr[inst - 1];
        }
        float pan = 0.5f;
        if(mi_.pan > 0.f)
            pan = 0.5f + (rnd01() - 0.5f) * mi_.pan;

        const float step   = speed_ * ratio;
        const bool  rev    = step < 0.f;
        const bool  resume = want_resume && resume_start_ == S;
        double      rel, maxT; // start position, frames available in the direction of travel
        float       totalU;    // gene length (samples; frames for a whole-splice gene)
        if(full_)
        {
            // whole splice: Slide is the start point, the gene runs from there to the end of the
            // splice (reverse: from the end back to it)
            const double s = std::min((double)tgt_.slide * (double)L, (double)L - 8.0);
            if(resume)
            {
                rel  = wrapd(resume_rel_, (double)L);
                maxT = rev ? rel : (double)L - rel;
            }
            else
            {
                rel  = rev ? (double)L - 1e-3 : s;
                maxT = (double)L - s;
            }
            totalU = (float)maxT;
        }
        else
        {
            const double W = std::min((double)D * std::fabs(step), (double)L);
            const double s = windowStart((double)L, W);
            rel            = resume ? wrapd(resume_rel_, (double)L) : (rev ? s + W - 1e-3 : s);
            if(rel < 0.0)
                rel = 0.0;
            if(rel >= (double)L)
                rel = (double)L - 1e-3;
            maxT   = rev ? rel : (double)L - rel;
            totalU = D;
        }

        Voice* v    = allocVoice();
        v->active   = true;
        v->killing  = false;
        v->kg       = 1.f;
        v->full     = full_;
        v->start    = S;
        v->len      = L;
        v->rel      = rel;
        v->traveled = 0.0;
        v->maxTravel = maxT;
        v->t        = 0.f;
        v->total    = std::max(8.f, totalU);
        v->ratio    = ratio;
        v->pan      = pan;
        v->fade     = std::min(fadeFor(v->total), (float)(0.5 * maxT));
    }

    // ------------------------------------------------------------ recording
    void requestRec(RecType t)
    {
        if(clkActive())
        {
            rec_wait_      = true;
            rec_wait_type_ = t;
        }
        else
            toggleRec(t);
    }
    void toggleRec(RecType t)
    {
        if(rec_.active)
        {
            if(!rec_.stopping)
                rec_.stopping = true;
        }
        else
            startRecord(t);
    }
    void startRecord(RecType t)
    {
        if(reel_mode_ || rec_.active || edit_cmd_ || edit_lock_ || sd_busy_)
            return;
        Reel& R = reel();
        if(R.n == 0)
            t = RecType::New;
        if(t == RecType::New)
        {
            if(R.len + 64 >= R.cap || R.n >= kMaxSplices)
                return;
            rec_.pos = R.len;
            if(R.n == 0)
            {
                R.marker[0] = 0;
                R.n         = 1;
            }
            else
            {
                R.marker[R.n] = R.len;
                R.n++;
            }
            rec_.splice = R.n - 1;
            markMarkers();
        }
        else
        {
            rec_.start  = R.marker[sel_];
            rec_.end    = spliceEnd(R, sel_);
            rec_.splice = sel_;
            if(rec_.end < rec_.start + 16)
                return;
            rec_.pos = (head_valid_ && head_abs_ >= rec_.start && head_abs_ < rec_.end)
                           ? head_abs_
                           : rec_.start;
        }
        rec_.type     = t;
        rec_.amt      = 0.f;
        rec_.stopping = false;
        rec_.active   = true;
    }
    void writeRecord(Reel& R, float inL, float inR, float mL, float mR)
    {
        if(rec_.stopping)
        {
            rec_.amt -= rec_ramp_;
            if(rec_.amt <= 0.f)
            {
                finishRecord(R);
                return;
            }
        }
        else if(rec_.amt < 1.f)
            rec_.amt = std::min(1.f, rec_.amt + rec_ramp_);

        const float wl = opt_.inop ? inL : mL;
        const float wr = opt_.inop ? inR : mR;
        Frame&      d  = R.data[rec_.pos];
        const float a  = rec_.amt;
        if(rec_.pos < dirty_lo_)
            dirty_lo_ = rec_.pos;
        if(rec_.pos + 1 > dirty_hi_)
            dirty_hi_ = rec_.pos + 1;
        change_age_ = 0;
        if(rec_.type == RecType::New)
        {
            d.l = wl * a;
            d.r = wr * a;
        }
        else
        {
            d.l += (wl - d.l) * a;
            d.r += (wr - d.r) * a;
        }
        rec_.pos++;
        if(rec_.type == RecType::New)
        {
            R.len = rec_.pos;
            if(rec_.pos >= R.cap)
            {
                rec_.amt = 0.f;
                finishRecord(R);
            }
        }
        else if(rec_.pos >= rec_.end)
            rec_.pos = rec_.start; // Time Lag Accumulation keeps looping
    }
    void finishRecord(Reel& R)
    {
        if(rec_.type == RecType::New)
        {
            R.len = rec_.pos;
            const uint32_t s = R.marker[rec_.splice];
            if(R.len < s + 64) // too short -> discard
            {
                R.n   = rec_.splice;
                R.len = R.n ? s : 0;
                if(sel_ >= R.n)
                    sel_ = R.n ? R.n - 1 : 0;
                pending_sel_ = sel_;
            }
            else
                sel_ = pending_sel_ = rec_.splice;
            org_n_ = -1;
            markMarkers();
            retrigger(); // loop the new recording right away
        }
        rec_.active   = false;
        rec_.stopping = false;
        rec_.type     = RecType::None;
    }

    // -------------------------------------------------------- splice editing
    void incrementSplice()
    {
        Reel& R = reel();
        if(R.n < 2)
            return;
        pending_sel_ = (pending_sel_ + 1) % R.n;
        if(opt_.omod)
            applyPending(true);
    }
    void addMarker()
    {
        Reel& R = reel();
        if(R.n == 0 || R.n >= kMaxSplices)
            return;
        const bool recNew = rec_.active && rec_.type == RecType::New;
        uint32_t   pos;
        if(recNew)
            pos = rec_.pos;
        else if(head_valid_)
            pos = head_abs_;
        else
            return;
        if(pos < 16 || pos > R.len)
            return;
        uint32_t k = 1;
        while(k < R.n && R.marker[k] <= pos)
            k++;
        if(pos < R.marker[k - 1] + 16)
            return;
        if(k < R.n && R.marker[k] < pos + 16)
            return;
        if(k == R.n && !recNew && R.len < pos + 16)
            return;
        for(uint32_t j = R.n; j > k; j--)
            R.marker[j] = R.marker[j - 1];
        R.marker[k] = pos;
        R.n++;
        if(k <= sel_)
            sel_++;
        if(k <= pending_sel_)
            pending_sel_++;
        if(recNew)
            rec_.splice = k;
        org_n_ = -1;
        markMarkers();
    }
    void deleteNextMarker()
    {
        Reel& R = reel();
        if(rec_.active || sel_ + 1 >= R.n)
            return;
        for(uint32_t j = sel_ + 1; j + 1 < R.n; j++)
            R.marker[j] = R.marker[j + 1];
        R.n--;
        if(pending_sel_ >= R.n)
            pending_sel_ = R.n - 1;
        erase_cnt_ = (uint32_t)(0.25f * sr_);
        org_n_     = -1;
        markMarkers();
    }
    void deleteAllMarkers()
    {
        Reel& R = reel();
        if(rec_.active || R.n == 0)
            return;
        R.n          = 1;
        sel_         = pending_sel_ = 0;
        erase_cnt_   = (uint32_t)(0.25f * sr_);
        org_n_       = -1;
        markMarkers();
        retrigger();
    }
    void deleteSpliceAudio()
    {
        if(rec_.active || reel().n == 0 || sd_busy_)
            return;
        erase_cnt_ = (uint32_t)(0.25f * sr_);
        edit_cmd_  = CMD_DEL_SPLICE; // executed in ServiceMain()
    }
    void clearReel()
    {
        if(rec_.active || sd_busy_)
            return;
        killAll();
        Reel& R = reel();
        R.len = R.n = 0;
        sel_ = pending_sel_ = 0;
        erase_cnt_          = (uint32_t)(0.25f * sr_);
        org_n_              = -1;
        markFull();
        markMarkers();
    }

    // ----------------------------------------------------------- reel mode
    void toggleReelMode()
    {
        if(rec_.active || sd_busy_ || edit_cmd_)
            return;
        if(!reel_mode_)
        {
            if(!sd_present_)
                return; // reel mode needs a mounted card
            reel_mode_ = true;
            const int e = entryOfSlot(reel_slot_);
            reel_org_idx_ = reel_hi_ = (e >= 0) ? e : reelEntries() - 1;
        }
        else
        {
            reel_mode_   = false;
            prev_active_ = false;
            const int slot = slotOfEntry(reel_hi_);
            if(slot < 0)
                postRequest(ReelRequest::NEW, -1);
            else if(slot != reel_slot_)
                postRequest(ReelRequest::LOAD, slot);
            org_n_ = -1;
        }
    }
    void deleteHighlightedReel()
    {
        if(!reel_mode_ || sd_busy_)
            return;
        const int slot = slotOfEntry(reel_hi_);
        if(slot < 0)
            return;
        erase_cnt_ = (uint32_t)(0.25f * sr_);
        postRequest(ReelRequest::DELETE_REEL, slot);
    }

    void updateStatus(const Reel& R)
    {
        Status& s       = st_;
        s.recording     = rec_.active;
        s.rec_waiting   = rec_wait_;
        s.busy          = edit_cmd_ != 0 || edit_lock_ || sd_busy_;
        s.sd_busy       = sd_busy_;
        s.sd_present    = sd_present_;
        s.reel_hi       = reel_mode_ ? slotOfEntry(reel_hi_) : reel_slot_;
        s.reel_count    = reelEntries() - 1;
        s.reel_mode     = reel_mode_;
        s.clk_active    = clkActive();
        s.eosg          = eosg_cnt_ > 0;
        s.erase_flash   = erase_cnt_ > 0;
        s.clk_flash     = clk_flash_cnt_ > 0;
        s.reel          = reel_slot_;
        s.splice        = (int)sel_;
        s.pending_splice = (int)pending_sel_;
        s.n_splices     = (int)R.n;
        s.gain_step     = gain_step_;
        s.speed         = speed_;
        s.morph_n       = mi_.N;
        s.clock_mode    = (int)cm_;
        s.morph_led     = (cm_ == CLK_STRETCH) ? MORPH_STRETCH : mi_.led;
        s.play_pos      = head_valid_ ? head_frac_ : 0.f;
        s.ramp          = head_valid_ ? std::min(1.f, ramp_) : 0.f;
        s.env           = env_;
        s.reel_fill     = R.cap ? (float)R.len / (float)R.cap : 0.f;
        const float a   = std::fabs(speed_);
        if(a < 0.02f)
            s.speed_state = SPEED_STOP;
        else if(std::fabs(a - 1.f) < 0.02f)
            s.speed_state = SPEED_UNITY;
        else if(std::fabs(a - 2.f) < 0.05f)
            s.speed_state = SPEED_OCT_UP;
        else if(std::fabs(a - 0.5f) < 0.02f)
            s.speed_state = SPEED_OCT_DOWN;
        else
            s.speed_state = speed_ < 0.f ? SPEED_REV : SPEED_FWD;
    }

    // ---------------------------------------------------------------- state
    float   sr_ = 48000.f;
    Options opt_;
    Params  tgt_;
    Status  st_;
    MorphInfo mi_;
    bool      full_ = true;

    Reel     reel_;
    uint32_t sel_ = 0, pending_sel_ = 0;
    int      org_idx_ = -1, org_n_ = -1, reel_org_idx_ = 0, reel_hi_ = 0;
    bool     reel_mode_ = false;
    int      reel_slot_ = 0;
    uint32_t reel_exists_ = 0;
    bool     sd_present_ = false;

    // reel preview (reel mode): first seconds of the highlighted reel, played as a loop
    Frame*            prev_buf_ = nullptr;
    uint32_t          prev_cap_ = 0, prev_len_ = 0, prev_pos_ = 0;
    volatile bool     prev_active_ = false;
    float             prev_gain_ = 0.f, main_gain_ = 1.f;

    // dirty tracking for the SD card layer
    bool     dirty_full_ = false, dirty_markers_ = false;
    uint32_t dirty_lo_ = 0xFFFFFFFFu, dirty_hi_ = 0, change_age_ = 0;
    volatile uint32_t marker_ver_ = 0;
    volatile uint8_t  req_type_ = 0;
    volatile int      req_slot_ = -1;
    volatile bool     sd_busy_  = false;

    Voice voices_[kMaxVoices];
    float speed_ = 1.f, sos_ = 1.f, gc_ = 1.f;
    float acc_ = 0.f, cur_spacing_ = 0.f;
    uint32_t resize_age_ = 0, resize_min_ = 4800;
    int      n_active_ = 0;
    bool     resume_valid_ = false;
    double   resume_rel_ = 0.0;
    uint32_t resume_start_ = 0;
    float    cur_gap_ = 0.f, silent_acc_ = 0.f;
    float    rem_min_ = 12000.f;
    bool  force_spawn_ = true, playing_ = true;
    bool  play_raw_ = false, play_seen_edge_ = false;

    RecCtx  rec_;
    bool    rec_wait_ = false;
    RecType rec_wait_type_ = RecType::Same;
    int     gain_step_ = 1;
    float   r_env_ = 0.f, env_ = 0.f;

    bool     head_valid_ = false;
    uint32_t head_abs_ = 0;
    float    head_frac_ = 0.f, ramp_ = 0.f;

    // clock
    uint32_t  samples_since_clk_ = 0, clk_timeout_ = 168000, clk_flash_cnt_ = 0;
    float     clk_period_ = 0.f, min_clk_period_ = 2666.f;
    ClockMode cm_ = CLK_NONE, cm_prev_ = CLK_NONE;
    double    ptr_ = 0.0, ts_base_ = 0.0;
    float     ts_phase_ = 0.f;

    uint32_t eosg_cnt_ = 0, eosg_len_ = 384, erase_cnt_ = 0;
    float    kill_step_ = 0.01f, fade_min_ = 96.f, min_gene_ = 32.f, rec_ramp_ = 0.005f;
    uint32_t rng_ = 12345u, gene_seq_ = 0;

    Btn b_rec_, b_spl_, b_sh_;

    volatile uint8_t edit_cmd_  = 0;
    volatile bool    edit_lock_ = false;
};

constexpr float Engine::kGainSteps[4];

} // namespace mg