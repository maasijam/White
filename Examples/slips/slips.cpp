#include <array>
#include "../../daisy_white.h"
#include "daisysp.h"
#include "inc/Quantizer.h"
#include "inc/digital.h"
#include "inc/random.h"


using namespace daisy;
using namespace daisysp;
using namespace white;
using namespace dsp;
using namespace randomvcv;

#define NUM_VOICES 32
#define MAX_POLY 16
#define MAX_STEPS 32
#define MAX_DELAY ((size_t)(10.0f * 48000.0f))

DaisyWhite hw;
Quantizer quan;

// Synthesis
PolyPluck<NUM_VOICES> synth;
DelayLine<float, MAX_DELAY> DSY_SDRAM_BSS delay;

static CrossFade drywetmix;

// Persistent filtered Value for smooth delay time changes.
float smooth_time;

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
	
Parameter params[PARAMS_LEN-2];
float output;
int eoc_loop_len = 0;
int cur_eoc_loop = 0;

void Update_Controls();
void Update_Digital();
void SetStepLed(int step);

void generate_sequence();
void generate_mod_sequence();
void generate_slips(float slip_amount);
void onReset();

void process_slips(float &output);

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




void audio_callback(AudioHandle::InputBuffer  in,
                   AudioHandle::OutputBuffer out,
                   size_t                                size)
{
	Update_Controls();
    Update_Digital();

    float delsig;           // Mono Audio Vars
    float decay;       // Pluck Vars
    float dry; // Effects Vars
	float deltime, delfb, kval;  // Delay Vars
	float drywetknob;
	float samplerate;
    samplerate = hw.AudioSampleRate();

    // Assign Output Buffers
    float *out_left, *out_right;
    out_left  = out[0];
    out_right = out[1];


	kval    = hw.GetKnobValue(hw.KNOB_10);
    deltime = (0.001f + (kval * kval) * 5.0f) * samplerate;
    delfb   = hw.GetKnobValue(hw.KNOB_11);


    // Handle Triggering the Plucks
    //trig = 0.0f;
    //if(hw.SwitchRisingEdge(hw.S1) || hw.gate_in[0].Trig())
    //    trig = 1.0f;

    // Set MIDI Note for new Pluck notes.
    //nn = 24.0f + hw.GetKnobValue(hw.KNOB_10) * 60.0f;
    //nn = static_cast<int32_t>(nn); // Quantize to semitones

    // Read knobs for decay;
    decay = 0.5f + (hw.GetKnobValue(hw.KNOB_3) * 0.5f);
    synth.SetDecay(decay);

	drywetknob = hw.GetKnobValue(hw.KNOB_2);
	drywetmix.SetPos(drywetknob);

    // Synthesis.
    for(size_t i = 0; i < size; i++)
    {
        
		// Smooth delaytime, and set.
        fonepole(smooth_time, deltime, 0.0005f);
        delay.SetDelay(smooth_time);

        


        // Create Reverb Send
        //dry  = sig;

		process_slips(output);

		delsig = delay.Read();
        delay.Write(output + (delsig * delfb));

		//dry  = output + delsig;
        dry = drywetmix.Process(output,delsig);

        // Output
        out_left[i]  = dry;
        out_right[i] = dry;
    }
}



int main(void)
{
    hw.Init(); 

    float samplerate = hw.AudioSampleRate();

    synth.Init(samplerate);
    
    //params[ROOT_PARAM].Init(hw.knob[hw.KNOB_1],1,12,Parameter::LINEAR);
	//params[STEPS_PARAM].Init(hw.knob[hw.KNOB_2],0,1,Parameter::LINEAR);
	//params[SCALE_PARAM].Init(hw.knob[hw.KNOB_4],0,1,Parameter::LINEAR);
	//params[START_PARAM].Init(hw.knob[hw.KNOB_5],0,1,Parameter::LINEAR);
	//params[PROB_PARAM].Init(hw.knob[hw.KNOB_6],0,1,Parameter::LINEAR);
	//params[SLIPS_PARAM].Init(hw.knob[hw.KNOB_7],0,1,Parameter::LINEAR);

	generate_sequence();
	generate_mod_sequence();

	delay.Init();
    delay.SetDelay(samplerate * 0.8f); // half second delay

	drywetmix.Init();
        	
    hw.StartAdc();
	hw.StartAudio(audio_callback);

	while(1)
	{	
		  
	}
}


void Update_Digital() {
	hw.ProcessDigitalControls();
    hw.ClearLeds();

    // check if the generate input is high
	if (hw.SwitchRisingEdge(hw.S8) || hw.gate_in[1].Trig()) {
		// generate a new sequence
		generate_sequence();
	}

	// check if the mod generate input is high
	if (hw.SwitchRisingEdge(hw.S4)) {
		generate_mod_sequence();
	}

	hw.SetRGBColor(hw.RGB_LED_4,eoc_pulse.process(1/hw.AudioSampleRate()) ? hw.GREEN : hw.OFF);

	// set the segment lights
	for (int i = 0; i < MAX_STEPS; i++) {
		//lights[SEGMENT_LIGHTS + i].setBrightness(i == current_step ? 1.f : 0.f);
		SetStepLed(current_step);
	}

	

	if(!hw.SwitchState(hw.S1B)) {eoc_loop_len = 0;}
	if(!hw.SwitchState(hw.S1A)) {eoc_loop_len = 3;}
	if(hw.SwitchState(hw.S1B) && hw.SwitchState(hw.S1A)) {eoc_loop_len = 1;}
  
    
    hw.UpdateLeds();
}

void Update_Controls() {
    hw.ProcessAnalogControls();

}

float map(float zero_to_one){
		return std::abs(-1 - 1) * zero_to_one + std::min(-1, 1);
	}

int irand(int min, int max) {
    return rand()%(max-min + 1) + min;
}

// function to generate a new sequence,
// given the number of steps, root note, and scale
void generate_sequence() {
	// clear the sequence
	the_sequence.clear();
	// generate the sequence
	for (int i = 0; i < MAX_STEPS; i++) {
		// generate a random value between 0 and 1
		//float random_value = map(randomvcv::uniform());
		//float random_value = static_cast<int32_t>(hw.GetRandomFloat(36.0f,84.0f));
		float random_value = static_cast<int32_t>(hw.GetRandomFloat(48.0f,60.0f));
		//float random_value = static_cast<int32_t>(hw.GetRandomFloat(60.0f,72.0f));
		//float random_value = static_cast<int32_t>(hw.GetRandomFloat(36.0f,48.0f));
		//float random_value = static_cast<int32_t>(hw.GetRandomFloat(72.0f,84.0f));
		//float random_value = 60.f;
		// add the value to the sequence
		the_sequence.push_back(random_value);
	}
}

// function to generate a new mod sequence
void generate_mod_sequence() {
	// clear the mod sequence
	mod_sequence.clear();
	// generate the mod sequence
	for (int i = 0; i < MAX_STEPS; i++) {
		// generate a random value between 0 and 1
		float random_value = hw.GetRandomFloat();
		// add the value to the mod sequence
		mod_sequence.push_back(random_value);
	}
}

// function to generate "slips" to apply to the sequence,
// given the slip amount (0 to 1) and slip range (0 to 1)
void generate_slips(float slip_amount) {
	// clear the slips
	the_slips.clear();
	// generate the slip vector
	for (int i = 0; i < MAX_STEPS; i++) {
		the_slips.push_back(0.0);
	}
	// convert the slip amount to a number of steps to slip
	int num_slips =	(int) (MAX_STEPS * slip_amount);
	// generate the slips
	for (int i = 0; i < num_slips; i++) {
		// pick a random step to slip (as long as it hasn't already been slipped this cycle)
		int slip_step = -1;
		while (slip_step < 0 || the_slips[slip_step] != 0.0) {
			slip_step = hw.GetRandomValue() % MAX_STEPS;
			
		}
		// pick a random amount to slip by (-1 to 1)
		// float slip_value = random::uniform() * slip_range * 2.0 - slip_range;
		//float slip_value = map(randomvcv::uniform());
		float slip_value =hw.GetRandomFloat(-12.0F,12.0F);
		// add the slip to the slip vector at the slip step
		the_slips[slip_step] = slip_value;
	}
}

void onReset() {
	// reset the step
	current_step = starting_step;
	// reset the steps gone through counter
	steps_gone_through = 0;
	// call the base class reset
	//Module::onReset(e);
}

void process_slips(float &output) {

	
	// set output channels
	//outputs[SEQUENCE_OUTPUT].setChannels(channels + 1);
	//outputs[GATE_OUTPUT].setChannels(channels + 1);
	//if (poly_mod) {
	//	outputs[MOD_SEQUENCE_OUTPUT].setChannels(channels + 1);
	//}
	//else {
	//	outputs[MOD_SEQUENCE_OUTPUT].setChannels(1);
	//}
	// get the starting step
	//starting_step = params[START_PARAM].Process();
	//starting_step = 0;
	starting_step = hw.GetKnobValue(hw.KNOB_8) * MAX_STEPS;
	starting_step = static_cast<int32_t>(starting_step);
	// get the number of steps
	int num_steps = hw.GetKnobValue(hw.KNOB_7) * MAX_STEPS;
	num_steps = static_cast<int32_t>(num_steps) + 1;
	//int num_steps = 16;
	// get the root note
	int root_note = hw.GetKnobValue(hw.KNOB_4) * 12;
	root_note = static_cast<int32_t>(root_note) + 1;
	//int root_note = 0;
	// get the scale
	int current_scale = hw.GetKnobValue(hw.KNOB_5) * quan.LAST_SCALE;
	current_scale = static_cast<int32_t>(current_scale);
	//int current_scale = 0;
	// get the slip amount
	float slip_amount = hw.GetKnobValue(hw.KNOB_1);
	//float slip_amount = 0;
	// get the step probability
	float step_prob = hw.GetKnobValue(hw.KNOB_6);
	//float step_prob = 1;

	float nn;
	
	// check if the starting step input is connected
	/*
	if (inputs[START_CV_INPUT].isConnected()) {
		// get the starting step input voltage
		float starting_step_input = inputs[START_CV_INPUT].getVoltage();
		// set the starting step
		starting_step = (int) ((starting_step_input / 10) * 64);
		starting_step %= 64;
		if (starting_step < 0) starting_step += 64;
		// x = (((x - x_min) % (x_max - x_min)) + (x_max - x_min)) % (x_max - x_min) + x_min;
		if (starting_step != last_starting_step) {
			current_step = starting_step + steps_gone_through;
		}
		last_starting_step = starting_step;
	}
	*/

	// check if the steps input is connected
	/*
	if (inputs[STEPS_CV_INPUT].isConnected()) {
		// get the steps input voltage
		float num_steps_input = inputs[STEPS_CV_INPUT].getVoltage();
		// check if the steps input voltage is out of bounds
		if (num_steps_input < 0 || num_steps_input > 10) {
			// clamp the steps input voltage
			num_steps_input = math::clamp(num_steps_input, 0.0f, 10.0f);
		}
		// set the number of steps
		num_steps = (int) ((num_steps_input / 10) * 64);
	}
	*/

	// check if the root input is connected
	/*
	if (inputs[ROOT_CV_INPUT].isConnected()) {
		// if the root input is not in v/oct mode
		if (!root_input_voct) {
			// get the root input voltage
			float root_note_input = inputs[ROOT_CV_INPUT].getVoltage();
			// check if the root input voltage is out of bounds
			if (root_note_input < 0 || root_note_input > 10) {
				// clamp the root input voltage
				root_note_input = math::clamp(root_note_input, 0.0f, 10.0f);
			}
			// set the root note
			root_note = (int) ((root_note_input / 10) * 12);
		}
		// if the root input is in v/oct mode
		else {
			// get the root input voltage
			float root_note_input = inputs[ROOT_CV_INPUT].getVoltage();
			// add 10 to the root input voltage to keep it positive
			root_note_input += 10;
			// get the octave
			float octave = floor(root_note_input);
			// strip out the octave
			float note = root_note_input - octave;
			// set the root note (0 to 11)
			root_note = (int)floor(note * 12) % 12;
		}
	}
	*/

	// check if the scale input is connected
	/*
	if (inputs[SCALE_CV_INPUT].isConnected()) {
		// get the scale input voltage
		float current_scale_input = inputs[SCALE_CV_INPUT].getVoltage();
		// check if the scale input voltage is out of bounds
		if (current_scale_input < 0 || current_scale_input > 10) {
			// clamp the scale input voltage
			current_scale_input = math::clamp(current_scale_input, 0.0f, 10.0f);
		}
		// set the scale
		current_scale = (int) ((current_scale_input / 10) * 11);
	}
	*/

	//if (rightExpander.module && rightExpander.module->model == modelSlipspander) {
	//	expanded = true;
	//	if (!was_expanded) get_custom_scale();
	//}
	//else {
		expanded = false;
	//}

	// check if the slip amount input is connected
	/*
	if (inputs[SLIPS_CV_INPUT].isConnected()) {
		// get the slip amount input voltage
		float slip_amount_input = inputs[SLIPS_CV_INPUT].getVoltage();
		// check if the slip amount input voltage is out of bounds
		if (slip_amount_input < 0 || slip_amount_input > 10) {
			// clamp the slip amount input voltage
			slip_amount_input = math::clamp(slip_amount_input, 0.0f, 10.0f);
		}
		// set the slip amount
		slip_amount = slip_amount_input / 10;
	}
	*/

	// check if the step probability input is connected
	/*
	if (inputs[PROB_CV_INPUT].isConnected()) {
		// get the step probability input voltage
		float step_prob_input = inputs[PROB_CV_INPUT].getVoltage();
		// check if the step probability input voltage is out of bounds
		if (step_prob_input < 0 || step_prob_input > 10) {
			// clamp the step probability input voltage
			step_prob_input = math::clamp(step_prob_input, 0.0f, 10.0f);
		}
		// set the step probability
		step_prob = step_prob_input / 10;
	}
	*/
	float trig = 0.f;

	// check if the clock input is high
	if (hw.gate_in[0].Trig()) {

		trig = 1.f;
		// increment the step
		current_step++;
		// increment curr_channel % channels
		curr_channel++;
		if (curr_channel > channels) curr_channel = 0;

		// check if the current step is higher than the number of steps
		if (current_step >= MAX_STEPS) {
			// loop back around to the beginning
			current_step = 0;
		}

		// increment the steps gone through counter
		steps_gone_through++;

		// if there are no steps left in the sequence
		if (steps_gone_through >= num_steps) {
			// reset the step
			current_step = starting_step;
			// reset the steps gone through counter
			steps_gone_through = 0;
			
			if(cur_eoc_loop >= eoc_loop_len) {
				// generate an eoc pulse
				eoc_pulse.trigger(0.1);
				cur_eoc_loop = 0;
			} else {
				cur_eoc_loop++;
			}

			
		}

		// reset the skip flag
		skip_step = false;
		// determine if the step should be skipped
		if (step_prob < 0.95f) {
			// get a random number between 0 and 1
			float rand = hw.GetRandomFloat();
			// check if the random number is greater than the step probability
			if (rand > step_prob) {
				// skip the step
				skip_step = true;
				trig = 0;
			}
		}
	}
	
	// check if the reset input is high
	//if (reset_trigger.process(hw.gate_in[1].Trig())) {
		// reset the step
	//	current_step = starting_step;
		// reset the steps gone through counter
	//	steps_gone_through = 0;
	//}

	
	

	// if we're on the first step
	if (current_step == starting_step) {
		// if we haven't generated new slips for this cycle
		if (!slips_generated) {
			// generate new slips
			generate_slips(slip_amount);
			// set the slips generated flag
			slips_generated = true;
		}
	} else {
		// reset the slips generated flag
		slips_generated = false;
	}

	// check if this step is a slip (the_slips[current_step] != 0)
	bool is_slip = the_slips[current_step] != 0;

	// get the voltage for the current step
	float out = math::clamp(the_sequence[current_step], 12.f, 84.f);
	//float mod_out = math::clamp(mod_sequence[current_step], -10.f, 10.f);

	// if the step is a slip
	if (is_slip) {
		// add the slip amount to the output
		out = math::clamp(the_sequence[current_step] + the_slips[current_step], 12.f, 84.f);
		if (mod_add_slips) {
			//mod_out = math::clamp(mod_sequence[current_step] + the_slips[current_step], -10.f, 10.f);
		}
	}

	// if the step should be skipped
	if (skip_step) {
		// check if the sequence output is connected
		//if (outputs[SEQUENCE_OUTPUT].isConnected()) {
			// set the output voltage to the last value
			// outputs[SEQUENCE_OUTPUT].setVoltage(quantize(last_value, root_note, current_scale));
			//for (int c = 0; c < channels + 1; c++) {
			//	if (expanded && custom_scale != NULL && custom_scale_len > 0) {
			//		if (c == curr_channel)
			//			outputs[SEQUENCE_OUTPUT].setVoltage(quan.quantize(last_value, root_note, custom_scale, custom_scale_len), c);
			//	} else {
			//		if (c == curr_channel)
			//			outputs[SEQUENCE_OUTPUT].setVoltage(quan.quantize(last_value, root_note, current_scale), c);
			//	}
			//}
			//w.SetCvOut1(round((quan.quantize(last_value, root_note, current_scale) / 12.f) * 819.2f));
			hw.SetCvOut1(round(((quan.quantize(last_value, root_note, current_scale)-60.f) / 12.f) * 819.2f));
			//float synthsig = synth.Process(trig, quan.quantize(last_value, root_note, current_scale)* 60.0f);

			nn = quan.quantize(last_value, root_note, current_scale);
			nn = static_cast<int32_t>(nn); // Quantize to semitones
			float synthsig = synth.Process(trig, nn);
        	output = synthsig;
		//}
		// check if the gate output is connected
		//if (outputs[GATE_OUTPUT].isConnected()) {
		//	// set the gate output to 0
		//	for (int c = 0; c < channels + 1; c++) {
		//		outputs[GATE_OUTPUT].setVoltage(0.f, c);
		//	}
		//}
		dsy_gpio_write(&hw.gate_out[0], false);

		/*
		if (outputs[MOD_SEQUENCE_OUTPUT].isConnected()) {
			if (mod_add_prob) {
				mod_out = last_mod_value;
			}
			if (mod_quantize) {
				if (poly_mod) {
					for (int c = 0; c < channels + 1; c++) {
						if (expanded && custom_scale != NULL && custom_scale_len > 0) {
							if (c == curr_channel)
								outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, custom_scale, custom_scale_len), c);
						} else {
							if (c == curr_channel)
								outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, current_scale));
						}
					}
				}
				else {
					if (expanded && custom_scale != NULL && custom_scale_len > 0) {
						outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, custom_scale, custom_scale_len));
					} else {
						outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, current_scale));
					}
				}
			} else {
				if (poly_mod) {
					for (int c = 0; c < channels + 1; c++) {
						if (c == curr_channel)
							outputs[MOD_SEQUENCE_OUTPUT].setVoltage(mod_out, c);
					}
				}
				else {
					outputs[MOD_SEQUENCE_OUTPUT].setVoltage(mod_out);
				}
			}
		}
		*/
		// set the gate light
		//lights[GATE_LIGHT].setBrightness(0);
	}
	else {
		// set the last value
		last_value = out;
		//last_mod_value = mod_out;
		// check if the sequence output is connected
		//if (outputs[SEQUENCE_OUTPUT].isConnected()) {
			// set the output voltage
			//for (int c = 0; c < channels + 1; c++) {
			//	if (expanded && custom_scale != NULL && custom_scale_len > 0) {
			//		if (c == curr_channel)
			//			outputs[SEQUENCE_OUTPUT].setVoltage(quan.quantize(out, root_note, custom_scale, custom_scale_len), c);
			//	} else {
			//		if (c == curr_channel)
						//outputs[SEQUENCE_OUTPUT].setVoltage(quan.quantize(out, root_note, current_scale), c);
						hw.SetCvOut1(round(((quan.quantize(out, root_note, current_scale)-60.f) / 12.f) * 819.2f));
						// Synthesize Plucks
						
						nn = quan.quantize(out, root_note, current_scale);
						//nn = 12.0f +  60.0f;
    					nn = static_cast<int32_t>(nn); // Quantize to semitones
						float synthsig = synth.Process(trig, nn);
        				output = synthsig;
			//	}
			//}
		//}
		// check if the gate output is connected
		//if (outputs[GATE_OUTPUT].isConnected()) {
			// set the gate output to the incoming clock signal
		//	for (int c = 0; c < channels + 1; c++) {
		//		c == curr_channel ?
		//			outputs[GATE_OUTPUT].setVoltage(inputs[CLOCK_INPUT].getVoltage(), c)
		//			: outputs[GATE_OUTPUT].setVoltage(0.f, c);
		//	}
		//}
		dsy_gpio_write(&hw.gate_out[0], hw.gate_in[0].State() ? true : false);

		// check if the slip gate output is connected
		//if (outputs[SLIP_GATE_OUTPUT].isConnected()) {
			// set the slip gate output to the incoming clock signal
		//	outputs[SLIP_GATE_OUTPUT].setVoltage(is_slip ? inputs[CLOCK_INPUT].getVoltage() : 0);
		//}
		// check if the mod sequence output is connected
		/*
		if (outputs[MOD_SEQUENCE_OUTPUT].isConnected()) {
			if (mod_quantize) {
				if (poly_mod) {
					for (int c = 0; c < channels + 1; c++) {
						if (expanded && custom_scale != NULL && custom_scale_len > 0) {
							if (c == curr_channel)
								outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, custom_scale, custom_scale_len), c);
						} else {
							if (c == curr_channel)
								outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, current_scale), c);
						}
					}
				}
				else {
					if (expanded && custom_scale != NULL && custom_scale_len > 0) {
						outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, custom_scale, custom_scale_len));
					} else {
						outputs[MOD_SEQUENCE_OUTPUT].setVoltage(quan.quantize(mod_out, root_note, current_scale));
					}
				}
			}
			else {
				if (poly_mod) {
					for (int c = 0; c < channels + 1; c++) {
						if (c == curr_channel)
							outputs[MOD_SEQUENCE_OUTPUT].setVoltage(mod_out, c);
					}
				}
				else {
					outputs[MOD_SEQUENCE_OUTPUT].setVoltage(mod_out);
				}
			}
		}
		*/

		// set the gate light
		//lights[GATE_LIGHT].setBrightness(inputs[CLOCK_INPUT].getVoltage() / 10);

		// set the slip gate light
		//lights[SLIP_GATE_LIGHT].setBrightness(is_slip ? inputs[CLOCK_INPUT].getVoltage() / 10 : 0);
	}
	

	// set the eoc output
	//outputs[EOC_OUTPUT].setVoltage(eoc_pulse.process(hw.AudioSampleRate()) ? 10.f : 0.f);
	dsy_gpio_write(&hw.gate_out[1], eoc_pulse.process((1/hw.AudioSampleRate())) ? 10.f : 0.f);
	// set the eoc light
	//lights[EOC_LIGHT].setBrightness(eoc_pulse.process(args.sampleTime) ? 1.f : 0.f);

	
	// set the expanded light
	//lights[EXPANDED_LIGHT].setBrightness(expanded ? 1.f : 0.f);

	// set the was_expanded flag
	was_expanded = expanded;
}


void SetStepLed(int step) {
	if(step < 8) {
		hw.SetRGBColor(hw.RGB_LED_1,hw.BLUE);
	} else if(step > 7 && step < 16){
		hw.SetRGBColor(hw.RGB_LED_2,hw.BLUE);
	} else if(step > 15 && step < 24) {
		hw.SetRGBColor(hw.RGB_LED_3,hw.BLUE);
	} else if(step > 23) {
		hw.SetRGBColor(hw.RGB_LED_4,hw.BLUE);
	}
	switch (step)
	{
	case 0:
	case 8:
	case 16:
	case 24:
		hw.SetGreenLeds(hw.GREEN_LED_3,1.f);
		break;
	case 1:
	case 9:
	case 17:
	case 25:
		hw.SetGreenLeds(hw.GREEN_LED_4,1.f);
		break;
	case 2:
	case 10:
	case 18:
	case 26:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_3,1.f);
		break;
	case 3:
	case 11:
	case 19:
	case 27:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_4,1.f);
		break;
	case 4:
	case 12:
	case 20:
	case 28:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_6,1.f);
		break;
	case 5:
	case 13:
	case 21:
	case 29:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_5,1.f);
		break;
	case 6:
	case 14:
	case 22:
	case 30:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_2,1.f);
		break;
	case 7:
	case 15:
	case 23:
	case 31:
		hw.SetGreenDirectLeds(hw.GREEN_D_LED_1,1.f);
		break;
	}
}