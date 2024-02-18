#include "settings.h"

#include <algorithm>


namespace slips {

using namespace std;
using namespace daisy;

void Settings::Init(DaisyWhite* hw) {
  hw_ = hw;
  
  

}



 /** @brief Sets the cv offset from an externally array of data */
inline void Settings::SetCalibrationData(CalibrationData cal_data)
{
    calibration_data_ = cal_data;
    
      
}

/** @brief Sets the cv offset from an externally array of data */
inline void Settings::GetCalibrationData(CalibrationData &cal_data)
{
    cal_data = calibration_data_;
       
}


/** @brief Loads and sets settings data */
void Settings::LoadCalibration()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    CalibrationData &cal_data = cal_storage.GetSettings();
    SetCalibrationData(cal_data);
        
}



void Settings::SaveCalibration()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    CalibrationData &cal_data = cal_storage.GetSettings();
    
    GetCalibrationData(cal_data);
   
    cal_storage.Save();
    
}

}  // namespace rings
