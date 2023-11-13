#include "settings.h"

#include <algorithm>


namespace nimbus {

using namespace std;
using namespace daisy;
using namespace white;

void Settings::Init(DaisyWhite* hw) {
  hw_ = hw; 
  //LoadCalibrationData();
  LoadState();
}

 /** @brief Sets the cv offset from an externally array of data */
inline void Settings::SetStateData(State state_data)
{
    state_ = state_data;
      
}



/** @brief Sets the cv offset from an externally array of data */
inline void Settings::GetStateData(State &state_data)
{
    state_data = state_;
       
}

/** @brief Sets the cv offset from an externally array of data */
inline void Settings::SetWarpCalData(CalibrationData cal_data)
{
    cal_ = cal_data;
      
}



/** @brief Sets the cv offset from an externally array of data */
inline void Settings::GetWarpCalData(CalibrationData &cal_data)
{
    cal_data = cal_;
       
}


/** @brief Loads and sets settings data */
void Settings::LoadState()
{
    daisy::PersistentStorage<State> state_storage(hw_->seed.qspi);
    State default_state;
    state_storage.Init(default_state, FLASH_BLOCK*2);
    State &state_data = state_storage.GetSettings();
    SetStateData(state_data);
        
}



void Settings::SaveState()
{
    daisy::PersistentStorage<State> state_storage(hw_->seed.qspi);
    State default_settings;
    state_storage.Init(default_settings, FLASH_BLOCK*2);
    State &state_data = state_storage.GetSettings();
    
    GetStateData(state_data);
   
    state_storage.Save();
    
}

void Settings::RestoreState()
{
    daisy::PersistentStorage<State> settings_storage(hw_->seed.qspi);
    State default_settings;
    settings_storage.Init(default_settings, FLASH_BLOCK*2);
    settings_storage.RestoreDefaults();
    State &settings_data = settings_storage.GetSettings();
    SetStateData(settings_data);
    
}

void Settings::RestoreCal()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    cal_storage.RestoreDefaults();
    CalibrationData &cal_data = cal_storage.GetSettings();
    SetWarpCalData(cal_data);
    
}

/** @brief Loads and sets calibration data */
void Settings::LoadCalibrationData()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData                           default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    CalibrationData &cal_data = cal_storage.GetSettings();
    SetWarpCalData(cal_data);
}

/** @brief Loads and sets calibration data */
void Settings::SaveCalibrationData()
{
    daisy::PersistentStorage<CalibrationData> cal_storage(hw_->seed.qspi);
    CalibrationData                           default_cal;
    cal_storage.Init(default_cal, FLASH_BLOCK);
    CalibrationData &cal_data = cal_storage.GetSettings();
    GetWarpCalData(cal_data);
    cal_storage.Save();
    ClearSaveCalFlag();
}

}  // namespace plaits