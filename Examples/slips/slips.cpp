#include <array>
#include "../../daisy_white.h"
#include "daisysp.h"
#include "slipsSeq.h"
#include "settings.h"
#include "ui.h"
#include "synth.h"


using namespace daisy;
using namespace daisysp;
using namespace white;
using namespace dsp;
using namespace randomvcv;
using namespace slips;


#define MAX_POLY 16
#define MAX_STEPS 32
#define MAX_DELAY ((size_t)(10.0f * 48000.0f))

DelayLine<float, MAX_DELAY> DSY_SDRAM_BSS delay;


DaisyWhite hw;
SlipsSeq slipsseq;

Ui ui;
Settings settings;

float output;

void Update_Controls();

SlipsSynth slipssynth;


void audio_callback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                                size)
{
	Update_Controls();
    ui.Poll();

    float delsig;           // Mono Audio Vars
    float decay;       // Pluck Vars
    float dry; // Effects Vars
	float deltime, delfb, kval;  // Delay Vars
	float drywetknob;
	float samplerate;
    samplerate = hw.AudioSampleRate();

    // Assign Output Buffers
    float *out_left, *out_right;
    out_left  = out[0];
    out_right = out[1];


	kval    = hw.GetKnobValue(hw.KNOB_10);
    deltime = (0.001f + (kval * kval) * 5.0f) * samplerate;
    delfb   = hw.GetKnobValue(hw.KNOB_11);


    // Handle Triggering the Plucks
    //trig = 0.0f;
    //if(hw.SwitchRisingEdge(hw.S1) || hw.gate_in[0].Trig())
    //    trig = 1.0f;

    // Set MIDI Note for new Pluck notes.
    //nn = 24.0f + hw.GetKnobValue(hw.KNOB_10) * 60.0f;
    //nn = static_cast<int32_t>(nn); // Quantize to semitones

    // Read knobs for decay;
    decay = 0.5f + (hw.GetKnobValue(hw.KNOB_3) * 0.5f);
    slipssynth.synth.SetDecay(decay);

	drywetknob = hw.GetKnobValue(hw.KNOB_2);
	slipssynth.drywetmix.SetPos(drywetknob);

    // Synthesis.
    for(size_t i = 0; i < size; i++)
    {
        
		// Smooth delaytime, and set.
        fonepole(slipssynth.smooth_time, deltime, 0.0005f);
        delay.SetDelay(slipssynth.smooth_time);

        


        // Create Reverb Send
        //dry  = sig;

		slipsseq.process_slips(output);

		delsig = delay.Read();
        delay.Write(output + (delsig * delfb));

		//dry  = output + delsig;
        dry = slipssynth.drywetmix.Process(output,delsig);

        // Output
        out_left[i]  = dry;
        out_right[i] = dry;
    }
}



int main(void)
{
    hw.Init(); 

    float samplerate = hw.AudioSampleRate();

    delay.Init();
    delay.SetDelay(samplerate * 0.8f); // half second delay

    slipssynth.Init(samplerate);
    
	slipsseq.Init(&hw,&slipssynth);

	slipsseq.generate_sequence();
	slipsseq.generate_mod_sequence();

	

	settings.Init(&hw);
	ui.Init(&settings,&slipsseq,&hw);
        	
    hw.StartAdc();
	hw.StartAudio(audio_callback);

	uint32_t last_save_time = System::GetNow(); 
	while(1)
	{	
		if (System::GetNow() - last_save_time > 100 && ui.readyToSaveSettings)
        {
          //ui.SaveAllSettings();
          last_save_time = System::GetNow();
          ui.readyToSaveSettings = false;
        }
        if (ui.readyToRestoreSettings) {
            //settings.RestoreAllSettings();
            ui.readyToRestoreSettings = false;
        }
	}
}



void Update_Controls() {
    hw.ProcessAnalogControls();

}

float map(float zero_to_one){
		return std::abs(-1 - 1) * zero_to_one + std::min(-1, 1);
	}

int irand(int min, int max) {
    return rand()%(max-min + 1) + min;
}