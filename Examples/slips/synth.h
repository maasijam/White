#ifndef SLIPS_SYNTH_H_
#define SLIPS_SYNTH_H_

#include "../../daisy_white.h"
#include "daisysp.h"

#define NUM_VOICES 32


using namespace daisy;
using namespace daisysp;


struct SlipsSynth {
	// Synthesis
	
	PolyPluck<NUM_VOICES> synth;
	
	CrossFade drywetmix;
	// Persistent filtered Value for smooth delay time changes.
	float smooth_time;
	void Init(float samplerate) {
		synth.Init(samplerate);

		

		drywetmix.Init();
	}
	
};

#endif  // SLIPS_SYNTH_H_