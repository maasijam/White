#ifndef NIMBUS_SETTINGS_H_
#define NIMBUS_SETTINGS_H_


#include "../../daisy_white.h"

namespace nimbus {

using namespace daisy;
using namespace white;

#define FLASH_BLOCK 4096




struct State {

  State() : 
  playback(0),
  quality(0)  {}

  
  int playback;
  int quality;
  


  /**@brief checks sameness */
    bool operator==(const State &rhs)
    {
        
            if(playback != rhs.playback)
            {
                return false;
            } else if(quality != rhs.quality)
            {
                return false;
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
    CalibrationData() : warp_scale(60.f), warp_offset(0.f) {}
    float warp_scale, warp_offset;
        

    /** @brief checks sameness */
    bool operator==(const CalibrationData &rhs)
    {
        if(warp_scale != rhs.warp_scale)
        {
            return false;
        }
        else if(warp_offset != rhs.warp_offset)
        {
            return false;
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

    bool cal_save_flag_;  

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
  DaisyWhite* hw_;
  

};

}  // namespace nimbus

#endif  // NIMBUS_SETTINGS_H_