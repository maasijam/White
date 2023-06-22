#include "../../daisy_white.h"

#include "arp.h"
#include "ui.h"
#include "voice.h"


using namespace daisy;
using namespace white;


DaisyWhite hw;



#define NUM_ARPS 2
#define BLOCK_SIZE 16

Arp* arpeggiatorArr_[NUM_ARPS];
Ui ui;
Patch* patch_[NUM_ARPS]; 
Voice* voice_[NUM_ARPS];
Voice::Frame outputPlaits[2][BLOCK_SIZE];
//Voice::Frame outputPlaits[1][BLOCK_SIZE];


void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size) {

    float sig_out[NUM_ARPS];
    hw.ProcessAnalogControls();
    ui.Poll();
    for (size_t i = 0; i < NUM_ARPS; i++)
      {
        if(hw.gate_in[i].Trig())
        {
            arpeggiatorArr_[i]->Trig();
        }
        patch_[i]->oscfreq = fmap(hw.knob[hw.KNOB_0].Value(),300.f,10000.f);
        
    }
    for (size_t i = 0; i < size; i++) 
    {
      
      
      for (size_t j = 0; j < NUM_ARPS; j++)
      {
        voice_[j]->Render(*patch_[j], outputPlaits[j], BLOCK_SIZE);  
        
      }  
      sig_out[0] = outputPlaits[0][i].out;  
      sig_out[1] = outputPlaits[1][i].aux;   
      OUT_L[i] = sig_out[0];
      OUT_R[i] = sig_out[1];
    }
  

}



void Init() {


    hw.Init(false);
    hw.SetAudioBlockSize(BLOCK_SIZE); 
	hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

    hw.ClearLeds();
    //hw.SetGreenLeds(hw.GREEN_LED_1,1.f);
    hw.UpdateLeds();
    //hw.UpdateLeds();

  
    for(size_t i = 0; i < NUM_ARPS; i++) {
        arpeggiatorArr_[i] = new Arp();
        arpeggiatorArr_[i]->Init();
        patch_[i] = new Patch();
        voice_[i] = new Voice();
        voice_[i]->Init(hw.AudioSampleRate());
  }
  

    ui.Init(arpeggiatorArr_, &hw);

  

  

    hw.StartAdc();
	hw.StartAudio(AudioCallback);
  
}

int main(void) {
  Init();
  while (1) {
        
  }
  
}
