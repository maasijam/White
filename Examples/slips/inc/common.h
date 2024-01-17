#pragma once
#include "common.h"
#include "math.h"






/** Digital signal processing routines and classes
*/
namespace dsp {


// Constants

static const float FREQ_C4 = 261.6256f;
static const float FREQ_A4 = 440.0000f;
static const float FREQ_SEMITONE = 1.0594630943592953f;

// Mathematical functions

/** The normalized sinc function
See https://en.wikipedia.org/wiki/Sinc_function
*/


// Conversion functions



template <typename T>
T dbToAmplitude(T db) {
	return std::pow(10, db / 20);
}

// Functions for parameter scaling



template <typename T>
T cubic(T x) {
	return x * x * x;
}



template <typename T>
T quintic(T x) {
	// optimal with -fassociative-math
	return x * x * x * x * x;
}






/** Useful for storing arrays of samples in ring buffers and casting them to `float*` to be used by interleaved processors, like SampleRateConverter */
template <size_t CHANNELS, typename T = float>
struct Frame {
	T samples[CHANNELS];
};


} // namespace dsp

