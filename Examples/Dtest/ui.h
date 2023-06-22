#ifndef PLAITS_UI_H_
#define PLAITS_UI_H_


#include "../../daisy_white.h"
#include "arp.h"

#define NUM_ARPS 2



using namespace daisy;
using namespace white;



class Ui {
 public:
  Ui() { }
  ~Ui() { }
  
  void Init(Arp** arp, 
            DaisyWhite* hw);
  
  void Poll();
  
  
  
  
 private:
  void UpdateLEDs();
  DaisyWhite* hw_;
  Arp* arp_[NUM_ARPS];

    int ui_task_;
  int pwm_counter_[NUM_ARPS];
};

#endif  // PLAITS_UI_H_
