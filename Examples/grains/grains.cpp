#include "daisysp.h"
#include "../../daisy_white.h"
#include <cmath>
#include "Grain.h"

using namespace daisysp;
using namespace daisy;
using namespace white;

static DaisyWhite hw;

static CrossFade dryWetControl, reverbDryWetControl;
static ReverbSc reverb;

const int   kLoopDelayLength    = 25;                       // In ms
const int   kAdcReadInterval    = 25;                       // In ms
const int   kCPUReportInterval  = 500;                      // In ms
const float kOnePoleCvCoeff     = 0.5f;                     // time = 1 / (sampleRate * coeff) so ~0.05s at 40Hz (1/kDelayLoopLength)
const int   kBufferDuration     = 10;                       // In seconds
const int   kBufferSize         = 48000 * kBufferDuration;  // Assume 48kHz sample rate

const int kGrainCount = 5;
static graindelay::Grain grains[kGrainCount];
float DSY_SDRAM_BSS grainBuffer[kBufferSize * kGrainCount];

// TODO Test if feedback works as expected

void Run();

static void AudioCallback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                                size)
{
    hw.ProcessAllControls();

    float voicesMix[2], grainProcess, inValue, reverbOut[2], reverbMix[2];
    int j;

    Run();
    for(size_t i = 0; i < size; i++)
    {
        inValue = in[0][i];

        voicesMix[0] = 0;
        voicesMix[1] = 0;
        for (j = 0; j < kGrainCount; j++)
        {
            grainProcess = grains[j].Process(inValue);
            voicesMix[0] += grainProcess * (grains[j].GetPan() * -0.5 + 0.5);
            voicesMix[1] += grainProcess * (grains[j].GetPan() * 0.5 + 0.5);
        }

        // TODO Make processing the reverb conditional to reverb mix being > 0
        reverb.Process(voicesMix[0], voicesMix[1], &reverbOut[0], &reverbOut[1]);
        for (j = 0; j < 2; j++)
        {
            reverbMix[j] = reverbDryWetControl.Process(voicesMix[j], reverbOut[j]);
            //out[i+j] = dryWetControl.Process(inValue, reverbMix[j]);
            out[j][i] = dryWetControl.Process(inValue, reverbMix[j]);
        }
    }


}

void InitGrains(const float sampleRate)
{
    const float readSpeeds[kGrainCount] = {0.5f, 0.25f, 1.4983f, -1.0f, -0.5f};    // In samples
    const float mixValues[kGrainCount] = {0.25f, 0.2f, 0.1f, 0.3f, 0.15f};         // Sum to 1

    for (int i = 0; i < kGrainCount; i++) {
        grains[i].Init(sampleRate, &grainBuffer[kBufferSize * i], kBufferSize);
        grains[i].SetAmp(mixValues[i] * 1.66f);
        grains[i].SetSpeed(readSpeeds[i]);
    }
}



void ReadAdcIn(float &dryWet, float &reverbDryWet, float &grainDensity, float &grainSize, float &feedback)
{
    
    
    fonepole(dryWet, hw.GetKnobValue(hw.KNOB_0), kOnePoleCvCoeff);
    fonepole(reverbDryWet, hw.GetKnobValue(hw.KNOB_1), kOnePoleCvCoeff);
    fonepole(grainDensity, hw.GetKnobValue(hw.KNOB_2), kOnePoleCvCoeff);
    fonepole(grainSize, hw.GetKnobValue(hw.KNOB_3), kOnePoleCvCoeff);
    fonepole(feedback, hw.GetKnobValue(hw.KNOB_4), kOnePoleCvCoeff);
}

void Init()
{
    // Initialize seed hardware
    hw.Init();
    //hw.SetAudioBlockSize(4);
    //hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);

   

    // Configure LFOs and envelopes
    float sampleRate = hw.AudioSampleRate();
    InitGrains(sampleRate);



    // Configure dry/wet control
    dryWetControl.Init(CROSSFADE_CPOW);
    reverbDryWetControl.Init(CROSSFADE_CPOW);

    // Configure reverb
    reverb.Init(sampleRate);
    reverb.SetFeedback(0.9);

    // Start ADC
    hw.StartAdc();

    // Start callback
    hw.StartAudio(AudioCallback);
}

void Run()
{
    
    float dryWet = 0, reverbDryWet = 0, grainDensity = 0, grainSize = 0, feedback = 0;
    int timeUntilNextAdcRead = 0;

	for (;;)
	{
        if (timeUntilNextAdcRead <= 0)
        {
            ReadAdcIn(dryWet, reverbDryWet, grainDensity, grainSize, feedback);
            dryWetControl.SetPos(dryWet);
            reverbDryWetControl.SetPos(reverbDryWet);
            for (int i = 0; i < kGrainCount; i++)
            {
                grains[i].SetGrainDensity(grainDensity);
                grains[i].SetDuration(grainSize);
                grains[i].SetFeedback(feedback);
            }
            timeUntilNextAdcRead = kAdcReadInterval;
        }
        timeUntilNextAdcRead -= kLoopDelayLength;


        System::Delay(kLoopDelayLength);
	}
}

int main(void)
{
    Init();
    
}
