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
const int kNumEngines = 6;

enum UiMode {
  UI_MODE_NORMAL,
  UI_MODE_SLOT_CHORD,
  UI_MODE_CONFIG,
  UI_MODE_HIDDEN,
  UI_MODE_CALIBRATION_C1_L,
  UI_MODE_CALIBRATION_C3_L,
  UI_MODE_CALIBRATION_C1_R,
  UI_MODE_CALIBRATION_C3_R,
  UI_MODE_CALIBRATION_FINISH,
  UI_MODE_ERROR,
  UI_MODE_TUNER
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
  void SaveState();
  void SaveCal();

  void StartCalibration();
  void CalibrateC1_L();
  void CalibrateC3_L();
  void CalibrateC1_R();
  void CalibrateC3_R();

  void TunerFreqs(float freqL, float freqR) {
    freqL_ = freqL;
    freqR_ = freqR;
  };
  

  bool readyToSaveState = false;
  bool readyToRestore = false;

  float lfovalue;
  float plaits_cv_scale[CV_CTRL_LAST] = {0,60.0,1,1.6,1.6,1.03};

  float levelL,levelR;
  float panL,panR;

  bool muteL,muteR;
  int outputSwState;
  bool tunerMode = false;
  
 private:
  void UpdateLEDs();
  void UpdateLEDsLeft();
  void UpdateLEDsRight();
  void ReadSwitches();
  void ReadSwitchesLeft();
  void ReadSwitchesRight();
  void ReadS3();
  void ProcessPotsHiddenParameters();
  void LoadState();
  void LoadCal();
   
  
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
  
  float freqL_;
  float freqR_;


  int pwm_counter_[2];
  int press_time_[kNumSWs];
  bool ignore_release_[kNumSWs];

  int mode_slotchord_count_[2] = {0,0};
  
  int active_engine_[2];
  int engineCounter_[2];

    /** @brief called during a customized calibration UI to record the 1V value */
    inline void CalibrateV1_L(float v1) { warp_v1_L_ = v1; }

    /** @brief called during a customized calibration UI to record the 3V value 
     *         and set that calibraiton has completed and can be saved. 
     */
    inline void CalibrateV3_L(float v3)
    {
        warp_v3_L_ = v3;
        voct_cal_L.Record(warp_v1_L_, warp_v3_L_);
        //settings_->cal_save_flag_ = true;
    }

    /** @brief called during a customized calibration UI to record the 1V value */
    inline void CalibrateV1_R(float v1) { warp_v1_R_ = v1; }

    /** @brief called during a customized calibration UI to record the 3V value 
     *         and set that calibraiton has completed and can be saved. 
     */
    inline void CalibrateV3_R(float v3)
    {
        warp_v3_R_ = v3;
        voct_cal_R.Record(warp_v1_R_, warp_v3_R_);
        settings_->cal_save_flag_ = true;
    }

    /** @brief Sets the calibration data for 1V/Octave over Warp CV 
     *  typically set after reading stored data from external memory.
     */
    inline void SetWarpCalDataL(float scale, float offset)
    {
        voct_cal_L.SetData(scale, offset);
    }

    /** @brief Gets the current calibration data for 1V/Octave over Warp CV 
     *  typically used to prepare data for storing after successful calibration
     */
    inline void GetWarpCalDataL(float &scale, float &offset)
    {
        voct_cal_L.GetData(scale, offset);
    }

    /** @brief Sets the calibration data for 1V/Octave over Warp CV 
     *  typically set after reading stored data from external memory.
     */
    inline void SetWarpCalDataR(float scale, float offset)
    {
        voct_cal_R.SetData(scale, offset);
    }

    /** @brief Gets the current calibration data for 1V/Octave over Warp CV 
     *  typically used to prepare data for storing after successful calibration
     */
    inline void GetWarpCalDataR(float &scale, float &offset)
    {
        voct_cal_R.GetData(scale, offset);
    }

    /** @brief Sets the cv offset from an externally array of data */
    inline void SetCvOffsetData(float *data)
    {
        for(int i = 0; i < hw_->CV_LAST; i++)
        {
            cv_offsets_[i] = data[i];
        }
    }

    /** @brief Fills an array with the offset data currently being used */
    inline void GetCvOffsetData(float *data)
    {
        for(int i = 0; i < hw_->CV_LAST; i++)
        {
            data[i] = cv_offsets_[i];
        }
    }

    /** @brief Return a MIDI note number value from -60 to 60 corresponding to 
     *      the -5V to 5V input range of the Warp CV input.
     */
    inline float GetWarpVoctL()
    {
        return voct_cal_L.ProcessInput(hw_->cv[hw_->CV_0].Value());
    }
    /** @brief Return a MIDI note number value from -60 to 60 corresponding to 
     *      the -5V to 5V input range of the Warp CV input.
     */
    inline float GetWarpVoctR()
    {
        return voct_cal_R.ProcessInput(hw_->cv[hw_->CV_4].Value());
    }

    


  
  /** Cal data */
  float                  warp_v1_L_, warp_v3_L_;
  float                  warp_v1_R_, warp_v3_R_;
  daisy::VoctCalibration voct_cal_L,voct_cal_R;
  float                  cv_offsets_[DaisyWhite::CV_LAST];
  float                   scaleL, scaleR;
  float                   offsetL, offsetR;

    
  
};

}  // namespace plaits

#endif  // PLAITS_UI_H_
