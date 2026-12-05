/* SPDX-License-Identifier: GPL-2.0-only */
#include "../frame-pacing.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 uint64_t p=1000000000,period=16666667;
 assert(mp_frame_submit_at(p,period,30,p+1000000)==p+period+period/8);
 assert(mp_frame_submit_at(p,period,30,p+25000000)==p+25000000);
 assert(mp_frame_submit_at(p,period,30,p+100000000)==p+100000000);
 assert(mp_frame_submit_at(p,period,60,p+1)==p+1);
 assert(mp_frame_submit_at(p,period,0,p+1)==p+1);
 assert(mp_frame_submit_at(0,period,30,p)==p);
 assert(mp_frame_submit_at(p,0,30,p+1)==p+1);
 assert(mp_frame_submit_at(p,period,30,p-1)==p-1);
 period=8333333;
 assert(mp_frame_submit_at(p,period,30,p+1)==p+3*period+period/8);
 puts("Frame pacing:30fps windows at60/120Hz, unpaced, idle, overdue and clock reset passed");
}
