// SPDX-License-Identifier: GPL-2.0-only
#include "ui.h"
#include "theme.h"
#include "indicators/battery.h"
#include "indicators/clock.h"
#include "indicators/activity.h"
#include <assert.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>
static uint32_t expected[256*64];static uint8_t actual[256*64];
static void check(const char *text,unsigned height,int x,int y,unsigned stride)
{
 memset(expected,0,sizeof expected);memset(actual,0,sizeof actual);
 struct mp_font_surface reference={expected,250,60,1,256};
 struct mp_ui_index_surface indexed={actual,250,60,stride};
 mp_font_draw_px(&reference,x,y,height,text,6);
 mp_ui_index_text_px(&indexed,x,y,height,text,6);
 for(unsigned row=0;row<60;row++)for(unsigned col=0;col<250;col++)assert(actual[row*stride+col]==expected[row*256+col]);
}
int main(void)
{
 struct mp_ui_index_surface edge={actual,250,60,256};
 mp_ui_index_text_px(&edge,INT_MIN,INT_MIN,27,"100%",6);mp_ui_index_text_px(&edge,INT_MAX,INT_MAX,27,"100%",6);
 const char *labels[]={"100%","75%","0%","00:00","23:59","gjpqy","Àçcent"};
 for(unsigned h=14;h<=30;h++)for(unsigned i=0;i<sizeof labels/sizeof *labels;i++){
  check(labels[i],h,0,0,256);check(labels[i],h,-7,-3,256);check(labels[i],h,219,49,256);
 }
 for(unsigned h=14;h<=30;h++){
  struct mp_theme theme=mp_theme_default;theme.status.text_height=h;
  struct mp_clock_indicator clock;mp_clock_indicator_init(&clock);mp_clock_indicator_update(&clock,23,59,60000,1000);
  struct mp_battery_indicator battery;mp_battery_indicator_init(&battery);mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_DISCHARGING},1000);
  struct mp_ui_clock now;mp_ui_clock_begin(&now,1000,0);struct mp_indicator_frame f;
  mp_clock_indicator_ops.tick(&clock,&theme,&now,&f);mp_battery_indicator_ops.tick(&battery,&theme,&now,&f);
  assert(clock.text_width==mp_font_width_px("23:59",h));assert(battery.percentage_width==mp_font_width_px("75%",h));
  memset(expected,0,sizeof expected);struct mp_font_surface s={expected,clock.text_width,h,1,clock.text_width};mp_font_draw_px(&s,0,0,h,"23:59",MP_THEME_STATUS_TEXT);
  for(unsigned i=0;i<clock.text_width*h;i++)assert(clock.pixels[i]==expected[i]);
  memset(expected,0,sizeof expected);s=(struct mp_font_surface){expected,battery.percentage_width,h,1,battery.percentage_width};mp_font_draw_px(&s,0,0,h,"75%",MP_THEME_STATUS_TEXT);
  for(unsigned i=0;i<battery.percentage_width*h;i++)assert(battery.percentage[i]==expected[i]);
  struct mp_activity_indicator activity={0};mp_activity_update(&activity,"75%",1,1000);
  struct mp_indicator_metrics metrics;assert(!mp_activity_indicator_ops.measure(&activity,&theme,&metrics));
  assert(metrics.width==battery.percentage_width+theme.status.text_gap+27&&metrics.height==theme.status.icon_height);
  memset(actual,0,sizeof actual);struct mp_ui_index_surface activity_surface={actual,metrics.width,metrics.height,256};
  mp_activity_indicator_ops.paint(&activity,&theme,&activity_surface);
  unsigned top=(theme.status.icon_height-h)/2;
  for(unsigned y=0;y<metrics.height;y++)for(unsigned x=0;x<battery.percentage_width;x++)assert(actual[y*256+x]==(y>=top&&y<top+h?battery.percentage[(y-top)*battery.percentage_width+x]:0));
  for(unsigned icon=0;icon<3;icon++){
   activity.icon=(int)icon;memset(actual,0,sizeof actual);mp_activity_indicator_ops.paint(&activity,&theme,&activity_surface);
   unsigned ink=0,left=battery.percentage_width+theme.status.text_gap;
   for(unsigned y=0;y<metrics.height;y++)for(unsigned x=left;x<metrics.width;x++)if(actual[y*256+x]){assert(y>=6&&y<36&&actual[y*256+x]==5);ink++;}
   assert(ink);
  }
 }
 puts("Canonical text parity passed: all indicator sizes, labels, UTF-8 and clipping.");
}
