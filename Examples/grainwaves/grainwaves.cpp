#include "../../daisy_white.h"
#include "daisysp.h"
#include "core_cm7.h"
#include "utils.h"
#include "sample.h"


using namespace daisy;
using namespace daisysp;
using namespace white;
using namespace std;



#define RECORDING_XFADE_OVERLAP 100 // Samples
#define RECORDING_BUFFER_SIZE (48000 * 5) // X seconds at 48kHz
#define MIN_GRAIN_SIZE 480 // 10 ms
#define MAX_GRAIN_SIZE (48000 * 2) // 2 second
#define MAX_GRAIN_COUNT 32

#define WAV_BUFFER_SIZE (48000 * 10) // X seconds at 48kHz
#define NUM_CHANNELS    4

struct Grain {
    int length = 0;
    int spawn_position = 0;
    int step = 0;
    float pan = 0; // 0 is left, 1 is right.
    float playback_speed = 0;
};

DaisyWhite patch;
CrossFade drywet;

FIL            file; /**< Can't be made on the stack (DTCMRAM) */
FatFSInterface fsi;
WAV_FormatTypeDef wavHeader;

Sample sample[NUM_CHANNELS];

bool fsi_loaded = false;
size_t read_ptr_;
float ReadSampleBuffer(int idx, uint32_t numSamples);

float DSY_SDRAM_BSS sampleBuff[NUM_CHANNELS][WAV_BUFFER_SIZE];
int16_t DSY_SDRAM_BSS convertBuffer[WAV_BUFFER_SIZE];


float DSY_SDRAM_BSS recording[RECORDING_BUFFER_SIZE];
size_t recording_length = RECORDING_BUFFER_SIZE;
size_t write_head = 0;

const uint8_t MAX_SPAWN_POINTS = 7;

bool is_recording = false;
bool is_stopping_recording = false;
size_t recording_xfade_step = 0;
bool is_tracking = true;

float spawn_position_scan_speed;
float spawn_position_offset;
float spawn_positions_splay;
float spawn_positions_count;
float pitch_shift_in_semitones;
int grain_length;
float grain_density; // Target concurrent grains
unsigned int spawn_time; // The number of samples between each new grain
float spawn_time_spread; // The variance of the spawn rate
uint32_t last_spawn_time_at_position[MAX_SPAWN_POINTS] = { 0 };
const int SPAWN_BAR_FLASH_MILLIS = 250;

int next_spawn_position_index = 0;
float spawn_position = 0.f;
float next_spawn_offset;
uint32_t samples_since_last_spawn = 0;

Grain grains[MAX_GRAIN_COUNT];
Stack<uint8_t, MAX_GRAIN_COUNT> available_grains;

int ui_task_;
int inputSrc;

static const int32_t kLongPressTime = 500;

void uipoll();
void UpdateLEDs();
void ReadSwitches();


// Responsible for wrapping the index
inline float get_sample(int index) {
    return recording[wrap(index, 0, recording_length)];
}

inline size_t get_spawn_position(int index) {
    int unwrapped_spawn_position;
    
    if (is_tracking) {
        unwrapped_spawn_position = write_head + (spawn_position_offset - (recording_length / 2));
    } else {
        unwrapped_spawn_position = spawn_position_offset;
    }
                    
    if (index == (int)spawn_positions_count - 1) {
        unwrapped_spawn_position += spawn_positions_splay;
    } else if (index != 0) {
        unwrapped_spawn_position += index * (spawn_positions_splay / (spawn_positions_count - 2));
    }
    
    return fwrap(unwrapped_spawn_position, 0.f, recording_length);
}

inline void record_xfaded_sample(float sample_in) {
    float xfade_magnitude = (recording_xfade_step + 1) / ((float)RECORDING_XFADE_OVERLAP + 1.f);

    recording[write_head] = lerp(
        recording[write_head],
        sample_in,
        xfade_magnitude
    );
}

bool ignore_release_[2];
int press_time_[2];

bool is_reset = false;
bool playback = false;



void AudioCallback(
    AudioHandle::InputBuffer  in,
    AudioHandle::OutputBuffer out,
    size_t size
) {
    
    float inputSource;
    
    
    patch.ProcessAnalogControls();
    uipoll();

    spawn_position_offset = patch.knob[patch.KNOB_7].Value() * recording_length;
    spawn_positions_count = 2.7f + map_to_range(patch.knob[patch.KNOB_5].Value(), 0, MAX_SPAWN_POINTS - 2);
    //spawn_position_offset = 0;
    //spawn_positions_count = 2.7f;

    // Deadzone at 0 to the spawn position splay
    float raw_spawn_pos_splay = map_to_range(patch.knob[patch.KNOB_6].Value(), -1, 1);
    //float raw_spawn_pos_splay = 0.5;
    if (raw_spawn_pos_splay < -0.05f) {
        raw_spawn_pos_splay = raw_spawn_pos_splay + 0.05f;
    } else if (raw_spawn_pos_splay > 0.05f) {
        raw_spawn_pos_splay = raw_spawn_pos_splay - 0.05f;
    } else {
        raw_spawn_pos_splay = 0;
        spawn_positions_count = 1;
    }
    spawn_positions_splay = raw_spawn_pos_splay * recording_length;

    pitch_shift_in_semitones = map_to_range(patch.knob[patch.KNOB_3].Value(), -25, 25); // Without CV this is more playable
    if(pitch_shift_in_semitones > 24)
    {
        pitch_shift_in_semitones = 24.f;
    } else if(pitch_shift_in_semitones < -24)
    {
        pitch_shift_in_semitones = -24.f;
    }

    grain_length = map_to_range(abs(patch.knob[patch.KNOB_2].Value() - 0.5f) * 2, MIN_GRAIN_SIZE, MAX_GRAIN_SIZE);
    if (patch.knob[patch.KNOB_2].Value() < 0.5f) {
        grain_length = -grain_length;
    }

    grain_density = map_to_range(patch.knob[patch.KNOB_1].Value() * patch.knob[patch.KNOB_1].Value(), 0.5f, MAX_GRAIN_COUNT);
    spawn_time = abs(grain_length) / grain_density;
    spawn_time_spread = patch.knob[patch.KNOB_4].Value(); 
    //spawn_time_spread = 0; 
    float actual_spawn_time = spawn_time * (1 + next_spawn_offset * spawn_time_spread);

    float mix_amount = patch.knob[patch.KNOB_0].Value();
    drywet.SetPos(mix_amount);

    
    
    

    

    // Process audio
    for(size_t i = 0; i < size; i++)
    {
        if(inputSrc < NUM_CHANNELS)
        {
            if(sample[inputSrc].getNumSamples() > 0)
            {
                inputSource = ReadSampleBuffer(inputSrc,sample[inputSrc].getNumSamples());
            } else {
                inputSource = IN_L[i];
            }
            
        } else {
            inputSource = IN_L[i];
        }
                    
        
        if (is_recording) {
            if (is_stopping_recording) {
                // Record a little extra at the end of the recording so we can xfade the values
                // and stop the pop sound
                record_xfaded_sample(inputSource);

                recording_xfade_step--;

                if (recording_xfade_step == 0) {
                    is_recording = false;
                    is_stopping_recording = false;
                }
            } else if (recording_xfade_step < RECORDING_XFADE_OVERLAP) {
                // xfade in the start of the recording to stop the pop sound
                record_xfaded_sample(inputSource);

                recording_xfade_step++;
            } else {
                recording[write_head] = inputSource;
            }

            
            if (recording_length < RECORDING_BUFFER_SIZE) {
                recording_length++;
            }
        }

        write_head++;
        if (write_head >= RECORDING_BUFFER_SIZE) {
            write_head = 0;
        }

        if (recording_length > 4800 /* A kinda abitrary number */) {
            samples_since_last_spawn++;

            // Spawn grains
            if (samples_since_last_spawn >= actual_spawn_time && !available_grains.IsEmpty()) {
                samples_since_last_spawn = 0;

                size_t new_grain_index = available_grains.PopBack();

                grains[new_grain_index].length = abs(grain_length);
                grains[new_grain_index].step = 0;
                grains[new_grain_index].pan = 0.5f + randF(-0.5f, 0.5f);
                
                grains[new_grain_index].spawn_position = get_spawn_position(next_spawn_position_index);
                last_spawn_time_at_position[next_spawn_position_index] = System::GetNow();
            
                float pitch_shift_in_octaves = pitch_shift_in_semitones / 12.f;

                // Reverse the playback if the length is negative
                if (grain_length > 0) {
                    grains[new_grain_index].playback_speed = pow(2, pitch_shift_in_octaves);
                } else {
                    grains[new_grain_index].playback_speed = -pow(2, pitch_shift_in_octaves);
                }

                next_spawn_offset = randF(-1.f, 1.f); // +/- 100%
                next_spawn_position_index = wrap(next_spawn_position_index + 1, 0, (int)spawn_positions_count);
            }

            // Calculate output
            float wet_l = 0.f;
            float wet_r = 0.f;

            for (int j = 0; j < MAX_GRAIN_COUNT; j++) {
                if (grains[j].step <= grains[j].length) {
                    size_t buffer_index = grains[j].spawn_position + grains[j].step * grains[j].playback_speed;

                    // playback_speed is a float so we need to interpolate between samples
                    float sample = get_sample(buffer_index);
                    float next_sample = get_sample(buffer_index + 1);

                    float decimal_portion = modf(grains[j].step * grains[j].playback_speed);
                    float interpolated_sample = sample * (1 - decimal_portion) + next_sample * decimal_portion;

                    // hacky bad envelope
                    float envelope_mult = min((grains[j].length - grains[j].step), grains[j].step) / max(1.f, (float)grains[j].length);
                    float signal = interpolated_sample * envelope_mult;

                    wet_l += (1.f - grains[j].pan) * signal;
                    wet_r += grains[j].pan * signal;

                    grains[j].step++;

                    if (grains[j].step > grains[j].length) {
                        available_grains.PushBack(j);
                    }
                }
            }
           
            float orig_l = inputSource;
            float orig_r = inputSource;
            float mix_left_SUM = drywet.Process(orig_l,wet_l);    //mix to mono if width 0.0
            float mix_right_SUM = drywet.Process(orig_r,wet_r);

            OUT_L[i] = mix_left_SUM;
            OUT_R[i] = mix_right_SUM;
            
            
            //sample[0].getSamples(&OUT_L[i], size);
        } else {
            OUT_L[i] = 0;
            OUT_R[i] = 0;
        }
    }

}





int main(void)
{
    patch.Init(true);

    drywet.Init();
    drywet.SetCurve(CROSSFADE_CPOW);

    ui_task_ = 0;
    inputSrc = 0;

    // Populate available grains stack
    for (u_int8_t i = 0; i < MAX_GRAIN_COUNT; i++) {
        available_grains.PushBack(i);
    }

    // Clear the buffers
    memset(recording, 0, sizeof(recording));

    // Initialize sample buffer pointers
    for (int s = 0; s < NUM_CHANNELS; s++)
        sample[s].init((float *)&sampleBuff[s][0], WAV_BUFFER_SIZE);

    uint32_t numSamples;

    /** SD card next */
    SdmmcHandler::Config sd_config;
    SdmmcHandler         sdcard;
    sd_config.Defaults();
    sd_config.speed           = daisy::SdmmcHandler::Speed::FAST; 
    sd_config.width           = daisy::SdmmcHandler::BusWidth::BITS_4;
    sdcard.Init(sd_config);

    fsi.Init(FatFSInterface::Config::MEDIA_SD);
    FATFS& fs = fsi.GetSDFileSystem();
    char filename[32];
    UINT bytes_read;

    //sampler.Init(fsi.GetSDPath());
    //sampler.SetLooping(true);
    if (f_mount(&fs, "/", 1) == FR_OK) {
        for (int s = 0; s < NUM_CHANNELS; s++) {

            sprintf(filename, "sample%d.wav", s + 1);
            if (f_open(&file, filename, (FA_OPEN_EXISTING | FA_READ)) == FR_OK) {

                FRESULT fr = f_read(&file, &wavHeader, sizeof(wavHeader), &bytes_read);
                if ((fr == FR_OK) && (wavHeader.NbrChannels == 1)) {
                    switch (wavHeader.BitPerSample) {

                        case 16:
                            numSamples = wavHeader.SubCHunk2Size / 2;
                            if (numSamples > WAV_BUFFER_SIZE)
                                numSamples = WAV_BUFFER_SIZE;                           
                            sample[s].setNumSamples(numSamples);
                            fr = f_read(&file, convertBuffer, (numSamples * 2), &bytes_read);
                            for (uint32_t i = 0; i < numSamples; i++) {
                                sampleBuff[s][i] = s162f(convertBuffer[i]);
                            }
                        break;

                        case 32:
                            numSamples = wavHeader.SubCHunk2Size / 4;
                            if (numSamples > WAV_BUFFER_SIZE)
                                numSamples = WAV_BUFFER_SIZE;                           
                            sample[s].setNumSamples(numSamples);
                            fr = f_read(&file, &sampleBuff[s][0], (numSamples * 4), &bytes_read);
                        break;

                        default:
                        break;
                    }
                }
                f_close(&file);
            }
        }
    }

    fill(&press_time_[0], &press_time_[2], 0);
    fill(&ignore_release_[0], &ignore_release_[2], false);

    patch.StartAdc();
    patch.StartAudio(AudioCallback);

    while(1) {
       
    }
} 

void uipoll() 
{
    
    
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

 void UpdateLEDs()
 {
    patch.ClearLeds();
    
    patch.SetRGBColor(patch.RGB_LED_1, is_recording ? patch.RED:(playback ? patch.GREEN : patch.OFF));
    

    if((pitch_shift_in_semitones > -0.05f && pitch_shift_in_semitones < 0.05f) ||
       (pitch_shift_in_semitones > -12.05f && pitch_shift_in_semitones < -11.95f) ||
       (pitch_shift_in_semitones > -24.05f && pitch_shift_in_semitones < -23.95f) ||
       (pitch_shift_in_semitones > 11.95f && pitch_shift_in_semitones < 12.05f) ||
       (pitch_shift_in_semitones > 23.95f && pitch_shift_in_semitones < 24.05f))
    {
        
        patch.SetRGBColor(patch.RGB_LED_4, patch.GREEN);

    } else if((pitch_shift_in_semitones > -7.05f && pitch_shift_in_semitones < -6.95f) ||
       (pitch_shift_in_semitones > -19.05f && pitch_shift_in_semitones < -18.95f) ||
       (pitch_shift_in_semitones > 6.95f && pitch_shift_in_semitones < 7.05f) ||
       (pitch_shift_in_semitones > 18.95f && pitch_shift_in_semitones < 19.05f))
    {
        patch.SetRGBColor(patch.RGB_LED_4, patch.CYAN);
    }

    switch (inputSrc)
    {
    case 0:
        patch.SetGreenLeds(patch.GREEN_LED_3, 1.f);
        break;
    case 1:
        patch.SetGreenLeds(patch.GREEN_LED_4, 1.f);
        break;
    case 2:
        patch.SetGreenDirectLeds(patch.GREEN_D_LED_1, 1.f);
        break;
    case 3:
        patch.SetGreenDirectLeds(patch.GREEN_D_LED_2, 1.f);
        break;
    default:
        break;
    }

    if(is_reset)
    {
        patch.SetRGBColor(patch.RGB_LED_1, patch.RED);
        patch.SetRGBColor(patch.RGB_LED_2, patch.RED);
        patch.SetRGBColor(patch.RGB_LED_3, patch.RED);
        patch.SetRGBColor(patch.RGB_LED_4, patch.RED);
    }

    patch.SetRGBColor(patch.RGB_LED_2, is_tracking ? patch.BLUE : patch.OFF);

    patch.UpdateLeds();
 }

 void ReadSwitches()
 {
    patch.ProcessDigitalControls();
    
    if (patch.SwitchRisingEdge(patch.S1)) {
        press_time_[0] = 0;
        ignore_release_[0] = false;
    }
    if (!patch.SwitchState(patch.S1)) {
        ++press_time_[0];
    } else {
        press_time_[0] = 0;
    }

    if((press_time_[0] >= kLongPressTime) && !is_recording)
    //if(patch.s[S_2].TimeHeldMs() >= 10 && !is_recording)
    {
        //resetMemory = true;
        press_time_[0] = 0;
        ignore_release_[0] = true;  
        write_head = 0; 
        
        is_reset = true;
        playback = false;

        memset(recording, 0, sizeof(recording));
    }

    // Toggle the record state on button press
    if(patch.SwitchFallingEdge(patch.S1) && !ignore_release_[0])
    {
        if (!is_recording) {
            is_recording = true;
            playback = false;
            recording_xfade_step = 0;
        } else {
            is_stopping_recording = true;
            playback = true;
        }
        is_reset = false;
    }
    if(patch.SwitchFallingEdge(patch.S1) && is_reset)
    {
        is_reset = false;
    }

    if (patch.SwitchRisingEdge(patch.S8)) {
        press_time_[1] = 0;
        ignore_release_[1] = false;
    }
    if (!patch.SwitchState(patch.S8)) {
        ++press_time_[1];
    } else {
        press_time_[1] = 0;
    }
    if(patch.SwitchFallingEdge(patch.S8) && !ignore_release_[1])
    {
       inputSrc++;
       if(inputSrc > 4) {
            inputSrc = 0;
       }
    }

    is_tracking = patch.SwitchState(patch.S0A) ? false : true;
    
 }
float ReadSampleBuffer(int idx, uint32_t numSamples)
    {
        
            float out = sampleBuff[idx][read_ptr_];
            read_ptr_++;
            if(read_ptr_ >= numSamples)
            {
                read_ptr_ = 0;
            }
            return out;
 }
        
