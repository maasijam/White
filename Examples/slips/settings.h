#ifndef SLIPS_SETTINGS_H_
#define SLIPS_SETTINGS_H_


#include "../daisy_white.h"

namespace slips {

using namespace white;

#define FLASH_BLOCK 4096

struct CalibrationData {

  CalibrationData() : pitch_scale(60.f), pitch_offset(0.f), offset{0.f} {}
  float pitch_offset, pitch_scale;
  float offset[DaisyWhite::CV_LAST];

  /** @brief checks sameness */
    bool operator==(const CalibrationData &rhs)
    {
        if(pitch_scale != rhs.pitch_scale)
        {
            return false;
        }
        else if(pitch_offset != rhs.pitch_offset)
        {
            return false;
        }
        else
        {
            for(int i = 0; i < DaisyWhite::CV_LAST; i++)
            {
                if(offset[i] != rhs.offset[i])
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
  void SaveCalibration();
  void LoadCalibration();


    /** @brief Sets the cv offset from an externally array of data */
  inline void SetCalibrationData(CalibrationData caldata);

  /** @brief Sets the cv offset from an externally array of data */
  inline void GetCalibrationData(CalibrationData &caldata);
  
  inline CalibrationData* mutable_calibration_data() {
    return &calibration_data_;
  }

  inline CalibrationData& calibration_data() {
    return calibration_data_;
  }
  
 private:

  CalibrationData calibration_data_;
  DaisyWhite* hw_;

};

}  // namespace rings

#endif  // RINGS_SETTINGS_H_
