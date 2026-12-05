/* SPDX-License-Identifier: GPL-2.0-only */
#include "../ui/scene-raster.c"
#include <assert.h>
#include <stdio.h>
int main(void){
 mp_ui_scene *s=calloc(1,sizeof *s);assert(s);unsigned width=17,height=19;uint32_t *source=malloc(width*height*4);assert(source);s->asset[0].pixels=source;
 for(unsigned pattern=0;pattern<5;pattern++)for(unsigned rotated=0;rotated<2;rotated++)for(unsigned frame=0;frame<8;frame++){
  if(!frame){sc_raster_clear(s,0);for(unsigned i=0;i<width*height;i++){unsigned alpha=pattern==0?0:pattern==1?255:pattern==2?(i%2?255:0):pattern==3?i%256:(i*73)%256;source[i]=((i*13079)&0xffffff)<<8|alpha;}}
  uint32_t actual[29*31+32],expected[29*31+32];for(unsigned i=0;i<29*31+32;i++)actual[i]=expected[i]=0x8273ac;
  mp_ui_canvas c={actual+16+(rotated?28*31:0),29,31,rotated?-31:1,rotated?1:29};
  mp_ui_canvas ref={expected+16+(rotated?28*31:0),29,31,c.x_stride,c.y_stride};
  mp_ui_bounds b={-8+(int)frame*3,-4+(int)frame,35,39};mp_ui_scene_image im={source,NULL,width,height,MP_UI_SCENE_RGBA,1,width};
  for(unsigned y=0;y<31;y++)for(unsigned x=0;x<29;x++)if((int)x>=b.x&&(int)x<b.x+b.width&&(int)y>=b.y&&(int)y<b.y+b.height){unsigned sx=(unsigned)((x-b.x)*width/b.width),sy=(unsigned)((y-b.y)*height/b.height);uint32_t v=source[sy*width+sx];uint32_t *p=ref.pixels+x*ref.x_stride+y*ref.y_stride;*p=mp_pixel_blend(*p,v>>8,v&255);}
  assert(sc_raster_image(s,&c,b,&im,0,0,width,height));assert(!memcmp(actual,expected,sizeof actual));assert(s->raster_bytes<=8*1024*1024);
 }
 sc_raster_clear(s,0);assert(!s->raster_bytes);free(source);free(s);puts("Raster coverage: transparent,opaque,mixed,clipped,moving and rotated exact pixel parity and guards passed");
}
