// SPDX-License-Identifier: GPL-2.0-only
#include "display-idle.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 struct mp_display_idle s={0};mp_display_idle_tick(&s,1000,30,1,0);
 assert(mp_display_idle_wait(&s,1000)==20000);
 mp_display_idle_tick(&s,20999,30,1,0);assert(s.phase==MP_DISPLAY_AWAKE);
 mp_display_idle_tick(&s,21000,30,1,0);assert(s.phase==MP_DISPLAY_DIM&&mp_display_idle_level(&s,8)==2);
 assert(mp_display_idle_level(&s,1)==1);mp_display_idle_tick(&s,31000,30,1,0);assert(s.phase==MP_DISPLAY_OFF&&mp_display_idle_level(&s,8)==0);
 assert(mp_display_idle_input(&s,305,1,32000));assert(s.phase==MP_DISPLAY_AWAKE);
 assert(mp_display_idle_input(&s,305,2,33000));assert(mp_display_idle_input(&s,103,1,33100));
 assert(mp_display_idle_input(&s,305,0,33200));assert(mp_display_idle_input(&s,103,0,33300));
 assert(!mp_display_idle_input(&s,103,1,34000));mp_display_idle_tick(&s,100000,30,1,0);assert(s.phase==MP_DISPLAY_AWAKE);
 mp_display_idle_input(&s,103,0,100100);mp_display_idle_tick(&s,130100,30,1,0);assert(s.phase==MP_DISPLAY_OFF);
 mp_display_idle_tick(&s,130101,30,1,1);assert(s.phase==MP_DISPLAY_AWAKE);
 mp_display_idle_tick(&s,150102,30,0,0);assert(s.phase==MP_DISPLAY_AWAKE);
 mp_display_idle_tick(&s,180102,30,0,0);assert(s.phase==MP_DISPLAY_OFF);
 mp_display_idle_lost(&s,180103);assert(!s.held&&!s.wake_barrier&&s.phase==MP_DISPLAY_AWAKE);
 mp_display_idle_tick(&s,180104,0,1,0);mp_display_idle_tick(&s,999999,0,1,0);assert(s.phase==MP_DISPLAY_AWAKE&&mp_display_idle_wait(&s,999999)==UINT_MAX);
 /* Long durations dim only in their final ten seconds and turn off at their deadline. */
 const unsigned long_timeouts[]={600,1200,1800};
 for(unsigned i=0;i<3;i++){
  struct mp_display_idle long_idle={0};uint64_t start=10000000,off=start+(uint64_t)long_timeouts[i]*1000;
  mp_display_idle_tick(&long_idle,start,long_timeouts[i],1,0);
  assert(mp_display_idle_wait(&long_idle,start)==long_timeouts[i]*1000-10000);
  mp_display_idle_tick(&long_idle,off-10001,long_timeouts[i],1,0);assert(long_idle.phase==MP_DISPLAY_AWAKE);
  mp_display_idle_tick(&long_idle,off-10000,long_timeouts[i],1,0);assert(long_idle.phase==MP_DISPLAY_DIM);
  assert(mp_display_idle_wait(&long_idle,off-10000)==10000);
  mp_display_idle_tick(&long_idle,off-1,long_timeouts[i],1,0);assert(long_idle.phase==MP_DISPLAY_DIM);
  mp_display_idle_tick(&long_idle,off,long_timeouts[i],1,0);assert(long_idle.phase==MP_DISPLAY_OFF);
 }
 puts("Display idle: deadlines, long durations, dimming, Never, inhibition, held keys, wake chord consumption and lost-input recovery passed.");
}
