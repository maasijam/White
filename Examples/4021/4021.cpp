#include <array>

#include "../../daisy_white.h"
#include "daisysp.h"



using namespace daisy;
using namespace daisysp;
using namespace white;





DaisyWhite hw;



enum
{
    S1      = 15,
    S2      = 14,
    S3      = 13,
    S4      = 12,
    S5      = 11,
    S6      = 10,
    S7      = 9,
    S8      = 8,
    S0A     = 7,
    S0B     = 6,
    S1A     = 5,
    S1B     = 4,
};




void audio_callback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                                size)
{
	Update_Controls();
    Update_Digital();

    for(size_t i = 0; i < size; i++)
        {
        
    }
}



int main(void)
{
    hw.Init(); 

    float samplerate = hw.AudioSampleRate();

   

        	
    hw.StartAdc();
	hw.StartAudio(audio_callback);

	while(1)
	{	
		  
	}
}


void Update_Digital() {

    hw.ClearLeds();

   
        if(hw.SwitchState(S1)) {
           
        }
        if(hw.SwitchRisingEdge(S2)) {
            
        }
       
        
        
        hw.SetRGBColor(hw.RGB_LED_1,static_cast<DaisyWhite::Colors>(lfos[0].waveform));
        hw.SetGreenLeds(hw.GREEN_LED_1,lfos[0].ledvalue);
        if(lfos[0].eoc){
            hw.SetRGBColor(hw.RGB_LED_2,hw.YELLOW);
        }
        dsy_gpio_write(&hw.gate_out[0], lfos[0].eoc);
   

   
    
    
    hw.UpdateLeds();
}

void Update_Controls() {
    hw.ProcessAllControls();
    AppMode(hw.AudioSampleRate());
}

void AppMode(float samplerate) {
    if(!hw.SwitchState(S0A)) {
        appMode[0] = lfo;
        
    } else if(!hw.SwitchState(S0B)) {
        appMode[0] = sh;
    } else {
        appMode[0] = env;
        
    }

    if(!hw.SwitchState(S1A)) {
        appMode[1] = lfo;
        
    } else if(!hw.SwitchState(S1B)) {
        appMode[1] = sh;
    } else {
        appMode[1] = env;
        
    }
}