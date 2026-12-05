// SPDX-License-Identifier: GPL-2.0-only
#include "asset-codec.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint64_t error(const uint32_t *source,size_t n,const uint32_t *palette,const uint8_t *indices)
{uint64_t total=0;for(size_t i=0;i<n;i++)for(unsigned s=0;s<24;s+=8){int d=(int)((source[i]>>s)&255)-(int)((palette[indices[i]]>>s)&255);total+=(unsigned)(d*d);}return total;}
int main(void)
{
 enum {N=128*64};uint32_t source[N],saved[N],palette[256],again[256];uint8_t indices[N],repeat[N];
 for(unsigned i=0;i<N;i++)source[i]=(i%256)*65537u;
 assert(mp_asset_palette(source,N,palette,indices,0)==256);assert(!error(source,N,palette,indices));
 /* One rare extra color must not collapse a 256-step grayscale ramp into
  * coarse histogram buckets. Use the full 256-entry adaptive palette. */
 source[N-1]=0x000100;assert(mp_asset_palette(source,N,palette,indices,40)==256);assert(error(source,N,palette,indices)<N/10);
 for(unsigned y=0;y<64;y++)for(unsigned x=0;x<128;x++)source[y*128+x]=(x*2)<<16|(y*4)<<8|(x+y);
 memcpy(saved,source,sizeof source);unsigned colors=mp_asset_palette(source,N,palette,indices,40);assert(colors>1&&colors<=256);assert(!memcmp(saved,source,sizeof source));
 uint64_t e=error(source,N,palette,indices);assert(e>0&&e<=40u*3*N);
 assert(mp_asset_palette(source,N,again,repeat,40)==colors);assert(!memcmp(again,palette,sizeof palette)&&!memcmp(repeat,indices,sizeof indices));
 assert(!mp_asset_palette(source,N,palette,indices,0));assert(!memcmp(saved,source,sizeof source));
 /* A uniformly populated RGB cube cannot meet this quality limit with 256
  * colors. Rejection must leave the full-color source available for fallback. */
 for(unsigned i=0;i<N;i++)source[i]=((i&31)*8)<<16|(((i>>5)&15)*16)<<8|(((i>>9)&15)*16);
 memcpy(saved,source,sizeof source);assert(!mp_asset_palette(source,N,palette,indices,40));assert(!memcmp(saved,source,sizeof source));
 assert(!mp_asset_palette(NULL,N,palette,indices,40));assert(!mp_asset_palette(source,0,palette,indices,40));assert(!mp_asset_palette(source,16u*1024u*1024u+1,palette,indices,40));
 assert(!mp_asset_palette(source,N,NULL,indices,40));assert(!mp_asset_palette(source,N,palette,NULL,40));
 printf("Palette: exact colors, adaptive reduction, deterministic output, quality rejection, unchanged source and input bounds passed (gradient MSE %.3f).\n",e/(3.0*N));
}
