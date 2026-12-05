/* SPDX-License-Identifier: GPL-2.0-only */
#include "../pixel-span.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t seed=1;
static uint32_t next(void){seed=seed*1664525u+1013904223u;return seed;}
int main(void){
 uint32_t actual[80],expected[80];
 for(unsigned alpha=0;alpha<=255;alpha++)for(unsigned count=0;count<=65;count++)for(unsigned offset=0;offset<4;offset++){
  for(unsigned i=0;i<80;i++)actual[i]=expected[i]=next();
  uint32_t ink=next();for(unsigned i=0;i<count;i++)expected[offset+i]=mp_pixel_blend(expected[offset+i],ink,alpha);
  mp_pixel_blend_span(actual+offset,count,ink,alpha);assert(!memcmp(actual,expected,sizeof actual));
 }
 for(unsigned n=0;n<=65152;n++)assert(n/255==((n+1+(n>>8))>>8));
 puts("Pixel spans: all alpha levels, tails, offsets, unused high bytes and buffer guards match scalar output");
}
