#include "../../daisy_white.h"
#include "daisysp.h"
#include "granular_processor.h"

//#define SHOW_KNOB_VALUES
#define TOGGLE_FREEZE_ON_HIGH //as opposed to Freezing only while the gate is open

#define AUDIO_BLOCK_SIZE 32 //DO NOT CHANGE!

#define MAIN_LOOP_DELAY 6                      //milliseconds
#define LED_UPDATE_DELAY 5  
#define CV_FREEZE_UPDATE_DEBOUNCE_INTERVAL 500 //milliseconds
#define CV_FREEZE_TRIGGER_THRESHOLD 0.65f //TODO: make these last 2 parameters

#define NUM_KNOBS 9
#define NUM_PARAMS 9


#define KNOB_CHANGE_TOLERANCE .001f
#define KNOB_CATCH_TOLERANCE .075f

#define PARAM_BUFFER_SIZE 8

using namespace daisysp;
using namespace daisy;
using namespace white;

enum DEVICE_STATE
{
    RUNNING,
    CV_MAPPING,
};


enum
{
    PLAYBACK_QUAL_16B_ST = 0,
    PLAYBACK_QUAL_16B_MO = 1,
    PLAYBACK_QUAL_8B_ST  = 2,
    PLAYBACK_QUAL_8B_MO  = 3,
};


enum MAPPABLE_CVS
{
    NONE,
    CV2,
    CV3,
    CV4,
};

inline float Constrain(float var, float min, float max)
{
    if(var < min)
    {
        var = min;
    }
    else if(var > max)
    {
        var = max;
    }
    return var;
}

class ParamControl
{
  public:
    ParamControl() {}
    ~ParamControl() {}

    void Init(AnalogControl* knob,
              bool           shifted,
              bool           has_alternate,
              Parameters*    params,
              int            param_num,
              MAPPABLE_CVS   mapped_cv = NONE)
    {
        knob_             = knob;
        shifted_          = shifted;
        has_alternate_    = has_alternate;
        params_           = params;
        param_num_        = param_num;
        param_val_        = 0.5f;
        mapped_cv_        = mapped_cv;
        knob_val_         = 0.f;
        knob_val_changed_ = false;
    }

    bool HasParamChanged() { return param_val_changed_; }
    bool HasKnobChanged() { return knob_val_changed_; }
    bool HasAlternate() { return has_alternate_; }

    bool ControlChange(float newval, bool catch_val = true)
    {
        auto delta = fabsf(newval - param_val_);
        auto ret
            = delta > KNOB_CHANGE_TOLERANCE && delta < KNOB_CATCH_TOLERANCE;

        if(ret)
        {
            param_val_         = newval;
            param_val_changed_ = true;

#ifdef SHOW_KNOB_VALUES
            snprintf(val_str, PARAM_BUFFER_SIZE, "%d", int(param_val_ * 100));
#endif
        }
        else
        {
            param_val_changed_ = false;
        };
        return ret;
    }

    float       GetValue() { return param_val_; }
    char*       GetValueAsString() { return val_str; }
    int         GetParamNum() { return param_num_; }
    bool        IsShifted() { return shifted_; }


    MAPPABLE_CVS GetMappedCV() { return mapped_cv_; }
    void         SetMappedCV(MAPPABLE_CVS mapped_cv) { mapped_cv_ = mapped_cv; }

    void Process()
    {
        float val;

        auto new_knob_val = knob_->Process();
        knob_val_changed_
            = fabsf(new_knob_val - knob_val_) > KNOB_CHANGE_TOLERANCE;
        knob_val_ = new_knob_val;

        if(mapped_cv_ == NONE)
        {
            val = new_knob_val;

            if(!ControlChange(val))
            {
                return;
            }
        }
        else
        {
            //Ignore the knob setting if parameter is mapped to a CV since param_val will be set by the CV
            //TODO: Use the knob as an offset to the incoming CV value
            val = param_val_;
        }

        switch(param_num_)
        {
            case 0: params_->position = val; break;
            case 1: params_->size = val; break;
            case 2:
                params_->pitch = powf(9.798f * (val - .5f), 2.f);
                params_->pitch *= val < .5f ? -1.f : 1.f;
                break;
            case 3: params_->density = val; break;
            case 4: params_->texture = val; break;
            case 5: params_->dry_wet = val; break;
            case 6: params_->stereo_spread = val; break;
            case 7: params_->feedback = val; break;
            case 8: params_->reverb = val; break;
        }
    }

  private:
    AnalogControl* knob_;
    bool           shifted_;
    bool           has_alternate_;
    Parameters*    params_;
    int            param_num_;
    float          param_val_;
    bool           param_val_changed_;
    float          knob_val_;
    bool           knob_val_changed_;
    char           val_str[PARAM_BUFFER_SIZE];

    MAPPABLE_CVS mapped_cv_;
};

GranularProcessorClouds processor;
DaisyWhite             hw;

// Pre-allocate big blocks in main memory and CCM. No malloc here.
uint8_t block_mem[118784];
uint8_t block_ccm[65536 - 128];


bool         param_val_changed_;
ParamControl param_controls[NUM_PARAMS];
Parameters*  parameters;
DEVICE_STATE current_device_state = RUNNING;
MAPPABLE_CVS currently_mapping_cv = NONE;
bool         can_map[4]           = {true};
int          led_update_gate = 0;
int          pressPlayMode = 0;
int          pressQualiMode = 0;

bool is_silenced, is_bypassed, is_shifted, is_frozen_by_button, is_frozen_by_cv;


uint32_t last_freeze_cv_update;

void Controls();
void UpdLEDs();
void ProcessButtons();

int Mod(int n, int m)
{
    return ((n % m) + m) % m;
}

void AudioCallback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                    size)
{
    
    Controls();

    FloatFrame input[size];
    FloatFrame output[size];

    for(size_t i = 0; i < size; i++)
    {
        input[i].l  = in[0][i] * .5f;
        input[i].r  = in[1][i] * .5f;
        output[i].l = output[i].r = 0.f;
    }

    processor.Process(input, output, size);

    for(size_t i = 0; i < size; i++)
    {
        out[0][i]       = output[i].l;
        out[1][i]       = output[i].r;
    }

}

void InitParams()
{
    param_controls[0].Init(&hw.knob[0],
                           false,
                           false,
                           parameters,
                           0);

    param_controls[1].Init(&hw.knob[1],
                           false,
                           false,
                           parameters,
                           1);

    param_controls[2].Init(&hw.knob[2],
                           false,
                           false,
                           parameters,
                           2);

    param_controls[3].Init(&hw.knob[3],
                           false,
                           false,
                           parameters,
                           3);

    param_controls[4].Init(&hw.knob[4],
                           false,
                           false,
                           parameters,
                           4);

    param_controls[5].Init(&hw.knob[5],
                           false,
                           false,
                           parameters,
                           5);

    param_controls[6].Init(&hw.knob[6],
                           false,
                           false,
                           parameters,
                           6);

    param_controls[7].Init(&hw.knob[7],
                           false,
                           false,
                           parameters,
                           7);

    param_controls[8].Init(&hw.knob[8],
                           false,
                           false,
                           parameters,
                           8);
}

int main(void)
{
    hw.Init();
    hw.SetAudioBlockSize(AUDIO_BLOCK_SIZE);
    float sample_rate = hw.AudioSampleRate();

    //init the luts
    InitResources(sample_rate);

    processor.Init(sample_rate,
                   block_mem,
                   sizeof(block_mem),
                   block_ccm,
                   sizeof(block_ccm));

    parameters = processor.mutable_parameters();

    processor.set_playback_mode(PLAYBACK_MODE_GRANULAR);
    processor.set_quality(0);

    InitParams();

    hw.ClearLeds();
    hw.UpdateLeds();

    //Process all params once to set inital state
    for(int i = NUM_PARAMS - 1; i >= 0; i--)
    {
        param_controls[i].Process();
    }

    
    //Delay for a second to show the splash screen
    System::Delay(1000);

    hw.StartAdc();
    hw.StartAudio(AudioCallback);

    while(1)
    {
        processor.Prepare();

        //Since we dont need to update the UI on every execution of the loop only update every nth iteration
        led_update_gate
            = Mod(led_update_gate + 1, LED_UPDATE_DELAY);
        if(led_update_gate == LED_UPDATE_DELAY - 1)
        {
            UpdLEDs();
        }

        //And we probably dont need to call Prepare so often so we can sleep a bit
        System::Delay(MAIN_LOOP_DELAY);
    }
}



void UpdLEDs()
{
    hw.ClearLeds();

    auto currentPlaybackMode = processor.playback_mode();

    hw.SetGreenLeds(
        hw.GREEN_LED_3,
        currentPlaybackMode == PLAYBACK_MODE_GRANULAR ? 1.f : 0.f);
    hw.SetGreenLeds(
        hw.GREEN_LED_4,
        currentPlaybackMode == PLAYBACK_MODE_STRETCH ? 1.f : 0.f);
    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_1,
        currentPlaybackMode == PLAYBACK_MODE_LOOPING_DELAY ? 1.f : 0.f);
    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_2,
        currentPlaybackMode == PLAYBACK_MODE_SPECTRAL ? 1.f : 0.f);

    auto currentPlaybackQuality = processor.quality();

    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_3,
        currentPlaybackQuality == PLAYBACK_QUAL_16B_ST ? 1.f : 0.f);
    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_4,
        currentPlaybackQuality == PLAYBACK_QUAL_16B_MO ? 1.f : 0.f);
    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_5,
        currentPlaybackQuality == PLAYBACK_QUAL_8B_ST ? 1.f : 0.f);
    hw.SetGreenDirectLeds(
        hw.GREEN_D_LED_6,
        currentPlaybackQuality == PLAYBACK_QUAL_8B_MO ? 1.f : 0.f);

    /*field.led_driver.SetLed(LED_MAP_CV_2,
                            current_device_state == CV_MAPPING
                                    && currently_mapping_cv == CV2
                                ? 1.f
                                : 0.f);
    field.led_driver.SetLed(LED_MAP_CV_3,
                            current_device_state == CV_MAPPING
                                    && currently_mapping_cv == CV3
                                ? 1.f
                                : 0.f);
    field.led_driver.SetLed(LED_MAP_CV_4,
                            current_device_state == CV_MAPPING
                                    && currently_mapping_cv == CV4
                                ? 1.f
                                : 0.f);*/

    hw.SetRGBColor(hw.RGB_LED_1, processor.frozen() ? hw.GREEN : hw.OFF);
    hw.SetRGBColor(hw.RGB_LED_2, is_silenced ? hw.GREEN : hw.OFF);
    hw.SetRGBColor(hw.RGB_LED_3, is_bypassed ? hw.GREEN : hw.OFF);
    hw.SetRGBColor(hw.RGB_LED_4, is_shifted ? hw.GREEN : hw.OFF);

    hw.UpdateLeds();
}

void ProcessParam(ParamControl& pc, bool auto_page_change)
{
    pc.Process();

    switch(current_device_state)
    {
        case RUNNING:
            if(pc.HasKnobChanged())
            {
                //If control is mapped to CV then don't change the page when its value is changed
                if(pc.GetMappedCV() == NONE && auto_page_change)
                {
                    
                }
            }
            break;

        case CV_MAPPING:
            if(can_map[currently_mapping_cv] == true)
            {
                //The knob has changed from the last iteration so we are mapping
                if(pc.HasKnobChanged())
                {
                    //If control has not been mapped yet or mapped to another CV then map it to the new CV
                    if(pc.GetMappedCV() != currently_mapping_cv)
                    {
                        pc.SetMappedCV(currently_mapping_cv);
                        //Only allow one mapping action per key press
                        can_map[currently_mapping_cv] = false;
                    }
                    else
                    {
                        //If the control is already mapped and the knob has been moved then unmap it
                        pc.SetMappedCV(NONE);
                        //Only allow one mapping action per key press
                        can_map[currently_mapping_cv] = false;
                    }
                }
            }
            break;

        default: break;
    }
}

void ProcessParams(bool auto_page_change = true)
{
    for(int i = NUM_PARAMS - 1; i >= 0; i--)
    {
        if((is_shifted
            && (param_controls[i].IsShifted()
                || !param_controls[i].HasAlternate()))
           || (!is_shifted && !param_controls[i].IsShifted()))
        {
            ProcessParam(param_controls[i], auto_page_change);
        }
    }
}

void ProcessButtons()
{
    /*if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_QUAL_16B_ST))
    {
        processor.set_quality(PLAYBACK_QUAL_16B_ST);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_QUAL_16B_MO))
    {
        processor.set_quality(PLAYBACK_QUAL_16B_MO);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_QUAL_8B_ST))
    {
        processor.set_quality(PLAYBACK_QUAL_8B_ST);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_QUAL_8B_MO))
    {
        processor.set_quality(PLAYBACK_QUAL_8B_MO);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_MODE_GRANULAR))
    {
        processor.set_playback_mode(PLAYBACK_MODE_GRANULAR);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_MODE_STRETCH))
    {
        processor.set_playback_mode(PLAYBACK_MODE_STRETCH);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_MODE_LOOPING_DELAY))
    {
        processor.set_playback_mode(PLAYBACK_MODE_LOOPING_DELAY);
        
    }

    if(field.KeyboardRisingEdge(BUTTON_PLAYBACK_MODE_SPECTRAL))
    {
        processor.set_playback_mode(PLAYBACK_MODE_SPECTRAL);
        
    }*/
    processor.set_playback_mode(static_cast<PlaybackMode>(pressPlayMode));
    processor.set_quality(pressQualiMode);

    if (hw.SwitchRisingEdge(hw.S2)) 
    {
        pressPlayMode++;
        if(pressPlayMode == PLAYBACK_MODE_LAST) {
            pressPlayMode = PLAYBACK_MODE_GRANULAR;
        }
    }
    if (hw.SwitchRisingEdge(hw.S3)) 
    {
        pressPlayMode--;
        if(pressPlayMode < PLAYBACK_MODE_GRANULAR) {
            pressPlayMode = PLAYBACK_MODE_SPECTRAL;
        }
    }
    if (hw.SwitchRisingEdge(hw.S6)) 
    {
        pressQualiMode++;
        if(pressQualiMode > PLAYBACK_QUAL_8B_MO) {
            pressQualiMode = PLAYBACK_QUAL_16B_ST;
        }
    }
    if (hw.SwitchRisingEdge(hw.S7)) 
    {
        pressQualiMode--;
        if(pressQualiMode < PLAYBACK_QUAL_16B_ST) {
            pressQualiMode = PLAYBACK_QUAL_8B_MO;
        }
    }

     if (hw.SwitchRisingEdge(hw.S1)) 
    {
        is_frozen_by_button = !is_frozen_by_button;
        processor.ToggleFreeze();
       
    }
    
    if (hw.SwitchRisingEdge(hw.S4)) 
    {
        is_silenced = !is_silenced;
        processor.set_silence(is_silenced);
        
    }

    if (hw.SwitchRisingEdge(hw.S5)) 
    {
        is_bypassed = !is_bypassed;
        processor.set_bypass(is_bypassed);
        
    }

    if (hw.SwitchRisingEdge(hw.S8)) 
    {
        is_shifted = !is_shifted;
        
    }
/*
    if(field.sw[0].RisingEdge())
    {
        
    }

    if(field.sw[1].RisingEdge())
    {
        
    }

    if(field.KeyboardRisingEdge(BUTTON_MAP_CV_2))
    {
        current_device_state = CV_MAPPING;
        currently_mapping_cv = CV2;
        can_map[CV2]         = true;
        
    }

    if(field.KeyboardFallingEdge(BUTTON_MAP_CV_2))
    {
        current_device_state = RUNNING;
        currently_mapping_cv = NONE;
    }

    if(field.KeyboardRisingEdge(BUTTON_MAP_CV_3))
    {
        current_device_state = CV_MAPPING;
        currently_mapping_cv = CV3;
        can_map[CV3]         = true;
        
    }

    if(field.KeyboardFallingEdge(BUTTON_MAP_CV_3))
    {
        current_device_state = RUNNING;
        currently_mapping_cv = NONE;
    }

    if(field.KeyboardRisingEdge(BUTTON_MAP_CV_4))
    {
        current_device_state = CV_MAPPING;
        currently_mapping_cv = CV4;
        can_map[CV4]         = true;
        
    }

    if(field.KeyboardFallingEdge(BUTTON_MAP_CV_4))
    {
        current_device_state = RUNNING;
        currently_mapping_cv = NONE;
    }

    processor.set_silence(is_silenced);
    processor.set_bypass(is_bypassed);*/
}

void ProcessGatesTriggersCv()
{
    //Using CV1 in as a gate to freeze and unfreeze the processor
    //0.7f should map to 3.5 volts for HIGH state
    //Debounced
    if(!is_frozen_by_button)
    {
#ifdef TOGGLE_FREEZE_ON_HIGH
        //Has the debounce interval elapsed? If not then we just disregard this value
        if(System::GetNow()
           > last_freeze_cv_update + CV_FREEZE_UPDATE_DEBOUNCE_INTERVAL)
        {
            auto  cv1               = hw.GetCv(hw.CV_0);
            float new_freeze_cv_val = cv1->Process();
            if(new_freeze_cv_val > CV_FREEZE_TRIGGER_THRESHOLD)
            {
                //Toggle freeze for the processor if the gate is held high
                is_frozen_by_cv    = !is_frozen_by_cv;
                parameters->freeze = is_frozen_by_cv;
            }
            last_freeze_cv_update = System::GetNow();
        }
#else
        auto  cv1               = field.GetCv(field.CV_1);
        float new_freeze_cv_val = cv1->Process();
        //Only freeze the processor while the gate is held high
        parameters->freeze = is_frozen_by_cv
            = (new_freeze_cv_val > GATE_TRIGGER_THRESHOLD);
#endif
    }
    else
    {
        is_frozen_by_cv = false;
    }

    parameters->trigger = hw.gate_in[0].Trig();
    parameters->gate    = hw.gate_in[0].State();

    //Send CV to all the mapped parameters
    for(int i = 0; i < NUM_PARAMS; i++)
    {
        if(param_controls[i].GetMappedCV() != NONE)
        {
            float cv_value = hw.GetCvValue(param_controls[i].GetMappedCV());
            float clamped_cv_value = Constrain(cv_value, 0.0f, 1.0f);
            param_controls[i].ControlChange(clamped_cv_value);
            param_controls[i].Process();
        }
    }
}

void Controls()
{
    hw.ProcessAllControls();
    ProcessParams();
    ProcessGatesTriggersCv();
    ProcessButtons();
}