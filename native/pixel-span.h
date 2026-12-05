/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PIXEL_SPAN_H
#define MP_PIXEL_SPAN_H
#include "pixel.h"
#if defined(__aarch64__)
#include <arm_neon.h>
#endif
/* Exact straight-alpha RGB blending. The scalar tail is also the portable
 * backend. Partial-alpha output ignores the unused high byte, like pixel.h. */
static inline void mp_pixel_blend_span(uint32_t *out,unsigned count,uint32_t ink,unsigned alpha)
{
 if(!alpha)return;
 if(alpha>=255){for(unsigned i=0;i<count;i++)out[i]=ink;return;}
 unsigned i=0;
#if defined(__aarch64__)
 uint8x16_t source=vreinterpretq_u8_u32(vdupq_n_u32(ink&0xffffffu));
 uint8x8_t a=vdup_n_u8((unsigned char)alpha),inverse=vdup_n_u8((unsigned char)(255-alpha));
 uint16x8_t one=vdupq_n_u16(1),round=vdupq_n_u16(127);
 for(;i+4<=count;i+=4){
  uint8x16_t destination=vreinterpretq_u8_u32(vandq_u32(vld1q_u32(out+i),vdupq_n_u32(0xffffffu)));
  uint16x8_t low=vmlal_u8(vmull_u8(vget_low_u8(source),a),vget_low_u8(destination),inverse);
  uint16x8_t high=vmlal_u8(vmull_u8(vget_high_u8(source),a),vget_high_u8(destination),inverse);
  low=vaddq_u16(low,round);high=vaddq_u16(high,round);
  /* floor(n/255), exact over the full rounded 8-bit blend range. */
  low=vaddq_u16(low,vaddq_u16(one,vshrq_n_u16(low,8)));
  high=vaddq_u16(high,vaddq_u16(one,vshrq_n_u16(high,8)));
  vst1q_u32(out+i,vreinterpretq_u32_u8(vcombine_u8(vshrn_n_u16(low,8),vshrn_n_u16(high,8))));
 }
#endif
 for(;i<count;i++)out[i]=mp_pixel_blend(out[i],ink,alpha);
}
#endif
