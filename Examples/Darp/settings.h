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
// Settings storage.

#ifndef PLAITS_SETTINGS_H_
#define PLAITS_SETTINGS_H_

#include "stmlib/stmlib.h"
#include "daisy_white.h"

namespace plaits {

using namespace daisy;
using namespace white;

#define FLASH_BLOCK 4096
#define NUM_ARPS 2

enum PlaitsPatched {
  TIMBRE_PATCHED,
  FM_PATCHED,
  MORPH_PATCHED,
  TRIG_PATCHED,
  LEVEL_PATCHED,
  PATCHED_LAST
};

struct State {

  State() : 
  arpscale{0,0},
  slotChord{{0,0,0,0},{0,0,0,0}}, 
  repeats{0,0},
  direction{0,0},
  engine{0,0},
  pan{0.5,0.5},
  octave{255,255},
  fine_tune{128,128},
  cv_ctrl{2,2}  {}

  
  int arpscale[NUM_ARPS];
  int slotChord[NUM_ARPS][4];
  int repeats[NUM_ARPS];
  int direction[NUM_ARPS];
  int engine[NUM_ARPS];
  float pan[NUM_ARPS];
  uint8_t octave[NUM_ARPS];
  uint8_t fine_tune[NUM_ARPS];
  uint8_t cv_ctrl[NUM_ARPS];

  


  /**@brief checks sameness */
    bool operator==(const State &rhs)
    {
        for(int i = 0; i < NUM_ARPS; i++)
        {
            if(arpscale[i] != rhs.arpscale[i])
            {
                return false;
            } else if(repeats[i] != rhs.repeats[i])
            {
                return false;
            } else if(direction[i] != rhs.direction[i])
            {
                return false;
            } else if(engine[i] != rhs.engine[i])
            {
                return false;
            } else if(pan[i] != rhs.pan[i])
            {
                return false;
            } else if(octave[i] != rhs.octave[i])
            {
                return false;
            } else if(fine_tune[i] != rhs.fine_tune[i])
            {
                return false;
            } else if(cv_ctrl[i] != rhs.cv_ctrl[i])
            {
                return false;
            }else
            {
                for(int j = 0; j < 4; j++)
                {
                    if(slotChord[i][j] != rhs.slotChord[i][j])
                        return false;
                }
            }
        }
        return true;
    }

    /** @brief Not equal operator */
    bool operator!=(const State &rhs) { return !operator==(rhs); }
};

/** @brief Calibration data container for Margolis 
*/
struct CalibrationData
{
    CalibrationData() : warp_scale_L(60.f), warp_offset_L(0.f),warp_scale_R(60.f), warp_offset_R(0.f), cv_offset{0.f} {}
    float warp_scale_L, warp_offset_L, warp_scale_R, warp_offset_R;
    float cv_offset[DaisyWhite::CV_LAST];
    
    

    /** @brief checks sameness */
    bool operator==(const CalibrationData &rhs)
    {
        if(warp_scale_L != rhs.warp_scale_L)
        {
            return false;
        }
        else if(warp_offset_L != rhs.warp_offset_L)
        {
            return false;
        }
        else if(warp_scale_R != rhs.warp_scale_R)
        {
            return false;
        }
        else if(warp_offset_R != rhs.warp_offset_R)
        {
            return false;
        }
        else
        {
            for(int i = 0; i < DaisyWhite::CV_LAST; i++)
            {
                if(cv_offset[i] != rhs.cv_offset[i])
                    return false;
            }
        }
        
        return true;
    }

    /** @brief Not equal operator */
    bool operator!=(const CalibrationData &rhs) { return !operator==(rhs); }
};

class Settings {
 public:
  Settings() { }
  ~Settings() { }
  
  void Init(DaisyWhite* hw);

  void SaveState();
  void LoadState();
  void RestoreState();
  void LoadCalibrationData();
  void SaveCalibrationData();
  void RestoreCal();

    bool cal_save_flag_ = false; 

    /** @brief Sets the cv offset from an externally array of data */
  inline void SetStateData(State statedata);

  /** @brief Sets the cv offset from an externally array of data */
  inline void GetStateData(State &statedata);

  /** @brief Sets the cv offset from an externally array of data */
  inline void SetWarpCalData(CalibrationData caldata);

  /** @brief Sets the cv offset from an externally array of data */
  inline void GetWarpCalData(CalibrationData &caldata);

  /** @brief Checks to see if calibration has been completed and needs to be saved */
    inline bool ReadyToSaveCal() const { return cal_save_flag_; }

    /** @brief signal the cal-save flag to clear once calibration data has been written to ext. flash memory */
    inline void ClearSaveCalFlag() { cal_save_flag_ = false; }


  inline const State& state() const {
    return state_;
  }

  inline State* mutable_state() {
    return &state_;
  }
  
  inline const CalibrationData& cal() const {
    return cal_;
  }

  inline CalibrationData* mutable_cal() {
    return &cal_;
  }

 private:
  State state_;
  CalibrationData cal_;
  DaisyWhite* hw_ = nullptr;
  

};

}  // namespace plaits

#endif  // PLAITS_SETTINGS_H_
