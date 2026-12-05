/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../apps/input-plus/model.h"
#include "../sdk/include/minpocket-controls.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
 for(int b=0;b<=1;b++){
  mp_ui_controls_configure((mp_ui_control_policy){b,400,80});struct input_state state;input_init(&state,-1);input_focus(&state,true);
  int confirm=b?BTN_SOUTH:BTN_EAST,back=b?BTN_EAST:BTN_SOUTH;
  assert(input_event(&state,EV_KEY,back,1,1000,-1));assert(state.down[back]&&!state.down[confirm]);
  input_event(&state,EV_KEY,back,0,1010,-1);
  assert(!input_event(&state,EV_KEY,confirm,1,1020,-1));assert(state.capture&&state.down[confirm]&&!state.down[back]);
  input_event(&state,EV_KEY,confirm,0,1030,-1);assert(!state.down[confirm]);
 }
 puts("Input Plus controls: both confirmation layouts preserve raw physical button readings and test-mode ownership passed.");return 0;
}
