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
daisysp::Oscillator tunerL,tunerR;

char shared_bufferL[16384] = {};
char shared_bufferR[16384] = {};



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
plaits::Voice::Frame outputPlaitsL[BLOCK_SIZE];
plaits::Voice::Frame outputPlaitsR[BLOCK_SIZE];

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size) {

  float arpLout, arpLaux, arpLmono;
  float arpRout, arpRaux, arpRmono;
  float outL, outR;
  float levelNull = 0.f;

  hw.ProcessAnalogControls();
  ui.Poll();

  if(!ui.tunerMode) 
  {

    panL.SetPos(ui.panL);
    panR.SetPos(ui.panR);

    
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
    
    if(!ui.muteL) {
        voiceL.Render(patchL, modulationsL, outputPlaitsL, BLOCK_SIZE);
    }
    if(!ui.muteR) {
        voiceR.Render(patchR, modulationsR, outputPlaitsR, BLOCK_SIZE);
    }

    

    for (size_t i = 0; i < size; i++) {
      arpLout = !ui.muteL ? (outputPlaitsL[i].out / 32768.f) * ui.levelL : 0.f;
      arpLaux = !ui.muteL ? (outputPlaitsL[i].aux / 32768.f) * ui.levelL : 0.f;
      arpRout = !ui.muteR ? (outputPlaitsR[i].out / 32768.f) * ui.levelR : 0.f;
      arpRaux = !ui.muteR ? (outputPlaitsR[i].aux / 32768.f) * ui.levelR : 0.f;

      arpLmono = arpLout + arpLaux;
      arpRmono = arpRout + arpRaux;

      switch (ui.outputSwState)
      {
      case MONO_STEREO:
      case MONO_OFF:
        outL = panL.Process(arpLmono,levelNull) + arpRout;
        outR = panL.Process(levelNull,arpLmono) + arpRaux;
        break;
      case STEREO_MONO:
      case OFF_MONO:
      outL = arpLout + panR.Process(arpRmono,levelNull);
      outR = arpLaux + panR.Process(levelNull,arpRmono);
        break;
      case MONO_MONO:
      outL = panL.Process(arpLmono,levelNull) + panR.Process(arpRmono,levelNull);
      outR = panL.Process(levelNull,arpLmono) + panR.Process(levelNull,arpRmono);
        break;
      
      default:
      outL = arpLout + arpRout;
      outR = arpLaux + arpRaux;
        break;
      }
      
      OUT_L[i] = outL;
      OUT_R[i] = outR;
    }
  } else {
    float tuneLFreq = fmap(hw.knob[hw.KNOB_0].Value(),220.f,880.f);
    tunerL.SetFreq(tuneLFreq);
    float tuneRFreq = fmap(hw.knob[hw.KNOB_3].Value(),220.f,880.f);
    tunerR.SetFreq(tuneRFreq);
    ui.TunerFreqs(tuneLFreq,tuneRFreq);

    for (size_t i = 0; i < size; i++) 
    {
        outL = tunerL.Process();
        outR = tunerR.Process();

        // left out
        OUT_L[i] = outL;

        // right out
        OUT_R[i] = outR;
    }
  }

}



void Init() {


  hw.Init(false);
	hw.SetAudioBlockSize(BLOCK_SIZE); 
	hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

  hw.ClearLeds();
  hw.UpdateLeds();

  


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

  tunerL.Init(hw.AudioSampleRate());
  // Set parameters for oscillator
  tunerL.SetWaveform(tunerL.WAVE_SIN);
  tunerL.SetFreq(220);
  tunerL.SetAmp(0.4);

  tunerR.Init(hw.AudioSampleRate());
  // Set parameters for oscillator
  tunerR.SetWaveform(tunerR.WAVE_SIN);
  tunerR.SetFreq(220);
  tunerR.SetAmp(0.4);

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
