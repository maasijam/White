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

static const int32_t kLongPressTime = 2000;
static const int32_t kLongCalPressTime = 10000;

//#define ENABLE_LFO_MODE

void Ui::Init(Patch* patch, Modulations* modulations, Voice* voice, Arp* arp, Settings* settings, DaisyWhite* hw) {
  hw_ = hw;
  patch_ = patch;
  modulations_ = modulations;
  settings_ = settings;
  voice_ = voice;
  arp_ = arp;

  ui_task_ = 0;
  
  mode_ = UI_MODE_NORMAL;
  engineCounter_ = 0;
     
  cv_ctrl_ = VOCT;
  
  //settings_->RestoreState();
  LoadState();

  
  // Engines 0,2,8,9
  PotsInit(engineCounter_);  
  
  
  pwm_counter_ = 0;
  //press_time_ =  0;
  fill(&press_time_[0], &press_time_[kNumSWs], 0);
  //ignore_release_ = false;
  fill(&ignore_release_[0], &ignore_release_[kNumSWs], false);
  
  active_engine_ = 0;
  cv_c1_ = 0.0f;
  pitch_lp_ = 0.0f;
  pitch_lp_calibration_ = 0.0f;
  cblind_ = 0;
  octave_ = 1.0f;

  
}

void Ui::LoadState() {
  const State& state = settings_->state();
  arp_->arpsettings.scaleIdx = state.scale;
  arp_->arpsettings.chordRepeats = state.repeats;
  arp_->arpsettings.chordDirection = state.direction;

  for(int i = 0; i < arpSlots; i++)
  {
    arp_->arpsettings.slotChordIdx[i] = state.slotChord[i];
  }
         
}


void Ui::SaveState() {
  State* state = settings_->mutable_state();
  state->scale = arp_->arpsettings.scaleIdx;
  state->direction = arp_->arpsettings.chordDirection;
  state->repeats = arp_->arpsettings.chordRepeats;
  for(int i = 0; i < arpSlots; i++)
  {
    state->slotChord[i] = arp_->arpsettings.slotChordIdx[i];
  }
  
  settings_->SaveState();
}

void Ui::UpdateLEDs() {
  hw_->ClearLeds();
  ++pwm_counter_;
  
  int pwm_counter = pwm_counter_ & 15;
  int triangle = (pwm_counter_ >> 4) & 31;
  triangle = triangle < 16 ? triangle : 31 - triangle;

  switch (mode_) {
    case UI_MODE_NORMAL:
      {

      switch (arp_->arpsettings.chord_slot_idx)
      {
      case 0:
          //SetChordColor(static_cast<int>(arp_->arpsettings.slotChordIdx[0] * numChords),DaisyWhite::RGB_LED_1);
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

      SetChordColor(arp_->arpsettings.slotChordIdx[arp_->arpsettings.chord_slot_idx],DaisyWhite::RGB_LED_1);
       

      }
      break;
    
    case UI_MODE_SLOT_CHORD_LEFT:
      {
          int chord1 = arp_->arpsettings.slotChordIdx[0];
          SetChordColor(chord1,DaisyWhite::RGB_LED_1);
          int chord2 = arp_->arpsettings.slotChordIdx[1];
          SetChordColor(chord2,DaisyWhite::RGB_LED_2);
          int chord3 = arp_->arpsettings.slotChordIdx[2];
          SetChordColor(chord3,DaisyWhite::RGB_LED_3);
          int chord4 = arp_->arpsettings.slotChordIdx[3];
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
      break;

      case UI_MODE_CONFIG_LEFT:
      {
        
        SetConfigColor(arp_->arpsettings.scaleIdx, DaisyWhite::RGB_LED_1);
        SetConfigColor(arp_->arpsettings.chordDirection, DaisyWhite::RGB_LED_2);
        SetConfigColor(arp_->arpsettings.chordRepeats, DaisyWhite::RGB_LED_3);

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
      break;
      
    case UI_MODE_CALIBRATION_C1:
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::ORANGE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::ORANGE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::ORANGE);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::ORANGE);
      }
      break;

    case UI_MODE_CALIBRATION_C3:
      if (pwm_counter < triangle) {
        hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::TURQ);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::TURQ);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::TURQ);
        hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::TURQ);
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
  hw_->UpdateLeds();
}

void Ui::ReadSwitches() {

  hw_->ProcessDigitalControls();
  int sw_pins[kNumSWs] = {hw_->S1,hw_->S2,hw_->S3,hw_->S4,hw_->S5,hw_->S6,hw_->S7,hw_->S8};

  switch (mode_) {
    case UI_MODE_NORMAL:
      {
         for (int i = 0; i < kNumSWs; ++i) { 
          if (hw_->SwitchRisingEdge(sw_pins[i])) {
            press_time_[i] = 0;
            ignore_release_[i] = false;
          }
          if (!hw_->SwitchState(sw_pins[i])) {
            ++press_time_[i];
          } else {
            press_time_[i] = 0;
          }
         }
        if (hw_->SwitchRisingEdge(hw_->S1)) {
          pots_[DaisyWhite::KNOB_9].Lock(false);
          //pots_[DaisyWhite::KNOB_10].Lock(false);
          
        }
        
        if (pots_[DaisyWhite::KNOB_9].editing_hidden_parameter1()) {
          mode_ = UI_MODE_SLOT_CHORD_LEFT; 
        }

       /* if(hw_->s1.DoubleClick()) {
          pots_[DaisyHank::KNOB_3].Unlock2();
          pots_[DaisyHank::KNOB_4].Unlock2();
          pots_[DaisyHank::KNOB_2].Unlock2();
          pots_[DaisyHank::KNOB_1].Unlock2();
          pots_[DaisyHank::KNOB_1].Lock(true);
          pots_[DaisyHank::KNOB_2].Lock(true);
          pots_[DaisyHank::KNOB_3].Lock(true);
          pots_[DaisyHank::KNOB_4].Lock(true);
          mode_ = UI_MODE_CONFIG;
        }*/

        
                
        /*if (hw_->SwitchFallingEdge(hw_->S1) && !ignore_release_) {
          RealignPots();
          readyToSaveState = true;
        }*/

        if (press_time_[1] >= kLongPressTime) {
          press_time_[1] = 0;
          ignore_release_[1] = true;
          mode_ = UI_MODE_SLOT_CHORD_LEFT;
        }

        if (press_time_[2] >= kLongPressTime) {
          press_time_[2] = 0;
          ignore_release_[2] = true;
          mode_ = UI_MODE_CONFIG_LEFT;
        }


        if (press_time_[0] >= kLongCalPressTime && press_time_[7] >= kLongCalPressTime) {
          press_time_[0] = press_time_[7]  = 0;
          RealignPots();
          StartCalibration();
        }

        /*if ((hw_->s1.TimeHeldMs() >= kLongCalPressTime) && !PotsCalCheck()) {
          mode_ = UI_MODE_ENGINE;
        }*/
        
      }
      break;
      
    case UI_MODE_SLOT_CHORD_LEFT:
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
          mode_ = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          if(arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] > LAST_CHORD -1 ) 
          { 
              arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = 0;
          } else {
              arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = (arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] + 1) % numChords; 
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          if(arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] == 0) 
          {
              arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = LAST_CHORD -1;
          } else {
            arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] = (arp_->arpsettings.slotChordIdx[mode_slotchord_count_[0]] - 1) % numChords;
          }
            
        }
      
      break;

    case UI_MODE_SLOT_CHORD_RIGHT:
        
      
      break;

    case UI_MODE_CONFIG_LEFT:
        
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
          mode_ = UI_MODE_NORMAL;
        }
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          switch (mode_slotchord_count_[0])
          {
          case 0:
            if(arp_->arpsettings.scaleIdx > LAST_SCALE-1 ) 
            { 
                arp_->arpsettings.scaleIdx = 0;
            } else {
                arp_->arpsettings.scaleIdx = (arp_->arpsettings.scaleIdx + 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arp_->arpsettings.chordDirection > LAST_DIR-1 ) 
            { 
                arp_->arpsettings.chordDirection = 0;
            } else {
                arp_->arpsettings.chordDirection = (arp_->arpsettings.chordDirection + 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arp_->arpsettings.chordRepeats > maxRepeats-1 ) 
            { 
                arp_->arpsettings.chordRepeats = 0;
            } else {
                arp_->arpsettings.chordRepeats = (arp_->arpsettings.chordRepeats + 1) % maxRepeats; 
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
            if(arp_->arpsettings.scaleIdx == 0) 
            { 
                arp_->arpsettings.scaleIdx = LAST_SCALE-1;
            } else {
                arp_->arpsettings.scaleIdx = (arp_->arpsettings.scaleIdx - 1) % LAST_SCALE; 
            }
            break;
          case 1:
            if(arp_->arpsettings.chordDirection == 0) 
            { 
                arp_->arpsettings.chordDirection = LAST_DIR-1;
            } else {
                arp_->arpsettings.chordDirection = (arp_->arpsettings.chordDirection - 1) % LAST_DIR; 
            }
            break;
          case 2:
            if(arp_->arpsettings.chordRepeats == 0) 
            { 
                arp_->arpsettings.chordRepeats =  maxRepeats-1;
            } else {
                arp_->arpsettings.chordRepeats = (arp_->arpsettings.chordRepeats - 1) % maxRepeats; 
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
    
    case UI_MODE_CALIBRATION_C1:
     
        /*if (hw_->SwitchRisingEdge(hw_->S1)) {
          press_time_ = 0;
          ignore_release_ = true;
          CalibrateC1();
          break;
        }*/
      
      break;
      
    case UI_MODE_CALIBRATION_C3:
      
        /*if (hw_->SwitchRisingEdge(hw_->S1)) {
          press_time_ = 0;
          ignore_release_ = true;
          CalibrateC3();
          break;
        }*/
      
      break;

     
    case UI_MODE_ERROR:
      for (int i = 0; i < kNumSWs; ++i) {
        if (hw_->SwitchRisingEdge(sw_pins[i])) {
          press_time_[i] = 0;
          ignore_release_[i] = true;
          mode_ = UI_MODE_NORMAL;
        }
      }
      break;
  }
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
  
  ONE_POLE(pitch_lp_, hw_->cv[DaisyWhite::CV_1].Value(), 0.7f);
  ONE_POLE(pitch_lp_calibration_, hw_->cv[DaisyWhite::CV_1].Value(), 0.1f);
  modulations_->note = pitch_lp_;
  
  ui_task_ = (ui_task_ + 1) % 4;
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
      
    case 3:
      DetectNormalization();
      break;
  }
  

#ifdef ENABLE_LFO_MODE
  int octave = static_cast<int>(octave_ * 10.0f);
  if (octave == 0) {
    patch_->note = -48.37f + transposition_ * 60.0f;
  } else if (octave == 9) {
    patch_->note = 60.0f + transposition_ * 48.0f;
  } else {
    const float fine = transposition_ * 7.0f;
    patch_->note = fine + static_cast<float>(octave) * 12.0f;
  }
#else
  int octave = static_cast<int>(octave_ * 9.0f);
  if (octave < 8) {
    const float fine = transposition_ * 7.0f;
    patch_->note = fine + static_cast<float>(octave) * 12.0f + 12.0f;
  } else {
    patch_->note = 24.0f + transposition_ * 48.0f;
  }
#endif  // ENABLE_LFO_MODE
}


void Ui::StartCalibration() {
  mode_ = UI_MODE_CALIBRATION_C1;
}

void Ui::CalibrateC1() {
  // Acquire offsets for all channels.
  float co[DaisyWhite::CV_LAST];
  for (int i = 0; i < DaisyWhite::CV_LAST; ++i) {
    if (i != DaisyWhite::CV_1) {
      co[i] = hw_->cv[i].Value();
    } else {
      co[i] = 0.f;
    }
  }
  auto &current_offset_data = co;
  hw_->SetCvOffsetData(current_offset_data);
  hw_->CalibrateV1(pitch_lp_calibration_);
  mode_ = UI_MODE_CALIBRATION_C3;
}

void Ui::CalibrateC3() {
  hw_->CalibrateV3(pitch_lp_calibration_);
    if(hw_->ReadyToSaveCal()) {
       mode_ = UI_MODE_NORMAL;
    } else {
      mode_ = UI_MODE_ERROR;
    }
}



/** @brief Loads and sets calibration data */
void Ui::SaveCalibrationData()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData                           default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    auto &cal_data = cal_storage.GetSettings();
    hw_->GetWarpCalData(cal_data.warp_scale, cal_data.warp_offset);
    cal_storage.Save();
    hw_->ClearSaveCalFlag();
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

void Ui::PotsInit(int engine){

  pots_[DaisyWhite::KNOB_0].Init(
      &transposition_, NULL, 1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_4].Init(
      &patch_->harmonics, NULL,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_1].Init(
        &patch_->decay, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_8].Init(
        &patch_->morph, NULL ,1.0f, 0.0f);
  pots_[DaisyWhite::KNOB_5].Init(
      &patch_->timbre, NULL, 1.0f, 0.0f);

  patch_->engine = engine;
  patch_->lpg_colour = static_cast<float>(0.5f) / 256.0f;
  
  

}

bool Ui::PotsCalCheck(){
    if(transposition_ < 0.01f && patch_->harmonics < 0.01f && patch_->timbre < 0.01f && (patch_->decay < 0.01 || patch_->morph < 0.01f)) {
      return true;
    } 
    return false;
}

}  // namespace plaits