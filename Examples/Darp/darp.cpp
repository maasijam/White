// Copyright 2016 Emilie Gillet.
// 
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.

#include "../../daisy_white.h"
#include "daisysp.h"
#include "dsp/dsp.h"
#include "dsp/voice.h"
#include "arp.h"
#include "settings.h"
#include "ui.h"


using namespace daisy;
using namespace daisysp;
using namespace white;
using namespace arp;

DaisyWhite hw;

using namespace plaits;
using namespace stmlib;

const bool test_adc_noise = false;

Modulations modulationsL;
Modulations modulationsR;
Patch patchL;
Patch patchR;
Settings settings;
Ui ui;
Voice voiceL;
Voice voiceR;
Arp arpeggiatorL;
Arp arpeggiatorR;
CrossFade panL, panR;

char shared_bufferL[16384] = {};
char shared_bufferR[16384] = {};

bool muteL,muteR;
bool monoL,monoR;

int outputSwState;


#define BLOCK_SIZE 16
plaits::Voice::Frame outputPlaitsL[BLOCK_SIZE];
plaits::Voice::Frame outputPlaitsR[BLOCK_SIZE];

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size) {

  float arpLout, arpLaux;
  float arpRout, arpRaux;
  float outL, outR;

  hw.ProcessAnalogControls();
  ui.Poll();

  
  modulationsL.level = 1;
  modulationsR.level = 1;

  patchL.frequency_modulation_amount = 1.f;
	patchL.timbre_modulation_amount = 1.f;
	patchL.morph_modulation_amount = 1.f;

  patchR.frequency_modulation_amount = 1.f;
	patchR.timbre_modulation_amount = 1.f;
	patchR.morph_modulation_amount = 1.f;

  modulationsL.timbre_patched = true;
  modulationsL.frequency_patched = true;
  modulationsL.morph_patched = true;
  modulationsL.trigger_patched = true;
  modulationsL.level_patched = false;

  modulationsR.timbre_patched = true;
  modulationsR.frequency_patched = true;
  modulationsR.morph_patched = true;
  modulationsR.trigger_patched = true;
  modulationsR.level_patched = false;

  if(hw.gate_in[0].Trig())
    {
        arpeggiatorL.Trig();
    }
  if(hw.gate_in[1].Trig())
    {
        arpeggiatorR.Trig();
    }
  modulationsL.note = arpeggiatorL.GetArpNote(modulationsL.note);
  modulationsL.trigger = 5.f * (hw.gate_in[0].State() ? 1.f : 0.f);
  modulationsR.note = arpeggiatorR.GetArpNote(modulationsR.note);
  modulationsR.trigger = 5.f * (hw.gate_in[1].State() ? 1.f : 0.f);
  
  if(!muteL) {
      voiceL.Render(patchL, modulationsL, outputPlaitsL, BLOCK_SIZE);
  }
  if(!muteR) {
      voiceR.Render(patchR, modulationsR, outputPlaitsR, BLOCK_SIZE);
  }

  

	for (size_t i = 0; i < size; i++) {
    arpLout = !muteL ? (outputPlaitsL[i].out / 32768.f) * ui.levelL : 0.f;
		arpLaux = !muteL ? (outputPlaitsL[i].aux / 32768.f) * ui.levelL : 0.f;
    arpRout = !muteR ? (outputPlaitsR[i].out / 32768.f) * ui.levelR : 0.f;
		arpRaux = !muteR ? (outputPlaitsR[i].aux / 32768.f) * ui.levelR : 0.f;

    switch (outputSwState)
    {
    case 1:
      // Mono left, stereo right
      outL = arpLout + arpLaux + arpRout;
      outR = arpLout + arpLaux + arpRaux;
      break;
    case 2:
      // Mono right, stereo left
    outL = arpLout + arpRout + arpRaux;
    outR = arpLaux + arpRout + arpRaux;
      break;
    case 3:
      // Both mono
    outL = outR = arpLout + arpLaux + arpRout + arpRaux;
      break;
    
    default:
    // Both stereo
    outL = arpLout + arpRout;
    outR = arpLaux + arpRaux;
      break;
    }
    
		OUT_L[i] = outL;
		OUT_R[i] = outR;
	}

}



void Init() {


  hw.Init(false);
	hw.SetAudioBlockSize(BLOCK_SIZE); // number of samples handled per callback
	hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

  hw.ClearLeds();
  hw.UpdateLeds();

  muteL = muteR = false;
  monoL = monoR = false;

  panL.Init();
  panR.Init();
  
  
  stmlib::BufferAllocator allocatorL(shared_bufferL, sizeof(shared_bufferL));
  voiceL.Init(&allocatorL);
  stmlib::BufferAllocator allocatorR(shared_bufferR, sizeof(shared_bufferR));
  voiceR.Init(&allocatorR);

  settings.Init(&hw);
  arpeggiatorL.Init();
  arpeggiatorR.Init();

  ui.Init(&patchL, 
          &patchR, 
          &modulationsL, 
          &modulationsR, 
          &voiceL, 
          &voiceR, 
          &arpeggiatorL, 
          &arpeggiatorR, 
          &settings, 
          &hw);

  hw.StartAdc();
	hw.StartAudio(AudioCallback);
  
}

int main(void) {
  Init();

  uint32_t last_save_time = System::GetNow(); 

  while (1) {

        muteL = !hw.SwitchState(hw.S0B) ? true : false;
        muteR = !hw.SwitchState(hw.S1B) ? true : false;

        monoL = !hw.SwitchState(hw.S0A) ? true : false;
        monoR = !hw.SwitchState(hw.S1A) ? true : false;

        outputSwState = (!hw.SwitchState(hw.S0A) ? 1 : 0) + (!hw.SwitchState(hw.S1A) ? 2 : 0) ;
    
        if (System::GetNow() - last_save_time > 100 && ui.readyToSaveState)
        {
          ui.SaveState();
          last_save_time = System::GetNow();
          ui.readyToSaveState = false;
        }
        if (ui.readyToRestore) {
            /** Collect the data from where ever in the application it is */
            settings.RestoreState();
            ui.readyToRestore = false;
        }
  }
  
}
