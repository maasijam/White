// main.cpp - Morphagene-style Tape & Microsound effect for DaisyWhite
//
// Needs: daisy_white.h/.cpp (your board support) + morphagene_engine.h, options_parser.h, wav_reel.h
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
// Toggle 0 (S0A/S0B)  clock mode : mid = value from options.txt (ckop), A = gene shift, B = time stretch
// Toggle 1 (S1A/S1B)  play mode  : mid = value from options.txt (pmod), A = momentary, B = trigger loop
// microSD (FAT32)     options.txt (created with defaults if missing) and the reels mg1.wav ...
//                     mgw.wav (32-bit float, 48 kHz, stereo, splice markers = cue points) in the
//                     root directory.  Reels are saved automatically 1.5 s after the last change.
//                     SHIFT LED: dim = card mounted, blinking = card busy (do not remove, do
//                     not record/delete).  If no card was found at power-up press SHIFT to mount.
// RGB LEDs       1 = reel, 2 = splice, 3 = vari-speed, 4 = morph
// Green LEDs     1 = REC, 2 = SPLICE, 3 = SHIFT, 4 = CLK / input gain
// Direct LEDs    playhead bar graph across the splice
// ---------------------------------------------------------------------------

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../../daisy_white.h"
#include "fatfs.h"
#include "gene_engine.h"
#include "options_parser.h"
#include "wav_reel.h"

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
constexpr bool kSwitchActiveLow = false; // false = confirmed on the DaisyWhite panel

// Set to 1 to find out which switch index / polarity your panel really uses:
// every switch is shown directly on an LED (no engine involved), see UpdateLeds().
#define MG_DEBUG_BUTTONS 0

// ------------------------------- globals -----------------------------------
static DaisyWhite hw;
static mg::Engine engine;
static mg::Frame DSY_SDRAM_BSS g_reel_mem[mg::kTotalFrames];

static mg::Options g_opt; // defaults = Morphagene options.txt all 0, overwritten by the SD card

// ------------------------------- SD card -----------------------------------
// Everything the SDMMC DMA reads/writes (FatFS window buffers, file buffers, my bounce
// buffer) must be in AXI SRAM.  With APP_TYPE = BOOT_SRAM libDaisy's linker script puts
// .bss/.data into DTCM RAM, which the SD DMA cannot reach -> f_mount() fails with
// FR_DISK_ERR (debug code 17).  Either use APP_TYPE = BOOT_QSPI (recommended, nothing to do)
// or build with -DMG_AXI_SECTION and add the ".axi_dma_bss" section to the linker script
// (see README, section 13).
#ifdef MG_AXI_SECTION
#define MG_DMA_RAM __attribute__((section(".axi_dma_bss")))
#else
#define MG_DMA_RAM
#endif

constexpr bool kSdFast = true;  // 50 MHz bus; set false (25 MHz) if the card/wiring is flaky
constexpr bool kSd4Bit = true;  // set false if the slot only has DAT0 wired (1-bit mode)

// 1: when no card is mounted the 6 direct LEDs show the error code in binary (LED 1 = bit 0):
//    1 = SDMMC init failed, 2 = FatFS link failed, 16 + n = f_mount() returned FRESULT n
//    (19 = FR_NOT_READY: card not answering / wiring, 13 = FR_NO_FILESYSTEM: not FAT32)
//    32 + n = a write/seek failed later with FRESULT n (39 = card full, 33 = disk error, 63 = unknown)
#define MG_DEBUG_SD 0

static void UiTick(); // LED refresh, also called while long transfers are running

static SdmmcHandler   g_sdmmc;
static FatFSInterface g_fsi MG_DMA_RAM;
alignas(32) static char    g_opt_text[8192] MG_DMA_RAM;
alignas(32) static uint8_t g_io[32768] MG_DMA_RAM; // bounce buffer for reel transfers
static mg::SaveJob         g_job;
static volatile bool       g_sd_ok = false, g_mount_req = false;
static volatile int        g_sd_err = 0; // see MG_DEBUG_SD

// FatFS file wrapped for wav_reel.h
struct FatFile
{
    FIL     fil;
    bool    is_open = false;
    FRESULT err     = FR_OK; // last failing FatFS result (for MG_DEBUG_SD)
    bool Open(const char* name, BYTE mode)
    {
        const FRESULT r = f_open(&fil, name, mode);
        is_open         = r == FR_OK;
        if(!is_open)
            err = r;
        return is_open;
    }
    void Close()
    {
        if(is_open)
            f_close(&fil);
        is_open = false;
    }
    bool Read(void* p, uint32_t n, uint32_t* got)
    {
        UINT g = 0;
        const FRESULT r = f_read(&fil, p, n, &g);
        *got = g;
        if(r != FR_OK)
            err = r;
        return r == FR_OK;
    }
    bool Write(const void* p, uint32_t n)
    {
        UINT w = 0;
        const FRESULT r = f_write(&fil, p, n, &w);
        if(r != FR_OK)
        {
            err = r;
            return false;
        }
        if(w != n) // short write: card full
        {
            err = FR_DENIED;
            return false;
        }
        return true;
    }
    bool Seek(uint32_t pos)
    {
        const FRESULT r = f_lseek(&fil, pos);
        if(r != FR_OK)
            err = r;
        return r == FR_OK;
    }
    uint32_t Size() { return (uint32_t)f_size(&fil); }
    bool     Truncate()
    {
        const FRESULT r = f_truncate(&fil);
        if(r != FR_OK)
            err = r;
        return r == FR_OK;
    }
};
alignas(32) static FatFile g_ff MG_DMA_RAM;

static uint32_t g_exists    = 0;  // reel files on the card (bit n = slot n)
static int      g_disk_slot = -1; // slot whose file layout is known ...
static int64_t  g_disk_len  = -1; // ... and the number of audio frames stored in it
static uint32_t g_retry_ms  = 0;  // do not retry a failed save before this time
static int      g_saved_slot = -1, g_saved_gain = -1;
static uint32_t g_state_change_ms = 0;

// slot 0..31 -> "mg1.wav" ... "mg9.wav", "mga.wav" ... "mgw.wav"
static void ReelName(int slot, char* out)
{
    out[0] = 'm';
    out[1] = 'g';
    out[2] = slot < 9 ? (char)('1' + slot) : (char)('a' + (slot - 9));
    out[3] = '.'; out[4] = 'w'; out[5] = 'a'; out[6] = 'v'; out[7] = 0;
}

static void ScanReels()
{
    g_exists = 0;
    FILINFO fi;
    char    n[8];
    for(int s = 0; s < mg::kMaxReelSlots; s++)
    {
        ReelName(s, n);
        if(f_stat(n, &fi) == FR_OK)
            g_exists |= 1u << s;
    }
}
static int FirstFreeSlot()
{
    for(int s = 0; s < mg::kMaxReelSlots; s++)
        if(!(g_exists & (1u << s)))
            return s;
    return -1; // card has 32 reels
}
static void SdLost() // an access failed: card removed or broken
{
    g_sd_ok = false;
    engine.SetSdPresent(false);
    g_disk_slot = -1;
    g_disk_len  = -1;
}

// options.txt: read; created with commented defaults when missing or unusable.
// NOTE: the data given to f_write() must live in AXI SRAM. A string literal sits in flash
// (QSPI) where the SD card DMA reads garbage, so it is copied into g_opt_text first.
static bool WriteDefaultOptions()
{
    const uint32_t n = sizeof(mg::kDefaultOptionsText) - 1;
    memcpy(g_opt_text, mg::kDefaultOptionsText, n);
    const bool ok = g_ff.Open("options.txt", FA_CREATE_ALWAYS | FA_WRITE) && g_ff.Write(g_opt_text, n);
    g_ff.Close();
    return ok;
}
static void ReadOptionsFile()
{
    int found = 0;
    if(g_ff.Open("options.txt", FA_READ))
    {
        UINT n = 0;
        if(f_read(&g_ff.fil, g_opt_text, sizeof(g_opt_text) - 1, &n) == FR_OK)
        {
            g_opt_text[n] = 0;
            found         = mg::ParseOptions(g_opt_text, n, g_opt);
        }
        g_ff.Close();
    }
    if(found <= 0)
        WriteDefaultOptions(); // missing, empty or garbled -> (re)create
}

// mgstate.txt: "<last reel slot> <input gain step>"
static void ReadStateFile(int& slot, int& gain)
{
    slot = 0;
    gain = 1;
    if(g_ff.Open("mgstate.txt", FA_READ))
    {
        char b[32] = {0};
        UINT n     = 0;
        f_read(&g_ff.fil, b, sizeof(b) - 1, &n);
        g_ff.Close();
        char* e = nullptr;
        const long s = strtol(b, &e, 10);
        if(e != b)
        {
            slot = (int)s;
            const long g = strtol(e, nullptr, 10);
            gain = (int)g;
        }
    }
    if(slot < 0 || slot >= mg::kMaxReelSlots) slot = 0;
    if(gain < 0 || gain > 3) gain = 1;
}
static void WriteStateFile(int slot, int gain)
{
    snprintf(g_opt_text, 16, "%d %d\r\n", slot, gain); // AXI SRAM buffer, see above
    if(g_ff.Open("mgstate.txt", FA_CREATE_ALWAYS | FA_WRITE))
    {
        g_ff.Write(g_opt_text, (uint32_t)strlen(g_opt_text));
        g_ff.Close();
    }
}

static void NewReel()
{
    const int slot = FirstFreeSlot();
    engine.BeginLoad();
    engine.EndLoad(0, nullptr, 0);
    g_disk_slot = -1;
    g_disk_len  = -1;
    engine.SetReelSlots(g_exists, slot < 0 ? engine.CurrentSlot() : slot);
}

static bool LoadReel(int slot)
{
    char name[8];
    ReelName(slot, name);
    uint32_t         markers[mg::kMaxSplices];
    mg::wav::ReadResult r;
    bool ok = g_ff.Open(name, FA_READ);
    if(ok)
    {
        engine.BeginLoad(); // audio is muted while the buffer is overwritten
        ok = mg::wav::ReadReel(g_ff, engine.ReelData(), engine.ReelCapacity(), markers, r,
                               g_io, sizeof(g_io), UiTick);
        g_ff.Close();
        engine.EndLoad(ok ? r.len : 0, markers, ok ? r.n_markers : 0);
    }
    if(!ok)
    {
        // unreadable file: continue with an empty reel in a *free* slot, never overwrite it
        NewReel();
        return false;
    }
    g_disk_slot = slot;
    g_disk_len  = r.native ? (int64_t)r.len : -1;
    engine.SetReelSlots(g_exists, slot);
    return true;
}

// Writes whatever changed since the last save.  true = nothing left to do / saved.
static bool SaveReel()
{
    if(!engine.IsDirty())
        return true;
    if(!engine.BeginSave(g_job))
        return false;
    const int slot = engine.CurrentSlot();
    char      name[8];
    ReelName(slot, name);
    g_ff.err = FR_OK;

    const bool partial = !g_job.full && g_disk_slot == slot && g_disk_len >= 0
                         && g_job.len >= (uint32_t)g_disk_len;
    bool ok;
    if(partial)
    {
        uint32_t lo = g_job.lo, hi = g_job.hi;
        if(g_job.len > (uint32_t)g_disk_len) // audio appended since the last save
        {
            lo = (hi > lo) ? (lo < (uint32_t)g_disk_len ? lo : (uint32_t)g_disk_len)
                           : (uint32_t)g_disk_len;
            hi = hi > g_job.len ? hi : g_job.len;
        }
        ok = g_ff.Open(name, FA_WRITE | FA_OPEN_EXISTING)
             && mg::wav::WritePartial(g_ff, engine.ReelData(), g_job.len, lo, hi, g_job.marker,
                                      g_job.n, g_io, sizeof(g_io), UiTick);
    }
    else
    {
        ok = g_ff.Open(name, FA_WRITE | FA_CREATE_ALWAYS)
             && mg::wav::WriteFull(g_ff, engine.ReelData(), g_job.len, g_job.marker, g_job.n,
                                   g_io, sizeof(g_io), UiTick);
    }
    g_ff.Close(); // flushes
    if(ok)
    {
        g_disk_slot = slot;
        g_disk_len  = (int64_t)g_job.len;
        g_exists |= 1u << slot;
        engine.SetReelSlots(g_exists, slot);
    }
    else
    {
        engine.RequeueSave(g_job); // still dirty
        g_sd_err = g_ff.err ? 32 + (int)g_ff.err : 63; // MG_DEBUG_SD: 32 + FatFS error
        g_disk_slot = -1;
        g_disk_len  = -1;
        g_retry_ms  = System::GetNow() + 5000;
        SdLost();                  // press SHIFT to mount again
    }
    engine.EndSave();
    return ok;
}

static void DeleteReel(int slot)
{
    char name[8];
    ReelName(slot, name);
    f_unlink(name);
    g_exists &= ~(1u << slot);
    if(slot == engine.CurrentSlot())
    {
        const int f = FirstFreeSlot();
        engine.BeginLoad();
        engine.EndLoad(0, nullptr, 0); // current reel becomes an empty new one
        g_disk_slot = -1;
        g_disk_len  = -1;
        engine.SetReelSlots(g_exists, f < 0 ? slot : f);
    }
    else
        engine.SetReelSlots(g_exists, engine.CurrentSlot());
}

static void HandleReelRequest(const mg::ReelRequest& rq)
{
    switch(rq.type)
    {
        case mg::ReelRequest::LOAD:
            if(SaveReel()) // never lose the current reel
                LoadReel(rq.slot);
            break;
        case mg::ReelRequest::NEW:
            if(SaveReel())
                NewReel();
            break;
        case mg::ReelRequest::DELETE_REEL: DeleteReel(rq.slot); break;
        default: break;
    }
}

// Mounts the card, reads options.txt, scans the reels and loads the last one.
static bool MountSd()
{
    g_sd_err = 0;
    SdmmcHandler::Config sd_cfg;
    sd_cfg.Defaults(); // IMPORTANT: the struct has no initialisers, unset fields are garbage
    sd_cfg.speed = kSdFast ? SdmmcHandler::Speed::FAST : SdmmcHandler::Speed::STANDARD;
    sd_cfg.width = kSd4Bit ? SdmmcHandler::BusWidth::BITS_4 : SdmmcHandler::BusWidth::BITS_1;
    // Init() only stores the settings; the card itself is initialised by f_mount() below
    if(g_sdmmc.Init(sd_cfg) != SdmmcHandler::Result::OK)
    {
        g_sd_err = 1;
        return false;
    }
    if(g_fsi.Initialized())
        g_fsi.DeInit();
    FatFSInterface::Config fsi_cfg;
    fsi_cfg.media = FatFSInterface::Config::MEDIA_SD;
    if(g_fsi.Init(fsi_cfg) != FatFSInterface::Result::OK)
    {
        g_sd_err = 2;
        return false;
    }
    const FRESULT fr = f_mount(&g_fsi.GetSDFileSystem(), "/", 1); // 1 = mount now
    if(fr != FR_OK)
    {
        g_sd_err = 16 + (int)fr;
        return false;
    }

    g_sd_ok = true;
    engine.SetSdPresent(true);
    ReadOptionsFile();
    ScanReels();
    int slot, gain;
    ReadStateFile(slot, gain);
    engine.SetGainStep(gain);
    g_saved_slot = slot;
    g_saved_gain = gain;

    if(engine.ReelLength() > 0)
    {
        // a reel was recorded before a card was available: it is copied to the card
        const int f = FirstFreeSlot();
        engine.SetReelSlots(g_exists, f < 0 ? 0 : f);
        engine.MarkAllDirty();
        g_disk_slot = -1;
        g_disk_len  = -1;
    }
    else
    {
        if(!(g_exists & (1u << slot)))
        {
            slot = -1; // last reel is gone: take the first existing one
            for(int s = 0; s < mg::kMaxReelSlots; s++)
                if(g_exists & (1u << s)) { slot = s; break; }
        }
        if(slot >= 0)
            LoadReel(slot);
        else
            NewReel();
    }
    return true;
}

// ---- reel preview (reel mode): the first 5 s of the highlighted reel play as a loop.
// The engine mutes the current reel and plays the preview buffer; this part fills the buffer
// from the card once the highlight has rested on a reel for 0.3 s.
static int      g_pv_want = -1, g_pv_loaded = -1, g_pv_failed = -1;
static uint32_t g_pv_since = 0;
static uint32_t g_pv_markers[mg::kMaxSplices];

static void LoadPreview(int slot)
{
    char name[8];
    ReelName(slot, name);
    mg::wav::ReadResult r;
    const bool ok = g_ff.Open(name, FA_READ)
                    && mg::wav::ReadReel(g_ff, engine.PreviewBuffer(), engine.PreviewCapacity(),
                                         g_pv_markers, r, g_io, sizeof(g_io), UiTick);
    g_ff.Close();
    if(ok && r.len >= 1024)
    {
        engine.PreviewStart(r.len);
        g_pv_loaded = slot;
    }
    else
        g_pv_failed = slot; // unreadable: do not try again for this highlight
}

static void PreviewService(uint32_t now)
{
    const mg::Status& st   = engine.GetStatus();
    const int         want = (st.reel_mode && st.reel_hi >= 0 && st.reel_hi != engine.CurrentSlot())
                                 ? st.reel_hi
                                 : -1;
    if(want != g_pv_want)
    {
        g_pv_want   = want;
        g_pv_since  = now;
        g_pv_failed = -1;
        g_pv_loaded = -1; // (the engine stops playing the old preview by itself)
        engine.PreviewStop();
    }
    if(want >= 0 && g_pv_loaded != want && g_pv_failed != want && now - g_pv_since >= 300)
        LoadPreview(want);
}

// Called from the main loop.
static void SdService()
{
    const uint32_t now = System::GetNow();
    if(g_mount_req)
    {
        g_mount_req = false;
        if(!g_sd_ok)
            MountSd();
        return;
    }
    if(!g_sd_ok)
        return;

    mg::ReelRequest rq;
    if(engine.TakeReelRequest(rq))
    {
        HandleReelRequest(rq);
        return;
    }
    if(now >= g_retry_ms && engine.SaveDue(1500))
    {
        SaveReel();
        return;
    }
    PreviewService(now);

    // remember last reel + input gain
    const int slot = engine.CurrentSlot(), gain = engine.GetGainStep();
    if(slot != g_saved_slot || gain != g_saved_gain)
    {
        if(g_state_change_ms == 0)
            g_state_change_ms = now ? now : 1;
        if(now - g_state_change_ms > 2000 && !engine.GetStatus().sd_busy)
        {
            WriteStateFile(slot, gain);
            g_saved_slot      = slot;
            g_saved_gain      = gain;
            g_state_change_ms = 0;
        }
    }
    else
        g_state_change_ms = 0;
}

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
static uint32_t g_blank = 0; // callbacks since audio start
constexpr uint32_t kSettleBlocks = 600; // ~0.2 s: ignore gates/buttons while inputs settle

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

    // ---- options: options.txt, toggles override ckop/pmod when not in the middle position
    mg::Options o  = g_opt;
    const int   t0 = Toggle3(DaisyWhite::S0A, DaisyWhite::S0B);
    const int   t1 = Toggle3(DaisyWhite::S1A, DaisyWhite::S1B);
    if(t0) o.ckop = (uint8_t)t0;
    if(t1) o.pmod = (uint8_t)t1;
    engine.SetOptions(o);
    engine.SetParams(p);

    // ---- gates (own edge detection on the GateInX() levels).
    // During the first ~0.2 s after start the ADC and the inputs are still settling: they are
    // read and their state is remembered, but no events are generated from them.
    const bool settled = g_blank >= kSettleBlocks;
    if(!settled)
        g_blank++;

    static bool    prev_clk = false, prev_rec = false, prev_shift = false, prev_splice = false;
    static Schmitt rec_g, shift_g, splice_g;
    const bool     clk = hw.GateIn1();
    const bool     rg  = rec_g.Process(Volts(C_REC_GATE), 2.5f, 1.5f);
    const bool     sg  = shift_g.Process(Volts(C_SHIFT_GATE), 2.5f, 1.5f);
    const bool     spg = C_SPLICE_GATE >= 0 ? splice_g.Process(Volts(C_SPLICE_GATE), 2.5f, 1.5f) : false;
    if(settled)
    {
        if(clk && !prev_clk) engine.ClockEdge();
        engine.PlayGate(hw.GateIn2());
        if(rg && !prev_rec) engine.RecGateEdge();
        if(sg && !prev_shift) engine.ShiftEdge();
        if(spg && !prev_splice) engine.SpliceEdge();
    }
    prev_clk    = clk;
    prev_rec    = rg;
    prev_shift  = sg;
    prev_splice = spg;

    // ---- buttons
    const float dt = (float)size / hw.AudioSampleRate();
    if(settled)
    {
        const bool shift = Down(kBtnShift);
        static bool prev_shift_btn = false;
        if(shift && !prev_shift_btn && !g_sd_ok)
            g_mount_req = true; // SHIFT mounts a card that was inserted after power-up
        prev_shift_btn = shift;
        engine.Buttons(Down(kBtnRec), Down(kBtnSplice), shift, dt);
    }

    // software PWM of the direct LEDs needs fast, regular calls (3 kHz here)
    for(int i = 0; i < 6; i++)
        hw.green_direct_leds[i].Update();

    engine.Process(in, out, size);

    // ---- control outputs
    const mg::Status& st = engine.GetStatus();
    hw.gate_out[0].Write(st.eosg ? 1 : 0);
    hw.gate_out[1].Write(st.recording ? 1 : 0);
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

    // 1: reel colour = slot; in reel mode it flashes and shows the highlighted reel,
    //    the "new reel" entry pulses pink/white
    if(st.reel_mode)
    {
        if(st.reel_hi < 0)
            SetRgb(0, slow ? Rgb{1.f, .2f, .6f} : Rgb{1.f, 1.f, 1.f}, 0.8f);
        else
            SetRgb(0, kPalette[st.reel_hi & 7], slow ? 1.f : 0.15f);
    }
    else
        SetRgb(0, kPalette[st.reel & 7], 0.5f);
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
    hw.SetGreenLeds(DaisyWhite::GREEN_LED_3,
                    (st.busy || st.sd_busy) ? (fast ? 1.f : 0.f) : (g_sd_ok ? 0.5f : 0.05f)); // lit = SD mounted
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
#if MG_DEBUG_SD
    if(!g_sd_ok)
        for(int i = 0; i < 6; i++)
            hw.SetGreenDirectLeds(static_cast<DaisyWhite::DirectLeds>(i),
                                  (g_sd_err >> i) & 1 ? 1.f : 0.f);
#endif
    hw.led_driver_.SwapBuffersAndTransmit(); // direct LEDs are updated in the audio callback
}

// LED refresh at 100 Hz; also called from the SD routines so the busy LED keeps blinking
static void UiTick()
{
    static uint32_t last = 0;
    const uint32_t  now  = System::GetNow();
    if(now - last >= 10)
    {
        last = now;
        UpdateLeds();
    }
}

// The SDRAM block holds the reel (169 s) followed by the 5 s reel-preview buffer.
static void InitEngine(float sr)
{
    engine.Init(g_reel_mem, mg::kReelFrames, sr);
    engine.InitPreview(g_reel_mem + mg::kReelFrames, (uint32_t)mg::kPreviewFrames);
}

// ---------------------------------- main -----------------------------------
int main(void)
{
    hw.Init(true); // 480 MHz
    hw.SetAudioBlockSize(kBlock);
    InitEngine(hw.AudioSampleRate());
    MountSd(); // options.txt + last reel; before audio starts, a long reel takes a few seconds
    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    while(1)
    {
        engine.ServiceMain(); // heavy edits (delete splice audio) run here
        SdService();          // reel load/save/delete, mounting
        UiTick();
        hw.DelayMs(1);
    }
}