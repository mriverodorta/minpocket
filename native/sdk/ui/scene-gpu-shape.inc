/* SPDX-License-Identifier: GPL-2.0-only */
/* Match document.c's integer rounded-panel coverage, including clipped panels.
 * Color and opacity stay uniforms, so every row can share the same mask. */
static uint64_t rounded_signature(unsigned w,unsigned h,unsigned radius){return identity("native-rounded-panel",w,h,radius);}
static unsigned rounded_mask(unsigned w,unsigned h,unsigned radius){
 uint64_t signature=rounded_signature(w,h,radius);unsigned key=find(signature);if(key)return key;
 if(!w||!h||w>1920||h>1440||radius>128)return 0;size_t count=(size_t)w*h;unsigned char *p=malloc(count);if(!p)return 0;
 for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
  int dx=(int)x<(int)radius?(int)radius-1-(int)x:(int)x>=(int)w-(int)radius?(int)x-((int)w-(int)radius):0;
  int dy=(int)y<(int)radius?(int)radius-1-(int)y:(int)y>=(int)h-(int)radius?(int)y-((int)h-(int)radius):0;
  p[(size_t)y*w+x]=dx*dx+dy*dy<=(int)(radius*radius)?255:0;
 }
 key=upload(signature,w,h,1,p,-1,0);free(p);return key;
}
