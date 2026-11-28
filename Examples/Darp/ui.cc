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

void Ui::Init(Patch** patch, 
              Modulations** modulations,
              Voice** voice, 
              Arp** arp, 
              Settings* settings, 
              DaisyWhite* hw) {
  hw_ = hw;
  settings_ = settings;
  ui_task_ = 0;
  
  octave_quantizer_.Init(9, 0.01f, false);

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    patch_[i] = patch[i];
    modulations_[i] = modulations[i];
    voice_[i] = voice[i];
    arp_[i] = arp[i];
    //arp_[i]->Init();
    engineCounter_[i] = 0;

    
    mode_[i] = UI_MODE_NORMAL;
    lock_mode_[i] = false;
    cv_ctrl_[i] = MORPH;
  }


  LoadState();
  LoadCal();

  PotsInit(engineCounter_[0],engineCounter_[1]);

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
      
    pwm_counter_[i] = 0;
    active_engine_[i] = 0;


    pitch_lp_[i] = 0.0f;
    pitch_lp_calibration_[i] = 0.0f;
    semitone_[i] = 0;
    
    //octave_[i] = 1.0f;

    mute[i] = false;
     
  }

  fill(&press_time_[0], &press_time_[kNumSWs], 0);
  fill(&ignore_release_[0], &ignore_release_[kNumSWs], false);

  

  cblind_ = 0;
  
  //readyToRestore = true;
  

  
  
}

void Ui::LoadState() {
  const State& state = settings_->state();
  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    
  
    arp_[i]->arpsettings.scaleIdx = state.arpscale[i];
    arp_[i]->arpsettings.chordRepeats = state.repeats[i];
    arp_[i]->arpsettings.chordDirection = state.direction[i];
    engineCounter_[i] = state.engine[i];
    pan[i] = state.pan[i];
    octave_[i] = static_cast<float>(state.octave[i]) / 256.0f;
    fine_tune_[i] = static_cast<float>(state.fine_tune[i]) / 256.0f;
    cv_ctrl_[i] = static_cast<CvCtrlState>(state.cv_ctrl[i]);

    for(int j = 0; j < arpSlots; j++)
    {
      arp_[i]->arpsettings.slotChordIdx[j] = state.slotChord[i][j];
    }
  }
         
}


void Ui::SaveState() {
  State* state = settings_->mutable_state();
  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    state->arpscale[i] = arp_[i]->arpsettings.scaleIdx;
    state->direction[i] = arp_[i]->arpsettings.chordDirection;
    state->repeats[i] = arp_[i]->arpsettings.chordRepeats;
    state->engine[i] = engineCounter_[i];
    state->pan[i] = pan[i];
    state->octave[i] = static_cast<uint8_t>(octave_[i] * 256.0f);
    state->fine_tune[i] = static_cast<uint8_t>(fine_tune_[i] * 256.0f);
    state->cv_ctrl[i] = static_cast<uint8_t>(cv_ctrl_[i]);

    for(int j = 0; j < arpSlots; j++)
    {
      state->slotChord[i][j] = arp_[i]->arpsettings.slotChordIdx[j];
    }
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

void Ui::UpdateLEDs() {
  hw_->ClearLeds();
  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    ++pwm_counter_[i];
    
    int pwm_counter = pwm_counter_[i] & 15;
    int triangle = (pwm_counter_[i] >> 4) & 31;
    triangle = triangle < 16 ? triangle : 31 - triangle;

    switch (mode_[i]) {
      case UI_MODE_NORMAL:
        {
          
          
          if(!lock_mode_[i]) {
            switch (arp_[i]->arpsettings.chord_slot_idx)
            {
            case 0:
                i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
                break;
              case 1:
                i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
                break;
              case 2:
                i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
                break;
              case 3:
                i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
                break;
              
              default:
                
                break;
            }

            SetChordColor(arp_[i]->arpsettings.slotChordIdx[arp_[i]->arpsettings.chord_slot_idx],(i == 0 ? DaisyWhite::RGB_LED_1 : DaisyWhite::RGB_LED_4));
            SetEngineColor(engineCounter_[i],(i == 0 ? DaisyWhite::RGB_LED_2 : DaisyWhite::RGB_LED_3)); 
            hw_->SetGreenLeds((i == 0 ? hw_->GREEN_LED_1 : hw_->GREEN_LED_2),hw_->gate_in[i].State() ? 1 : 0.f);
          }
          
        }
        break;
      
      case UI_MODE_SLOT_CHORD:
        {
            if(!lock_mode_[i]) {
            
              int chord1 = arp_[i]->arpsettings.slotChordIdx[0];
              SetChordColor(chord1,DaisyWhite::RGB_LED_1);
              int chord2 = arp_[i]->arpsettings.slotChordIdx[1];
              SetChordColor(chord2,DaisyWhite::RGB_LED_2);
              int chord3 = arp_[i]->arpsettings.slotChordIdx[2];
              SetChordColor(chord3,DaisyWhite::RGB_LED_3);
              int chord4 = arp_[i]->arpsettings.slotChordIdx[3];
              SetChordColor(chord4,DaisyWhite::RGB_LED_4);

              switch (mode_slotchord_count_[i])
              {
              case 0:
                  i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
                  break;
                case 1:
                  i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
                  break;
                case 2:
                  i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
                  break;
                case 3:
                  i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
                  break;
                
                default:
                  
                  break;
              }
            }
            
          
        }
        break;

        case UI_MODE_CONFIG:
        {
          if(!lock_mode_[i]) {
          
            SetConfigColor(arp_[i]->arpsettings.scaleIdx, DaisyWhite::RGB_LED_1);
            SetConfigColor(arp_[i]->arpsettings.chordDirection, DaisyWhite::RGB_LED_2);
            SetConfigColor(arp_[i]->arpsettings.chordRepeats, DaisyWhite::RGB_LED_3);
            SetConfigColor(cv_ctrl_[i], DaisyWhite::RGB_LED_4);

            switch (mode_slotchord_count_[i])
              {
              case 0:
                  i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
                  break;
                case 1:
                  i == 0 ? hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
                  break;
                case 2:
                  i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
                  break;
                case 3:
                  i == 0 ? hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f) : hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
                  break;
                
                default:
                  
                  break;
              }
          
          }
          
        }
        break;

        case UI_MODE_DISPLAY_OCTAVE:
      {
        int octave = static_cast<float>(octave_[i] * 11.0f);
        int ledidx[8] = {hw_->GREEN_LED_3,hw_->GREEN_LED_4,hw_->GREEN_D_LED_1,hw_->GREEN_D_LED_2,hw_->GREEN_D_LED_3,hw_->GREEN_D_LED_4,hw_->GREEN_D_LED_5,hw_->GREEN_D_LED_6};
        for (int i = 0; i < 8; ++i) {
          float GateColor = 0.f;
          if (octave == 0) {
            GateColor = i == (triangle >> 1) ? 0.f : 1.f;
          } else if (octave == 10) {
            GateColor = 1.f;
          } else if (octave == 9) {
            GateColor = (i & 1) == ((triangle >> 3) & 1)
                ? 0.f
                : 1.f;
          } else {
            GateColor = (octave - 1) == i ? 1.f : 0.f;
          }
          if(i < 2) 
          {
            hw_->SetGreenLeds(ledidx[i],GateColor);
          } else {
            hw_->SetGreenDirectLeds(static_cast<DaisyWhite::DirectLeds>(ledidx[i]),GateColor);
          }
        }
      }
      break;

        case UI_MODE_HIDDEN:
        {
          if(!lock_mode_[i]) {
            SetPanLeds(pan[i]);
          }
        }
        break;
        
      case UI_MODE_CALIBRATION_C1_L:
        if (pwm_counter < triangle && i == 0) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::ORANGE);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::ORANGE);
        }
        break;

      case UI_MODE_CALIBRATION_C3_L:
        if (pwm_counter < triangle && i == 0) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::TURQ);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::TURQ);
        }
        break;
      case UI_MODE_CALIBRATION_C1_R:
        if(i == 0) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
          if (pwm_counter < triangle) {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::ORANGE);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::ORANGE);
          }
        }
        break;

      case UI_MODE_CALIBRATION_C3_R:
        if(i == 0) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
          if (pwm_counter < triangle) {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::TURQ);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::TURQ);
          }
        }
        break;

      case UI_MODE_CALIBRATION_FINISH:
          if(i == 0) {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::GREEN);
          }
        break;

        case UI_MODE_TUNER:
        {
          // Abstand der beiden Engines in Halbtönen
          const float diff = fabsf(patch_[1]->note - patch_[0]->note);
          // Toleranz: 0.12 Halbtöne ≈ 12 Cent, entspricht den bisherigen ±0,7 %
          const float tol = 0.12f;
          // Abstand zum nächsten ganzzahligen Vielfachen von 12 Halbtönen
          const float oct_dist = fabsf(diff - 12.0f * roundf(diff / 12.0f));

          const bool is_unison = diff < tol;
          const bool is_octave = !is_unison && oct_dist < tol;

          if (is_unison) {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_1, DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_2, DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3, DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4, DaisyWhite::GREEN);
          } else if (is_octave) {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_1, DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_2, DaisyWhite::CYAN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3, DaisyWhite::CYAN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4, DaisyWhite::GREEN);
          } else {
            hw_->SetRGBColor(DaisyWhite::RGB_LED_1, DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_2, DaisyWhite::WHITE);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3, DaisyWhite::WHITE);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4, DaisyWhite::GREEN);
          }
        }
        break;

          case UI_MODE_RANDOM:
          {
            
              if (pwm_counter < triangle && i == 1) {
                hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::CYAN);
                hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::CYAN);
                hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::CYAN);
                hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::CYAN);
              }
            
          }
        break;

        case UI_MODE_OFF_L:
          {
            
              
            
          }
        break;
        case UI_MODE_OFF_R:
          {
            
              
            
          }
        break;

      
      case UI_MODE_ERROR:
        if (pwm_counter < triangle) {
          for (int j = 0; j < kNumLEDs; ++j) {
            hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(j),DaisyWhite::RED);
          }
        }
        break;
    }
  }
  hw_->UpdateLeds();
}



void Ui::ReadSwitches() {

  int sw_pins[kNumSWs] = {hw_->S1,hw_->S2,hw_->S3,hw_->S4,hw_->S5,hw_->S6,hw_->S7,hw_->S8};
  
  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    
  
    switch (mode_[i]) {
      case UI_MODE_NORMAL:
        {
            if(i == 0) 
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
              if (hw_->SwitchRisingEdge(hw_->S4)) {
                press_time_[3] = 0;
                ignore_release_[3] = false;
              }
              if (!hw_->SwitchState(hw_->S4)) {
                ++press_time_[3];
              } else {
                press_time_[3] = 0;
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
                mode_[i] = UI_MODE_HIDDEN; 
              }
              if (hw_->SwitchRisingEdge(hw_->S4)) {
                pots_[DaisyWhite::KNOB_4].Lock();          
              }
              if (pots_[DaisyWhite::KNOB_4].editing_hidden_parameter()) {
                lock_mode_[1] = true;
                mode_[i] = UI_MODE_DISPLAY_OCTAVE; 
              }

              if(!lock_mode_[i]) {
                //if (hw_->SwitchRisingEdge(hw_->S4)) {
                if (hw_->SwitchFallingEdge(hw_->S4) && !ignore_release_[3]) {

                      
                      if(engineCounter_[i] > kNumEngines -1 ) 
                      { 
                          engineCounter_[i] = 0;
                      } else {
                          engineCounter_[i] = (engineCounter_[i] + 1) % kNumEngines; 
                      }  
                      patch_[i]->engine = engineCounter_[i];  
                      RealignPots();
                      readyToSaveState = true;    
                  }
              }

              if (press_time_[1] >= kLongPressTime && !press_time_[2]) {
                press_time_[1] = 0;
                ignore_release_[1] = true;
                lock_mode_[1] = true;
                mode_[i] = UI_MODE_SLOT_CHORD;
                mode_[1] = UI_MODE_OFF_R;
              }

              if (press_time_[2] >= kLongPressTime && !press_time_[1]) {
                press_time_[2] = 0;
                ignore_release_[2] = true;
                lock_mode_[1] = true;
                mode_[i] = UI_MODE_CONFIG;
                mode_[1] = UI_MODE_OFF_R;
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
            } else {
              if (hw_->SwitchRisingEdge(hw_->S5)) {
                press_time_[4] = 0;
                ignore_release_[4] = false;
              }
              if (!hw_->SwitchState(hw_->S5)) {
                ++press_time_[4];
              } else {
                press_time_[4] = 0;
              }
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
              if (hw_->SwitchRisingEdge(hw_->S5)) {
                pots_[DaisyWhite::KNOB_7].Lock();          
              }
              if (pots_[DaisyWhite::KNOB_7].editing_hidden_parameter()) {
                lock_mode_[0] = true;
                mode_[i] = UI_MODE_DISPLAY_OCTAVE; 
              }
              if(!lock_mode_[i]) {
            
                //if (hw_->SwitchRisingEdge(hw_->S5)) {
                if (hw_->SwitchFallingEdge(hw_->S5) && !ignore_release_[4]) {
                  if(engineCounter_[i] > kNumEngines -1 ) 
                  { 
                      engineCounter_[i] = 0;
                  } else {
                      engineCounter_[i] = (engineCounter_[i] + 1) % kNumEngines; 
                  }   
                  patch_[i]->engine = engineCounter_[i];  
                  RealignPots();
                  readyToSaveState = true;     
                }
              }
              if (press_time_[5] >= kLongPressTime && !press_time_[6]) {
                press_time_[5] = 0;
                ignore_release_[5] = true;
                lock_mode_[0] = true;
                mode_[i] = UI_MODE_SLOT_CHORD;
                mode_[0] = UI_MODE_OFF_L;
              }

              if (press_time_[6] >= kLongPressTime && !press_time_[5]) {
                press_time_[6] = 0;
                ignore_release_[6] = true;
                lock_mode_[0] = true;
                mode_[i] = UI_MODE_CONFIG;
                mode_[0] = UI_MODE_OFF_L;
              }

              if (press_time_[5] >= kLongPressTime && press_time_[6] >= kLongPressTime) {
                  //tunerMode = true;
                  press_time_[5] = press_time_[6] = 0;
                  mode_[i] = UI_MODE_TUNER;
              }
              if (press_time_[3] >= kLongPressTime && press_time_[4] >= kLongPressTime) {
                  //tunerMode = true;
                  press_time_[3] = press_time_[4] = 0;
                  mode_[i] = UI_MODE_RANDOM;
              }
            }          
        }
        break;
        
      case UI_MODE_SLOT_CHORD:
        if(i == 0)
        {
          if(!lock_mode_[0])
          {
            if (hw_->SwitchRisingEdge(hw_->S2)) {
                press_time_[1] = 0;
                ignore_release_[1] = false;
              }
            if (hw_->SwitchFallingEdge(hw_->S2) && !ignore_release_[1]) {
              mode_slotchord_count_[i] = (mode_slotchord_count_[i] + 1) % arpSlots;
            }
            if (!hw_->SwitchState(hw_->S2)) {
                ++press_time_[1];
              } else {
                press_time_[1] = 0;
              }
            if (press_time_[1] >= kLongPressTime) {
              press_time_[1] = 0;
              readyToSaveState = true;
              mode_slotchord_count_[i] = 0;
              lock_mode_[1] = false;
              mode_[0] = mode_[1] = UI_MODE_NORMAL;
            }
          }
        } else {
          if(!lock_mode_[1])
          {
            if (hw_->SwitchRisingEdge(hw_->S6)) {
              press_time_[5] = 0;
              ignore_release_[5] = false;
            }
            if (hw_->SwitchFallingEdge(hw_->S6) && !ignore_release_[5]) {
              mode_slotchord_count_[i] = (mode_slotchord_count_[i] + 1) % arpSlots;
            }
            if (!hw_->SwitchState(hw_->S6)) {
              ++press_time_[5];
            } else {
              press_time_[5] = 0;
            }
            if (press_time_[5] >= kLongPressTime) {
              press_time_[5] = 0;
              readyToSaveState = true;
              mode_slotchord_count_[i] = 0;
              lock_mode_[0] = false;
              mode_[0] = mode_[1] = UI_MODE_NORMAL;
            }
          }
        }
                
        if (hw_->SwitchRisingEdge(hw_->S4)) {
          if(arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] > LAST_CHORD -1 ) 
          { 
              arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] = 0;
          } else {
              arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] = (arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] + 1) % numChords; 
          }
        }
        if (hw_->SwitchRisingEdge(hw_->S5)) {
          if(arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] == 0) 
          {
              arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] = LAST_CHORD -1;
          } else {
            arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] = (arp_[i]->arpsettings.slotChordIdx[mode_slotchord_count_[i]] - 1) % numChords;
          }
            
        }
        
        break;

      

      case UI_MODE_CONFIG:
          if(i == 0)
          {
            if (hw_->SwitchRisingEdge(hw_->S3)) {
              press_time_[2] = 0;
              ignore_release_[2] = false;
            }
            if (hw_->SwitchFallingEdge(hw_->S3) && !ignore_release_[2]) {
              mode_slotchord_count_[i] = (mode_slotchord_count_[i] + 1) % arpSlots;
            }
            if (!hw_->SwitchState(hw_->S3)) {
              ++press_time_[2];
            } else {
              press_time_[2] = 0;
            }
            if (press_time_[2] >= kLongPressTime) {
              press_time_[2] = 0;
              readyToSaveState = true;
              mode_slotchord_count_[i] = 0;
              lock_mode_[1] = false;
              mode_[0] = mode_[1] = UI_MODE_NORMAL;
            }
          } else {
            if (hw_->SwitchRisingEdge(hw_->S7)) {
              press_time_[6] = 0;
              ignore_release_[6] = false;
            }
            if (hw_->SwitchFallingEdge(hw_->S7) && !ignore_release_[6]) {
              mode_slotchord_count_[i] = (mode_slotchord_count_[i] + 1) % arpSlots;
            }
            if (!hw_->SwitchState(hw_->S7)) {
              ++press_time_[6];
            } else {
              press_time_[6] = 0;
            }
            if (press_time_[6] >= kLongPressTime) {
              press_time_[6] = 0;
              readyToSaveState = true;
              mode_slotchord_count_[i] = 0;
              lock_mode_[0] = false;
              mode_[0] = mode_[1] = UI_MODE_NORMAL;
            }
          }
          
          if (hw_->SwitchRisingEdge(hw_->S4)) {
            switch (mode_slotchord_count_[i])
            {
            case 0:
              if(arp_[i]->arpsettings.scaleIdx > LAST_SCALE-1 ) 
              { 
                  arp_[i]->arpsettings.scaleIdx = 0;
              } else {
                  arp_[i]->arpsettings.scaleIdx = (arp_[i]->arpsettings.scaleIdx + 1) % LAST_SCALE; 
              }
              break;
            case 1:
              if(arp_[i]->arpsettings.chordDirection > LAST_DIR-1 ) 
              { 
                  arp_[i]->arpsettings.chordDirection = 0;
              } else {
                  arp_[i]->arpsettings.chordDirection = (arp_[i]->arpsettings.chordDirection + 1) % LAST_DIR; 
              }
              break;
            case 2:
              if(arp_[i]->arpsettings.chordRepeats > maxRepeats-1 ) 
              { 
                  arp_[i]->arpsettings.chordRepeats = 0;
              } else {
                  arp_[i]->arpsettings.chordRepeats = (arp_[i]->arpsettings.chordRepeats + 1) % maxRepeats; 
              }
              break;
            case 3:
              if(cv_ctrl_[i] > CV_CTRL_LAST ) 
              { 
                  cv_ctrl_[i] = static_cast<CvCtrlState>(0);
              } else {
                  cv_ctrl_[i] = static_cast<CvCtrlState>((cv_ctrl_[i] + 1) % CV_CTRL_LAST); 
              }
              break;
            
            default:
              break;
            }
          }
          if (hw_->SwitchRisingEdge(hw_->S5)) {
            switch (mode_slotchord_count_[i])
            {
            case 0:
              if(arp_[i]->arpsettings.scaleIdx == 0) 
              { 
                  arp_[i]->arpsettings.scaleIdx = LAST_SCALE-1;
              } else {
                  arp_[i]->arpsettings.scaleIdx = (arp_[i]->arpsettings.scaleIdx - 1) % LAST_SCALE; 
              }
              break;
            case 1:
              if(arp_[i]->arpsettings.chordDirection == 0) 
              { 
                  arp_[i]->arpsettings.chordDirection = LAST_DIR-1;
              } else {
                  arp_[i]->arpsettings.chordDirection = (arp_[i]->arpsettings.chordDirection - 1) % LAST_DIR; 
              }
              break;
            case 2:
              if(arp_[i]->arpsettings.chordRepeats == 0) 
              { 
                  arp_[i]->arpsettings.chordRepeats =  maxRepeats-1;
              } else {
                  arp_[i]->arpsettings.chordRepeats = (arp_[i]->arpsettings.chordRepeats - 1) % maxRepeats; 
              }
              break;
             case 3:
              if(cv_ctrl_[i] == 0) 
              { 
                  cv_ctrl_[i] = static_cast<CvCtrlState>(CV_CTRL_LAST - 1);
              } else {
                  cv_ctrl_[i] = static_cast<CvCtrlState>((cv_ctrl_[i] - 1) % CV_CTRL_LAST); 
              }
              break;
            
            default:
              break;
            }
              
          }
        
        break;

      case UI_MODE_HIDDEN:
        if(i == 0)
        {
          if (hw_->SwitchFallingEdge(hw_->S1)) {
            pots_[DaisyWhite::KNOB_9].Unlock();
            press_time_[0] = 0;
            readyToSaveState = true;
            lock_mode_[1] = false;
            mode_[i] = UI_MODE_NORMAL;
          }
        } else {
          if (hw_->SwitchFallingEdge(hw_->S8)) {
            pots_[DaisyWhite::KNOB_10].Unlock();
            press_time_[7] = 0;
            readyToSaveState = true;
            lock_mode_[0] = false;
            mode_[i] = UI_MODE_NORMAL;
          }
        }

      case UI_MODE_DISPLAY_OCTAVE:
        for (int i = 0; i < kNumSWs; ++i) {
          if (hw_->SwitchFallingEdge(sw_pins[i])) {
            pots_[DaisyWhite::KNOB_0].Unlock();
            pots_[DaisyWhite::KNOB_3].Unlock();
            pots_[DaisyWhite::KNOB_4].Unlock();
            pots_[DaisyWhite::KNOB_7].Unlock();
            pots_[DaisyWhite::KNOB_9].Unlock();
            pots_[DaisyWhite::KNOB_10].Unlock();
            press_time_[i] = 0;
            lock_mode_[0] = lock_mode_[1] = false;
            readyToSaveState = true;
            mode_[0] = mode_[1]  = UI_MODE_NORMAL;
          }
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
              ignore_release_[0] = ignore_release_[7] = true;
              lock_mode_[1] = false;
              mode_[i] = UI_MODE_NORMAL;
              break;
            }
        
        
        break;

        case UI_MODE_TUNER:
          if(i == 1)
          {
              if (hw_->SwitchRisingEdge(sw_pins[5]) || hw_->SwitchRisingEdge(sw_pins[6])) {
              press_time_[5] = press_time_[6] = 0;
              ignore_release_[5] = ignore_release_[6] = true;
              //tunerMode = false;
              mode_[i] = UI_MODE_NORMAL;
            }
          }
        break;

        case UI_MODE_RANDOM:
          if(i == 1)
          {
              if (hw_->SwitchRisingEdge(hw_->S4)) {
                RandomState();
                //ignore_release_[5] = ignore_release_[6] = true;
              //tunerMode = false;
              mode_[i] = UI_MODE_NORMAL;
            }
          }
        break;

        case UI_MODE_OFF_L:
          {
            
              
            
          }
        break;
        case UI_MODE_OFF_R:
          {
            
              
            
          }
        break;


      
      case UI_MODE_ERROR:
        for (int j = 0; j < kNumSWs; ++j) {
          if (hw_->SwitchRisingEdge(sw_pins[j])) {
            press_time_[j] = 0;
            ignore_release_[j] = true;
            mode_[i] = UI_MODE_NORMAL;
          }
        }
        break;
    }
  }
};


void Ui::ReadS3() {
      mute[0] = !hw_->SwitchState(hw_->S0B) ? true : false;
      mute[1] = !hw_->SwitchState(hw_->S1B) ? true : false;

      outputSwState = (!hw_->SwitchState(hw_->S0A) ? 1 : 0) + (!hw_->SwitchState(hw_->S1A) ? 3 : 0) + (!hw_->SwitchState(hw_->S0B) ? 2 : 0) + (!hw_->SwitchState(hw_->S1B) ? 6 : 0);
}

void Ui::ReadAllSwitches() {

  hw_->ProcessDigitalControls();
  ReadSwitches();
  ReadS3();
}

void Ui::ProcessPotsHiddenParameters() {
  for (int i = 0; i < DaisyWhite::KNOB_LAST; ++i) {
    pots_[i].ProcessUIRate();
  }
}


static inline int QuantizeSemitone(float x, int last, float hysteresis = 0.15f)
{
    if (fabsf(x - static_cast<float>(last)) > 0.5f + hysteresis)
        return static_cast<int>(roundf(x));
    return last;
}

void Ui::Poll() {

  for (int i = 0; i < DaisyWhite::KNOB_LAST; ++i) {
    pots_[i].ProcessControlRate(hw_->knob[i].Value());
  }

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    modulations_[i]->timbre = (i == 0 ? hw_->cv[hw_->CV_2].Value() * plaits_cv_scale[i][1] : hw_->cv[hw_->CV_6].Value() * plaits_cv_scale[i][1]);
    modulations_[i]->decay = (i == 0 ? hw_->cv[hw_->CV_1].Value() * plaits_cv_scale[i][0] : hw_->cv[hw_->CV_5].Value() * plaits_cv_scale[i][0]);

    if(i == 0)
    {
      modulations_[i]->engine = cv_ctrl_[i] == ENGINE ? hw_->cv[hw_->CV_3].Value() * plaits_cvx_scale[i][3] : 0;
      modulations_[i]->harmonics = cv_ctrl_[i] == HARM ? hw_->cv[hw_->CV_3].Value() * plaits_cvx_scale[i][1] : 0;
      modulations_[i]->morph = cv_ctrl_[i] == MORPH ? hw_->cv[hw_->CV_3].Value() * plaits_cvx_scale[i][2] : 0;
      modulations_[i]->frequency = cv_ctrl_[i] == FM ? hw_->cv[hw_->CV_3].Value() * plaits_cvx_scale[i][0] : 0;
      modulations_[i]->level = cv_ctrl_[i] == LEVEL ? hw_->cv[hw_->CV_3].Value() * plaits_cvx_scale[i][4] : 0;
    } else {
      modulations_[i]->engine = cv_ctrl_[i] == ENGINE ? hw_->cv[hw_->CV_7].Value() * plaits_cvx_scale[i][3] : 0;
      modulations_[i]->harmonics = cv_ctrl_[i] == HARM ? hw_->cv[hw_->CV_7].Value() * plaits_cvx_scale[i][1] : 0;
      modulations_[i]->morph = cv_ctrl_[i] == MORPH ? hw_->cv[hw_->CV_7].Value() * plaits_cvx_scale[i][2] : 0;
      modulations_[i]->frequency = cv_ctrl_[i] == FM ? hw_->cv[hw_->CV_7].Value() * plaits_cvx_scale[i][0] : 0;
      modulations_[i]->level = cv_ctrl_[i] == LEVEL ? hw_->cv[hw_->CV_7].Value() * plaits_cvx_scale[i][4] : 0;
    }
    if(cv_ctrl_[i] == LEVEL) 
    {
      modulations_[i]->level_patched = true;
    } else {
      modulations_[i]->level_patched = false;
    }
    
  }
  
  ONE_POLE(pitch_lp_[0], GetWarpVoctL(), 0.7f);
  ONE_POLE(pitch_lp_calibration_[0], hw_->cv[DaisyWhite::CV_0].Value(), 0.1f);
  modulations_[0]->note = pitch_lp_[0];

  ONE_POLE(pitch_lp_[1], GetWarpVoctR(), 0.7f);
  ONE_POLE(pitch_lp_calibration_[1], hw_->cv[DaisyWhite::CV_4].Value(), 0.1f);
  modulations_[1]->note = pitch_lp_[1];
  
  ui_task_ = (ui_task_ + 1) % 3;
  switch (ui_task_) {
    case 0:
      UpdateLEDs();
      break;
    case 1:
      ReadAllSwitches();
      break;
    
    case 2:
      ProcessPotsHiddenParameters();
      break;

   
    
  }
  

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    const int octave = static_cast<int>(octave_[i] * 11.0f);
    if (octave == 0) {
      patch_[i]->note = -48.37f + transposition_[i] * 60.0f;
    } else if (octave == 9) {
      patch_[i]->note = 53.0f + fine_tune_[i] * 14.0f + 12.0f * static_cast<float>(
          octave_quantizer_.Process(0.5f * transposition_[i] + 0.5f) - 4);
    } else if (octave == 10) {
      semitone_[i] = QuantizeSemitone(transposition_[i] * 24.0f, semitone_[i]);
      patch_[i]->note = 60.0f + static_cast<float>(semitone_[i]);
    } else {
      semitone_[i] = QuantizeSemitone(transposition_[i] * 7.0f, semitone_[i]);
      patch_[i]->note = static_cast<float>(semitone_[i])
                        + static_cast<float>(octave) * 12.0f;
    }
  }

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
      hw_->SetRGBColor(rgb_idx,DaisyWhite::WHITE);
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

void Ui::PotsInit(int e1, int e2){
  for (size_t i = 0; i < NUM_ARPS; i++)
  {

    pots_[i == 0 ? DaisyWhite::KNOB_0 : DaisyWhite::KNOB_3].Init(
        &transposition_[i], &fine_tune_[i], 0.005f, 2.0f, -1.0f);
    pots_[i == 0 ? DaisyWhite::KNOB_4 : DaisyWhite::KNOB_7].Init(
        &patch_[i]->harmonics, &octave_[i], 0.005f, 1.0f, 0.0f);
    pots_[i == 0 ? DaisyWhite::KNOB_1 : DaisyWhite::KNOB_2].Init(
          &patch_[i]->decay, NULL ,0.01f,1.0f, 0.0f);
    pots_[i == 0 ? DaisyWhite::KNOB_8 : DaisyWhite::KNOB_11].Init(
          &patch_[i]->morph, NULL,0.01f ,1.0f, 0.0f);
    pots_[i == 0 ? DaisyWhite::KNOB_5 : DaisyWhite::KNOB_6].Init(
        &patch_[i]->timbre, NULL,0.01f, 1.0f, 0.0f);
    pots_[i == 0 ? DaisyWhite::KNOB_9 : DaisyWhite::KNOB_10].Init(
        &level[i], &pan[i],0.01f, 1.0f, 0.0f);

    patch_[i]->engine = i == 0 ? e1 : e2;
    patch_[i]->lpg_colour = static_cast<float>(0.5f) / 256.0f;

  }

}

void Ui::RandomState() {

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
    
  
    arp_[i]->arpsettings.scaleIdx = 0;
    arp_[i]->arpsettings.chordRepeats = 0;
    arp_[i]->arpsettings.chordDirection = 0;
    engineCounter_[i] = 0;
    
    for(int j = 0; j < arpSlots; j++)
    {
      arp_[i]->arpsettings.slotChordIdx[j] = 0;
    }
  }
         
}

}  // namespace plaits