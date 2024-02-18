#ifndef SLIPSSEQ_H_
#define SLIPSSEQ_H_


#include "../daisy_white.h"
#include "inc/Quantizer.h"
#include "inc/digital.h"
#include "inc/random.h"
#include "synth.h"

namespace slips {

using namespace white;
using namespace daisy;
using namespace dsp;
using namespace randomvcv;

#define MAX_STEPS 32

enum ParamId {
		ROOT_PARAM,
		STEPS_PARAM,
		SCALE_PARAM,
		START_PARAM,
		PROB_PARAM,
		SLIPS_PARAM,
		GENERATE_PARAM,
		MODGEN_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		CLOCK_INPUT,
		ROOT_CV_INPUT,
		STEPS_CV_INPUT,
		RESET_INPUT,
		SCALE_CV_INPUT,
		START_CV_INPUT,
		GENERATE_TRIGGER_INPUT,
		PROB_CV_INPUT,
		QUANTIZE_INPUT,
		SLIPS_CV_INPUT,
		MODGEN_TRIGGER_INPUT,
		INPUTS_LEN
	};
	enum OutputId {
		QUANTIZE_OUTPUT,
		SEQUENCE_OUTPUT,
		GATE_OUTPUT,
		SLIP_GATE_OUTPUT,
		EOC_OUTPUT,
		MOD_SEQUENCE_OUTPUT,
		OUTPUTS_LEN
	};


class SlipsSeq {
 public:
  SlipsSeq() { }
  ~SlipsSeq() { }
  
    void Init(DaisyWhite* hw,SlipsSynth* slipssynth);

    float output;
    int eoc_loop_len = 0;
    int cur_eoc_loop = 0;

	bool isCvOutCal = false;
  
    void generate_sequence();
    void generate_mod_sequence();
    void generate_slips(float slip_amount);
    void onReset();
 
    void process_slips(float &output);
    

    Parameter params[PARAMS_LEN-2];
    // the sequence
	// float the_sequence[64] = {0.0f};
	std::vector<float> the_sequence = std::vector<float>(MAX_STEPS, 0.0f);
	// mod sequence
	std::vector<float> mod_sequence = std::vector<float>(MAX_STEPS, 0.0f);
	// the slips
	// float the_slips[64] = {0.0f};
	std::vector<float> the_slips = std::vector<float>(MAX_STEPS, 0.0f);
	// the number of steps gone through in this cycle
	int steps_gone_through = 0;
	// the current step
	int current_step = 0;
	// the last value
	float last_value = 0.0f;
	// schmitt trigger for clock input
	dsp::SchmittTrigger clock_trigger;
	// schmitt trigger for reset input
	dsp::SchmittTrigger reset_trigger;
	// schmitt trigger for generatee input
	dsp::SchmittTrigger generate_trigger;
	// schmitt trigger for generatee manual button
	dsp::SchmittTrigger generate_button_trigger;
	// schmitt trigger for modgen input
	dsp::SchmittTrigger modgen_trigger;
	// schmitt trigger for modgen manual button
	dsp::SchmittTrigger modgen_button_trigger;
	// pulse generator for end of cycle output
	dsp::PulseGenerator eoc_pulse;
	// a bool to check if slips have already been generated for this cycle
	bool slips_generated = false;
	// a bool to check if root note input expects 0-10V or a v/oct value
	bool root_input_voct = false;
	// track whether the current step should be skipped
	bool skip_step = false;
	// a bool to track if slipspander is connected
	bool expanded = false;
	// a bool to track if slipspander was connected last cycle
	bool was_expanded = false;
	// a custom scale array in case slipspander is connected
	int *custom_scale = NULL;
	// the length of the custom scale
	int custom_scale_len = 0;
	// the starting step
	int starting_step = 0;
	// the last frame's starting step
	int last_starting_step = 0;
	// output channels
	int channels = 0;
	// current channel
	int curr_channel = 0;
	// toggle poly mod output
	bool poly_mod = true;

	

	// a bool to track whether to quantize the mod sequence
	bool mod_quantize = false;
	// a bool to track if slips should be added to the mod sequence
	bool mod_add_slips = false;
	// a bool to track if step probability should be added to the mod sequence
	bool mod_add_prob = false;
	// a float to track the last mod sequence value
	float last_mod_value = 0.0f;
  
 private:

    DaisyWhite* hw_;
    Quantizer quan_;
    SlipsSynth* slipssynth_;

};

}  // namespace slips

#endif  // SLIPSSEQ_H_
