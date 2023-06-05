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
//
// -----------------------------------------------------------------------------
//
// UI and CV processing ("controller" and "view")

#ifndef PLAITS_UI_H_
#define PLAITS_UI_H_

#include "stmlib/stmlib.h"


#include "daisy_white.h"
#include "dsp/voice.h"
#include "pot_controller.h"
#include "arp.h"
#include "settings.h"

namespace plaits {

using namespace daisy;
using namespace arp;
using namespace white;

const int kNumNormalizedChannels = 3;
const int kProbeSequenceDuration = 32;
const int kNumLEDs = 4;
const int kNumSWs = 8;
const int kNumEngines = 7;

enum UiMode {
  UI_MODE_NORMAL,
  UI_MODE_SLOT_CHORD,
  UI_MODE_CONFIG,
  UI_MODE_HIDDEN,
  UI_MODE_CALIBRATION_C1,
  UI_MODE_CALIBRATION_C3,
  UI_MODE_ERROR,
};

enum CvCtrlState {
  VOCT,
  FM,
  HARM,
  TIMBRE,
  MORPH,
  MODEL,
  CV_CTRL_LAST,
};




class Ui {
 public:
  Ui() { }
  ~Ui() { }
  
  void Init(Patch* patchL,
            Patch* patchR, 
            Modulations* modulationsL,
            Modulations* modulationsR, 
            Voice* voiceL,
            Voice* voiceR, 
            Arp* arpL,
            Arp* arpR, 
            Settings* settings, 
            DaisyWhite* hw);
  
  void Poll();
  
  
  void SaveCalibrationData();
  //void SaveStateData();
  void SaveState();

  void StartCalibration();
  void CalibrateC1();
  void CalibrateC3();

  

  bool readyToSaveState = false;
  bool readyToRestore = false;

  float lfovalue;
  float plaits_cv_scale[CV_CTRL_LAST] = {0,60.0,1,1.6,1.6,1.03};

  float levelL,levelR;
  float panL,panR;
  
 private:
  void UpdateLEDs();
  void UpdateLEDsLeft();
  void UpdateLEDsRight();
  void ReadSwitches();
  void ReadSwitchesLeft();
  void ReadSwitchesRight();
  void ProcessPotsHiddenParameters();
  void LoadState();
  
  
  void DetectNormalization();
  
  

  void RealignPots() {
    pots_[DaisyWhite::KNOB_9].Realign();
    pots_[DaisyWhite::KNOB_10].Realign();
  }

  //void LoadStateData();

  //void SetLedsState(int idx);
  void SetLedsOctRange(int idx);
  void SetChordColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetConfigColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetEngineColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetPanLeds(float pan);

  void PotsInit(int engineL, int engineR);
  //bool PotsCalCheck();
    
  UiMode mode_[2];
  bool lock_mode_[2];
  float transpositionL_;
  float transpositionR_;
  
  int ui_task_;
  float cv_ctrl_;
  uint8_t cblind_;
  float octaveL_;
  float octaveR_;

  DaisyWhite* hw_;
  Patch* patchL_;
  Patch* patchR_;
  Modulations* modulationsL_;
  Modulations* modulationsR_;
  Voice* voiceL_;
  Voice* voiceR_;
  PotController pots_[DaisyWhite::KNOB_LAST];
  float pitch_lp_[2];
  float pitch_lp_calibration_[2];
  
  Settings* settings_;
  Arp* arpL_;
  Arp* arpR_;
  


  int pwm_counter_[2];
  int press_time_[kNumSWs];
  bool ignore_release_[kNumSWs];

  int mode_slotchord_count_[2] = {0,0};
  
  int active_engine_[2];
  int engineCounter_[2];

  
  float cv_c1_[2];  // For calibration
  
};

}  // namespace plaits

#endif  // PLAITS_UI_H_
