#include "ui.h"

#include <algorithm>



namespace slips {

const int32_t kLongPressDuration = 3000;

using namespace std;
using namespace white;

void Ui::Init(
    Settings* settings,
    SlipsSeq* slipsseq,
    DaisyWhite* hw) {
  //leds_.Init();
  //switches_.Init();
  
  settings_ = settings;
  slipsseq_ = slipsseq;
  hw_ = hw;

   LoadAllSettings();

  ui_task_ = 0;
  

  mode_ = UI_MODE_NORMAL;

}

void Ui::LoadAllSettings() {
  


}

void Ui::SaveAllSettings() {
  
  
}



void Ui::UpdateLeds() {

  hw_->ClearLeds();


  switch (mode_) {
    case UI_MODE_NORMAL:
      {
        hw_->SetRGBColor(hw_->RGB_LED_4,slipsseq_->eoc_pulse.process(1/hw_->AudioSampleRate()) ? hw_->GREEN : hw_->OFF);

		// set the segment lights
		for (int i = 0; i < MAX_STEPS; i++) {
			//lights[SEGMENT_LIGHTS + i].setBrightness(i == current_step ? 1.f : 0.f);
			SetStepLed(slipsseq_->current_step);
		}
      }
      break;
    
    case UI_MODE_CALIBRATION_C1:
      
      break;

    case UI_MODE_CALIBRATION_C3:
      
      break;
    case UI_MODE_CALIBRATION_OUTS:
		{
		hw_->SetRGBColor(hw_->RGB_LED_1,hw_->RED);
		hw_->SetGreenLeds(hw_->GREEN_D_LED_1,1.f);
		 }
      break;
    
  }
  
  hw_->UpdateLeds();
}


void Ui::StartCalibration() {
  mode_ = UI_MODE_CALIBRATION_C1;
}

void Ui::CalibrateC1() {
  
  mode_ = UI_MODE_CALIBRATION_C3;
}

void Ui::CalibrateC3() {
  
}


void Ui::ReadSwitches() {

  hw_->ProcessDigitalControls();
  //int s_pins[2] = {hw_->S4,hw_->S5};



      switch (mode_) {
          case UI_MODE_CALIBRATION_C1:
            CalibrateC1();
            break;
          case UI_MODE_CALIBRATION_C3:
            CalibrateC3();
            break;
          
          case UI_MODE_NORMAL:
            {
              // check if the generate input is high
	            if (hw_->SwitchRisingEdge(hw_->S8) || hw_->gate_in[1].Trig()) {
		            // generate a new sequence
		            slipsseq_->generate_sequence();
	            }

	            // check if the mod generate input is high
              //if (hw_->SwitchRisingEdge(hw_->S4)) {
              //  slipsseq_->generate_mod_sequence();
              //}

              if(!hw_->SwitchState(hw_->S1B)) {slipsseq_->eoc_loop_len = 0;}
	            if(!hw_->SwitchState(hw_->S1A)) {slipsseq_->eoc_loop_len = 3;}
	            if(hw_->SwitchState(hw_->S1B) && hw_->SwitchState(hw_->S1A)) {slipsseq_->eoc_loop_len = 1;}

				if (hw_->SwitchRisingEdge(hw_->S1)) {
		            mode_ = UI_MODE_CALIBRATION_OUTS;
					slipsseq_->isCvOutCal = true;
	            }
              
            }
            break;
			case UI_MODE_CALIBRATION_OUTS:
	 			{
					if (hw_->SwitchRisingEdge(hw_->S2)) {
						noteAdjust = noteAdjust + 0.005f;
					}
					if (hw_->SwitchRisingEdge(hw_->S3)) {
						noteAdjust = noteAdjust - 0.005f;
					}

					if (hw_->SwitchRisingEdge(hw_->S4)) {
						noteCal = noteCal + 0.5f;
						noteAdjust = 0;
					}
					if (hw_->SwitchRisingEdge(hw_->S5)) {
						noteCal = noteCal - 0.5f;
						noteAdjust = 0;
					}
					
					sendCvOutNote(noteCal + noteAdjust);
				}
            break;
          }
  }

void Ui::Poll() {


  ui_task_ = (ui_task_ + 1) % 2;
  switch (ui_task_) {
    case 0:
      UpdateLeds();
      break;
    
    case 1:
      ReadSwitches();
      break;
    case 2:
      
      break;
    case 3:
      
      break;
  }
  
}

void Ui::SetStepLed(int step) {
	if(step < 8) {
		hw_->SetRGBColor(hw_->RGB_LED_1,hw_->BLUE);
	} else if(step > 7 && step < 16){
		hw_->SetRGBColor(hw_->RGB_LED_2,hw_->BLUE);
	} else if(step > 15 && step < 24) {
		hw_->SetRGBColor(hw_->RGB_LED_3,hw_->BLUE);
	} else if(step > 23) {
		hw_->SetRGBColor(hw_->RGB_LED_4,hw_->BLUE);
	}
	switch (step)
	{
	case 0:
	case 8:
	case 16:
	case 24:
		hw_->SetGreenLeds(hw_->GREEN_LED_3,1.f);
		break;
	case 1:
	case 9:
	case 17:
	case 25:
		hw_->SetGreenLeds(hw_->GREEN_LED_4,1.f);
		break;
	case 2:
	case 10:
	case 18:
	case 26:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_3,1.f);
		break;
	case 3:
	case 11:
	case 19:
	case 27:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_4,1.f);
		break;
	case 4:
	case 12:
	case 20:
	case 28:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_6,1.f);
		break;
	case 5:
	case 13:
	case 21:
	case 29:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_5,1.f);
		break;
	case 6:
	case 14:
	case 22:
	case 30:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_2,1.f);
		break;
	case 7:
	case 15:
	case 23:
	case 31:
		hw_->SetGreenDirectLeds(hw_->GREEN_D_LED_1,1.f);
		break;
	}
}

void Ui::sendCvOutNote(float note) {
	hw_->SetCvOut1((note) * 833.0f);
}
  
}  // namespace slips
