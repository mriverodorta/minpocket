// SPDX-License-Identifier: GPL-2.0-only
#include "font.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum {W=640,H=180,N=W*H,G=16};
static uint32_t a[N+G*2],b[N+G*2],rot[N+G*2];
int main(void){
 struct mp_font_surface sa={a+G,W,H,1,W},sb={b+G,W,H,1,W},sr={rot+G+(W-1)*H,W,H,-H,1};
 for(unsigned scale=1;scale<=8;scale++){
  memset(a,0,sizeof a);memset(b,0,sizeof b);
  mp_font_draw(&sa,4,24,scale,"Été Ag Fusion",1);mp_font_draw_px(&sb,4,24,scale*7,"Été Ag Fusion",1);
  assert(!memcmp(a,b,sizeof a));assert(mp_font_width("Été Ag Fusion",scale)==mp_font_width_px("Été Ag Fusion",scale*7));
 }
 for(unsigned height=14;height<=84;height++){
  memset(a,0,sizeof a);mp_font_draw_px(&sa,4,36,height,"A",1);
  unsigned first=H,last=0;
  for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++)if(sa.pixels[y*W+x]){if(y<first)first=y;if(y>last)last=y;}
  assert(first==36&&last-first+1==height);
  for(unsigned i=0;i<N+G*2;i++)a[i]=rot[i]=0x123456;
  mp_font_draw_px(&sa,-4,-3,height,"Été g Fusion",1);mp_font_draw_px(&sr,-4,-3,height,"Été g Fusion",1);
  for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++)assert(sa.pixels[y*W+x]==sr.pixels[-(ptrdiff_t)x*H+y]);
  for(unsigned i=0;i<G;i++)assert(a[i]==0x123456&&a[G+N+i]==0x123456&&rot[i]==0x123456&&rot[G+N+i]==0x123456);
 }
 assert(mp_font_width_px("Metroid Fusion",42)==498);
 assert(mp_font_width_px("Metroid Fusion",56)<=675&&mp_font_width_px("Metroid Fusion",57)>675);
 puts("Pixel fonts: exact integer-scale equivalence, UTF-8, one-pixel capital heights, clipping and portrait strides passed.");
}
