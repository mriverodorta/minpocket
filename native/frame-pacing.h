/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_FRAME_PACING_H
#define MP_FRAME_PACING_H
#include <stdint.h>
/* Queue after the preceding refresh so legacy KMS presents on the selected
 * refresh. Rendering can finish earlier without blocking input or services. */
static inline uint64_t mp_frame_submit_at(uint64_t presented,uint64_t period,unsigned fps,uint64_t now)
{
 if(!fps||!period||!presented||now<presented)return now;
 uint64_t denominator=period*fps;
 unsigned ticks=(unsigned)((UINT64_C(1000000000)+denominator/2)/denominator);
 if(ticks<=1||now-presented>period*ticks*2)return now;
 uint64_t earliest=presented+period*(ticks-1)+period/8;
 return earliest>now?earliest:now;
}
#endif
