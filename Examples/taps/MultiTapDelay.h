/*
 * MultiTapDelay.h  -  Multi-Tap-Delay für den Electro-Smith Daisy Seed
 * ---------------------------------------------------------------------
 * Header-only, keine Abhängigkeit zu DaisySP/libDaisy (nur <cmath> etc.),
 * keine dynamische Speicherallokation. Mono-/Stereo-Eingang, Stereo-Ausgang.
 *
 * PARAMETER
 *   SetTime(sek)        Gesamtlänge des Delays = Zeitpunkt des letzten Taps
 *                       (1 ms ... MaxTimeMs, Standard 1 s)
 *   SetNumTaps(n)       Anzahl Taps, 1 ... 20 (gleichmäßig auf Time verteilt)
 *   SetFeedback(0..1)   Rückkopplung vom Delay-Ende (Time) zum Eingang
 *   SetTapLevels(0..1)  0 = alle Taps gleich laut,
 *                       1 = jeder spätere Tap deutlich leiser (ca. -43 dB beim letzten)
 *   SetDiffusion(0..1)  Tiefpass (2-Pol, 12 dB/Okt.) vor dem Delay-Speicher:
 *                       0 = aus (offen), 1 = ca. 500 Hz. Wirkt im Feedback kumulativ.
 *   SetSpread(-1..1)    Verschiebt die Verteilung der Taps:
 *                       0  = gleichmäßig
 *                       >0 = Taps rücken Richtung "jetzt" (Dry-Signal) zusammen
 *                       <0 = Taps rücken Richtung maximale Delay-Zeit zusammen
 *                       (Der letzte Tap bleibt immer bei Time.)
 *   SetDryWet(0..1)     Equal-Power-Mix (0 = nur Dry, 1 = nur Wet)
 *   SetPanRandom(0..1)  Verteilt die Taps zufällig im Stereo-Panorama:
 *                       0 = alle Taps in der Mitte, 1 = volle Breite (links ... rechts).
 *                       Bei jeder Tap-Anzahl n wird die Stereobreite in n gleich breite
 *                       Abschnitte geteilt, jeder Tap bekommt zufällig einen davon.
 *                       Das Muster bleibt beim Drehen stabil; Randomize() würfelt
 *                       ein neues (z.B. per Taster). Constant-Power-Panning, die
 *                       Mittenstellung entspricht dem Pegel ohne Panning.
 *
 * AUDIO
 *   float Process(float in)                    Mono rein, Mono raus (Mittel aus L/R)
 *   ProcessStereo(in, outL, outR)              Mono rein, Stereo raus
 *   ProcessStereo(inL, inR, outL, outR)        Stereo rein (Delay-Eingang = (L+R)/2,
 *                                              Dry-Signal bleibt stereo), Stereo raus
 *
 * ZEITÄNDERUNGEN (Time-Glide)
 *   Ändert sich die Delayzeit, gleiten die Abgriffe wie bei einem Bandecho: Die
 *   Leserate bleibt dabei zwischen 0.4x und 2x der normalen Rate (kMaxGlideUp /
 *   kMaxGlideDown). Schnellere Änderungen würden den Lesekopf rückwärts oder
 *   mit extremem Tempo durch den Puffer ziehen (Knacksen, Aliasing, im Feedback
 *   verstärkt). Große Zeitsprünge brauchen deshalb ein paar Sekunden zum Einlaufen.
 *
 * TAP TEMPO
 *   TapTempo()          bei jedem Tastendruck aufrufen (im Audio-Callback). Ab dem 2. Tipp
 *                       wird SetTime() aus dem Abstand gesetzt und true zurückgegeben.
 *                       Gleichmäßiges Tippen wird geglättet, Tipps unter 50 ms werden
 *                       ignoriert, nach 4 s ohne Tipp beginnt eine neue Messung.
 *                       Zeiten über der Maximalzeit werden halbiert.
 *                       Hinweis: Die Anwendung muss danach SetTime() vom Poti pausieren
 *                       (sonst überschreibt das Poti den Wert sofort), siehe taps.cpp.
 *                       Wirkt auf die manuelle Zeit, also bei ausgeschaltetem Sync.
 *
 * EXTERNE CLOCK
 *   SetSync(true)       Time wird aus dem Takt abgeleitet
 *   ClockTick()         bei jeder steigenden Flanke aufrufen, oder
 *   SetClockGate(bool)  den Pegel des Clock-Eingangs übergeben (Flankenerkennung intern)
 *   SetClockDivision(r) Faktor auf die Clock-Periode (z.B. 0.25, 0.5, 1, 2, 4).
 *                       Wird die Zeit länger als die Maximalzeit, wird sie automatisch halbiert.
 *   Die Taps unterteilen die (ggf. geteilte/vervielfachte) Clock-Periode.
 *   WICHTIG: ClockTick()/SetClockGate() im selben Kontext wie Process() aufrufen
 *   (also im Audio-Callback), damit die Messung exakt in Samples erfolgt.
 *   Die Genauigkeit entspricht der Blockdauer (Block 16 @ 48 kHz = 0,33 ms).
 *
 * MAXIMALE DELAYZEIT / SPEICHER
 *   template <size_t MaxTimeMs = 1000, size_t MaxSampleRate = 48000>
 *   Der Puffer wird daraus berechnet:  MaxTimeMs * MaxSampleRate / 1000 + 8 Samples
 *
 *   mtd::MultiTapDelay<>              1 s   @ 48 kHz  (192 KB)
 *   mtd::MultiTapDelay<4000>          4 s   @ 48 kHz  (768 KB)  -> SDRAM nötig
 *   mtd::MultiTapDelay<2000, 96000>   2 s   @ 96 kHz  (768 KB)  -> SDRAM nötig
 *
 *   Faustregel: Alles über ca. 400 KB gehört in den SDRAM (64 MB):
 *     static mtd::MultiTapDelay<4000> DSY_SDRAM_BSS delay;
 *   Läuft der Daisy mit höherer Samplerate als MaxSampleRate, wird die maximale
 *   Zeit automatisch verkürzt (kein Überlauf). GetMaxTime() liefert den Wert.
 *   Die Klasse hat bewusst keinen Konstruktor/keine Initialwerte (dort läuft der
 *   statische Konstruktor vor der SDRAM-Initialisierung) -> Init() IMMER aufrufen!
 *
 * RECHENZEIT
 *   Die Parameter-Updates sind in getrennte Stufen aufgeteilt (Zeit, Verteilung,
 *   Pegel/Panorama), sodass z.B. ein Time-Poti nur 20 Multiplikationen auslöst.
 *   Für den Daisy empfiehlt sich im Makefile  OPT = -O2  (statt -Os) und eine
 *   Blockgröße von 12-16 Samples.
 *
 * BEISPIEL (main.cpp)
 * ---------------------------------------------------------------------
 *   #include "daisy_seed.h"
 *   #include "MultiTapDelay.h"
 *   using namespace daisy;
 *
 *   static DaisySeed hw;
 *   static mtd::MultiTapDelay<4000> DSY_SDRAM_BSS delay;   // bis 4 s Delay
 *   static AdcChannelConfig adc_cfg[8];
 *   static GPIO clk_in, sync_sw;
 *
 *   void AudioCallback(AudioHandle::InputBuffer in,
 *                      AudioHandle::OutputBuffer out, size_t size)
 *   {
 *       // exponentielle Kennlinie: 1 ms ... Maximalzeit
 *       delay.SetTime(0.001f * powf(delay.GetMaxTime() / 0.001f, hw.adc.GetFloat(0)));
 *       delay.SetNumTaps(1 + (int)(hw.adc.GetFloat(1) * 19.999f));
 *       delay.SetFeedback(hw.adc.GetFloat(2));
 *       delay.SetTapLevels(hw.adc.GetFloat(3));
 *       delay.SetDiffusion(hw.adc.GetFloat(4));
 *       delay.SetSpread(hw.adc.GetFloat(5) * 2.f - 1.f);
 *       delay.SetDryWet(hw.adc.GetFloat(6));
 *       delay.SetPanRandom(hw.adc.GetFloat(7));
 *       // delay.Randomize();                    // z.B. bei Tastendruck: neues Muster
 *       delay.SetSync(!sync_sw.Read());               // Schalter gegen GND
 *
 *       for(size_t i = 0; i < size; i++)
 *       {
 *           delay.SetClockGate(clk_in.Read());        // max. 3,3 V am Pin!
 *           delay.ProcessStereo(in[0][i], in[1][i], out[0][i], out[1][i]);
 *       }
 *   }
 *
 *   int main()
 *   {
 *       hw.Init();
 *       hw.SetAudioBlockSize(16);
 *       delay.Init(hw.AudioSampleRate());
 *       for(int i = 0; i < 8; i++) adc_cfg[i].InitSingle(hw.GetPin(15 + i));
 *       hw.adc.Init(adc_cfg, 8);
 *       hw.adc.Start();
 *       clk_in.Init(hw.GetPin(9),  GPIO::Mode::INPUT, GPIO::Pull::PULLDOWN);
 *       sync_sw.Init(hw.GetPin(10), GPIO::Mode::INPUT, GPIO::Pull::PULLUP);
 *       hw.StartAudio(AudioCallback);
 *       while(1) {}
 *   }
 */

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace mtd
{

template <size_t MaxTimeMs = 1000, size_t MaxSampleRate = 48000>
class MultiTapDelay
{
  public:
    static constexpr int   kMaxTaps    = 20;
    static constexpr float kMaxTimeSec = (float)MaxTimeMs / 1000.f;

    // Maximale Änderung der Delayzeit in Samples pro Sample (= Lesetempo-Abweichung).
    // Zeit wird länger -> Lesekopf wird langsamer (min. 1-0.6 = 0.4x),
    // Zeit wird kürzer -> Lesekopf wird schneller (max. 1+1.0 = 2x).
    static constexpr float kMaxGlideUp   = 0.6f;
    static constexpr float kMaxGlideDown = 1.0f;

    // ------------------------------------------------------------------
    // Initialisierung (setzt ALLE Zustände, löscht den Puffer)
    // ------------------------------------------------------------------
    void Init(float sample_rate)
    {
        sr_ = sample_rate;
        // Hermite-Interpolation braucht Reserve am Pufferende
        max_delay_ = fminf(sr_ * kMaxTimeSec, (float)(kSize - 4));
        max_time_  = max_delay_ / sr_;

        for(size_t i = 0; i < kSize; i++)
            buf_[i] = 0.f;
        w_ = 0;

        slew_coef_  = 1.f - expf(-1.f / (0.050f * sr_)); // Time-/Tap-Glide
        gain_coef_  = 1.f - expf(-1.f / (0.020f * sr_)); // Tap-Pegel
        param_coef_ = 1.f - expf(-1.f / (0.010f * sr_)); // Feedback/Mix/Filter

        // Parameter
        time_       = 0.3f;
        num_taps_   = 4;
        feedback_   = 0.3f;
        tap_level_  = 0.f;
        spread_     = 0.f;
        drywet_     = 0.5f;
        pan_amount_ = 0.f;
        sync_       = false;
        first_      = true; // erster Block: Abgriffe springen direkt auf die Zielwerte

        // Filter
        lp_coef_target_ = 1.f;
        lp_coef_s_      = 1.f;
        lp1_ = lp2_ = 0.f;

        // Clock
        clock_counter_  = 0;
        clock_timeout_  = (uint32_t)(4.f * sr_);
        clock_period_   = 0.f;
        clock_div_      = 1.f;
        clock_has_prev_ = false;
        has_clock_      = false;
        gate_prev_      = false;

        // Tap Tempo
        tap_counter_  = 0;
        tap_period_   = 0.f;
        tap_has_prev_ = false;

        // Geglättete Werte
        feedback_s_ = feedback_;
        dw_s_       = drywet_;
        dw_applied_ = -1.f;
        UpdateMixGains();

        // Pan-Muster würfeln (setzt dirty_), dann alle Stufen berechnen
        rng_ = 0x2545F491u;
        Randomize();
        dirty_ = kDirtyAll;
        UpdateTargets();

        fb_delay_ = time_samples_target_;
        for(int i = 0; i < kMaxTaps; i++)
        {
            tap_delay_[i]  = tap_delay_target_[i];
            tap_gain_l_[i] = tap_gain_target_l_[i];
            tap_gain_r_[i] = tap_gain_target_r_[i];
        }
    }

    // Löscht nur den Delay-Inhalt (Parameter bleiben)
    void Clear()
    {
        for(size_t i = 0; i < kSize; i++)
            buf_[i] = 0.f;
        lp1_ = lp2_ = 0.f;
    }

    // ------------------------------------------------------------------
    // Parameter
    // ------------------------------------------------------------------
    void SetTime(float seconds)
    {
        seconds = Clamp(seconds, 0.001f, max_time_);
        if(fabsf(seconds - time_) > 1e-5f)
        {
            time_ = seconds;
            if(!SyncActive())
                dirty_ |= kDirtyTime;
        }
    }

    void SetNumTaps(int taps)
    {
        taps = taps < 1 ? 1 : (taps > kMaxTaps ? kMaxTaps : taps);
        if(taps != num_taps_)
        {
            num_taps_ = taps;
            dirty_ |= kDirtyTaps;
        }
    }

    void SetFeedback(float fb) { feedback_ = Clamp(fb, 0.f, 1.f); }

    void SetTapLevels(float level)
    {
        level = Clamp(level, 0.f, 1.f);
        if(fabsf(level - tap_level_) > 5e-4f)
        {
            tap_level_ = level;
            dirty_ |= kDirtyGain;
        }
    }

    void SetDiffusion(float amount)
    {
        amount = Clamp(amount, 0.f, 1.f);
        if(amount < 1e-4f)
        {
            lp_coef_target_ = 1.f; // Filter aus
        }
        else
        {
            const float fc = 20000.f * powf(0.025f, amount); // 20 kHz ... 500 Hz
            float       a  = 1.f - expf(-6.2831853f * fc / sr_);
            lp_coef_target_ = a > 1.f ? 1.f : a;
        }
    }

    void SetSpread(float spread)
    {
        spread = Clamp(spread, -1.f, 1.f);
        if(fabsf(spread - spread_) > 5e-4f)
        {
            spread_ = spread;
            dirty_ |= kDirtyShape;
        }
    }

    void SetDryWet(float mix) { drywet_ = Clamp(mix, 0.f, 1.f); }

    // 0 = alle Taps mittig, 1 = zufällig über die volle Stereobreite
    void SetPanRandom(float amount)
    {
        amount = Clamp(amount, 0.f, 1.f);
        if(fabsf(amount - pan_amount_) > 5e-4f)
        {
            pan_amount_ = amount;
            dirty_ |= kDirtyGain;
        }
    }

    // Würfelt ein neues Pan-Muster (optional mit Seed, z.B. Timer-Wert eines Tasters).
    // Bei JEDER Tap-Anzahl n wird die Stereobreite in n gleich breite Abschnitte geteilt;
    // jeder aktive Tap bekommt zufällig einen davon (plus kleine Streuung). So ist das
    // Bild immer über links und rechts verteilt und nie einseitig.
    void Randomize(uint32_t seed = 0)
    {
        if(seed != 0)
        {
            rng_ ^= seed * 2654435761u;
            if(rng_ == 0)
                rng_ = 0x9E3779B9u;
        }
        int idx[kMaxTaps];
        for(int i = 0; i < kMaxTaps; i++)
            idx[i] = i;
        for(int i = kMaxTaps - 1; i > 0; i--) // Fisher-Yates-Mischung
        {
            const int j = (int)(NextRand() % (uint32_t)(i + 1));
            const int t = idx[i];
            idx[i]      = idx[j];
            idx[j]      = t;
        }
        for(int i = 0; i < kMaxTaps; i++)
        {
            pan_perm_[i] = (uint8_t)idx[i];
            pan_jit_[i]  = 0.1f + 0.8f * Rand01();
        }
        dirty_ |= kDirtyTaps;
    }

    // ------------------------------------------------------------------
    // Externe Clock
    // ------------------------------------------------------------------
    void SetSync(bool on)
    {
        if(on != sync_)
        {
            sync_ = on;
            dirty_ |= kDirtyTime;
        }
    }

    void SetClockDivision(float ratio)
    {
        ratio = Clamp(ratio, 0.0625f, 16.f);
        if(ratio != clock_div_)
        {
            clock_div_ = ratio;
            if(sync_)
                dirty_ |= kDirtyTime;
        }
    }

    // Pegel des Clock-Eingangs übergeben (steigende Flanke löst einen Tick aus)
    void SetClockGate(bool gate)
    {
        if(gate && !gate_prev_)
            ClockTick();
        gate_prev_ = gate;
    }

    // Eine Clock-Flanke melden
    void ClockTick()
    {
        const uint32_t min_period = (uint32_t)(0.002f * sr_); // Prellen ignorieren
        if(clock_has_prev_)
        {
            if(clock_counter_ < min_period)
                return;
            const float period = (float)clock_counter_;
            if(clock_period_ > 0.f
               && fabsf(period - clock_period_) < 0.25f * clock_period_)
                clock_period_ += 0.5f * (period - clock_period_); // Jitter glätten
            else
                clock_period_ = period; // Tempowechsel: sofort übernehmen
            has_clock_ = true;
            if(sync_)
                dirty_ |= kDirtyTime;
        }
        clock_has_prev_ = true;
        clock_counter_  = 0;
    }

    // Tap Tempo: bei jedem Tipp aufrufen. true = neue Zeit wurde gesetzt (ab 2. Tipp)
    bool TapTempo()
    {
        bool valid = false;
        if(tap_has_prev_)
        {
            if(tap_counter_ < (uint32_t)(0.05f * sr_)) // Prellen/Doppeltipp ignorieren
                return false;
            const float period = (float)tap_counter_;
            if(tap_period_ > 0.f && fabsf(period - tap_period_) < 0.25f * tap_period_)
                tap_period_ += 0.5f * (period - tap_period_); // gleichmäßiges Tippen glätten
            else
                tap_period_ = period;
            float t = tap_period_;
            while(t > max_delay_)
                t *= 0.5f; // zu lang -> Teilung durch 2
            SetTime(t / sr_);
            valid = true;
        }
        tap_has_prev_ = true;
        tap_counter_  = 0;
        return valid;
    }

    bool  IsSynced() const { return SyncActive(); }
    float GetTime() const { return time_samples_target_ / sr_; } // Zielzeit in s
    float GetMaxTime() const { return max_time_; }               // tatsächliche Maximalzeit in s

    // ------------------------------------------------------------------
    // Audio
    // ------------------------------------------------------------------

    // Mono rein, Mono raus
    float Process(float in)
    {
        float wl, wr;
        ProcessCore(in, wl, wr);
        return in * dry_gain_ + 0.5f * (wl + wr) * wet_gain_;
    }

    // Mono rein, Stereo raus
    void ProcessStereo(float in, float& out_l, float& out_r)
    {
        float wl, wr;
        ProcessCore(in, wl, wr);
        out_l = in * dry_gain_ + wl * wet_gain_;
        out_r = in * dry_gain_ + wr * wet_gain_;
    }

    // Stereo rein (Dry bleibt stereo), Stereo raus
    void ProcessStereo(float in_l, float in_r, float& out_l, float& out_r)
    {
        float wl, wr;
        ProcessCore(0.5f * (in_l + in_r), wl, wr);
        out_l = in_l * dry_gain_ + wl * wet_gain_;
        out_r = in_r * dry_gain_ + wr * wet_gain_;
    }

    void ProcessBlock(const float* in, float* out, size_t n)
    {
        for(size_t i = 0; i < n; i++)
            out[i] = Process(in[i]);
    }

  private:
    static constexpr size_t kSize       = MaxTimeMs * MaxSampleRate / 1000 + 8;
    static constexpr float  kMinDelay   = 2.f;   // Samples (Hermite-Mindestabstand)
    static constexpr float  kLevelRange = 5.f;   // Tap-Levels=1 -> exp(-5) ~ -43 dB
    static constexpr float  kLn3        = 1.09861229f;
    static constexpr float  kHalfPi     = 1.57079633f;

    // Stufen der Parameter-Aktualisierung (Bitmaske)
    enum : uint8_t
    {
        kDirtyTime  = 1,  // Delayzeiten der Taps (billig: Multiplikationen)
        kDirtyShape = 2,  // Verteilung der Taps (Spread)
        kDirtyGain  = 4,  // Tap-Pegel und Panorama
        kDirtyTaps  = 8,  // Tap-Anzahl / Pan-Muster
        kDirtyAll   = 15,
    };

    // Bewusst KEINE Member-Initialisierer (siehe Hinweis oben) -> Init()!
    float    buf_[kSize];
    size_t   w_;
    float    sr_, max_delay_, max_time_;
    float    slew_coef_, gain_coef_, param_coef_;

    // Parameter
    float   time_, feedback_, tap_level_, spread_, drywet_, pan_amount_;
    int     num_taps_;
    bool    sync_, first_;
    uint8_t dirty_;

    // Zwischenspeicher der Tap-Geometrie
    float tap_ln_[kMaxTaps];     // ln((i+1)/n)
    float tap_pos_[kMaxTaps];    // Position 0..1 relativ zu Time (nach Spread)
    float pan_pos_[kMaxTaps];    // Panorama-Position -1..1 (vor Pan-Amount)
    uint8_t pan_perm_[kMaxTaps]; // feste Zufalls-Reihenfolge der Taps
    float   pan_jit_[kMaxTaps];  // feste Zufalls-Streuung innerhalb des Abschnitts
    uint32_t rng_;

    // Ziele / aktuelle Werte der Taps
    float time_samples_target_, fb_delay_;
    float tap_delay_target_[kMaxTaps];
    float tap_delay_[kMaxTaps];
    float tap_gain_target_l_[kMaxTaps], tap_gain_target_r_[kMaxTaps];
    float tap_gain_l_[kMaxTaps], tap_gain_r_[kMaxTaps];

    // Filter / Mix
    float lp_coef_target_, lp_coef_s_, lp1_, lp2_;
    float feedback_s_, dw_s_, dw_applied_, dry_gain_, wet_gain_;

    // Clock
    uint32_t clock_counter_, clock_timeout_;
    float    clock_period_, clock_div_;
    bool     clock_has_prev_, has_clock_, gate_prev_;

    // Tap Tempo
    uint32_t tap_counter_;
    float    tap_period_;
    bool     tap_has_prev_;

    // ------------------------------------------------------------------
    // Gemeinsamer Kern: liefert nur das Wet-Signal (links/rechts)
    // ------------------------------------------------------------------
    void ProcessCore(float in, float& wet_l, float& wet_r)
    {
        if(clock_counter_ < clock_timeout_)
            clock_counter_++;
        else
            clock_has_prev_ = false;

        if(tap_counter_ < clock_timeout_)
            tap_counter_++;
        else
        {
            tap_has_prev_ = false; // zu lange nichts getippt -> neu beginnen
            tap_period_   = 0.f;
        }

        if(dirty_)
            UpdateTargets();

        // Direkt nach Init() kein Einlaufen der Zeiten (die Potis stehen ja schon)
        if(first_)
        {
            first_    = false;
            fb_delay_ = time_samples_target_;
            for(int i = 0; i < kMaxTaps; i++)
            {
                tap_delay_[i]  = tap_delay_target_[i];
                tap_gain_l_[i] = tap_gain_target_l_[i];
                tap_gain_r_[i] = tap_gain_target_r_[i];
            }
        }

        // Parameter glätten
        feedback_s_ += param_coef_ * (feedback_ - feedback_s_);
        lp_coef_s_ += param_coef_ * (lp_coef_target_ - lp_coef_s_);
        dw_s_ += param_coef_ * (drywet_ - dw_s_);
        if(fabsf(dw_s_ - dw_applied_) > 1e-5f)
            UpdateMixGains();

        // Feedback-Abgriff genau bei "Time" (vor dem Schreiben gelesen)
        fb_delay_ = Glide(fb_delay_, time_samples_target_);
        const float fb = ReadAt(Wrap((int)w_ - 1), fb_delay_ - 1.f);

        // Eingang + Feedback -> Tiefpass ("Diffusion") -> Puffer
        const float x = SoftClip(in + feedback_s_ * fb);
        lp1_ += lp_coef_s_ * (x - lp1_);
        lp2_ += lp_coef_s_ * (lp1_ - lp2_);
        if(fabsf(lp2_) < 1e-15f)
            lp1_ = lp2_ = 0.f; // Denormals vermeiden
        buf_[w_] = lp2_;

        // Taps lesen, panoramieren und summieren
        float wl = 0.f, wr = 0.f;
        for(int i = 0; i < kMaxTaps; i++)
        {
            const float gtl = tap_gain_target_l_[i];
            const float gtr = tap_gain_target_r_[i];
            float       gl  = tap_gain_l_[i];
            float       gr  = tap_gain_r_[i];
            if(gl + gr < 1e-5f)
            {
                tap_delay_[i] = tap_delay_target_[i]; // unhörbar -> springen
                if(gtl == 0.f && gtr == 0.f)
                {
                    tap_gain_l_[i] = tap_gain_r_[i] = 0.f;
                    continue;
                }
            }
            gl += gain_coef_ * (gtl - gl);
            gr += gain_coef_ * (gtr - gr);
            tap_gain_l_[i] = gl;
            tap_gain_r_[i] = gr;
            tap_delay_[i]  = Glide(tap_delay_[i], tap_delay_target_[i]);
            const float s  = ReadAt((int)w_, tap_delay_[i]);
            wl += gl * s;
            wr += gr * s;
        }
        wet_l = SoftClip(wl);
        wet_r = SoftClip(wr);

        w_ = (w_ + 1 == kSize) ? 0 : w_ + 1;
    }

    // ------------------------------------------------------------------
    // Delayzeit-Glide mit begrenzter Geschwindigkeit
    // ------------------------------------------------------------------
    float Glide(float cur, float target) const
    {
        float step = slew_coef_ * (target - cur);
        if(step > kMaxGlideUp)
            step = kMaxGlideUp;
        else if(step < -kMaxGlideDown)
            step = -kMaxGlideDown;
        return cur + step;
    }

    // ------------------------------------------------------------------
    bool SyncActive() const { return sync_ && has_clock_; }

    uint32_t NextRand() // xorshift32
    {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return rng_;
    }

    float Rand01() { return (float)(NextRand() >> 8) * (1.f / 16777216.f); }

    static float Clamp(float x, float lo, float hi)
    {
        return x < lo ? lo : (x > hi ? hi : x);
    }

    static int Wrap(int i)
    {
        if(i < 0)
            i += (int)kSize;
        else if(i >= (int)kSize)
            i -= (int)kSize;
        return i;
    }

    // Sinus für 0 ... pi/2 (Polynom, Fehler < 1e-5) - spart teure sinf/cosf
    static float SinQuarter(float x)
    {
        const float x2 = x * x;
        return x
               * (1.f
                  + x2
                        * (-0.16666667f
                           + x2 * (0.0083333333f + x2 * (-0.00019841270f + x2 * 2.7557319e-6f))));
    }

    // Transparent bis 0.8, darüber weiche Sättigung (billig: eine Division, kein tanhf)
    static float SoftClip(float x)
    {
        const float k = 0.8f;
        const float a = fabsf(x);
        if(a <= k)
            return x;
        const float d = a - k;
        const float y = k + d / (1.f + 5.f * d); // strebt gegen 1.0, Steigung 1 am Knie
        return x < 0.f ? -y : y;
    }

    void UpdateMixGains()
    {
        dw_applied_ = dw_s_;
        const float a = dw_s_ * kHalfPi;
        dry_gain_     = SinQuarter(kHalfPi - a);
        wet_gain_     = SinQuarter(a);
    }

    // Zeit in Samples (manuell oder aus der Clock)
    float CurrentTimeSamples() const
    {
        float t = time_ * sr_;
        if(SyncActive())
        {
            t = clock_period_ * clock_div_;
            while(t > max_delay_)
                t *= 0.5f; // zu lang -> Teilung durch 2
        }
        return Clamp(t, kMinDelay, max_delay_);
    }

    // ------------------------------------------------------------------
    // Parameter-Stufen. Jede Stufe läuft nur, wenn sich ihre Eingänge ändern.
    // ------------------------------------------------------------------
    void UpdateTargets()
    {
        uint8_t f = dirty_;
        dirty_    = 0;
        const int n = num_taps_;

        // Stufe 1: Tap-Anzahl / Pan-Muster (selten: wenige logf)
        if(f & kDirtyTaps)
        {
            for(int i = 0; i < n; i++)
            {
                tap_ln_[i] = logf((float)(i + 1) / (float)n);

                // Rang des Taps unter den n aktiven Taps (zufällige Reihenfolge)
                int rank = 0;
                for(int j = 0; j < n; j++)
                    if(pan_perm_[j] < pan_perm_[i])
                        rank++;
                pan_pos_[i] = -1.f + 2.f * ((float)rank + pan_jit_[i]) / (float)n;
            }
            f |= kDirtyShape | kDirtyGain;
        }

        // Stufe 2: Verteilung (Spread): pos = p^gamma = exp(gamma * ln p)
        if(f & kDirtyShape)
        {
            const float gamma = expf(spread_ * kLn3); // 1/3 ... 3
            for(int i = 0; i < n; i++)
                tap_pos_[i] = expf(gamma * tap_ln_[i]);
            f |= kDirtyTime;
        }

        // Stufe 3: Delayzeiten (nur Multiplikationen)
        if(f & kDirtyTime)
        {
            const float tsamp    = CurrentTimeSamples();
            time_samples_target_ = tsamp;
            for(int i = 0; i < kMaxTaps; i++)
                tap_delay_target_[i]
                    = i < n ? Clamp(tsamp * tap_pos_[i], kMinDelay, max_delay_) : tsamp;
        }

        // Stufe 4: Pegel und Panorama (Polynome statt sinf/cosf, Pegel per Rekursion)
        if(f & kDirtyGain)
        {
            const float ratio
                = n > 1 ? expf(-tap_level_ * kLevelRange / (float)(n - 1)) : 1.f;

            float base[kMaxTaps];
            float g     = 1.f;
            float sumsq = 0.f;
            for(int i = 0; i < n; i++)
            {
                base[i] = g;
                sumsq += g * g;
                g *= ratio;
            }
            // Energie-Normalisierung (Mitte = 1.0 pro Kanal, wie ohne Panning)
            const float norm = 1.41421356f / sqrtf(sumsq);

            for(int i = 0; i < kMaxTaps; i++)
            {
                if(i < n)
                {
                    const float pan   = pan_amount_ * pan_pos_[i];       // -1 ... 1
                    const float angle = (pan + 1.f) * 0.78539816f;       // 0 ... pi/2
                    const float gain  = base[i] * norm;
                    tap_gain_target_l_[i] = gain * SinQuarter(kHalfPi - angle);
                    tap_gain_target_r_[i] = gain * SinQuarter(angle);
                }
                else
                {
                    tap_gain_target_l_[i] = 0.f;
                    tap_gain_target_r_[i] = 0.f;
                }
            }
        }
    }

    // 4-Punkt-Hermite-Interpolation. newest = Index des neuesten Samples,
    // d = Verzögerung in Samples relativ dazu (1 <= d <= kSize-4)
    float ReadAt(int newest, float d) const
    {
        const int   di = (int)d;
        const float t  = 1.f - (d - (float)di);
        const int   i0 = newest - di - 2; // Index von y[-1]

        float ym1, y0, y1, y2;
        if(i0 >= 0 && i0 + 3 < (int)kSize) // Normalfall: 4 zusammenhängende Werte
        {
            const float* p = &buf_[i0];
            ym1 = p[0];
            y0  = p[1];
            y1  = p[2];
            y2  = p[3];
        }
        else // Pufferrand: mit Umbruch
        {
            ym1 = buf_[Wrap(i0)];
            y0  = buf_[Wrap(i0 + 1)];
            y1  = buf_[Wrap(i0 + 2)];
            y2  = buf_[Wrap(i0 + 3)];
        }

        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    }
};

static_assert(std::is_trivially_default_constructible<MultiTapDelay<>>::value,
              "MultiTapDelay muss ohne Konstruktor bleiben (SDRAM-Platzierung)");

} // namespace mtd