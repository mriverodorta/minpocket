// SPDX-License-Identifier: GPL-2.0-only
#include "asset-cache.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static double smooth_ref(double t){if(t<0)return 0;if(t>1)return 1;return t*t*(3-2*t);}
static double reference(unsigned x,unsigned y)
{
 double a=(960.-x)/720.,b=((double)y-360.)/331.;
 double c=((double)x-192.)/614.,d=((double)y-201.)/446.;
 double shade=smooth_ref((1.-c*c-d*d)/(1.-53084./65536.));
 return smooth_ref(1.-a*a-b*b)*(1.-.94*shade);
}
int main(void)
{
 static const unsigned char source[]={0,1,2,3};static const uint32_t palette[256]={0xffffff,0xff0000,0x00ff00,0x0000ff};
 struct mp_game_art art={2,2,source,palette};
 struct mp_asset_spec s={&art,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",MP_ASSET_CURVED_BACKGROUND,960,720,0x24283b,25,4,94};
 unsigned levels[256]={0},count=0;double max_error=0;
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++){
  unsigned alpha=mp_asset_curved_alpha(&s,x,y);assert(alpha<=65536);
  if(x<=240)assert(alpha==0);
  if(y==0||y==719)assert(alpha==0);
  {unsigned index=alpha*255/65536;if(!levels[index]){levels[index]=1;++count;}}
  double error=fabs((double)alpha/65536.-reference(x,y));if(error>max_error)max_error=error;
 }
 assert(count>200);assert(max_error<.001);printf("Maximum fixed-point/oracle opacity error: %.7f\n",max_error);
 assert(mp_asset_curved_alpha(&s,450,360)>mp_asset_curved_alpha(&s,450,100));
 assert(mp_asset_curved_alpha(&s,650,270)<8000);
 struct mp_asset_spec plain=s;plain.top_contrast=0;
 assert(mp_asset_curved_alpha(&plain,650,270)>mp_asset_curved_alpha(&s,650,270));
 for(unsigned y=0;y<720;y+=7)for(unsigned x=0;x<960;x+=7){
  double dx=(960.-x)/720.,dy=((double)y-360.)/331.;
  assert(fabs((double)mp_asset_curved_alpha(&plain,x,y)/65536.-smooth_ref(1.-dx*dx-dy*dy))<.0001);
 }

 size_t bytes=960*720*sizeof(uint32_t);uint32_t *full=malloc(bytes),*parts=malloc(bytes),*portrait=malloc(bytes);assert(full&&parts&&portrait);
 assert(!mp_asset_render(&s,full));
 memset(parts,0,bytes);for(unsigned x=0;x<960;x+=60)assert(!mp_asset_render_region(&s,x,0,60,720,parts+x*720,720,1));
 assert(!memcmp(full,parts,bytes));
 assert(!mp_asset_render_region(&s,0,0,960,720,portrait+959*720,-720,1));
 for(unsigned x=0;x<960;x++)for(unsigned y=0;y<720;y++)assert(full[x*720+y]==portrait[(959-x)*720+y]);
 assert(mp_asset_render_region(&s,950,0,20,720,parts,720,1));
 free(full);free(parts);free(portrait);
 puts("Curved mask: 691,200 independent math samples, dark left quarter, smooth levels, text shade, clipping without seams and portrait strides passed.");
}
