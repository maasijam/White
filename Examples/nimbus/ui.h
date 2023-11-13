#ifndef NIMBUS_UI_H_
#define NIMBUS_UI_H_



#include "../../daisy_white.h"
#include "settings.h"
#include "dsp/granular_processor.h"



namespace nimbus {

using namespace daisy;
using namespace white;


const int kNumNormalizedChannels = 3;
const int kProbeSequenceDuration = 32;
const int kNumLEDs = 4;
const int kNumSWs = 8;
const int kNumEngines = 3;

enum UiMode {
  UI_MODE_NORMAL,
  UI_MODE_CALIBRATION_C1,
  UI_MODE_CALIBRATION_C3,
  UI_MODE_CALIBRATION_FINISH,
  UI_MODE_RESTORE,
  UI_MODE_ERROR
};

enum
{
    PLAYBACK_QUAL_16B_ST = 0,
    PLAYBACK_QUAL_16B_MO = 1,
    PLAYBACK_QUAL_8B_ST  = 2,
    PLAYBACK_QUAL_8B_MO  = 3,
};

class Ui {
 public:
  Ui() { }
  ~Ui() { }
  
  void Init(GranularProcessorClouds* processor,
            Settings* settings, 
            DaisyWhite* hw);
  
  void Poll();
   
  
  void SaveCalibrationData();
  void SaveState();
  void SaveCal();

  void StartCalibration();
  void CalibrateC1();
  void CalibrateC3();
 
  

  bool readyToSaveState = false;
  bool readyToRestore = false;

  float lfovalue;


  
 private:
  void UpdateLEDs();
  void ReadSwitches();
  void LoadState();
  void LoadCal();
   

  //void LoadStateData();


    
  UiMode mode_;

  
  int ui_task_;



  DaisyWhite* hw_;

  float pitch_lp;
  float pitch_lp_calibration;
  
  Settings* settings_;
  GranularProcessorClouds* processor_;




  int press_time_[kNumSWs];
  bool ignore_release_[kNumSWs];


    /** @brief called during a customized calibration UI to record the 1V value */
    inline void CalibrateV1(float v1) { warp_v1_ = v1; }

    /** @brief called during a customized calibration UI to record the 3V value 
     *         and set that calibraiton has completed and can be saved. 
     */
    inline void CalibrateV3(float v3)
    {
        warp_v3_ = v3;
        voct_cal.Record(warp_v1_, warp_v3_);
        settings_->cal_save_flag_ = true;
    }



    /** @brief Sets the calibration data for 1V/Octave over Warp CV 
     *  typically set after reading stored data from external memory.
     */
    inline void SetWarpCalData(float scale, float offset)
    {
        voct_cal.SetData(scale, offset);
    }

    /** @brief Gets the current calibration data for 1V/Octave over Warp CV 
     *  typically used to prepare data for storing after successful calibration
     */
    inline void GetWarpCalData(float &scale, float &offset)
    {
        voct_cal.GetData(scale, offset);
    }


    /** @brief Sets the cv offset from an externally array of data */
    inline void SetCvOffsetData(float *data)
    {
        for(int i = 0; i < hw_->CV_LAST; i++)
        {
            cv_offsets_[i] = data[i];
        }
    }

    /** @brief Fills an array with the offset data currently being used */
    inline void GetCvOffsetData(float *data)
    {
        for(int i = 0; i < hw_->CV_LAST; i++)
        {
            data[i] = cv_offsets_[i];
        }
    }

    /** @brief Return a MIDI note number value from -60 to 60 corresponding to 
     *      the -5V to 5V input range of the Warp CV input.
     */
    inline float GetWarpVoct()
    {
        return voct_cal.ProcessInput(hw_->cv[hw_->CV_0].Value());
    }
    


  
  /** Cal data */
  float                  warp_v1_, warp_v3_;
  daisy::VoctCalibration voct_cal;
  float                  cv_offsets_[DaisyWhite::CV_LAST];
  float                   scale;
  float                   offset;

    int pwm_counter_;
    bool is_silenced, is_bypassed, is_shifted, is_frozen_by_button, is_frozen_by_cv;
    int          pressPlayMode;
    int          pressQualiMode;
  
};

}  // namespace plaits

#endif  // NIMBUS_UI_H_
