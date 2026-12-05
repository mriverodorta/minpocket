// SPDX-License-Identifier: GPL-2.0-only
#include "status-scale-preview.h"
#include "status-theme.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { W=480, H=320 };
static uint32_t pixels[4][W*H], background[W*H];
struct sample { unsigned width; int visible; };
static int measure(const void *ctx, const struct mp_theme *theme, struct mp_indicator_metrics *m)
{ (void)theme; const struct sample *s=ctx; *m=(struct mp_indicator_metrics){s->width,20,32}; return 0; }
static void tick(void *ctx, const struct mp_theme *theme, struct mp_ui_clock *clock, struct mp_indicator_frame *f)
{ (void)theme;(void)clock;const struct sample*s=ctx;*f=(struct mp_indicator_frame){s->visible,s->width,0}; }
static void paint(const void *ctx, const struct mp_theme *theme, struct mp_ui_index_surface *s)
{ (void)ctx;(void)theme;for(unsigned y=0;y<s->height;++y)for(unsigned x=0;x<s->width;++x)s->pixels[y*s->stride+x]=(x+y)%3?5:0; }
static const struct mp_status_indicator_ops ops={measure,tick,paint};
static struct mp_font_surface surface(unsigned n, unsigned portrait)
{ return portrait?(struct mp_font_surface){pixels[n]+(W-1)*H,W,H,-H,1}:(struct mp_font_surface){pixels[n],W,H,1,W}; }
static void run(unsigned portrait, enum mp_orientation orientation)
{
 for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)background[y*W+x]=(x%120)<<16|(y%120)<<8|(x+y)%120;
 for(unsigned n=0;n<4;++n)memcpy(pixels[n],background,sizeof background);
 struct mp_theme theme=mp_test_legacy_status_theme();theme.status.layout.orientation=orientation;
 struct mp_status_bar bar;assert(!mp_status_bar_init(&bar,&theme,W,H));
 struct sample a={23,1},b={17,1};struct mp_status_indicator items[]={{"a",&ops,&a},{"b",&ops,&b}};
 for(unsigned i=0;i<2;++i)assert(!mp_status_bar_register(&bar,&items[i],i,0));
 mp_status_bar_tick(&bar,1000,0);
 struct mp_status_preview preview={0};struct mp_status_preview_cache cache[2]={{0},{0}};
 for(unsigned step=0;step<48;++step){
  unsigned tenths=step<16?5+step:step<32?20-(step-16):5+step-32;
  if(step==16){a.width=30;mp_status_bar_tick(&bar,2000,0);}
  if(step==32){a.visible=0;mp_status_bar_tick(&bar,3000,0);}
  struct mp_ui_rect saved=bar.bounds,box=mp_status_preview_bounds(&bar,tenths);
  assert(box.x+(int)box.width==W&&box.y==0);
  assert(box.width==(bar.bounds.width*tenths+5)/10&&box.height==(bar.bounds.height*tenths+5)/10);
  struct mp_font_surface dst=surface(step%2,portrait),ref=surface(2,portrait);
  assert(mp_status_preview_paint(&preview,&bar,&dst,&cache[step%2],tenths)>=0);
  assert(!memcmp(&bar.bounds,&saved,sizeof saved));
  memcpy(pixels[2],background,sizeof background);struct mp_status_preview_cache clean={0};
  assert(mp_status_preview_paint(&preview,&bar,&ref,&clean,tenths)>=0);
  assert(!memcmp(pixels[step%2],pixels[2],sizeof background));
  mp_status_preview_cache_dispose(&clean);
  for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)if(x<(unsigned)box.x||y>=box.height){
   ptrdiff_t at=(ptrdiff_t)x*dst.x_stride+(ptrdiff_t)y*dst.y_stride;
   ptrdiff_t physical=dst.pixels-pixels[step%2]+at;
   assert(dst.pixels[at]==background[physical]);
  }
  /* The preview endpoints must exactly match the shipping 1x/2x painters. */
  if(tenths==10||tenths==20){
   struct mp_status_bar endpoint;theme.status.pixel_scale=tenths/10;
   assert(!mp_status_bar_init(&endpoint,&theme,W,H));
   for(unsigned i=0;i<2;++i)assert(!mp_status_bar_register(&endpoint,&items[i],i,0));
   mp_status_bar_tick(&endpoint,4000,0);memcpy(pixels[3],background,sizeof background);
   struct mp_font_surface exact=surface(3,portrait);struct mp_status_bar_cache endpoint_cache={0};
   assert(mp_status_bar_paint(&endpoint,&exact,&endpoint_cache)>=0);
   assert(!memcmp(pixels[3],pixels[step%2],sizeof background));
   mp_status_bar_cache_dispose(&endpoint_cache);mp_status_bar_dispose(&endpoint);
  }
 }
 a.visible=0;b.visible=0;mp_status_bar_tick(&bar,5000,0);
 for(unsigned i=0;i<2;++i){struct mp_font_surface dst=surface(i,portrait);
  assert(mp_status_preview_paint(&preview,&bar,&dst,&cache[i],13)>=0);
  assert(!memcmp(pixels[i],background,sizeof background));mp_status_preview_cache_dispose(&cache[i]);}
 mp_status_preview_dispose(&preview);mp_status_bar_dispose(&bar);
}
int main(void)
{
 assert(mp_status_preview_step(5,-1)==5&&mp_status_preview_step(20,1)==20);
 for(unsigned scale=5;scale<20;++scale)assert(mp_status_preview_step(scale,1)==scale+1);
 for(unsigned scale=20;scale>5;--scale)assert(mp_status_preview_step(scale,-1)==scale-1);
 for(unsigned portrait=0;portrait<2;++portrait){run(portrait,MP_HORIZONTAL);run(portrait,MP_VERTICAL);}
 puts("Scale preview: 0.5..2.0 in exact tenths, both orientations/strides, resize, transparency, endpoint pixels and two-buffer restoration passed.");
}
