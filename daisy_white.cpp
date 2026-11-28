#include "daisy_white.h"
#ifndef SAMPLE_RATE
#define SAMPLE_RATE DSY_AUDIO_SAMPLE_RATE /**< & */
#endif

using namespace daisy;
using namespace white;


// WHITE Pins
#define PIN_GATE_IN1 10
#define PIN_GATE_IN2 0
#define PIN_GATE_OUT1 13
#define PIN_GATE_OUT2 14


#define PIN_ADC_KNOB_MUX 15
#define PIN_ADC_CV_MUX 16
#define PIN_ADC_KNOB_CV_MUX 17

#define PIN_MUX_SEL_2 9
#define PIN_MUX_SEL_1 8
#define PIN_MUX_SEL_0 7

#define PIN_CD4021_D1 26
#define PIN_CD4021_CS 27
#define PIN_CD4021_CLK 28




static I2CHandle::Config white_led_i2c_config;

static LedDriverPca9685<1, true>::DmaBuffer DMA_BUFFER_MEM_SECTION
    white_led_dma_buffer_a,
    white_led_dma_buffer_b;



void DaisyWhite::Init(bool boost)
{
    for(auto& s : switches_state_) s = 0xFF;
    
    seed.Configure();
    seed.Init(boost);

    // gate in 
    Pin gate1_pin = seed.GetPin(PIN_GATE_IN1);
    gate_in[0].Init(gate1_pin, false);
    Pin gate2_pin = seed.GetPin(PIN_GATE_IN2);
    gate_in[1].Init(gate2_pin, false);


    // ADCs
    AdcChannelConfig adc_cfg[3];

    // POT/CV MUX
    adc_cfg[0].InitMux(seed.GetPin(PIN_ADC_KNOB_MUX),
                             8,
                             seed.GetPin(PIN_MUX_SEL_0),
                             seed.GetPin(PIN_MUX_SEL_1),
                             seed.GetPin(PIN_MUX_SEL_2));
    adc_cfg[1].InitMux(seed.GetPin(PIN_ADC_CV_MUX),
                             8,
                             seed.GetPin(PIN_MUX_SEL_0),
                             seed.GetPin(PIN_MUX_SEL_1),
                             seed.GetPin(PIN_MUX_SEL_2));
    adc_cfg[2].InitMux(seed.GetPin(PIN_ADC_KNOB_CV_MUX),
                             8,
                             seed.GetPin(PIN_MUX_SEL_0),
                             seed.GetPin(PIN_MUX_SEL_1),
                             seed.GetPin(PIN_MUX_SEL_2));
    
    seed.adc.Init(adc_cfg,3,daisy::AdcHandle::OVS_128);

   
 
    //seed.adc.Start();

    for(size_t i = 0; i < 20; i++) {
        if(i < 8) {
            knob[i].Init(seed.adc.GetMuxPtr(0, i), AudioCallbackRate()); 
        } else if(i > 7 && i < 16) {
            cv[i-8].InitBipolarCv(seed.adc.GetMuxPtr(1, i-8), AudioCallbackRate()); 
        } else if(i > 15 && i < 20) {
            knob[i-8].Init(seed.adc.GetMuxPtr(2, i-16), AudioCallbackRate());
        } 
    } 

    white_led_i2c_config.periph         = I2CHandle::Config::Peripheral::I2C_1;
    white_led_i2c_config.speed          = I2CHandle::Config::Speed::I2C_1MHZ;
    white_led_i2c_config.mode           = I2CHandle::Config::Mode::I2C_MASTER;
    white_led_i2c_config.pin_config.scl = seed.GetPin(11); // PB8
    white_led_i2c_config.pin_config.sda = seed.GetPin(12); // PB9

    // LEDs
    // PCA9685 addresses 0x00
    uint8_t   addr[1] = {0x00};
    I2CHandle i2c;
    i2c.Init(white_led_i2c_config);
    led_driver_.Init(i2c, addr, white_led_dma_buffer_a, white_led_dma_buffer_b); 

    // Keyboard
    ShiftRegister4021<2>::Config switches_cfg;
    switches_cfg.clk     = seed.GetPin(PIN_CD4021_CLK);
    switches_cfg.latch   = seed.GetPin(PIN_CD4021_CS);
    switches_cfg.data[0] = seed.GetPin(PIN_CD4021_D1);
    switches_sr_.Init(switches_cfg);

    DacHandle::Config cfg;
    cfg.bitdepth   = DacHandle::BitDepth::BITS_12;
    cfg.buff_state = DacHandle::BufferState::ENABLED;
    cfg.mode       = DacHandle::Mode::POLLING;
    cfg.chn        = DacHandle::Channel::BOTH;
    seed.dac.Init(cfg);

    int direct_led_pins[6] = {18,19,20,24,21,25};
    for(size_t i = 0; i < DIRECT_LEDS_LAST; i++)
    {
        green_direct_leds[i].Init(seed.GetPin(direct_led_pins[i]),true);
    }

    gate_out[0].Init(seed.GetPin(PIN_GATE_OUT1), GPIO::Mode::OUTPUT, GPIO::Pull::NOPULL);
    gate_out[1].Init(seed.GetPin(PIN_GATE_OUT2), GPIO::Mode::OUTPUT, GPIO::Pull::NOPULL);

    

    
}

void DaisyWhite::SetAudioSampleRate(daisy::SaiHandle::Config::SampleRate sr)
{
    seed.SetAudioSampleRate(sr);
    SetHidUpdateRates();
}

float DaisyWhite::AudioSampleRate()
{
    return seed.AudioSampleRate();
}

void DaisyWhite::SetAudioBlockSize(size_t size)
{
    seed.SetAudioBlockSize(size);
    SetHidUpdateRates();
}

size_t DaisyWhite::AudioBlockSize()
{
    return seed.AudioBlockSize();
}

float DaisyWhite::AudioCallbackRate()
{
    return seed.AudioCallbackRate();
}

void DaisyWhite::StartAudio(AudioHandle::AudioCallback cb)
{
    seed.StartAudio(cb);
}

void DaisyWhite::StartAudio(AudioHandle::InterleavingAudioCallback cb)
{
    seed.StartAudio(cb);
}

void DaisyWhite::StopAudio()
{
    seed.StopAudio();
}

void DaisyWhite::ChangeAudioCallback(AudioHandle::AudioCallback cb)
{
    seed.ChangeAudioCallback(cb);
}

void DaisyWhite::ChangeAudioCallback(AudioHandle::InterleavingAudioCallback cb)
{
    seed.ChangeAudioCallback(cb);
}

void DaisyWhite::StartAdc()
{
    seed.adc.Start();
}
void DaisyWhite::StopAdc()
{
    seed.adc.Stop();
}




/** Turns on the built-in 12-bit DAC on the Daisy Seed */
void DaisyWhite::StartDac()
{
    //dsy_dac_start(DSY_DAC_CHN_BOTH);
}

void DaisyWhite::ProcessAnalogControls()
{
    for(size_t i = 0; i < KNOB_LAST; i++)
    {
        knob[i].Process();
    }
    for(size_t i = 0; i < CV_LAST; i++)
    {
        cv[i].Process();
    }
}

bool DaisyWhite::GateIn1()
{
    return !gate_in[0].State();
}
bool DaisyWhite::GateIn2()
{
    return !gate_in[1].State();
}
bool DaisyWhite::TrigIn1()
{
    return gate_in[0].Trig();
}
bool DaisyWhite::TrigIn2()
{
    return gate_in[1].Trig();
}

void DaisyWhite::ProcessDigitalControls()
{
    switches_sr_.Update();
    for(size_t i = 0; i < 16; i++)
    {
        uint16_t keyidx, keyoffset;
        keyoffset = i > 7 ? 8 : 0;
        keyidx    = (7 - (i % 8)) + keyoffset;
        switches_state_[keyidx]
            = switches_sr_.State(i) | (switches_state_[keyidx] << 1);
    }
}


float DaisyWhite::GetKnobValue(int idx) const
{
    //return (knob[idx].Value());
    return knob[idx < KNOB_LAST ? idx : 0].Value();
}
float DaisyWhite::GetCvValue(int idx) const 
{
    //return (cv[idx].Value());
    return cv[idx < CV_LAST ? idx : 0].Value();
}

AnalogControl* DaisyWhite::GetCv(size_t idx)
{
    return &cv[idx < CV_LAST ? idx : 0];
}

void DaisyWhite::DelayMs(size_t del)
{
    seed.DelayMs(del);
}

void DaisyWhite::SetHidUpdateRates()
{
    for(size_t i = 0; i < KNOB_LAST; i++)
    {
        knob[i].SetSampleRate(AudioCallbackRate());
    }
    for(size_t i = 0; i < CV_LAST; i++)
    {
        cv[i].SetSampleRate(AudioCallbackRate());
    }
}

void DaisyWhite::SetCvOut1(uint16_t val)
{
    seed.dac.WriteValue(DacHandle::Channel::ONE, val);
}

void DaisyWhite::SetCvOut2(uint16_t val)
{
    seed.dac.WriteValue(DacHandle::Channel::TWO, val);
}

bool DaisyWhite::SwitchState(size_t idx) const
{
    return switches_state_[idx] == 0x00;
}

bool DaisyWhite::SwitchRisingEdge(size_t idx) const
{
    return switches_state_[idx] == 0x7F;
}

bool DaisyWhite::SwitchFallingEdge(size_t idx) const
{
    return switches_state_[idx] == 0x80;
}

void DaisyWhite::ClearLeds()
{
    
    for (size_t i = 0; i < LEDDRIVER_LEDS_LAST; i++)
    {
        if(i < 4) {
            SetRgbLeds(static_cast<LeddriverLeds>(i), 0.0f, 0.0f, 0.0f);
        } else  {
            //SetGreenLeds(static_cast<LeddriverLeds>(i), 0.0f);
            SetGreenLeds((i+8), 0.0f);
        } 
    }
    for(size_t i = 0; i < DIRECT_LEDS_LAST; i++)
    {
        SetGreenDirectLeds(static_cast<DirectLeds>(i), 0.0f);
    }
    
}

void DaisyWhite::UpdateLeds()
{
    led_driver_.SwapBuffersAndTransmit();
    for(size_t i = 0; i < DIRECT_LEDS_LAST; i++)
    {
        green_direct_leds[i].Update();
    }
}

void DaisyWhite::SetRgbLeds(LeddriverLeds idx, float r, float g, float b)
{
    uint8_t r_addr[4] = {LED_1_R,
                                     LED_2_R,
                                     LED_3_R,
                                     LED_4_R};
    uint8_t g_addr[4] = {LED_1_G,
                                     LED_2_G,
                                     LED_3_G,
                                     LED_4_G};
    uint8_t b_addr[4] = {LED_1_B,
                                     LED_2_B,
                                     LED_3_B,
                                     LED_4_B};


    led_driver_.SetLed(r_addr[idx], r);
    led_driver_.SetLed(g_addr[idx], g);
    led_driver_.SetLed(b_addr[idx], b);
}
void DaisyWhite::SetGreenLeds(size_t idx, float bright)
{
    led_driver_.SetLed(idx, bright);
}

void DaisyWhite::SetGreenDirectLeds(DirectLeds idx, float bright)
{
    green_direct_leds[idx].Set(bright);
}

void DaisyWhite::SetRGBColor (LeddriverLeds idx, Colors color)
{
    
    switch (color)
    {
    case RED:
        SetRgbLeds(idx,1.f,0.f,0.f);
        break;
    case GREEN:
        SetRgbLeds(idx,0.f,0.7f,0.f);
        break;
    case BLUE:
        SetRgbLeds(idx,0.f,0.f,1.f);
        break;
    case YELLOW:
        SetRgbLeds(idx,1.f,0.7f,0.f);
        break;
    case CYAN:
        SetRgbLeds(idx,0.f,1.f,1.f);
        break;
    case PURPLE:
        SetRgbLeds(idx,1.f,0.f,1.f);
        break;
    case ORANGE:
        SetRgbLeds(idx,1.f,0.3f,0.f);
        break;
    case DARKGREEN:
        SetRgbLeds(idx,0.f,0.2f,0.f);
        break;
    case DARKBLUE:
        SetRgbLeds(idx,0.2f,0.2f,0.6f);
        break;
    case DARKRED:
        SetRgbLeds(idx,0.4f,0.f,0.f);
        break;
    case TURQ:
        SetRgbLeds(idx,0.f,0.5f,0.5f);
        break;
    case GREY:
        SetRgbLeds(idx,0.75f,0.75f,0.75f);
        break;
    case DARKORANGE:
        SetRgbLeds(idx,0.5f,0.2f,0.f);
        break;
    case WHITE:
        SetRgbLeds(idx,1.f,1.f,1.f);
        break;
    case OFF:
        SetRgbLeds(idx,0.f,0.f,0.f);
        break;
    }
    
}

float DaisyWhite::CVKnobCombo(float CV_Val,float Pot_Val)
{
    float output{};
    output = CV_Val + Pot_Val;

    if(output < 0.0f)
    {
        output = 0.0f;
    }

    if(output > 1.0f)
    {
        output = 1.0f;
    }

    return output;
}

