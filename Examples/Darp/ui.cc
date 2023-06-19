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

#include "ui.h"

#include <algorithm>

#include "stmlib/dsp/dsp.h"
#include "stmlib/system/system_clock.h"

namespace plaits {
  
using namespace std;
using namespace stmlib;
using namespace white;

static const int32_t kLongPressTime = 1500;
static const int32_t kLongCalPressTime = 3000;

//#define ENABLE_LFO_MODE

void Ui::Init(Patch* patchL,
              Patch* patchR, 
              Modulations* modulationsL,
              Modulations* modulationsR, 
              Voice* voiceL,
              Voice* voiceR, 
              Arp* arpL,
              Arp* arpR, 
              Settings* settings, 
              DaisyWhite* hw) {
  hw_ = hw;
  patchL_ = patchL;
  modulationsL_ = modulationsL;
  voiceL_ = voiceL;
  arpL_ = arpL;

  patchR_ = patchR;
  modulationsR_ = modulationsR;
  voiceR_ = voiceR;
  arpR_ = arpR;

  settings_ = settings;

  ui_task_ = 0;
  
  mode_[0] = UI_MODE_NORMAL;
  mode_[1] = UI_MODE_NORMAL;
  lock_mode_[0] = false;
  lock_mode_[1] = false;
  engineCounter_[0] = 0;
  engineCounter_[1] = 0;
     
  cv_ctrl_ = VOCT;
  
  LoadState();
  LoadCal();

  PotsInit(engineCounter_[0],engineCounter_[1]);  
  
  
  pwm_counter_[0] = 0;
  pwm_counter_[1] = 0;
  fill(&press_time_[0], &press_time_[kNumSWs], 0);
  fill(&ignore_release_[0], &ignore_release_[kNumSWs], false);
  
  active_engine_[0] = 0;
  active_engine_[1] = 0;

  pitch_lp_[0] = 0.0f;
  pitch_lp_calibration_[0] = 0.0f;

  pitch_lp_[1] = 0.0f;
  pitch_lp_calibration_[1] = 0.0f;
  cblind_ = 0;
  octaveL_ = 1.0f;
  octaveR_ = 1.0f;

  muteL = muteR = false;
  tunerMode = false;
  
}

void Ui::LoadState() {
  const State& state = settings_->state();
  arpL_->arpsettings.scaleIdx = state.scaleL;
  arpL_->arpsettings.chordRepeats = state.repeatsL;
  arpL_->arpsettings.chordDirection = state.directionL;
  engineCounter_[0] = state.engineL;
  panL = state.panL;

  arpR_->arpsettings.scaleIdx = state.scaleR;
  arpR_->arpsettings.chordRepeats = state.repeatsR;
  arpR_->arpsettings.chordDirection = state.directionR;
  engineCounter_[1] = state.engineR;
  panR = state.panR;

  for(int i = 0; i < arpSlots; i++)
  {
    arpL_->arpsettings.slotChordIdx[i] = state.slotChordL[i];
    arpR_->arpsettings.slotChordIdx[i] = state.slotChordR[i];
  }
         
}


void Ui::SaveState() {
  State* state = settings_->mutable_state();
  state->scaleL = arpL_->arpsettings.scaleIdx;
  state->directionL = arpL_->arpsettings.chordDirection;
  state->repeatsL = arpL_->arpsettings.chordRepeats;
  state->engineL = engineCounter_[0];
  state->panL = panL;

  state->scaleR = arpR_->arpsettings.scaleIdx;
  state->directionR = arpR_->arpsettings.chordDirection;
  state->repeatsR = arpR_->arpsettings.chordRepeats;
  state->engineR = engineCounter_[1];
  state->panR = panR;

  for(int i = 0; i < arpSlots; i++)
  {
    state->slotChordL[i] = arpL_->arpsettings.slotChordIdx[i];
    state->slotChordR[i] = arpR_->arpsettings.slotChordIdx[i];
  }
  
  settings_->SaveState();
}

void Ui::LoadCal() {
  const CalibrationData& cal = settings_->cal();
  scaleL = cal.warp_scale_L;
  scaleR = cal.warp_scale_R;
  offsetL = cal.warp_offset_L;
  offsetR = cal.warp_offset_R;
  
  SetWarpCalDataL(scaleL, offsetL);
  SetWarpCalDataR(scaleR, offsetR);
         
}

void Ui::SaveCal() {
  CalibrationData* cal = settings_->mutable_cal();
  cal->warp_scale_L = scaleL;
  cal->warp_offset_L = offsetL;
  cal->warp_scale_R = scaleR;
  cal->warp_offset_R = offsetR;
  
  
  settings_->SaveCalibrationData();
}

void Ui::UpdateLEDsLeft() {
  ++pwm_counter_[0];
  
  int pwm_counter = pwm_counter_[0] & 15;
  int triangle = (pwm_counter_[0] >> 4) & 31;
  triangle = triangle < 16 ? triangle : 31 - triangle;

  switch (mode_[0]) {
    case UI_MODE_NORMAL:
      {
        if(!lock_mode_[0]) {
          switch (arpL_->arpsettings.chord_slot_idx)
          {
          case 0:
              hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f);
              break;
            case 1:
              hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f);
              break;
            case 2:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f);
              break;
            case 3:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f);
              break;
            
            default:
              
              break;
          }

          SetChordColor(arpL_->arpsettings.slotChordIdx[arpL_->arpsettings.chord_slot_idx],DaisyWhite::RGB_LED_1);
          SetEngineColor(engineCounter_[0],DaisyWhite::RGB_LED_2); 
          hw_->SetGreenLeds(hw_->GREEN_LED_1,hw_->GateIn1() ? 0 : 1.f);
        }

      }
      break;
    
    case UI_MODE_SLOT_CHORD:
      {
          if(!lock_mode_[0]) {
          
            int chord1 = arpL_->arpsettings.slotChordIdx[0];
            SetChordColor(chord1,DaisyWhite::RGB_LED_1);
            int chord2 = arpL_->arpsettings.slotChordIdx[1];
            SetChordColor(chord2,DaisyWhite::RGB_LED_2);
            int chord3 = arpL_->arpsettings.slotChordIdx[2];
            SetChordColor(chord3,DaisyWhite::RGB_LED_3);
            int chord4 = arpL_->arpsettings.slotChordIdx[3];
            SetChordColor(chord4,DaisyWhite::RGB_LED_4);

            switch (mode_slotchord_count_[0])
            {
            case 0:
                hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f);
                break;
              case 1:
                hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f);
                break;
              case 2:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f);
                break;
              case 3:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f);
                break;
              
              default:
                
                break;
            }
          }
          
        
      }
      break;

      case UI_MODE_CONFIG:
      {
        if(!lock_mode_[0]) {
        
          SetConfigColor(arpL_->arpsettings.scaleIdx, DaisyWhite::RGB_LED_1);
          SetConfigColor(arpL_->arpsettings.chordDirection, DaisyWhite::RGB_LED_2);
          SetConfigColor(arpL_->arpsettings.chordRepeats, DaisyWhite::RGB_LED_3);

          switch (mode_slotchord_count_[0])
            {
            case 0:
                hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f);
                break;
              case 1:
                hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f);
                break;
              case 2:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f);
                break;
              case 3:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f);
                break;
              
              default:
                
                break;
            }
        
        }
        
      }
      break;

      case UI_MODE_HIDDEN:
      {
        if(!lock_mode_[0]) {
          SetPanLeds(panL);
        }
      }
      break;
      
    case UI_MODE_CALIBRATION_C1_L:
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::ORANGE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::ORANGE);
      }
      break;

    case UI_MODE_CALIBRATION_C3_L:
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::TURQ);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::TURQ);
      }
      break;
    case UI_MODE_CALIBRATION_C1_R:
      hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
      hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::ORANGE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::ORANGE);
      }
      break;

    case UI_MODE_CALIBRATION_C3_R:
      hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
      hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::TURQ);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::TURQ);
      }
      break;

    case UI_MODE_CALIBRATION_FINISH:
     
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::GREEN);

      break;

      case UI_MODE_TUNER:
     
       

      break;

    
    case UI_MODE_ERROR:
      if (pwm_counter < triangle) {
        for (int i = 0; i < kNumLEDs; ++i) {
          hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(i),DaisyWhite::RED);
        }
      }
      break;
  }
  //hw_->UpdateLeds();
}

void Ui::UpdateLEDsRight() {
  //hw_->ClearLeds();
  ++pwm_counter_[1];
  
  int pwm_counter = pwm_counter_[1] & 15;
  int triangle = (pwm_counter_[1] >> 4) & 31;
  triangle = triangle < 16 ? triangle : 31 - triangle;

  switch (mode_[1]) {
    case UI_MODE_NORMAL:
      {
        if(!lock_mode_[1]) {
          switch (arpR_->arpsettings.chord_slot_idx)
          {
          case 0:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
              break;
            case 1:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
              break;
            case 2:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
              break;
            case 3:
              hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
              break;
            
            default:
              
              break;
          }

          SetChordColor(arpR_->arpsettings.slotChordIdx[arpR_->arpsettings.chord_slot_idx],DaisyWhite::RGB_LED_4);
          SetEngineColor(engineCounter_[1],DaisyWhite::RGB_LED_3); 
          hw_->SetGreenLeds(hw_->GREEN_LED_2,hw_->GateIn2() ? 0 : 1.f); 
        }
      }
      break;
    
    case UI_MODE_SLOT_CHORD:
      {
          if(!lock_mode_[1]) {
          
            int chord1 = arpR_->arpsettings.slotChordIdx[0];
            SetChordColor(chord1,DaisyWhite::RGB_LED_1);
            int chord2 = arpR_->arpsettings.slotChordIdx[1];
            SetChordColor(chord2,DaisyWhite::RGB_LED_2);
            int chord3 = arpR_->arpsettings.slotChordIdx[2];
            SetChordColor(chord3,DaisyWhite::RGB_LED_3);
            int chord4 = arpR_->arpsettings.slotChordIdx[3];
            SetChordColor(chord4,DaisyWhite::RGB_LED_4);

            switch (mode_slotchord_count_[1])
            {
            case 0:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
                break;
              case 1:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
                break;
              case 2:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
                break;
              case 3:
                hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
                break;
              
              default:
                
                break;
            }

          }
          
        
      }
      break;

      case UI_MODE_CONFIG:
      {
        
        
        if(!lock_mode_[1]) {

          SetConfigColor(arpR_->arpsettings.scaleIdx, DaisyWhite::RGB_LED_1);
          SetConfigColor(arpR_->arpsettings.chordDirection, DaisyWhite::RGB_LED_2);
          SetConfigColor(arpR_->arpsettings.chordRepeats, DaisyWhite::RGB_LED_3);

          switch (mode_slotchord_count_[1])
            {
            case 0:
            hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
            break;
          case 1:
            hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
            break;
          case 2:
            hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
            break;
          case 3:
            hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
            break;
              
              default:
                
                break;
            }
        
        }
        
      }
      break;

      case UI_MODE_HIDDEN:
      {
        if(!lock_mode_[1]) {
          SetPanLeds(panR);
        }
      }
      break;
      
    case UI_MODE_CALIBRATION_C1_L:
      
      break;

    case UI_MODE_CALIBRATION_C3_L:
      
      break;

    case UI_MODE_CALIBRATION_C1_R:
      
      break;

    case UI_MODE_CALIBRATION_C3_R:
      
      break;

    case UI_MODE_CALIBRATION_FINISH:
     
      break;
    case UI_MODE_TUNER:
      if(freqL_ / freqR_ > 0.995f && freqL_ / freqR_ < 1.005f) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::GREEN);
      } else {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::WHITE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::WHITE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::GREEN);
      }
      break;

    
    case UI_MODE_ERROR:
      if (pwm_counter < triangle) {
        for (int i = 0; i < kNumLEDs; ++i) {
          hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(i),DaisyWhite::RED);
        }
      }
      break;
  }

}

void Ui::UpdateLEDs() {
  hw_->ClearLeds();
  UpdateLEDsLeft();
  UpdateLEDsRight();
  hw_->UpdateLeds();
}

void Ui::ReadSwitchesLeft() {

  int sw_pins[kNumSWs] = {hw_->S1,hw_->S2,hw_->S3,hw_->S4,hw_->S5,hw_->S6,hw_->S7,hw_->S8};

  switch (mode_[0]) {
    case UI_MODE_NORMAL:
      {
         
          if (hw_->SwitchRisingEdge(hw_->S2)) {
            press_time_[1] = 0;
            ignore_release_[1] = false;
          }
          if (!hw_->SwitchState(hw_->S2)) {
            ++press_time_[1];
          } else {
            press_time_[1] = 0;
          }
          if (hw_->SwitchRisingEdge(hw_->S3)) {
            press_time_[2] = 0;
            ignore_release_[2] = false;
          }
          if (!hw_->SwitchState(hw_->S3)) {
            ++press_time_[2];
          } else {
            press_time_[2] = 0;
          }
          if (hw_->SwitchRisingEdge(hw_->S1)) {
            press_time_[0] = 0;
            ignore_release_[0] = false;
          }
          if (!hw_->SwitchState(hw_->S1)) {
            ++press_time_[0];
          } else {
            press_time_[0] = 0;
          }
          if (hw_->SwitchRisingEdge(hw_->S8)) {
            press_time_[7] = 0;
            ignore_release_[7] = false;
          }
          if (!hw_->SwitchState(hw_->S8)) {
            ++press_time_[7];
          } else {
            press_time_[7] = 0;
          }
         
        if (hw_->SwitchRisingEdge(hw_->S1)) {
          pots_[DaisyWhite::KNOB_9].Lock();          
        }
        
        if (pots_[DaisyWhite::KNOB_9].editing_hidden_parameter()) {
          lock_mode_[1] = true;
          mode_[0] = UI_MODE_HIDDEN; 
        }
        if(!lock_mode_[0]) {
          if (hw_->SwitchRisingEdge(hw_->S4)) {
                
                if(engineCounter_[0] > kNumEngines -1 ) 
                { 
                    engineCounter_[0] = 0;
                } else {
                    engineCounter_[0] = (engineCounter_[0] + 1) % kNumEngines; 
                }  
                patchL_->engine = engineCounter_[0];  
                readyToSaveState = true;    
            }
        }
        

        if (press_time_[1] >= kLongPressTime && !press_time_[2]) {
          press_time_[1] = 0;
          ignore_release_[1] = true;
          lock_mode_[1] = true;
          mode_[0] = UI_MODE_SLOT_CHORD;
        }

        if (press_time_[2] >= kLongPressTime && !press_time_[1]) {
          press_time_[2] = 0;
          ignore_release_[2] = true;
          lock_mode_[1] = true;
          mode_[0] = UI_MODE_CONFIG;
        }

        if (press_time_[1] >= kLongPressTime && press_time_[2] >= kLongPressTime) {
            readyToRestore = true;
        }

                

        if (press_time_[0] >= kLongCalPressTime && press_time_[7] >= kLongCalPressTime) {
          press_time_[0] = press_time_[7]  = 0;
          lock_mode_[1] = true;
          RealignPots();
          StartCalibration();
        }
        
      }
      break;
      
    case UI_MODE_SLOT_CHORD:
        if (hw_->SwitchRisingEdge(hw_->S2)) {
            press_time_[1] = 0;
            ignore_release_[1] = false;
          }
        
        if (hw_->SwitchFallingEdge(hw_->S2) && !ignore_release_[1]) {
          mode_slotchord_count_[0] = (mode_slotchord_count_[0] + 1) % arpSlots;
        }
        if (!hw_->SwitchState(hw_->S2)) {
            ++press_time_[1];
          } else {
            press_time_[1] = 0;
          }
        if (press_time_[1] >= kLongPressTime) {
          press_time_[1] = 0;
          readyToSaveState = true;
          mode_slotchord_count_[0] = 0;
          lock_mode_[1] = false;
          mode_[0] = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          if(arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] > LAST_CHORD -1 ) 
          { 
              arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = 0;
          } else {
              arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = (arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] + 1) % numChords; 
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          if(arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] == 0) 
          {
              arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = LAST_CHORD -1;
          } else {
            arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = (arpL_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] - 1) % numChords;
          }
            
        }
      
      break;

    

    case UI_MODE_CONFIG:
        
        if (hw_->SwitchRisingEdge(hw_->S3)) {
            press_time_[2] = 0;
            ignore_release_[2] = false;
          }
        
        if (hw_->SwitchFallingEdge(hw_->S3) && !ignore_release_[2]) {
          mode_slotchord_count_[0] = (mode_slotchord_count_[0] + 1) % arpSlots;
        }
        if (!hw_->SwitchState(hw_->S3)) {
            ++press_time_[2];
          } else {
            press_time_[2] = 0;
          }
        if (press_time_[2] >= kLongPressTime) {
          press_time_[2] = 0;
          readyToSaveState = true;
          mode_slotchord_count_[0] = 0;
          lock_mode_[1] = false;
          mode_[0] = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          switch (mode_slotchord_count_[0])
          {
          case 0:
            if(arpL_->arpsettings.scaleIdx > LAST_SCALE-1 ) 
            { 
                arpL_->arpsettings.scaleIdx = 0;
            } else {
                arpL_->arpsettings.scaleIdx = (arpL_->arpsettings.scaleIdx + 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arpL_->arpsettings.chordDirection > LAST_DIR-1 ) 
            { 
                arpL_->arpsettings.chordDirection = 0;
            } else {
                arpL_->arpsettings.chordDirection = (arpL_->arpsettings.chordDirection + 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arpL_->arpsettings.chordRepeats > maxRepeats-1 ) 
            { 
                arpL_->arpsettings.chordRepeats = 0;
            } else {
                arpL_->arpsettings.chordRepeats = (arpL_->arpsettings.chordRepeats + 1) % maxRepeats; 
            }
            break;
          case 3:
            /* code */
            break;
          
          default:
            break;
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          switch (mode_slotchord_count_[0])
          {
          case 0:
            if(arpL_->arpsettings.scaleIdx == 0) 
            { 
                arpL_->arpsettings.scaleIdx = LAST_SCALE-1;
            } else {
                arpL_->arpsettings.scaleIdx = (arpL_->arpsettings.scaleIdx - 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arpL_->arpsettings.chordDirection == 0) 
            { 
                arpL_->arpsettings.chordDirection = LAST_DIR-1;
            } else {
                arpL_->arpsettings.chordDirection = (arpL_->arpsettings.chordDirection - 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arpL_->arpsettings.chordRepeats == 0) 
            { 
                arpL_->arpsettings.chordRepeats =  maxRepeats-1;
            } else {
                arpL_->arpsettings.chordRepeats = (arpL_->arpsettings.chordRepeats - 1) % maxRepeats; 
            }
            break;
          case 3:
            /* code */
            break;
          
          default:
            break;
          }
            
        }
      
      break;

     case UI_MODE_HIDDEN:
          if (hw_->SwitchFallingEdge(hw_->S1)) {
          pots_[DaisyWhite::KNOB_9].Unlock();
          press_time_[0] = 0;
          readyToSaveState = true;
          lock_mode_[1] = false;
          mode_[0] = UI_MODE_NORMAL;
        }
     break;
    
    case UI_MODE_CALIBRATION_C1_L:
     
        if (hw_->SwitchRisingEdge(hw_->S1)) {
          press_time_[0] = 0;
          ignore_release_[0] = true;
          CalibrateC1_L();
          break;
        }
      
      break;
      
    case UI_MODE_CALIBRATION_C3_L:
      
        if (hw_->SwitchRisingEdge(hw_->S1)) {
          press_time_[0] = 0;
          ignore_release_[0] = true;
          CalibrateC3_L();
          break;
        }
      
      break;
      case UI_MODE_CALIBRATION_C1_R:
     
        if (hw_->SwitchRisingEdge(hw_->S8)) {
          press_time_[7] = 0;
          ignore_release_[7] = true;
          CalibrateC1_R();
          break;
        }
      
      break;
      
    case UI_MODE_CALIBRATION_C3_R:
      
        if (hw_->SwitchRisingEdge(hw_->S8)) {
          press_time_[7] = 0;
          ignore_release_[7] = true;
          CalibrateC3_R();
          break;
        }
      
      break;

    case UI_MODE_CALIBRATION_FINISH:
      
       if (hw_->SwitchRisingEdge(hw_->S8) || hw_->SwitchRisingEdge(hw_->S1)) {
          press_time_[0] = press_time_[7] = 0;
          ignore_release_[0] = ignore_release_[1] = true;
          lock_mode_[1] = false;
          mode_[0] = UI_MODE_NORMAL;
          break;
        }
      
      break;

      case UI_MODE_TUNER:
      
      break;

     
    case UI_MODE_ERROR:
      for (int i = 0; i < kNumSWs; ++i) {
        if (hw_->SwitchRisingEdge(sw_pins[i])) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          mode_[0] = UI_MODE_NORMAL;
        }
      }
      break;
  }
};

void Ui::ReadSwitchesRight() {

  int sw_pins[kNumSWs] = {hw_->S1,hw_->S2,hw_->S3,hw_->S4,hw_->S5,hw_->S6,hw_->S7,hw_->S8};

  switch (mode_[1]) {
    case UI_MODE_NORMAL:
      {
         
          if (hw_->SwitchRisingEdge(hw_->S6)) {
            press_time_[5] = 0;
            ignore_release_[5] = false;
          }
          if (!hw_->SwitchState(hw_->S6)) {
            ++press_time_[5];
          } else {
            press_time_[5] = 0;
          }
          if (hw_->SwitchRisingEdge(hw_->S7)) {
            press_time_[6] = 0;
            ignore_release_[6] = false;
          }
          if (!hw_->SwitchState(hw_->S7)) {
            ++press_time_[6];
          } else {
            press_time_[6] = 0;
          }
         
        if (hw_->SwitchRisingEdge(hw_->S8)) {
          pots_[DaisyWhite::KNOB_10].Lock();         
        }
        
        if (pots_[DaisyWhite::KNOB_10].editing_hidden_parameter()) {
          lock_mode_[0] = true;
          mode_[1] = UI_MODE_HIDDEN; 
        }
        if(!lock_mode_[1]) {
          if (hw_->SwitchRisingEdge(hw_->S5)) {
              if(engineCounter_[1] > kNumEngines -1 ) 
              { 
                  engineCounter_[1] = 0;
              } else {
                  engineCounter_[1] = (engineCounter_[1] + 1) % kNumEngines; 
              }   
              patchR_->engine = engineCounter_[1];  
              readyToSaveState = true;     
          }
        }

        if (press_time_[5] >= kLongPressTime && !press_time_[6]) {
          press_time_[5] = 0;
          ignore_release_[5] = true;
          lock_mode_[0] = true;
          mode_[1] = UI_MODE_SLOT_CHORD;
        }

        if (press_time_[6] >= kLongPressTime && !press_time_[5]) {
          press_time_[6] = 0;
          ignore_release_[6] = true;
          lock_mode_[0] = true;
          mode_[1] = UI_MODE_CONFIG;
        }

        if (press_time_[5] >= kLongPressTime && press_time_[6] >= kLongPressTime) {
            tunerMode = true;
            press_time_[5] = press_time_[6] = 0;
            mode_[1] = UI_MODE_TUNER;
            mode_[0] = UI_MODE_TUNER;
        }
        
      }
      break;
      
    case UI_MODE_SLOT_CHORD:
        if (hw_->SwitchRisingEdge(hw_->S6)) {
            press_time_[5] = 0;
            ignore_release_[5] = false;
          }
        
        if (hw_->SwitchFallingEdge(hw_->S6) && !ignore_release_[5]) {
          mode_slotchord_count_[1] = (mode_slotchord_count_[1] + 1) % arpSlots;
        }
        if (!hw_->SwitchState(hw_->S6)) {
            ++press_time_[5];
          } else {
            press_time_[5] = 0;
          }
        if (press_time_[5] >= kLongPressTime) {
          press_time_[5] = 0;
          readyToSaveState = true;
          mode_slotchord_count_[1] = 0;
          lock_mode_[0] = false;
          mode_[1] = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          if(arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] > LAST_CHORD -1 ) 
          { 
              arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] = 0;
          } else {
              arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] = (arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] + 1) % numChords; 
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          if(arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] == 0) 
          {
              arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] = LAST_CHORD -1;
          } else {
            arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] = (arpR_->arpsettings.slotChordIdx[mode_slotchord_count_[1]] - 1) % numChords;
          }
            
        }
      
      break;

    

    case UI_MODE_CONFIG:
        
        if (hw_->SwitchRisingEdge(hw_->S7)) {
            press_time_[6] = 0;
            ignore_release_[6] = false;
          }
        
        if (hw_->SwitchFallingEdge(hw_->S7) && !ignore_release_[6]) {
          mode_slotchord_count_[1] = (mode_slotchord_count_[1] + 1) % arpSlots;
        }
        if (!hw_->SwitchState(hw_->S7)) {
            ++press_time_[6];
          } else {
            press_time_[6] = 0;
          }
        if (press_time_[6] >= kLongPressTime) {
          press_time_[6] = 0;
          readyToSaveState = true;
          mode_slotchord_count_[1] = 0;
          lock_mode_[0] = false;
          mode_[1] = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          switch (mode_slotchord_count_[1])
          {
          case 0:
            if(arpR_->arpsettings.scaleIdx > LAST_SCALE-1 ) 
            { 
                arpR_->arpsettings.scaleIdx = 0;
            } else {
                arpR_->arpsettings.scaleIdx = (arpR_->arpsettings.scaleIdx + 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arpR_->arpsettings.chordDirection > LAST_DIR-1 ) 
            { 
                arpR_->arpsettings.chordDirection = 0;
            } else {
                arpR_->arpsettings.chordDirection = (arpR_->arpsettings.chordDirection + 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arpR_->arpsettings.chordRepeats > maxRepeats-1 ) 
            { 
                arpR_->arpsettings.chordRepeats = 0;
            } else {
                arpR_->arpsettings.chordRepeats = (arpR_->arpsettings.chordRepeats + 1) % maxRepeats; 
            }
            break;
          
          default:
            break;
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          switch (mode_slotchord_count_[1])
          {
          case 0:
            if(arpR_->arpsettings.scaleIdx == 0) 
            { 
                arpR_->arpsettings.scaleIdx = LAST_SCALE-1;
            } else {
                arpR_->arpsettings.scaleIdx = (arpR_->arpsettings.scaleIdx - 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arpR_->arpsettings.chordDirection == 0) 
            { 
                arpR_->arpsettings.chordDirection = LAST_DIR-1;
            } else {
                arpR_->arpsettings.chordDirection = (arpR_->arpsettings.chordDirection - 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arpR_->arpsettings.chordRepeats == 0) 
            { 
                arpR_->arpsettings.chordRepeats =  maxRepeats-1;
            } else {
                arpR_->arpsettings.chordRepeats = (arpR_->arpsettings.chordRepeats - 1) % maxRepeats; 
            }
            break;
          
          default:
            break;
          }
            
        }
      
      break;

      case UI_MODE_HIDDEN:
          if (hw_->SwitchFallingEdge(hw_->S8)) {
          pots_[DaisyWhite::KNOB_10].Unlock();
          press_time_[7] = 0;
          readyToSaveState = true;
          lock_mode_[0] = false;
          mode_[1] = UI_MODE_NORMAL;
        }
     break;
    
    case UI_MODE_CALIBRATION_C1_L:
     
      break;
      
    case UI_MODE_CALIBRATION_C3_L:
      
      break;

    case UI_MODE_CALIBRATION_C1_R:
     
      break;
      
    case UI_MODE_CALIBRATION_C3_R:
      
      break;
    
    case UI_MODE_CALIBRATION_FINISH:
      
      break;
    case UI_MODE_TUNER:
        if (hw_->SwitchRisingEdge(sw_pins[5]) || hw_->SwitchRisingEdge(sw_pins[6])) {
          press_time_[5] = press_time_[6] = 0;
          ignore_release_[5] = ignore_release_[6] = true;
          tunerMode = false;
          mode_[1] = UI_MODE_NORMAL;
          mode_[0] = UI_MODE_NORMAL;
        }
      break;

     
    case UI_MODE_ERROR:
      for (int i = 0; i < kNumSWs; ++i) {
        if (hw_->SwitchRisingEdge(sw_pins[i])) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          mode_[0] = UI_MODE_NORMAL;
        }
      }
      break;
  }
}

void Ui::ReadS3() {
      muteL = !hw_->SwitchState(hw_->S0B) ? true : false;
      muteR = !hw_->SwitchState(hw_->S1B) ? true : false;

      outputSwState = (!hw_->SwitchState(hw_->S0A) ? 1 : 0) + (!hw_->SwitchState(hw_->S1A) ? 3 : 0) + (!hw_->SwitchState(hw_->S0B) ? 2 : 0) + (!hw_->SwitchState(hw_->S1B) ? 6 : 0);
}

void Ui::ReadSwitches() {

  hw_->ProcessDigitalControls();
  ReadSwitchesLeft();
  ReadSwitchesRight();
  ReadS3();
}

void Ui::ProcessPotsHiddenParameters() {
  for (int i = 0; i < DaisyWhite::KNOB_LAST; ++i) {
    pots_[i].ProcessUIRate();
  }
}


void Ui::DetectNormalization() {

}

void Ui::Poll() {

  for (int i = 0; i < DaisyWhite::KNOB_LAST; ++i) {
    pots_[i].ProcessControlRate(hw_->knob[i].Value());
  }
  
  ONE_POLE(pitch_lp_[0], GetWarpVoctL(), 0.7f);
  ONE_POLE(pitch_lp_calibration_[0], hw_->cv[DaisyWhite::CV_0].Value(), 0.1f);
  modulationsL_->note = pitch_lp_[0];

  ONE_POLE(pitch_lp_[1], GetWarpVoctR(), 0.7f);
  ONE_POLE(pitch_lp_calibration_[1], hw_->cv[DaisyWhite::CV_4].Value(), 0.1f);
  modulationsR_->note = pitch_lp_[1];
  
  ui_task_ = (ui_task_ + 1) % 3;
  switch (ui_task_) {
    case 0:
      UpdateLEDs();
      break;
    case 1:
      ReadSwitches();
      break;
    
    case 2:
      ProcessPotsHiddenParameters();
      break;
    
  }
  

#ifdef ENABLE_LFO_MODE
  int octave = static_cast<int>(octaveL_ * 10.0f);
  if (octave == 0) {
    patch_->note = -48.37f + transpositionL_ * 60.0f;
  } else if (octave == 9) {
    patch_->note = 60.0f + transpositionL_ * 48.0f;
  } else {
    const float fine = transpositionL_ * 7.0f;
    patch_->note = fine + static_cast<float>(octave) * 12.0f;
  }
#else
  int octaveL = static_cast<int>(octaveL_ * 9.0f);
  if (octaveL < 8) {
    const float fineL = transpositionL_ * 7.0f;
    patchL_->note = fineL + static_cast<float>(octaveL) * 12.0f + 12.0f;
  } else {
    patchL_->note = 24.0f + transpositionL_ * 48.0f;
  }
  int octaveR = static_cast<int>(octaveR_ * 9.0f);
  if (octaveR < 8) {
    const float fineR = transpositionR_ * 7.0f;
    patchR_->note = fineR + static_cast<float>(octaveR) * 12.0f + 12.0f;
  } else {
    patchR_->note = 24.0f + transpositionR_ * 48.0f;
  }
#endif  // ENABLE_LFO_MODE
}


void Ui::StartCalibration() {
  mode_[0] = UI_MODE_CALIBRATION_C1_L;
}

void Ui::CalibrateC1_L() {
  // Acquire offsets for all channels.
  float co[DaisyWhite::CV_LAST];
  for (int i = 0; i < DaisyWhite::CV_LAST; ++i) {
    if (i != DaisyWhite::CV_0 && i != DaisyWhite::CV_4) {
      co[i] = hw_->cv[i].Value();
    } else {
      co[i] = 0.f;
    }
  }
  auto &current_offset_data = co;
  SetCvOffsetData(current_offset_data);
  CalibrateV1_L(pitch_lp_calibration_[0]);
  mode_[0] = UI_MODE_CALIBRATION_C3_L;
}

void Ui::CalibrateC3_L() {
  CalibrateV3_L(pitch_lp_calibration_[0]);
    if(settings_->ReadyToSaveCal()) {
       mode_[0] = UI_MODE_CALIBRATION_C1_R;
    } else {
      mode_[0] = UI_MODE_ERROR;
    }
}
void Ui::CalibrateC1_R() {
  CalibrateV1_R(pitch_lp_calibration_[1]);
  mode_[0] = UI_MODE_CALIBRATION_C3_R;
}

void Ui::CalibrateC3_R() {
  CalibrateV3_R(pitch_lp_calibration_[1]);
  if(settings_->ReadyToSaveCal()) {
       mode_[0] = UI_MODE_CALIBRATION_FINISH;
  } else {
      mode_[0] = UI_MODE_ERROR;
  }
}






void Ui::SetLedsOctRange(int idx)
{
    hw_->SetRGBColor(DaisyWhite::RGB_LED_1,(idx == 1 || idx == 5 || idx == 6 || idx == 7 || idx == 8  ? DaisyWhite::YELLOW : DaisyWhite::OFF));
    hw_->SetRGBColor(DaisyWhite::RGB_LED_2,(idx == 2 || idx == 5 || idx == 8 ? DaisyWhite::YELLOW : DaisyWhite::OFF));
    hw_->SetRGBColor(DaisyWhite::RGB_LED_3,(idx == 3 || idx == 6 || idx == 8 ? DaisyWhite::YELLOW : DaisyWhite::OFF));
    hw_->SetRGBColor(DaisyWhite::RGB_LED_4,(idx == 4 || idx == 7 || idx == 8 ? DaisyWhite::YELLOW : DaisyWhite::OFF));
}

void Ui::SetChordColor(int idx, DaisyWhite::LeddriverLeds rgb_idx)
{
    
    switch (idx)
    {
    case I:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::BLUE);
      break;
    case IS2:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::TURQ);
      break;
    case IS4:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::CYAN);
      break;
    case I7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::DARKGREEN);
      break;
    case IV:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::RED);
      break;
    case IV7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::DARKRED);
      break;
    case V:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::BLUE);
      break;
    case V7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::DARKBLUE);
      break;
    case VI:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::ORANGE);
      break;
    case VI7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::DARKORANGE);
      break;
    case II:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::YELLOW);
      break;
    case III:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::PURPLE);
      break;
    
    default:
      break;
    }
}

void Ui::SetConfigColor(int idx, DaisyWhite::LeddriverLeds rgb_idx)
{
    
    switch (idx)
    {
    case 0:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::BLUE);
      break;
    case 1:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::RED);
      break;
    case 2:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::GREEN);
      break;
    case 3:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::YELLOW);
      break;
    case 4:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::PURPLE);
      break;
    case 5:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::CYAN);
      break;
    case 6:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::ORANGE);
      break;
    case 7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::WHITE);
      break;
    
    default:
      break;
    }
}

void Ui::SetEngineColor(int idx, DaisyWhite::LeddriverLeds rgb_idx)
{
    
    switch (idx)
    {
    case 0:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::BLUE);
      break;
    case 1:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::RED);
      break;
    case 2:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::GREEN);
      break;
    case 3:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::YELLOW);
      break;
    case 4:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::PURPLE);
      break;
    case 5:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::CYAN);
      break;
    case 6:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::ORANGE);
      break;
    case 7:
      hw_->SetRGBColor(rgb_idx,DaisyWhite::WHITE);
      break;
    
    default:
      break;
    }
}

void Ui::SetPanLeds(float pan)
{
    int idx;
    idx = static_cast<int>(pan * 5);
    
    switch (idx)
    {
    case 0:
      hw_->SetRGBColor(hw_->RGB_LED_1,DaisyWhite::YELLOW);
      break;
    case 1:
      hw_->SetRGBColor(hw_->RGB_LED_1,DaisyWhite::YELLOW);
      hw_->SetRGBColor(hw_->RGB_LED_2,DaisyWhite::YELLOW);
      break;
    case 2:
      hw_->SetRGBColor(hw_->RGB_LED_2,DaisyWhite::YELLOW);
      hw_->SetRGBColor(hw_->RGB_LED_3,DaisyWhite::YELLOW);
      break;
    case 3:
      hw_->SetRGBColor(hw_->RGB_LED_3,DaisyWhite::YELLOW);
      hw_->SetRGBColor(hw_->RGB_LED_4,DaisyWhite::YELLOW);
      break;
    case 4:
      hw_->SetRGBColor(hw_->RGB_LED_4,DaisyWhite::YELLOW);
      break;    
    default:
      break;
    }
}

void Ui::PotsInit(int engineL, int engineR){

  pots_[DaisyWhite::KNOB_0].Init(
      &transpositionL_, NULL, 1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_4].Init(
      &patchL_->harmonics, NULL,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_1].Init(
        &patchL_->decay, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_8].Init(
        &patchL_->morph, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_5].Init(
      &patchL_->timbre, NULL, 1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_9].Init(
      &levelL, &panL, 1.0f, 0.0f);

  patchL_->engine = engineL;
  patchL_->lpg_colour = static_cast<float>(0.5f) / 256.0f;

  pots_[DaisyWhite::KNOB_3].Init(
      &transpositionR_, NULL, 1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_7].Init(
      &patchR_->harmonics, NULL,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_2].Init(
        &patchR_->decay, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_11].Init(
        &patchR_->morph, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_6].Init(
      &patchR_->timbre, NULL, 1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_10].Init(
      &levelR, &panR, 1.0f, 0.0f);

  patchR_->engine = engineR;
  patchR_->lpg_colour = static_cast<float>(0.5f) / 256.0f;
  
  

}



}  // namespace plaits