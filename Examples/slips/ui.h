#ifndef SLIPS_UI_H_
#define SLIPS_UI_H_


#include "Settings.h"
#include "slipsSeq.h"
#include "../daisy_white.h"

namespace slips {

using namespace white;
using namespace daisy;




enum UiMode {
  UI_MODE_NORMAL,
  UI_MODE_CALIBRATION_C1,
  UI_MODE_CALIBRATION_C3,
  UI_MODE_CALIBRATION_OUTS,
};


class Ui {
 public:
  Ui() { }
  ~Ui() { }
  
  void Init(
      Settings* settings,
      SlipsSeq* slipsseq,
      DaisyWhite* hw);
  void Poll();

  
  void SaveAllSettings();


   bool readyToSaveSettings = false;
    bool readyToRestoreSettings = false;
  
  
 private:

  void StartCalibration();
  void CalibrateC1();
  void CalibrateC3();

  void ReadSwitches();
  void UpdateLeds();

  void LoadAllSettings();
  void SetStepLed(int step);
  void sendCvOutNote(float note);
  
  int ui_task_;
  float noteAdjust = 0;
  float noteCal = 0.5;


  System system_clock;

  uint32_t press_time_[2];
  UiMode mode_;

  DaisyWhite* hw_;
  Settings* settings_;
  SlipsSeq* slipsseq_;
  

};

}  // namespace slips

#endif  // SLIPS_UI_H_
