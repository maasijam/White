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

Patch* patchArr_[NUM_ARPS];
Modulations* modulationsArr_[NUM_ARPS];
Voice* voiceArr_[NUM_ARPS];
Arp* arpeggiatorArr_[NUM_ARPS];
Settings settings;
Ui ui;

float plaits_cv_scale[NUM_ARPS][2] = {{1,1.6},{1,1.6}}; // Decay, Timbre
float plaits_cvx_scale[NUM_ARPS][4] = {{60.0,1,1.6,1.03},{60.0,1,1.6,1.03}}; // FM, Harm, Morph, Engine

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

  float arpLout, arpLaux, arpLmono;
  float arpRout, arpRaux, arpRmono;
  float outL, outR;
  

  hw.ProcessAnalogControls();
  ui.Poll();
  
  for(size_t i = 0; i < NUM_ARPS; i++) {
    
    modulationsArr_[i]->timbre = (i == 0 ? hw.cv[hw.CV_2].Value() * plaits_cv_scale[i][1] : hw.cv[hw.CV_6].Value() * plaits_cv_scale[i][1]);
    modulationsArr_[i]->decay = (i == 0 ? hw.cv[hw.CV_1].Value() * plaits_cv_scale[i][0] : hw.cv[hw.CV_5].Value() * plaits_cv_scale[i][0]);

    //modulationsArr_[i]->engine = (i == 0 ? hw.cv[hw.CV_3].Value() * plaits_cvx_scale[i][3] : hw.cv[hw.CV_7].Value() * plaits_cvx_scale[i][3]);
    //modulationsArr_[i]->harmonics = (i == 0 ? hw.cv[hw.CV_3].Value() * plaits_cvx_scale[i][1] : hw.cv[hw.CV_7].Value() * plaits_cvx_scale[i][1]);
    modulationsArr_[i]->morph = (i == 0 ? hw.cv[hw.CV_3].Value() * plaits_cvx_scale[i][2] : hw.cv[hw.CV_7].Value() * plaits_cvx_scale[i][2]);
    //modulationsArr_[i]->frequency = (i == 0 ? hw.cv[hw.CV_3].Value() * plaits_cvx_scale[i][0] : hw.cv[hw.CV_7].Value() * plaits_cvx_scale[i][0]);
    
    modulationsArr_[i]->level = 1;

    patchArr_[i]->frequency_modulation_amount = 1.f;
    patchArr_[i]->timbre_modulation_amount = 1.f;
    patchArr_[i]->morph_modulation_amount = 1.f;

    modulationsArr_[i]->timbre_patched = true;
    modulationsArr_[i]->frequency_patched = true;
    modulationsArr_[i]->morph_patched = true;
    modulationsArr_[i]->trigger_patched = true;
    modulationsArr_[i]->level_patched = false;


    if(hw.gate_in[i].Trig())
      {
          arpeggiatorArr_[i]->Trig();
      }

    modulationsArr_[i]->note = arpeggiatorArr_[i]->GetArpNote(modulationsArr_[i]->note);
    modulationsArr_[i]->trigger = 5.f * (hw.gate_in[i].State() ? 1.f : 0.f);


    if(!ui.mute[i]) {
      voiceArr_[i]->Render(*patchArr_[i], *modulationsArr_[i], outputPlaits[i], BLOCK_SIZE);
    }

  } 
    

    for (size_t i = 0; i < size; i++) 
    {
      
      arpLout = !ui.mute[0] ? (outputPlaits[0][i].out / 32768.f) * ui.level[0] : 0.f;
      arpLaux = !ui.mute[0] ? (outputPlaits[0][i].aux / 32768.f) * ui.level[0] : 0.f;
      arpRout = !ui.mute[1] ? (outputPlaits[1][i].out / 32768.f) * ui.level[1] : 0.f;
      arpRaux = !ui.mute[1] ? (outputPlaits[1][i].aux / 32768.f) * ui.level[1] : 0.f;

      arpLmono = arpLout + arpLaux;
      arpRmono = arpRout + arpRaux;

      switch (ui.outputSwState)
      {
      case MONO_STEREO:
      case MONO_OFF:
        outL = (arpLmono * (1.f - ui.pan[0])) + arpRout;
        outR = (arpLmono * ui.pan[0]) + arpRaux;
        break;
      case STEREO_MONO:
      case OFF_MONO:
      outL = arpLout + (arpRmono * (1.f - ui.pan[1]));
      outR = arpLaux + (arpRmono * ui.pan[1]);
        break;
      case MONO_MONO:
      outL = (arpLmono * (1.f - ui.pan[0])) + (arpRmono * (1.f - ui.pan[1]));
      outR = (arpLmono * ui.pan[0]) + (arpRmono * ui.pan[1]);
        break;
      
      default:
      outL = arpLout + arpRout;
      outR = arpLaux + arpRaux;
        break;
      }
      
      OUT_L[i] = outL;
      OUT_R[i] = outR;
    }
    ui.set_active_engine(voiceArr_[0]->active_engine(),0);
    ui.set_active_engine(voiceArr_[1]->active_engine(),1);
  

}



void Init() {


  hw.Init(false);
	hw.SetAudioBlockSize(BLOCK_SIZE); 
	hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

  hw.ClearLeds();
  hw.UpdateLeds();

  stmlib::BufferAllocator allocator1(shared_buffer1, sizeof(shared_buffer1));
  stmlib::BufferAllocator allocator2(shared_buffer2, sizeof(shared_buffer2));

  for(size_t i = 0; i < NUM_ARPS; i++) {
    patchArr_[i] = new Patch();
    modulationsArr_[i] = new Modulations();
    voiceArr_[i] = new Voice();
    arpeggiatorArr_[i] = new Arp();
    
    voiceArr_[i]->Init(i == 0 ? &allocator1 : &allocator2);
    arpeggiatorArr_[i]->Init();
    
  }
  
  settings.Init(&hw);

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
