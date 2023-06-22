
#include "voice.h"
#include "daisysp.h"



using namespace std;
using namespace daisysp;

void Voice::Init(float samplerate) {
    osc1.Init(samplerate);
    osc1.SetWaveform(osc1.WAVE_SQUARE);
    osc1.SetAmp(1.f);
    osc1.SetFreq(1000);

    osc2.Init(samplerate);
    osc2.SetWaveform(osc2.WAVE_SQUARE);
    osc2.SetAmp(1.f);
    osc2.SetFreq(2000);

}

void Voice::Render(
    const Patch& patch,
    Frame* frames,
    size_t size) {
        
        osc1.SetFreq(patch.oscfreq); 
        osc2.SetFreq(patch.oscfreq);

      frames->out = osc1.Process();
      frames->aux = osc2.Process();


}
  

