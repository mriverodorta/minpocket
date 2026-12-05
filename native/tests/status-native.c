// SPDX-License-Identifier: GPL-2.0-only
/* Real providers and selected native theme. No device or DRM access. */
#include "status-bar.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
enum { W=960,H=720 };
static struct mp_status_bar bar;
static struct mp_battery_indicator battery;
static struct mp_wifi_indicator wifi;
static uint32_t pixels[3][W*H],background[W*H];
static struct mp_status_bar_cache caches[2];
static void compare(unsigned buffer)
{
 struct mp_font_surface target={pixels[buffer]+(W-1)*H,W,H,-H,1},ref={pixels[2]+(W-1)*H,W,H,-H,1};
 assert(mp_status_bar_paint(&bar,&target,&caches[buffer])>=0);
 memcpy(pixels[2],background,sizeof background);struct mp_status_bar_cache fresh={0};
 assert(mp_status_bar_paint(&bar,&ref,&fresh)>=0);assert(!memcmp(pixels[buffer],pixels[2],sizeof background));
 mp_status_bar_cache_dispose(&fresh);
 assert(!bar.scaled_pixels&&!bar.scaled_capacity);
}
static void clipping(void)
{
 const int levels[]={0,5,6,33,34,66,67,99,100};
 for(unsigned height=30;height<=54;++height)for(unsigned level=0;level<sizeof levels/sizeof *levels;++level){
  struct mp_theme theme=mp_theme_default;theme.status.icon_height=height;
  struct mp_battery_indicator indicator;mp_battery_indicator_init(&indicator);
  mp_battery_indicator_update(&indicator,(struct mp_battery_reading){levels[level],MP_BATTERY_DISCHARGING},1000);
  struct mp_ui_clock clock;mp_ui_clock_begin(&clock,1000,1);struct mp_indicator_frame frame;
  mp_battery_indicator_ops.tick(&indicator,&theme,&clock,&frame);
  struct mp_indicator_metrics metrics;assert(!mp_battery_indicator_ops.measure(&indicator,&theme,&metrics));
  const unsigned widths[]={0,1,metrics.width-1,metrics.width},heights[]={0,1,height-1,height};
  for(unsigned w=0;w<4;++w)for(unsigned h=0;h<4;++h){
   uint8_t data[256*54+2];memset(data,0xa5,sizeof data);
   struct mp_ui_index_surface window={data+1,widths[w],heights[h],256};
   for(unsigned y=0;y<heights[h];++y)memset(window.pixels+y*256,0,widths[w]);
   mp_battery_indicator_ops.paint(&indicator,&theme,&window);
   assert(data[0]==0xa5&&data[sizeof data-1]==0xa5);
   for(unsigned y=0;y<54;++y)for(unsigned x=0;x<256;++x)
    if(y>=heights[h]||x>=widths[w])assert(window.pixels[y*256+x]==0xa5);
  }
 }
}
static void configured_thresholds(void)
{
 const struct mp_theme *theme=&mp_theme_default;const int thresholds[]={5,10,15,20};
 for(unsigned t=0;t<4;t++)for(int level=0;level<=100;level++){
  struct mp_battery_indicator indicator;mp_battery_indicator_init(&indicator);
  mp_battery_indicator_set_critical_percent(&indicator,thresholds[t],1000);
  mp_battery_indicator_update(&indicator,(struct mp_battery_reading){level,MP_BATTERY_DISCHARGING},2000);
  struct mp_ui_clock clock;struct mp_indicator_frame frame;mp_ui_clock_begin(&clock,2000,1);
  mp_battery_indicator_ops.tick(&indicator,theme,&clock,&frame);assert(indicator.critical==(level<=thresholds[t]));
  unsigned filled=level<=5?0:level<=33?1:level<=66?2:3;
  assert(indicator.frame==(indicator.critical?0:filled));
  unsigned labels=indicator.stats.label_builds;
  uint8_t on[160*54]={0},off[160*54]={0};struct mp_ui_index_surface a={on,160,54,160},b={off,160,54,160};
  mp_battery_indicator_ops.paint(&indicator,theme,&a);
  mp_ui_clock_begin(&clock,2500,1);mp_battery_indicator_ops.tick(&indicator,theme,&clock,&frame);
  assert(indicator.frame==(indicator.critical?4:filled));mp_battery_indicator_ops.paint(&indicator,theme,&b);
  assert(indicator.stats.label_builds==labels);
  for(unsigned y=0;y<54;y++)for(unsigned x=0;x<160;x++)if(indicator.critical){
   if(on[y*160+x])assert(on[y*160+x]==MP_THEME_STATUS_ALERT);
   if(x<indicator.percentage_width+theme->status.text_gap)assert(on[y*160+x]==off[y*160+x]);
   else assert(!off[y*160+x]);
  }
  mp_battery_indicator_update(&indicator,(struct mp_battery_reading){level,MP_BATTERY_DISCHARGING},2750);
  mp_ui_clock_begin(&clock,2750,1);mp_battery_indicator_ops.tick(&indicator,theme,&clock,&frame);
  assert(indicator.frame==(indicator.critical?4:filled));
  mp_ui_clock_begin(&clock,2750,0);mp_battery_indicator_ops.tick(&indicator,theme,&clock,&frame);assert(indicator.frame==(indicator.critical?0:filled));
  mp_battery_indicator_update(&indicator,(struct mp_battery_reading){level,MP_BATTERY_CHARGING},3000);
  mp_ui_clock_begin(&clock,3000,1);mp_battery_indicator_ops.tick(&indicator,theme,&clock,&frame);
  assert(!indicator.critical&&indicator.frame==(level<=33?1:level<=66?2:3));
 }
 /* A saved-threshold change updates the current reading, color cache and phase immediately. */
 struct mp_battery_indicator indicator;mp_battery_indicator_init(&indicator);
 mp_battery_indicator_update(&indicator,(struct mp_battery_reading){12,MP_BATTERY_DISCHARGING},1000);
 mp_battery_indicator_set_critical_percent(&indicator,15,2000);assert(indicator.critical&&indicator.blink_epoch_ms==2000);
 mp_battery_indicator_set_critical_percent(&indicator,15,2250);assert(indicator.blink_epoch_ms==2000);
 mp_battery_indicator_set_critical_percent(&indicator,20,2500);assert(indicator.critical&&indicator.blink_epoch_ms==2000);
 mp_battery_indicator_set_critical_percent(&indicator,10,3000);assert(!indicator.critical);
 mp_battery_indicator_set_critical_percent(&indicator,99,4000);assert(indicator.critical_percent==5&&!indicator.critical);
}

int main(void)
{
 const struct mp_theme *theme=&mp_theme_default;
 assert(theme->status.pixel_scale==1&&theme->status.icon_height==42&&theme->status.text_height==27);
 assert(!theme->status.box.border.left&&!theme->status.box.border.bottom);
 assert(!theme->status.box.background_alpha&&theme->status.box.frame.art==MP_FRAME_NONE);
 assert(!theme->status.box.border.top&&!theme->status.box.border.right);
 assert(!theme->status.layout.padding.top&&!theme->status.layout.padding.bottom);
 assert(theme->status.layout.margin.top==3&&theme->status.layout.margin.right==10);
 for(unsigned i=0;i<W*H;++i)background[i]=(i%120)<<16|(i%90)<<8|i%80;
 for(unsigned i=0;i<3;++i)memcpy(pixels[i],background,sizeof background);
 assert(!mp_status_bar_init(&bar,theme,W,H));mp_battery_indicator_init(&battery);mp_wifi_indicator_init(&wifi);
 struct mp_status_indicator items[]={{"battery",&mp_battery_indicator_ops,&battery},{"wifi",&mp_wifi_indicator_ops,&wifi}};
 for(unsigned i=0;i<2;++i)assert(!mp_status_bar_register(&bar,&items[i],i,0));
 mp_status_bar_tick(&bar,0,0);assert(!bar.bounds.width);
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_DISCHARGING},1000);
 mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_CONNECTED,-45},1000);
 mp_status_bar_tick(&bar,1000,0);
 unsigned battery_width=bar.items[0].metrics.width, wifi_width=bar.items[1].metrics.width;
 unsigned combined=battery_width+wifi_width+theme->status.layout.gap;
 assert(bar.bounds.width==combined&&bar.bounds.height==42);
 assert(bar.bounds.x==W-(int)combined-10&&bar.bounds.y==3);
 assert(battery.percentage_width==66&&battery.art_height==42);
 for(unsigned i=0;i<2;++i)compare(i);
 uint32_t last_revision=wifi.native_revision;unsigned builds=battery.stats.battery_builds;
 for(unsigned i=0;i<10;++i){assert(!mp_status_bar_tick(&bar,1100+i*17,0));assert(mp_status_bar_wait_ms(&bar,1100+i*17)==UINT_MAX);}
 assert(wifi.native_revision==last_revision&&battery.stats.battery_builds==builds);
 for(unsigned level=0;level<=100;++level){
  uint64_t now=2000+level*5000;
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){(int)level,MP_BATTERY_DISCHARGING},now-1);
  mp_status_bar_tick(&bar,now-1,0);
  unsigned resting=level<=5?0:level<=33?1:level<=66?2:3;
  assert(battery.frame==resting);
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){(int)level,MP_BATTERY_CHARGING},now);
  unsigned active=level<=33?1:level<=66?2:3;
  mp_status_bar_tick(&bar,now,0);
  unsigned width=bar.bounds.width;
  assert(bar.bounds.height==42&&battery.frame==active);
  mp_status_bar_tick(&bar,now+499,1);
  assert(battery.frame==active&&mp_status_bar_wait_ms(&bar,now+499)==(level==100?UINT_MAX:1));
  unsigned text_start=battery.percentage_width+theme->status.text_gap;
  uint8_t first[160*42]={0},next[160*42]={0};
  struct mp_ui_index_surface a={first,160,42,160},b={next,160,42,160};
  mp_battery_indicator_ops.paint(&battery,theme,&a);
  compare(0);
  mp_status_bar_tick(&bar,now+500,1);
  assert(bar.bounds.width==width&&battery.frame==(level==100?3:active-1));
  assert(mp_status_bar_wait_ms(&bar,now+500)==(level==100?UINT_MAX:500));
  mp_battery_indicator_ops.paint(&battery,theme,&b);
  unsigned first_ink=0,next_ink=0;
  for(unsigned y=0;y<42;++y){
   assert(!memcmp(first+y*160,next+y*160,text_start));
   for(unsigned x=text_start;x<160;++x){
    first_ink+=first[y*160+x]==5;
    next_ink+=next[y*160+x]==5;
    /* Every completed slot and casing pixel stays present and unchanged. */
    if(next[y*160+x])assert(first[y*160+x]==next[y*160+x]);
   }
  }
  assert(first_ink&&next_ink);
  assert(level==100?first_ink==next_ink:first_ink>next_ink);
  compare(1);
  mp_status_bar_tick(&bar,now+1000,1);
  assert(bar.bounds.width==width&&battery.frame==active);
  assert(mp_status_bar_wait_ms(&bar,now+1000)==(level==100?UINT_MAX:500));
  compare(0);
 }
 /* Critical empty icon blinks. Its percentage and layout remain steady. */
 for(int level=0;level<=5;++level){
  uint64_t now=510000+(unsigned)level*4000;
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){level,MP_BATTERY_DISCHARGING},now);
  mp_status_bar_tick(&bar,now,1);assert(battery.frame==0);
  unsigned width=bar.bounds.width,labels=battery.stats.label_builds;
  uint8_t on[160*42]={0},off[160*42]={0};
  struct mp_ui_index_surface a={on,160,42,160},b={off,160,42,160};
  mp_battery_indicator_ops.paint(&battery,theme,&a);compare(0);
  mp_status_bar_tick(&bar,now+500,1);assert(battery.frame==4);
  assert(bar.bounds.width==width&&mp_status_bar_wait_ms(&bar,now+500)==500);
  mp_battery_indicator_ops.paint(&battery,theme,&b);compare(1);
  unsigned text_end=battery.percentage_width+theme->status.text_gap,red=0;
  for(unsigned y=0;y<42;++y)for(unsigned x=0;x<160;++x){
   if(on[y*160+x])assert(on[y*160+x]==MP_THEME_STATUS_ALERT);
   if(x<text_end)assert(on[y*160+x]==off[y*160+x]);
   else {red+=on[y*160+x]!=0;assert(!off[y*160+x]);}
  }
  assert(red&&battery.stats.label_builds==labels);
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){level,MP_BATTERY_DISCHARGING},now+750);
  mp_status_bar_tick(&bar,now+750,1);assert(battery.frame==4); /* Sampling cannot restart the blink. */
  mp_status_bar_tick(&bar,now+750,0);assert(battery.frame==0&&mp_status_bar_wait_ms(&bar,now+750)==UINT_MAX);
  compare(0);
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){level,MP_BATTERY_CHARGING},now+1000);
  mp_status_bar_tick(&bar,now+1000,1);assert(battery.frame==1&&battery.stats.label_builds==labels+1);
  for(unsigned i=0;i<battery.percentage_width*battery.label_height;++i)
   if(battery.percentage[i])assert(battery.percentage[i]==MP_THEME_STATUS_TEXT);
  compare(1);
 }
 /* The percentage can reach 100 before the charger reports Full. */
 uint64_t charge_start=540000,blink=charge_start+500;
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){99,MP_BATTERY_DISCHARGING},charge_start-1);
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){99,MP_BATTERY_CHARGING},charge_start);
 mp_status_bar_tick(&bar,charge_start,1);assert(battery.frame==3);
 mp_status_bar_tick(&bar,blink,1);assert(battery.frame==2);
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){100,MP_BATTERY_CHARGING},blink);
 mp_status_bar_tick(&bar,blink,1);
 assert(battery.frame==3&&mp_status_bar_wait_ms(&bar,blink)==UINT_MAX);compare(0);
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){100,MP_BATTERY_FULL},blink+1);
 mp_status_bar_tick(&bar,blink+1,1);
 assert(battery.frame==3&&mp_status_bar_wait_ms(&bar,blink+1)==UINT_MAX);compare(1);
 assert(!mp_status_bar_tick(&bar,blink+1000,1));
 for(unsigned state=MP_WIFI_OFFLINE;state<=MP_WIFI_CONNECTED;++state){
  mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){(enum mp_wifi_state)state,-45},600000+state*3000);
  mp_status_bar_tick(&bar,600000+state*3000,0);
  for(unsigned frame=0;frame<MP_WIFI_CACHE_FRAMES;++frame)
   for(unsigned i=0;i<sizeof wifi.native_frames[frame];++i)assert(wifi.native_frames[frame][i]<MP_THEME_ICON_COLORS);
  compare(state%2);
 }
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_FULL},620000);
 struct mp_theme vertical=*theme;vertical.status.layout.orientation=MP_VERTICAL;
 assert(!mp_status_bar_set_theme(&bar,&vertical));mp_status_bar_tick(&bar,620000,0);
 assert(bar.bounds.width==(battery_width>wifi_width?battery_width:wifi_width));
 assert(bar.bounds.height==84+theme->status.layout.gap);
 assert(battery.frame==3&&mp_status_bar_wait_ms(&bar,620000)==UINT_MAX);
 for(unsigned i=0;i<2;++i)compare(i);
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){-1,MP_BATTERY_UNKNOWN},630000);
 mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_UNKNOWN,MP_WIFI_NO_SIGNAL},630000);
 mp_status_bar_tick(&bar,630000,0);assert(!bar.bounds.width);
 for(unsigned i=0;i<2;++i){compare(i);assert(!memcmp(pixels[i],background,sizeof background));mp_status_bar_cache_dispose(&caches[i]);}
 mp_status_bar_dispose(&bar);configured_thresholds();clipping();
 puts("Native status: thirds, active-slot charging, critical red blink, steady full/text/layout, reduced motion and cache restoration passed.");
}
