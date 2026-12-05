/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-internal.h"
#include "../../pixel.h"
#include <stdlib.h>
#include <string.h>
#define RASTER_LIMIT (8u*1024*1024)
void sc_raster_clear(mp_ui_scene *s,unsigned slot){
 struct mp_scene_asset *a=&s->asset[slot];
 if(a->raster_rgb)s->raster_bytes-=a->raster_bytes;
 free(a->raster_rgb);free(a->raster_alpha);free(a->raster_runs);free(a->raster_columns);
 a->raster_rgb=NULL;a->raster_alpha=NULL;a->raster_runs=NULL;a->raster_columns=NULL;a->raster_w=a->raster_h=a->raster_bytes=0;
}
static unsigned alpha_class(unsigned alpha){return alpha==0?0:alpha==255?255:256;}
/* Immutable coverage runs avoid scanning every opaque/transparent alpha byte
 * on each frame. Metadata shares the existing eight-MiB raster budget. */
static void coverage(mp_ui_scene *s,unsigned slot)
{
 struct mp_scene_asset *a=&s->asset[slot];unsigned w=a->raster_w,h=a->raster_h;
 if(h>UINT16_MAX)return;size_t count=0;
 for(unsigned x=0;x<w;x++)for(unsigned y=0;y<h;){unsigned kind=alpha_class(a->raster_alpha[(size_t)x*h+y]);while(++y<h&&alpha_class(a->raster_alpha[(size_t)x*h+y])==kind){}++count;}
 size_t extra=count*sizeof *a->raster_runs+((size_t)w+1)*sizeof *a->raster_columns;
 if(extra>RASTER_LIMIT-a->raster_bytes)return;
 while(s->raster_bytes+extra>RASTER_LIMIT){unsigned victim=32;for(unsigned i=0;i<32;i++)if(i!=slot&&s->asset[i].raster_rgb&&(victim==32||s->asset[i].raster_age<s->asset[victim].raster_age))victim=i;if(victim==32)return;sc_raster_clear(s,victim);}
 struct mp_scene_raster_run *runs=malloc(count*sizeof *runs);unsigned *columns=malloc(((size_t)w+1)*sizeof *columns);
 if(!runs||!columns){free(runs);free(columns);return;}
 unsigned at=0;
 for(unsigned x=0;x<w;x++){columns[x]=at;for(unsigned y=0;y<h;){unsigned kind=alpha_class(a->raster_alpha[(size_t)x*h+y]);while(++y<h&&alpha_class(a->raster_alpha[(size_t)x*h+y])==kind){}runs[at++]=(struct mp_scene_raster_run){(uint16_t)y,(uint16_t)kind};}}
 columns[w]=at;a->raster_runs=runs;a->raster_columns=columns;a->raster_bytes+=(unsigned)extra;s->raster_bytes+=(unsigned)extra;
}
int sc_raster_image(mp_ui_scene *s,const mp_ui_canvas *c,mp_ui_bounds b,const mp_ui_scene_image *im,unsigned sx,unsigned sy,unsigned sw,unsigned sh){
 /* Only loader-owned immutable RGBA assets qualify. Mutable model images must
  * reflect every update and retain the ordinary sampling path. */
 if(im->format!=MP_UI_SCENE_RGBA||b.width<=0||b.height<=0)return 0;
 unsigned slot=32;for(unsigned i=0;i<32;i++)if(s->asset[i].pixels==im->pixels){slot=i;break;}if(slot==32)return 0;
 unsigned w=(unsigned)b.width,h=(unsigned)b.height;size_t pixels=(size_t)w*h;
 if(pixels>RASTER_LIMIT/5)return 0;
 struct mp_scene_asset *a=&s->asset[slot];
 if(!a->raster_rgb||a->raster_w!=w||a->raster_h!=h||a->raster_sx!=sx||a->raster_sy!=sy||a->raster_sw!=sw||a->raster_sh!=sh){
  sc_raster_clear(s,slot);
  while(s->raster_bytes+pixels*5>RASTER_LIMIT){
   unsigned victim=32;
   for(unsigned i=0;i<32;i++)if(i!=slot&&s->asset[i].raster_rgb&&(victim==32||s->asset[i].raster_age<s->asset[victim].raster_age))victim=i;
   if(victim==32)return 0;sc_raster_clear(s,victim);
  }
  uint32_t *rgb=malloc(pixels*4);unsigned char *alpha=malloc(pixels);
  if(!rgb||!alpha){free(rgb);free(alpha);return 0;}
  if(h<=8192)for(unsigned y=0;y<h;y++)s->sample_y[y]=sy+(unsigned)((uint64_t)y*sh/h);
  for(unsigned x=0;x<w;x++){
   unsigned px=sx+(unsigned)((uint64_t)x*sw/w);
   for(unsigned y=0;y<h;y++){
    unsigned py=h<=8192?s->sample_y[y]:sy+(unsigned)((uint64_t)y*sh/h);
    uint32_t value=((const uint32_t *)im->pixels)[(ptrdiff_t)px*im->x_stride+(ptrdiff_t)py*im->y_stride];
    size_t at=(size_t)x*h+y;rgb[at]=value>>8;alpha[at]=(unsigned char)value;
   }
  }
  a->raster_rgb=rgb;a->raster_alpha=alpha;a->raster_w=w;a->raster_h=h;a->raster_sx=sx;a->raster_sy=sy;a->raster_sw=sw;a->raster_sh=sh;a->raster_bytes=(unsigned)pixels*5;s->raster_bytes+=a->raster_bytes;coverage(s,slot);
 }
 a->raster_age=++s->raster_clock;
 int x0=b.x>0?b.x:0,y0=b.y>0?b.y:0,x1=b.x+b.width<(int)c->width?b.x+b.width:(int)c->width,y1=b.y+b.height<(int)c->height?b.y+b.height:(int)c->height;
 for(int x=x0;x<x1;x++){
  size_t at=(size_t)(x-b.x)*h+(unsigned)(y0-b.y);
  uint32_t *out=c->pixels+(ptrdiff_t)x*c->x_stride+(ptrdiff_t)y0*c->y_stride;
  int y=y0;
  if(a->raster_runs&&c->y_stride==1){
   unsigned column=(unsigned)(x-b.x),run=a->raster_columns[column];
   while(y<y1&&run<a->raster_columns[column+1]){
    struct mp_scene_raster_run r=a->raster_runs[run++];int end=b.y+r.end;if(end<=y)continue;if(end>y1)end=y1;unsigned count=(unsigned)(end-y);
    if(r.alpha==255)memcpy(out,a->raster_rgb+at,count*4);
    else if(r.alpha)for(unsigned i=0;i<count;i++)out[i]=mp_pixel_blend(out[i],a->raster_rgb[at+i],a->raster_alpha[at+i]);
    at+=count;out+=count;y=end;
   }
   continue;
  }
  while(y<y1){
   unsigned alpha=a->raster_alpha[at];
   if(alpha==255&&c->y_stride==1){
    size_t end=at+1;while(y+(int)(end-at)<y1&&a->raster_alpha[end]==255)end++;
    size_t count=end-at;memcpy(out,a->raster_rgb+at,count*4);at=end;y+=(int)count;out+=count;
   }else{
    if(alpha)*out=alpha==255?a->raster_rgb[at]:mp_pixel_blend(*out,a->raster_rgb[at],alpha);
    ++at;++y;out+=c->y_stride;
   }
  }
 }
 return 1;
}
