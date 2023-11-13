#include "ui.h"

#include <algorithm>

//#include "stmlib/dsp/dsp.h"
//#include "stmlib/system/system_clock.h"

namespace nimbus {
  
using namespace std;
//using namespace stmlib;
using namespace white;

static const int32_t kLongPressTime = 1500;
static const int32_t kLongCalPressTime = 3000;



void Ui::Init(GranularProcessorClouds* processor,
              Settings* settings, 
              DaisyWhite* hw) {
  hw_ = hw;
  settings_ = settings;
  ui_task_ = 0;
  processor_ = processor;

  LoadState();
  //LoadCal();
  processor_->set_playback_mode(static_cast<PlaybackMode>(pressPlayMode));
  processor_->set_quality(pressQualiMode);
  
}

void Ui::LoadState() {
  const State& state = settings_->state();
  
    pressPlayMode = state.playback;
    pressQualiMode = state.quality;
             
}


void Ui::SaveState() {
  State* state = settings_->mutable_state();
  
    state->playback = pressPlayMode;
    state->quality = pressQualiMode;
   
  settings_->SaveState();
}

void Ui::LoadCal() {
  const CalibrationData& cal = settings_->cal();
  scale = cal.warp_scale;
  offset = cal.warp_offset;
  
  SetWarpCalData(scale, offset);
         
}

void Ui::SaveCal() {
  CalibrationData* cal = settings_->mutable_cal();
  cal->warp_scale = scale;
  cal->warp_offset = offset;
  
  
  settings_->SaveCalibrationData();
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
          
            auto currentPlaybackMode = processor_->playback_mode();

            hw_->SetGreenLeds(
                hw_->GREEN_LED_3,
                currentPlaybackMode == PLAYBACK_MODE_GRANULAR ? 1.f : 0.f);
            hw_->SetGreenLeds(
                hw_->GREEN_LED_4,
                currentPlaybackMode == PLAYBACK_MODE_STRETCH ? 1.f : 0.f);
            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_1,
                currentPlaybackMode == PLAYBACK_MODE_LOOPING_DELAY ? 1.f : 0.f);
            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_2,
                currentPlaybackMode == PLAYBACK_MODE_SPECTRAL ? 1.f : 0.f);

            auto currentPlaybackQuality = processor_->quality();

            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_3,
                currentPlaybackQuality == PLAYBACK_QUAL_16B_ST ? 1.f : 0.f);
            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_4,
                currentPlaybackQuality == PLAYBACK_QUAL_16B_MO ? 1.f : 0.f);
            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_5,
                currentPlaybackQuality == PLAYBACK_QUAL_8B_ST ? 1.f : 0.f);
            hw_->SetGreenDirectLeds(
                hw_->GREEN_D_LED_6,
                currentPlaybackQuality == PLAYBACK_QUAL_8B_MO ? 1.f : 0.f);


            hw_->SetRGBColor(hw_->RGB_LED_1, processor_->frozen() ? hw_->GREEN : hw_->OFF);
            hw_->SetRGBColor(hw_->RGB_LED_2, is_silenced ? hw_->GREEN : hw_->OFF);
            hw_->SetRGBColor(hw_->RGB_LED_3, is_bypassed ? hw_->GREEN : hw_->OFF);
            hw_->SetRGBColor(hw_->RGB_LED_4, is_shifted ? hw_->GREEN : hw_->OFF);
          
        }
        break;
      
        
      case UI_MODE_CALIBRATION_C1:
        if (pwm_counter < triangle) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::ORANGE);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::ORANGE);
        }
        break;

      case UI_MODE_CALIBRATION_C3:
        if (pwm_counter < triangle) {
          hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::TURQ);
          hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::TURQ);
        }
        break;


      case UI_MODE_CALIBRATION_FINISH:
          
            hw_->SetRGBColor(DaisyWhite::RGB_LED_1,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_2,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_3,DaisyWhite::GREEN);
            hw_->SetRGBColor(DaisyWhite::RGB_LED_4,DaisyWhite::GREEN);

        break;

    case UI_MODE_RESTORE:
        if (pwm_counter < triangle) {
          for (int j = 0; j < kNumLEDs; ++j) {
            hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(j),DaisyWhite::RED);
          }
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
 
  hw_->UpdateLeds();
}



void Ui::ReadSwitches() {
    hw_->ProcessDigitalControls();
  int sw_pins[kNumSWs] = {hw_->S1,hw_->S2,hw_->S3,hw_->S4,hw_->S5,hw_->S6,hw_->S7,hw_->S8};
  
   
  
    switch (mode_) {
      case UI_MODE_NORMAL:
        {
           
            
                processor_->set_playback_mode(static_cast<PlaybackMode>(pressPlayMode));
                processor_->set_quality(pressQualiMode);

                if (hw_->SwitchRisingEdge(hw_->S2)) 
                {
                    pressPlayMode++;
                    if(pressPlayMode == PLAYBACK_MODE_LAST) {
                        pressPlayMode = PLAYBACK_MODE_GRANULAR;
                    }
                    readyToSaveState = true;
                }
                if (hw_->SwitchRisingEdge(hw_->S3)) 
                {
                    pressPlayMode--;
                    if(pressPlayMode < PLAYBACK_MODE_GRANULAR) {
                        pressPlayMode = PLAYBACK_MODE_SPECTRAL;
                    }
                    readyToSaveState = true;
                }
                if (hw_->SwitchRisingEdge(hw_->S6)) 
                {
                    pressQualiMode++;
                    if(pressQualiMode > PLAYBACK_QUAL_8B_MO) {
                        pressQualiMode = PLAYBACK_QUAL_16B_ST;
                    }
                    readyToSaveState = true;
                }
                if (hw_->SwitchRisingEdge(hw_->S7)) 
                {
                    pressQualiMode--;
                    if(pressQualiMode < PLAYBACK_QUAL_16B_ST) {
                        pressQualiMode = PLAYBACK_QUAL_8B_MO;
                    }
                    readyToSaveState = true;
                }

                if (hw_->SwitchRisingEdge(hw_->S1)) 
                {
                    is_frozen_by_button = !is_frozen_by_button;
                    processor_->ToggleFreeze();
                
                }
                
                if (hw_->SwitchRisingEdge(hw_->S4)) 
                {
                    is_silenced = !is_silenced;
                    processor_->set_silence(is_silenced);
                    
                }

                if (hw_->SwitchRisingEdge(hw_->S5)) 
                {
                    is_bypassed = !is_bypassed;
                    processor_->set_bypass(is_bypassed);
                    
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

                if (press_time_[7] >= kLongPressTime) 
                {
                    //is_shifted = !is_shifted;
                    readyToRestore = true;
                    mode_ = UI_MODE_RESTORE;
                }
           
            
                   
        }
        break;
            
      
      case UI_MODE_CALIBRATION_C1:
        
        
          if (hw_->SwitchRisingEdge(hw_->S1)) {
            press_time_[0] = 0;
            ignore_release_[0] = true;
            CalibrateC1();
            break;
          }
        
        break;
        
      case UI_MODE_CALIBRATION_C3:
        
          if (hw_->SwitchRisingEdge(hw_->S1)) {
            press_time_[0] = 0;
            ignore_release_[0] = true;
            CalibrateC3();
            break;
          }
       
        break;

      case UI_MODE_CALIBRATION_FINISH:
        
          if (hw_->SwitchRisingEdge(hw_->S8) || hw_->SwitchRisingEdge(hw_->S1)) {
              press_time_[0] = press_time_[7] = 0;
              ignore_release_[0] = ignore_release_[7] = true;
              
              mode_ = UI_MODE_NORMAL;
              break;
            }
        
        
        break;
    
    case UI_MODE_RESTORE:
        for (int j = 0; j < kNumSWs; ++j) {
          if (hw_->SwitchRisingEdge(sw_pins[j])) {
            press_time_[j] = 0;
            ignore_release_[j] = true;
            mode_ = UI_MODE_NORMAL;
          }
        }
        break;
      
      case UI_MODE_ERROR:
        for (int j = 0; j < kNumSWs; ++j) {
          if (hw_->SwitchRisingEdge(sw_pins[j])) {
            press_time_[j] = 0;
            ignore_release_[j] = true;
            mode_ = UI_MODE_NORMAL;
          }
        }
        break;
    }

};



void Ui::Poll() {


  
  ui_task_ = (ui_task_ + 1) % 3;
  switch (ui_task_) {
    case 0:
      UpdateLEDs();
      break;
    case 1:
      ReadSwitches();
      break;
    
    case 2:
      
      break;

    
  }
  
}


void Ui::StartCalibration() {
  mode_ = UI_MODE_CALIBRATION_C1;
}

void Ui::CalibrateC1() {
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
  CalibrateV1(pitch_lp_calibration);
  mode_ = UI_MODE_CALIBRATION_C3;
}

void Ui::CalibrateC3() {
  CalibrateV3(pitch_lp_calibration);
    if(settings_->ReadyToSaveCal()) {
       mode_ = UI_MODE_CALIBRATION_FINISH;
    } else {
      mode_ = UI_MODE_ERROR;
    }
}

}  // namespace nimbus