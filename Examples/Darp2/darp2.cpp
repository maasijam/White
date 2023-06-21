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

#define NUM_ARPS 2

const bool test_adc_noise = false;

Modulations modulationsArr[NUM_ARPS];
Patch patchArr[NUM_ARPS];
Settings settings;
Ui ui;
Voice voiceArr[NUM_ARPS];
Arp arpeggiatorArr[NUM_ARPS];
CrossFade pan[NUM_ARPS];


char shared_buffer1[16384] = {};
char shared_buffer2[16384] = {};




enum swStates {
  MONO_MONO = 4,
  STEREO_STEREO = 0,
  MONO_STEREO = 1,
  STEREO_MONO = 3,
  MONO_OFF = 7,
  OFF_MONO = 5,
  STEREO_OFF = 6,
  OFF_STEREO = 2,
  OFF_OFF = 8
};


#define BLOCK_SIZE 16
plaits::Voice::Frame outputPlaits[NUM_ARPS][BLOCK_SIZE];


void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size) {

  float arpout[NUM_ARPS], arpaux[NUM_ARPS], arpmono[NUM_ARPS];
  float sig_out[NUM_ARPS];
  float levelNull = 0.f;

  hw.ProcessAnalogControls();
  ui.Poll();

  

  for(size_t i = 0; i < NUM_ARPS; i++) {
    
    pan[i].SetPos(ui.pan[i]);
    //panR.SetPos(ui.panR);

    
    modulationsArr[i].level = 1;
    //modulationsR.level = 1;

    patchArr[i].frequency_modulation_amount = 1.f;
    patchArr[i].timbre_modulation_amount = 1.f;
    patchArr[i].morph_modulation_amount = 1.f;

    //patchR.frequency_modulation_amount = 1.f;
    //patchR.timbre_modulation_amount = 1.f;
    //patchR.morph_modulation_amount = 1.f;

    modulationsArr[i].timbre_patched = true;
    modulationsArr[i].frequency_patched = true;
    modulationsArr[i].morph_patched = true;
    modulationsArr[i].trigger_patched = true;
    modulationsArr[i].level_patched = false;

    //modulationsR.timbre_patched = true;
    //modulationsR.frequency_patched = true;
    //modulationsR.morph_patched = true;
    //modulationsR.trigger_patched = true;
    //modulationsR.level_patched = false;

    if(hw.gate_in[i].Trig())
      {
          arpeggiatorArr[i].Trig();
      }
    //if(hw.gate_in[1].Trig())
    //  {
    //      arpeggiatorR.Trig();
    //  }
    modulationsArr[i].note = arpeggiatorArr[i].GetArpNote(modulationsArr[i].note);
    modulationsArr[i].trigger = 5.f * (hw.gate_in[i].State() ? 1.f : 0.f);
    //modulationsR.note = arpeggiatorR.GetArpNote(modulationsR.note);
    //modulationsR.trigger = 5.f * (hw.gate_in[1].State() ? 1.f : 0.f);

    if(!ui.mute[i]) {
      voiceArr[i].Render(patchArr[i], modulationsArr[i], outputPlaits[i], BLOCK_SIZE);
    }

  } 
    
  
  //if(!ui.muteR) {
  //    voice[1].Render(patch[1], modulations[1], outputPlaits[1], BLOCK_SIZE);
  //}
  
    

    for (size_t i = 0; i < size; i++) 
    {
      for (size_t j = 0; j < NUM_ARPS; j++)
      {
        
      
        arpout[j] = !ui.mute[j] ? (outputPlaits[j][i].out / 32768.f) * ui.level[j] : 0.f;
        arpaux[j] = !ui.mute[j] ? (outputPlaits[j][i].aux / 32768.f) * ui.level[j] : 0.f;
        

        arpmono[j] = arpout[j] + arpaux[j];
      }

      switch (ui.outputSwState)
      {
      case MONO_STEREO:
      case MONO_OFF:
        sig_out[0] = pan[0].Process(arpmono[0],levelNull) + arpout[1];
        sig_out[1] = pan[0].Process(levelNull,arpmono[0]) + arpaux[1];
        break;
      case STEREO_MONO:
      case OFF_MONO:
        sig_out[0] = arpout[0] + pan[1].Process(arpmono[1],levelNull);
        sig_out[1] = arpaux[0] + pan[1].Process(levelNull,arpmono[1]);
        break;
      case MONO_MONO:
        sig_out[0] = pan[0].Process(arpmono[0],levelNull) + pan[1].Process(arpmono[1],levelNull);
        sig_out[1] = pan[0].Process(levelNull,arpmono[0]) + pan[1].Process(levelNull,arpmono[1]);
        break;
      
      default:
        sig_out[0] = arpout[0] + arpout[1];
        sig_out[1] = arpaux[0] + arpaux[1];
        break;
      }
      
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

  stmlib::BufferAllocator allocator1(shared_buffer1, sizeof(shared_buffer1));
  stmlib::BufferAllocator allocator2(shared_buffer2, sizeof(shared_buffer2));

  Patch* patchArr_[NUM_ARPS];
  Modulations* modulationsArr_[NUM_ARPS];
  Voice* voiceArr_[NUM_ARPS];
  Arp* arpeggiatorArr_[NUM_ARPS];
  for(size_t i = 0; i < NUM_ARPS; i++) {
    patchArr_[i] = &patchArr[i];
    modulationsArr_[i] = &modulationsArr[i];
    voiceArr_[i] = &voiceArr[i];
    pan[i].Init();
    arpeggiatorArr_[i] = &arpeggiatorArr[i];
    
    voiceArr[i].Init(i == 0 ? &allocator1 : &allocator2);
    arpeggiatorArr[i].Init();
  }
  

  
  //stmlib::BufferAllocator allocatorL(shared_bufferL, sizeof(shared_bufferL));
  //voiceL.Init(&allocatorL);
  //stmlib::BufferAllocator allocatorR(shared_bufferR, sizeof(shared_bufferR));
  //voiceR.Init(&allocatorR);

  settings.Init(&hw);

  //settings.RestoreState();
  

  
  
  
  //arpeggiatorR.Init();

  ui.Init(patchArr_, 
          modulationsArr_, 
          voiceArr_, 
          arpeggiatorArr_, 
          &settings, 
          &hw);

  

  

  hw.StartAdc();
	hw.StartAudio(AudioCallback);
  
}

int main(void) {
  Init();

  uint32_t last_save_time = System::GetNow(); 

  while (1) {
        hw.SetGreenLeds(hw.GREEN_LED_1,hw.GateIn1() ? 0 : 1.f);
        hw.UpdateLeds();
        
    
        if (System::GetNow() - last_save_time > 100 && ui.readyToSaveState)
        {
          ui.SaveState();
          last_save_time = System::GetNow();
          ui.readyToSaveState = false;
        }
        if (ui.readyToRestore) {
            settings.RestoreState();
            settings.RestoreCal();
            ui.readyToRestore = false;
        }
        if (settings.ReadyToSaveCal()) {
            ui.SaveCal();
        }
  }
  
}
