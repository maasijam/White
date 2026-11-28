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
#include "stmlib/dsp/hysteresis_quantizer.h"

#include "daisy_white.h"
#include "dsp/voice.h"
#include "pot_controller.h"
#include "arp.h"
#include "settings.h"

#define NUM_ARPS 2

namespace plaits {

using namespace daisy;
using namespace arp;
using namespace white;

const int kNumNormalizedChannels = 3;
const int kProbeSequenceDuration = 32;
const int kNumLEDs = 4;
const int kNumSWs = 8;
const int kNumEngines = 3;

enum UiMode {
  UI_MODE_NORMAL,
  UI_MODE_SLOT_CHORD,
  UI_MODE_CONFIG,
  UI_MODE_HIDDEN,
  UI_MODE_DISPLAY_OCTAVE,
  UI_MODE_CALIBRATION_C1_L,
  UI_MODE_CALIBRATION_C3_L,
  UI_MODE_CALIBRATION_C1_R,
  UI_MODE_CALIBRATION_C3_R,
  UI_MODE_CALIBRATION_FINISH,
  UI_MODE_ERROR,
  UI_MODE_TUNER,
  UI_MODE_RANDOM,
  UI_MODE_OFF_L,
  UI_MODE_OFF_R
};

enum CvCtrlState {
  FM,
  HARM,
  MORPH,
  ENGINE,
  LEVEL,
  CV_CTRL_LAST,
};




class Ui {
 public:
  Ui() { }
  ~Ui() { }
  
  void Init(Patch** patch, 
            Modulations** modulations, 
            Voice** voice, 
            Arp** arp, 
            Settings* settings, 
            DaisyWhite* hw);
  
  void Poll();
  
  void set_active_engine(int active_engine, int idx) {
    active_engine_[idx] = active_engine;
  }
  
  
  void SaveCalibrationData();
  void SaveState();
  void SaveCal();

  void StartCalibration();
  void CalibrateC1_L();
  void CalibrateC3_L();
  void CalibrateC1_R();
  void CalibrateC3_R();

  
  

  bool readyToSaveState = false;
  bool readyToRestore = false;

  float lfovalue;
  float plaits_cv_scale[NUM_ARPS][2] = {{1,1.6},{1,1.6}}; // Decay, Timbre
  float plaits_cvx_scale[NUM_ARPS][5] = {{60.0,1,1.6,1.03,0.6},{60.0,1,1.6,1.03,0.6}}; // FM, Harm, Morph, Engine

  float level[NUM_ARPS];
  float pan[NUM_ARPS];

  bool mute[NUM_ARPS];
  int outputSwState;

  
 private:
  void UpdateLEDs();
  void ReadAllSwitches();
  void ReadSwitches();
  void ReadS3();
  void ProcessPotsHiddenParameters();
  void LoadState();
  void LoadCal();
  void RandomState();
   
  
  void DetectNormalization();
  
  

  void RealignPots() {
    pots_[DaisyWhite::KNOB_9].Realign();
    pots_[DaisyWhite::KNOB_10].Realign();
    pots_[DaisyWhite::KNOB_0].Realign();
    pots_[DaisyWhite::KNOB_3].Realign();
    pots_[DaisyWhite::KNOB_4].Realign();
    pots_[DaisyWhite::KNOB_7].Realign();
  }

  //void LoadStateData();

  //void SetLedsState(int idx);
  void SetLedsOctRange(int idx);
  void SetChordColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetConfigColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetEngineColor(int idx, DaisyWhite::LeddriverLeds rgb_idx);
  void SetPanLeds(float pan);

  void PotsInit(int engine1, int engine2);
  //bool PotsCalCheck();
    
  UiMode mode_[NUM_ARPS];

  CvCtrlState cv_ctrl_[NUM_ARPS];
  bool lock_mode_[NUM_ARPS];
  float transposition_[NUM_ARPS];
  float fine_tune_[NUM_ARPS];
  int semitone_[NUM_ARPS]; 
  
  int ui_task_;
  uint8_t cblind_;
  float octave_[NUM_ARPS];

  DaisyWhite* hw_;
  Patch* patch_[NUM_ARPS];
  Modulations* modulations_[NUM_ARPS];
  Voice* voice_[NUM_ARPS];
  PotController pots_[DaisyWhite::KNOB_LAST];
  float pitch_lp_[NUM_ARPS];
  float pitch_lp_calibration_[NUM_ARPS];
  
  Settings* settings_;
  Arp* arp_[NUM_ARPS];
  
  float freq_[NUM_ARPS];


  int pwm_counter_[NUM_ARPS];
  int press_time_[kNumSWs];
  bool ignore_release_[kNumSWs];

  int mode_slotchord_count_[NUM_ARPS] = {0,0};
  
  int active_engine_[NUM_ARPS];
  int engineCounter_[NUM_ARPS];

  stmlib::HysteresisQuantizer2 octave_quantizer_;

    /** @brief called during a customized calibration UI to record the 1V value */
    inline void CalibrateV1_L(float v1) { warp_v1_L_ = v1; }

    /** @brief called during a customized calibration UI to record the 3V value 
     *         and set that calibraiton has completed and can be saved. 
     */
    inline void CalibrateV3_L(float v3)
    {
        warp_v3_L_ = v3;
        voct_cal_L.Record(warp_v1_L_, warp_v3_L_);
        settings_->cal_save_flag_ = true;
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
