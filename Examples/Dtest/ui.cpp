// Copyright 2016 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// UI and CV processing ("controller" and "view")

#include "ui.h"

#include <algorithm>

  
using namespace white;



void Ui::Init(Arp** arp, DaisyWhite* hw) {
  hw_ = hw;
  ui_task_ = 0;  

  for (size_t i = 0; i < NUM_ARPS; i++)
  {
   
    
    
    
    arp_[i] = arp[i];
   
   
  }

  
}








void Ui::UpdateLEDs() {
  hw_->ClearLeds();
  for (size_t i = 0; i < NUM_ARPS; i++)
  {
         ++pwm_counter_[i];
    
    int pwm_counter = pwm_counter_[i] & 15;
    int triangle = (pwm_counter_[i] >> 4) & 31;
    triangle = triangle < 16 ? triangle : 31 - triangle;
    if (pwm_counter < triangle) {
        hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(i),DaisyWhite::ORANGE);
    }
    if (arp_[i]->isTrig) {
        hw_->SetRGBColor(static_cast<DaisyWhite::LeddriverLeds>(i+2),DaisyWhite::BLUE);
    }
  }
  hw_->UpdateLeds();
}

void Ui::Poll() {

  
  ui_task_ = (ui_task_ + 1) % 3;
  switch (ui_task_) {
    case 0:
      UpdateLEDs();
      break;
    case 1:
      //ReadAllSwitches();
      break;
    
    case 2:
      //ProcessPotsHiddenParameters();
      break;
    
  }
  

}

















