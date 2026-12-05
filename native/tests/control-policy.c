/* SPDX-License-Identifier: GPL-2.0-only */
#include "direction-repeat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 for(int confirm=0;confirm<=1;confirm++)for(unsigned delay=400;delay<=1000;delay+=100)for(unsigned interval=50;interval<=150;interval+=10){
  mp_ui_controls_configure((mp_ui_control_policy){confirm,delay,interval});
  mp_ui_control_policy p=mp_ui_controls_policy();assert(p.confirm_b==confirm&&p.delay_ms==delay&&p.interval_ms==interval);
  assert(mp_ui_controls_code(305)==(confirm?304u:305u));assert(mp_ui_controls_code(304)==(confirm?305u:304u));assert(mp_ui_controls_code(103)==103);
  assert(!strcmp(mp_ui_controls_confirm_label(),confirm?"B":"A"));assert(!strcmp(mp_ui_controls_back_label(),confirm?"A":"B"));
  struct mp_direction_repeat r={0};assert(mp_direction_repeat_input(&r,103,1,1000));assert(mp_direction_repeat_wait(&r,1000)==delay);
  assert(!mp_direction_repeat_input(&r,103,2,1010));assert(!mp_direction_repeat_take(&r,1000+delay-1));assert(mp_direction_repeat_take(&r,1000+delay)==103);
  assert(!mp_direction_repeat_take(&r,1000+delay+interval-1));assert(mp_direction_repeat_take(&r,1000+delay+interval)==103);
  assert(mp_direction_repeat_take(&r,10000)==103);assert(!mp_direction_repeat_take(&r,10000));
  mp_direction_repeat_input(&r,103,0,10001);assert(!mp_direction_repeat_take(&r,20000));
 }
 mp_ui_controls_configure((mp_ui_control_policy){2,450,55});mp_ui_control_policy p=mp_ui_controls_policy();assert(!p.confirm_b&&p.delay_ms==400&&p.interval_ms==80);
 puts("Control policy: 154 layout/timing combinations, inclusive bounds, defaults, prompt labels, release priority and no repeat bursts passed.");return 0;
}
