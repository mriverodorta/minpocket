// SPDX-License-Identifier: GPL-2.0-only
/* Portable frame/layout integration tests; never opens a device or DRM. */
#include "status-bar.h"
#include "status-theme.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static struct mp_theme test_theme;

enum { W=480,H=320 };
static uint32_t pixels[3][W*H],background[W*H];
struct sample {unsigned width;int visible;uint64_t changed;};
static int measure(const void *ctx,const struct mp_theme*t,struct mp_indicator_metrics*m)
{(void)t;const struct sample*s=ctx;*m=(struct mp_indicator_metrics){s->width,20,32};return 0;}
static void tick(void*ctx,const struct mp_theme*t,struct mp_ui_clock*c,struct mp_indicator_frame*f)
{(void)t;(void)c;const struct sample*s=ctx;*f=(struct mp_indicator_frame){s->visible,s->width,s->changed};}
static void paint(const void*ctx,const struct mp_theme*t,struct mp_ui_index_surface*s)
{(void)ctx;(void)t;for(unsigned y=0;y<s->height;++y)for(unsigned x=0;x<s->width;++x)s->pixels[y*s->stride+x]=5;}
static const struct mp_status_indicator_ops ops={measure,tick,paint};
static struct mp_font_surface surface(unsigned n)
{return(struct mp_font_surface){pixels[n],W,H,1,W};}
static uint32_t get(unsigned n,int x,int y){assert(x>=0&&y>=0&&x<W&&y<H);return pixels[n][y*W+x];}
static void reset(void)
{
 for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)background[y*W+x]=((x%120)<<16)|((y%120)<<8)|((x+y)%120);
 for(unsigned n=0;n<3;++n)memcpy(pixels[n],background,sizeof background);
}
static void compare(struct mp_status_bar*b,struct mp_status_bar_cache caches[2],unsigned n)
{
 struct mp_font_surface dst=surface(n),ref=surface(2);assert(mp_status_bar_paint(b,&dst,&caches[n])>=0);
 memcpy(pixels[2],background,sizeof background);struct mp_status_bar_cache full={0};
 assert(mp_status_bar_paint(b,&ref,&full)>=0);assert(!memcmp(pixels[n],pixels[2],sizeof background));
 mp_status_bar_cache_dispose(&full);
}
static void frame_pixels(const struct mp_status_bar*b,unsigned n)
{
 struct mp_ui_rect r=b->bounds;if(!r.width)return;
 const struct mp_box_style*s=&b->theme.status.box;
 for(unsigned x=8;x<r.width;++x)assert(get(n,r.x+(int)x,r.y)==s->background);
 for(unsigned y=0;y<r.height-8;++y)assert(get(n,r.x+(int)r.width-1,r.y+(int)y)==s->background);
 for(unsigned x=8;x<r.width;++x){
  assert(get(n,r.x+(int)x,r.y+(int)r.height-8)==s->frame.highlight);
  assert(get(n,r.x+(int)x,r.y+(int)r.height-7)==s->frame.mid);
  assert(get(n,r.x+(int)x,r.y+(int)r.height-1)==s->frame.shadow);
 }
 static const char cap[8][9]={".hfffffd",".hlffffm","..hffffm","..hlfffm","...hfffm","...hlffm","....hmmf","....ssss"};
 for(unsigned y=0;y<8;++y)for(unsigned x=0;x<8;++x){
  int dx=r.x+(int)x,dy=r.y+(int)r.height-8+(int)y;uint32_t expected=0;
  switch(cap[y][x]){case'.':expected=background[dy*W+dx];break;case'h':expected=s->frame.highlight;break;
   case'l':expected=s->frame.light;break;case'm':expected=s->frame.mid;break;case'f':expected=s->frame.face;break;
   case'd':expected=s->frame.recess;break;default:expected=s->frame.shadow;}
  assert(get(n,dx,dy)==expected);
 }
}
static void counts(enum mp_orientation orientation)
{
 reset();struct mp_theme theme=test_theme;theme.status.layout.orientation=orientation;
 struct mp_status_bar bar;assert(!mp_status_bar_init(&bar,&theme,W,H));struct sample data[8];char names[8][8];
 struct mp_status_bar_cache caches[2]={{0},{0}};unsigned sum=0;
 for(unsigned i=0;i<8;++i){
  data[i]=(struct sample){10+3*i,1,1000*i};snprintf(names[i],8,"item%u",i);
  struct mp_status_indicator d={names[i],&ops,&data[i]};assert(!mp_status_bar_register(&bar,&d,i,1000*i));
  sum+=data[i].width;mp_status_bar_tick(&bar,1000*i+800,1);
  if(orientation==MP_HORIZONTAL)assert(bar.bounds.width==sum+i*12+18&&bar.bounds.height==38);
  else assert(bar.bounds.width==data[i].width+18&&bar.bounds.height==(i+1)*20+i*12+18);
  assert(bar.bounds.x+(int)bar.bounds.width==W&&bar.bounds.y==0);
  for(unsigned n=0;n<2;++n){compare(&bar,caches,n);frame_pixels(&bar,n);}
  for(unsigned j=0;j<=i;++j){struct mp_ui_rect r;assert(!mp_status_bar_item_layout(&bar,names[j],&r));
   assert(r.width==data[j].width&&r.height==20);
   assert(r.x>=bar.bounds.x+13&&r.y>=5);
   assert(r.x+(int)r.width<=W-5&&r.y+(int)r.height<=(int)bar.bounds.height-13);
  }
 }
 /* T109: unnamed providers are bag items and reserve nothing; one that never showed retires at once. */
 struct mp_status_indicator ninth={"overflow",&ops,&data[0]};assert(!mp_status_bar_register(&bar,&ninth,8,9000));assert(!mp_status_bar_unregister(&bar,"overflow",9000)&&bar.count==8);
 /* Disable, restore, then remove entries while the frame follows the animation. */
 for(unsigned i=0;i<8;++i){uint64_t now=10000+i*1000;assert(!mp_status_bar_set_enabled(&bar,names[i],0,now));
  for(unsigned t=0;t<=800;t+=40){mp_status_bar_tick(&bar,now+t,1);compare(&bar,caches,(t/40)%2);}
 }
 assert(!bar.bounds.width&&!bar.bounds.height);for(unsigned n=0;n<2;++n){compare(&bar,caches,n);assert(!memcmp(pixels[n],background,sizeof background));}
 for(unsigned i=0;i<8;++i)assert(!mp_status_bar_set_enabled(&bar,names[i],1,20000));
 mp_status_bar_tick(&bar,20800,1);compare(&bar,caches,0);compare(&bar,caches,1);frame_pixels(&bar,0);
 uint64_t generation=bar.generation;uint32_t *cache=caches[0].box.backdrop,*work=bar.effects.storage;
 for(unsigned i=0;i<20;++i){assert(!mp_status_bar_tick(&bar,21000+i*17,1));assert(mp_status_bar_wait_ms(&bar,21000+i*17)==UINT_MAX);}
 assert(generation==bar.generation&&cache==caches[0].box.backdrop&&work==bar.effects.storage);
 while(bar.count){assert(!mp_status_bar_unregister(&bar,bar.items[bar.count-1].indicator.id,22000));mp_status_bar_tick(&bar,23000,0);compare(&bar,caches,0);compare(&bar,caches,1);}
 assert(!bar.bounds.width);for(unsigned n=0;n<2;++n) { mp_status_bar_cache_dispose(&caches[n]); }
 mp_status_bar_dispose(&bar);
}
static void delayed_and_reflow(void)
{
 reset();struct mp_status_bar bar;assert(!mp_status_bar_init(&bar,&test_theme,W,H));
 struct sample a={20,0,0},b={12,1,0};struct mp_status_indicator first={"first",&ops,&a},second={"second",&ops,&b};
 assert(!mp_status_bar_register(&bar,&first,0,0));assert(!mp_status_bar_register(&bar,&second,1,0));
 mp_status_bar_tick(&bar,800,1);assert(bar.bounds.width==30&&bar.items[1].gap==0);
 struct mp_status_bar_cache caches[2]={{0},{0}};compare(&bar,caches,0);compare(&bar,caches,1);
 a.visible=1;a.changed=1000;unsigned previous=bar.bounds.width;
 for(unsigned t=1000;t<=1800;t+=16){mp_status_bar_tick(&bar,t,1);assert(bar.bounds.width>=previous);previous=bar.bounds.width;compare(&bar,caches,t/16%2);}
 assert(bar.bounds.width==62);a.width=31;mp_status_bar_tick(&bar,1900,1);assert(bar.bounds.width==73);
 struct mp_theme vertical=bar.theme;vertical.status.layout.orientation=MP_VERTICAL;assert(!mp_status_bar_set_theme(&bar,&vertical));
 mp_status_bar_tick(&bar,2000,1);assert(bar.bounds.width==49&&bar.bounds.height==70);compare(&bar,caches,0);compare(&bar,caches,1);frame_pixels(&bar,0);
 assert(!mp_status_bar_set_theme(&bar,&test_theme));mp_status_bar_tick(&bar,2100,1);assert(bar.bounds.width==73&&bar.bounds.height==38);compare(&bar,caches,0);compare(&bar,caches,1);
 for(unsigned n=0;n<2;++n) { mp_status_bar_cache_dispose(&caches[n]); }
 mp_status_bar_dispose(&bar);
 struct mp_theme bad=test_theme;bad.status.box.border.top=1;assert(mp_status_bar_init(&bar,&bad,W,H)==MP_STATUS_INVALID);
}
static void fast_reference(void)
{
 static uint8_t art[200*100];const uint32_t palette[]={0,0x7dcfff,0xe0af68};
 const struct mp_ui_rect cases[]={{20,30,160,60},{55,12,146,41},{-8,-3,110,75},{320,270,150,45}};
 for(unsigned mode=0;mode<3;++mode)for(unsigned portrait=0;portrait<2;++portrait){
  reset();struct mp_box_style style=test_theme.status.box;
  if(mode){style.frame=(struct mp_pixel_frame){0};style.border=mode==1?(struct mp_ui_edges){0}:(struct mp_ui_edges){1,3,2,4};}
  struct mp_box_cache fast={0},general={0};struct mp_box_workspace work={0};
  struct mp_font_surface dst=surface(0),ref=surface(1);
  if(portrait){dst=(struct mp_font_surface){pixels[0]+(W-1)*H,W,H,-H,1};ref=(struct mp_font_surface){pixels[1]+(W-1)*H,W,H,-H,1};}
  assert(mp_box_can_index_paint(&style));
  for(unsigned step=0;step<4;++step){
   struct mp_ui_rect box=cases[step];style.clip_children=step%2;
   for(unsigned y=0;y<box.height;++y)for(unsigned x=0;x<box.width;++x)art[y*box.width+x]=(uint8_t)((x+3*y)%9<3?(x+y)%2+1:0);
   struct mp_ui_index_surface content={art,box.width,box.height,box.width};
   assert(!mp_box_index_paint(&style,&dst,box,&content,palette,3,(struct mp_ui_rect){0,0,box.width,box.height},&fast,step!=0));
   assert(!mp_box_paint(&style,&ref,box,&content,palette,3,&general,&work,step!=0));
   assert(!memcmp(pixels[0],pixels[1],sizeof background));
   art[10*box.width+20]=2;
   assert(!mp_box_index_paint(&style,&dst,box,&content,palette,3,(struct mp_ui_rect){20,10,1,1},&fast,1));
   assert(!mp_box_paint(&style,&ref,box,&content,palette,3,&general,&work,1));
   assert(!memcmp(pixels[0],pixels[1],sizeof background));
  }
  style.opacity=254;assert(!mp_box_can_index_paint(&style));
  mp_box_cache_dispose(&fast);mp_box_cache_dispose(&general);mp_box_workspace_dispose(&work);
 }
}
/* Compare the whole 2x group against a native render. Transparent pixels
 * retain the physical scene, including the Moonstone chamfer. */
static void doubled(void)
{
 for(unsigned portrait=0;portrait<2;++portrait)for(unsigned vertical=0;vertical<2;++vertical){
  reset();struct mp_theme theme=test_theme;theme.status.pixel_scale=2;
  theme.status.layout.orientation=vertical?MP_VERTICAL:MP_HORIZONTAL;
  struct mp_status_bar bar,native;assert(!mp_status_bar_init(&bar,&theme,W,H));
  theme.status.pixel_scale=1;assert(!mp_status_bar_init(&native,&theme,W/2,H/2));
  struct sample a={23,1,0},b={17,1,0};
  struct mp_status_indicator indicators[]={{"one",&ops,&a},{"two",&ops,&b}};
  for(unsigned i=0;i<2;++i){assert(!mp_status_bar_register(&bar,&indicators[i],i,0));assert(!mp_status_bar_register(&native,&indicators[i],i,0));}
  struct mp_status_bar_cache caches[2]={{0},{0}};
  static uint32_t reference[W/2*H/2];
  for(unsigned step=0;step<8;++step){
   if(step==2){a.width=30;}
   if(step==3){a.visible=0;a.changed=3000;}
   if(step==5){b.visible=0;b.changed=5000;}
   unsigned now=step*1000+800;mp_status_bar_tick(&bar,now,1);mp_status_bar_tick(&native,now,1);
   for(unsigned i=0;i<W/2*H/2;++i)reference[i]=0x050607;
   struct mp_font_surface src={reference,W/2,H/2,1,W/2};struct mp_status_bar_cache clean={0};
   assert(mp_status_bar_paint(&native,&src,&clean)>=0);mp_status_bar_cache_dispose(&clean);
   struct mp_font_surface dst=surface(step%2);
   if(portrait)dst=(struct mp_font_surface){pixels[step%2]+(W-1)*H,W,H,-H,1};
   assert(mp_status_bar_paint(&bar,&dst,&caches[step%2])>=0);
   struct mp_ui_rect box=mp_status_bar_screen_bounds(&bar);
   assert(box.width==native.bounds.width*2&&box.height==native.bounds.height*2);
   if(box.width)assert(box.x+(int)box.width==W&&box.y==0);
   for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){
    uint32_t expected=reference[(y/2)*(W/2)+x/2];
    ptrdiff_t index=(ptrdiff_t)x*dst.x_stride+(ptrdiff_t)y*dst.y_stride;
    if(expected==0x050607){
     ptrdiff_t physical=(dst.pixels-pixels[step%2])+index;
     expected=background[physical];
    }
    assert(dst.pixels[index]==expected);
   }
  }
  for(unsigned i=0;i<2;++i)mp_status_bar_cache_dispose(&caches[i]);
  mp_status_bar_dispose(&native);mp_status_bar_dispose(&bar);
 }
}
int main(void){
    test_theme = mp_test_legacy_status_theme();
counts(MP_HORIZONTAL);counts(MP_VERTICAL);delayed_and_reflow();fast_reference();doubled();puts("Moonstone: 1..8 indicators, both orientations, native caps/tiles, dynamic sizing, no leading hidden gap, entry/exit, reflow, stable idle caches and two-buffer restoration passed.");return 0;}
