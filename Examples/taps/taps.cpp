#include "../../daisy_white.h"
#include "MultiTapDelay.h"

using namespace daisy;
using namespace white;

static DaisyWhite hw;
static mtd::MultiTapDelay<4000> DSY_SDRAM_BSS delay;

// ---------------------------------------------------------------------------
// Hilfsfunktionen
// ---------------------------------------------------------------------------

// Poti + CV: CV (bipolar, -1 ... +1) wird zum Poti addiert, Ergebnis auf 0 ... 1 begrenzt.
// Zuordnung: KNOB_n gehört zu CV_n.
static float Ctl(int knob_idx, int cv_idx)
{
    return hw.CVKnobCombo(hw.GetCvValue(cv_idx), hw.GetKnobValue(knob_idx));
}

// Wert 0 ... 1 in 'steps' Stufen (0 ... steps-1) umsetzen, mit Hysterese: Rauschen am
// CV-Eingang lässt die Stufe an einer Schwelle nicht hin- und herspringen.
static int QuantizeHyst(float x, int steps, int& last)
{
    const float pos = x * (float)steps;
    int         idx = (int)pos;
    if(idx > steps - 1)
        idx = steps - 1;
    // Stufe wechselt erst, wenn der Wert 0.25 Stufen über die Kante hinaus ist
    if(pos < (float)last - 0.25f || pos > (float)last + 1.25f)
        last = idx;
    return last;
}

// Tap Tempo (S1)
static bool  tap_prev     = true; // Startzustand von SwitchState(): kein Tipp beim Einschalten
static bool  tap_override = false;
static float tap_knob_ref = 0.f;

// ---------------------------------------------------------------------------

void AudioCallback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                    size)
{
    hw.ProcessAllControls();

    // --- Tap Tempo mit S1 -------------------------------------------------
    // Reagiert auf den Wechsel des Schalterzustands. Löst das bei dir beim
    // Loslassen statt beim Drücken aus, ist das egal: Es zählen nur die Abstände.
    const float time_knob = hw.GetKnobValue(hw.KNOB_0);
    const bool  tap_now   = hw.SwitchState(hw.S1);
    if(tap_now && !tap_prev)
    {
        if(delay.TapTempo()) // ab dem 2. Tipp gültig
        {
            tap_override = true; // Poti pausiert, bis es bewegt wird
            tap_knob_ref = time_knob;
        }
    }
    tap_prev = tap_now;

    // Bewegt man das Time-Poti, übernimmt es wieder
    if(tap_override && fabsf(time_knob - tap_knob_ref) > 0.02f)
        tap_override = false;

    // --- Parameter: Poti + CV ---------------------------------------------
    static int taps_idx = -10;

    if(!tap_override)
        delay.SetTime(0.001f
                      * powf(delay.GetMaxTime() / 0.001f, Ctl(hw.KNOB_0, hw.CV_0)));
    delay.SetNumTaps(1 + QuantizeHyst(Ctl(hw.KNOB_1, hw.CV_1), 20, taps_idx));
    delay.SetFeedback(Ctl(hw.KNOB_2, hw.CV_2));
    delay.SetTapLevels(Ctl(hw.KNOB_3, hw.CV_3));
    delay.SetDiffusion(Ctl(hw.KNOB_4, hw.CV_4));
    delay.SetSpread(Ctl(hw.KNOB_5, hw.CV_5) * 2.f - 1.f);
    delay.SetDryWet(Ctl(hw.KNOB_6, hw.CV_6));
    delay.SetPanRandom(Ctl(hw.KNOB_7, hw.CV_7));
    // delay.Randomize();                      // z.B. bei Tastendruck: neues Pan-Muster
    delay.SetSync(!hw.SwitchState(hw.S0B));    // externe Clock an/aus

    for(size_t i = 0; i < size; i++)
    {
        delay.SetClockGate(hw.GateIn1());      // max. 3,3 V am Pin!
        delay.ProcessStereo(in[0][i], in[1][i], out[0][i], out[1][i]);
    }
}

int main()
{
    hw.Init();
    hw.SetAudioBlockSize(16);
    delay.Init(hw.AudioSampleRate());

    hw.StartAdc();
    hw.StartAudio(AudioCallback);
    while(1)
    {
    }
}