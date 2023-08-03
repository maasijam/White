#include "FeedbackSynthControls.h"
#include <functional>

using namespace infrasonic;
using namespace infrasonic::FeedbackSynth;
using namespace daisy;
using namespace white;


void Controls::Init(DaisyWhite &hw, Engine &engine) {
    params_.Init(hw.AudioSampleRate() / hw.AudioBlockSize());
    /*
    del_sw_.Init(
        static_cast<dsy_gpio_pin>(kDelaySwitchPin),
        1000.0f,
        Switch::TYPE_TOGGLE,
        Switch::POLARITY_INVERTED,
        Switch::PULL_UP
    );*/
    
    registerParams(engine);
}

void Controls::Update(DaisyWhite &hw) {
    //hw.ProcessAnalogControls();
    params_.UpdateNormalized(Parameter::Frequency,          hw.knob[hw.KNOB_0].Process());
    params_.UpdateNormalized(Parameter::FeedbackGain,       hw.knob[hw.KNOB_1].Process());
    params_.UpdateNormalized(Parameter::FeedbackBody,       hw.knob[hw.KNOB_2].Process());
    params_.UpdateNormalized(Parameter::FeedbackLPFCutoff,  hw.knob[hw.KNOB_3].Process());
    params_.UpdateNormalized(Parameter::FeedbackHPFCutoff,  hw.knob[hw.KNOB_4].Process());
    params_.UpdateNormalized(Parameter::ReverbMix,          hw.knob[hw.KNOB_5].Process());
    // Special mapping for reverb feedback/decay (anti-exponential tension curve)
    params_.UpdateNormalized(Parameter::ReverbDecay,        ftension(hw.knob[hw.KNOB_6].Process(), -3.0f));
    params_.UpdateNormalized(Parameter::EchoDelaySend,      hw.knob[hw.KNOB_7].Process());
    // Delay switch doubles or halves delay time instantly for doppler warp
    //del_sw_.Debounce();
    hw.ProcessDigitalControls();
    float delay_norm = hw.knob[hw.KNOB_8].Process();
    float delay_scale = hw.SwitchState(DaisyWhite::S0A) ? 1.0f : 0.5f;
    params_.UpdateNormalized(Parameter::EchoDelayTime, delay_norm * delay_scale);
    params_.UpdateNormalized(Parameter::EchoDelayFeedback,  hw.knob[hw.KNOB_9].Process());
    params_.UpdateNormalized(Parameter::OutputVolume,       hw.knob[hw.KNOB_10].Process());
}



void Controls::registerParams(Engine &engine) {
    using namespace std::placeholders;

    // String freq/pitch as note number
    params_.Register(Parameter::Frequency, 40.0f, 16.0f, 72.0f,
        std::bind(&Engine::SetStringPitch, &engine, _1), 0.2f);

    // Feedback Gain in dbFS
    params_.Register(Parameter::FeedbackGain, -60.0f, -60.0f, 12.0f,
        std::bind(&Engine::SetFeedbackGain, &engine, _1));

    // Feedback body/delay in seconds
    params_.Register(Parameter::FeedbackBody, 0.001f, 0.001f, 0.1f,
        std::bind(&Engine::SetFeedbackDelay, &engine, _1), 1.0f, daisysp::Mapping::EXP);

    // Feedback filter cutoffs in hz
    params_.Register(Parameter::FeedbackLPFCutoff, 18000.0f, 100.0f, 18000.0f,
        std::bind(&Engine::SetFeedbackLPFCutoff, &engine, _1), 0.05f, daisysp::Mapping::LOG);
    params_.Register(Parameter::FeedbackHPFCutoff, 250.0f, 10.0f, 4000.0f,
        std::bind(&Engine::SetFeedbackHPFCutoff, &engine, _1), 0.05f, daisysp::Mapping::LOG);

    // Reverb Mix
    params_.Register(Parameter::ReverbMix, 0.0f, 0.0f, 1.0f,
        std::bind(&Engine::SetReverbMix, &engine, _1));

    // Reverb Feedback (input is mapped to anti-exponential on ADC read)
    params_.Register(Parameter::ReverbDecay, 0.2f, 0.2f, 1.0f,
        std::bind(&Engine::SetReverbFeedback, &engine, _1));

    // Echo Delay send
    params_.Register(Parameter::EchoDelaySend, 0.0f, 0.0f, 1.0f,
        std::bind(&Engine::SetEchoDelaySendAmount, &engine, _1), 0.05f, daisysp::Mapping::EXP);

    // Echo Delay time in s
    params_.Register(Parameter::EchoDelayTime, 0.5f, 0.05f, 5.0f,
        std::bind(&Engine::SetEchoDelayTime, &engine, _1), 0.1f, daisysp::Mapping::EXP);

    // Echo Delay feedback
    params_.Register(Parameter::EchoDelayFeedback, 0.0f, 0.0f, 1.5f,
        std::bind(&Engine::SetEchoDelayFeedback, &engine, _1));

    // Output level
    params_.Register(Parameter::OutputVolume, 0.5f, 0.0f, 1.0f,
        std::bind(&Engine::SetOutputLevel, &engine, _1), 0.05f, daisysp::Mapping::EXP);
}
