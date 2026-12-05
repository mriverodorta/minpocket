/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCENE_FADE_H
#define MP_SCENE_FADE_H
#include <stdint.h>
static inline unsigned sc_square_ratio(int64_t delta,unsigned radius){if(!radius)return 262144;int64_t q=delta*65536/(int64_t)radius;if(q>131072||q< -131072)return 262144;return (unsigned)(q*q>>16);}
static inline unsigned sc_smooth(unsigned t){return t>=65536?65536:(unsigned)((((uint64_t)t*t)>>16)*(196608u-2*t)>>16);}
static inline unsigned sc_curved_alpha(unsigned w,unsigned h,unsigned left,unsigned inset,unsigned shade,unsigned x,unsigned y){
 unsigned q=sc_square_ratio((int64_t)w-x,w*(100-left)/100)+sc_square_ratio((int64_t)y-h/2,h*(50-inset)/100);if(q>=65536)return 0;unsigned alpha=sc_smooth(65536-q);
 if(shade){unsigned t=sc_square_ratio((int64_t)x-w/5,w*64/100)+sc_square_ratio((int64_t)y-h*28/100,h*62/100);unsigned f=t<=53084?65536:t>=65536?0:sc_smooth((unsigned)((uint64_t)(65536-t)*65536/(65536-53084)));alpha=(unsigned)((uint64_t)alpha*(65536-(uint64_t)f*shade/100)>>16);}
 static const unsigned char bayer[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};unsigned v=alpha*255,a=v>>16;if((v&65535)>(unsigned)bayer[y&3][x&3]*4096+2048&&a<255)++a;return a;
}
#endif
