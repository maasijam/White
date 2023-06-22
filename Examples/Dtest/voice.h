
#ifndef PLAITS_DSP_VOICE_H_
#define PLAITS_DSP_VOICE_H_

#include "../../stmlib/stmlib.h"
#include "daisysp.h"

using namespace daisysp;


struct Patch {
  int engine;
  float oscfreq;
};

class Voice {
 public:
  Voice() { }
  ~Voice() { }

  struct Frame {
    short out;
    short aux;
  };

  void Init(float samplerate);
  void Render(
      const Patch& patch,
      Frame* frames,
      size_t size);

    private:
    Oscillator osc1,osc2;
};

#endif  