/* SPDX-License-Identifier: GPL-2.0-only */
#include "settings-view.h"
#include "status-bar.h"
#include "sdk/include/minpocket-keyboard.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include "indicators/clock.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t a[960*720+32],b[960*720+32];
static uint8_t indices[16*16];
static void capture(const char *out,unsigned f,unsigned i,const uint32_t *p)
{if(!out)return;char path[512];snprintf(path,sizeof path,"%s/style-%u-%u.ppm",out,f,i);FILE *file=fopen(path,"wb");assert(file);fprintf(file,"P6\n960 720\n255\n");for(unsigned n=0;n<960*720;n++){fputc(p[n]>>16&255,file);fputc(p[n]>>8&255,file);fputc(p[n]&255,file);}assert(!fclose(file));}
static void alpha_paths(void)
{
 uint32_t palette[256]={0};palette[13]=0xddaacc;palette[109]=0x123456;
 for(unsigned alpha=0;alpha<=255;alpha++){unsigned index=mp_ui_coverage_index(alpha,13),decoded=mp_ui_index_rgba(index,palette,MP_UI_COVERAGE_PALETTE)>>24;assert(decoded<=alpha+8&&alpha<=decoded+8);}
 assert(mp_ui_index_rgba(109,palette,256)==0xff123456);
 struct mp_font_surface surface={a,16,16,1,16};struct mp_ui_index_surface content={indices,16,16,16};memset(indices,mp_ui_coverage_index(102,13),sizeof indices);
 struct mp_box_style style=mp_theme_default.status.box;style.background_alpha=0;style.opacity=255;style.frame.art=MP_FRAME_NONE;style.border=(struct mp_ui_edges){0};style.radius=(struct mp_ui_corners){0};style.shadow.alpha=0;style.blur=style.backdrop_blur=0;style.blend_mode=MP_BLEND_NORMAL;
 for(unsigned opaque=0;opaque<2;opaque++){struct mp_box_cache cache={0};style.background_alpha=opaque?255:0;for(unsigned n=0;n<256;n++)a[n]=n&1?0x125534:0x291a5d;
  assert(!mp_box_index_paint(&style,&surface,(struct mp_ui_rect){0,0,16,16},&content,palette,MP_UI_COVERAGE_PALETTE,(struct mp_ui_rect){0,0,16,16},&cache,0));
  for(unsigned n=0;n<256;n++){uint32_t bg=opaque?style.background:n&1?0x125534:0x291a5d;assert(a[n]==mp_pixel_blend(bg,palette[13],102));}mp_box_cache_dispose(&cache);
 }
}
static void keyboard_pairs(void)
{
 mp_keyboard *k=mp_keyboard_create();assert(k);
 struct mp_keyboard_field field={"Network name","Café Wi-Fi",MP_KEYBOARD_TEXT,1};
 assert(mp_keyboard_open(k,&field,1,"Connect to network","Connect",NULL,NULL,NULL));
 for(unsigned screen=0;screen<2;screen++){
  if(screen){mp_keyboard_input(k,MP_KB_SELECT,1,1000);mp_keyboard_input(k,MP_KB_SELECT,0,1001);}
  for(unsigned n=0;n<960*720;n++)a[16+n]=b[16+n]=0x24283b;
  assert(!mp_keyboard_draw_strided(k,a+16,1,960));
  assert(!mp_keyboard_draw_strided(k,b+16+959*720,-720,1));
  for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(a[16+y*960+x]==b[16+(959-x)*720+y]);
 }
 mp_keyboard_destroy(k);
}
static void stateful_battery(void)
{
 const int thresholds[]={5,10,15,20};
 for(unsigned k=0;k<4;k++){
  struct mp_battery_indicator indicator;mp_battery_indicator_init(&indicator);
  mp_battery_indicator_set_critical_percent(&indicator,thresholds[k],1000);
  mp_battery_indicator_show_percentage(&indicator,0);
  mp_battery_indicator_update(&indicator,(struct mp_battery_reading){thresholds[k],MP_BATTERY_DISCHARGING},2000);
  struct mp_ui_clock time;struct mp_indicator_frame frame;mp_ui_clock_begin(&time,2000,1);
  mp_battery_indicator_ops.tick(&indicator,&mp_theme_default,&time,&frame);assert(indicator.critical&&indicator.frame==0);
  uint8_t on[256*54]={0},off[256*54]={0};struct mp_ui_index_surface a={on,256,54,256},b={off,256,54,256};
  mp_battery_indicator_ops.paint(&indicator,&mp_theme_default,&a);
  mp_ui_clock_begin(&time,2500,1);mp_battery_indicator_ops.tick(&indicator,&mp_theme_default,&time,&frame);assert(indicator.frame==4);
  mp_battery_indicator_ops.paint(&indicator,&mp_theme_default,&b);
  unsigned icon_start=indicator.percentage_width+mp_theme_default.status.text_gap,visible=0;
  for(unsigned y=0;y<54;y++)for(unsigned x=0;x<256;x++){
   if(on[y*256+x]){assert((on[y*256+x]&15)==MP_THEME_STATUS_ALERT);visible++;}
   if(x>=icon_start)assert(!off[y*256+x]);else assert(on[y*256+x]==off[y*256+x]);
  }assert(visible);
  for(unsigned level=67;level<=100;level+=33){
   mp_battery_indicator_update(&indicator,(struct mp_battery_reading){(int)level,MP_BATTERY_CHARGING},3000);
   mp_ui_clock_begin(&time,3000,1);mp_battery_indicator_ops.tick(&indicator,&mp_theme_default,&time,&frame);assert(!indicator.critical&&indicator.frame==3);
   mp_ui_clock_begin(&time,3500,1);mp_battery_indicator_ops.tick(&indicator,&mp_theme_default,&time,&frame);assert(indicator.frame==(level==100?3:2));
  }
 }
}
int main(int argc,char **argv)
{
 const char *out=argc>1?argv[1]:NULL;alpha_paths();unsigned pairs=0;
 for(unsigned f=0;f<MP_STYLE_FONT_COUNT;f++)for(unsigned i=0;i<MP_STYLE_ICON_COUNT;i++){
  assert(!mp_style_configure(f,i));mp_style_selection selected=mp_style_get();assert(selected.font==f&&selected.icons==i);stateful_battery();assert(mp_style_configure(MP_STYLE_FONT_COUNT,i)==-1);assert(mp_style_get().generation==selected.generation);
  for(unsigned n=0;n<16;n++)a[n]=a[960*720+16+n]=b[n]=b[960*720+16+n]=0xdeadbeef;
  struct mp_font_surface normal={a+16,960,720,1,960},portrait={b+16+959*720,960,720,-720,1};
  struct mp_sv_snapshot s={.ready=1,.typeface=(int)f,.icons=(int)i,.animations=1,.button_hints=1,.battery_percent=1,.wifi_indicator=1,.task_indicators=1,.clock_mode=2};
  struct mp_settings_view v;mp_sv_init(&v);v.category=MP_SV_APPEARANCE;v.categories=0;v.rail_px=v.rail.from=v.rail.target=60;v.selected[MP_SV_APPEARANCE][0]=1;
  mp_sv_draw(&v,&s,&mp_theme_default,&normal);mp_sv_draw(&v,&s,&mp_theme_default,&portrait);
  for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(a[16+y*960+x]==b[16+(959-x)*720+y]);
  assert(mp_sv_key(&v,&s,MP_SV_ACCEPT,1000).action==MP_SV_NONE&&v.modal==MP_SV_CHOICE_MODAL&&v.modal_choice_count==6&&v.choice==f);struct mp_sv_event e=mp_sv_key(&v,&s,MP_SV_ACCEPT,1001);assert(e.action==MP_SV_TYPEFACE&&e.value==(int)f);
  v.selected[MP_SV_APPEARANCE][0]=2;mp_sv_key(&v,&s,MP_SV_ACCEPT,1002);assert(v.modal_choice_count==5&&v.choice==i);e=mp_sv_key(&v,&s,MP_SV_ACCEPT,1003);assert(e.action==MP_SV_ICONS&&e.value==(int)i);
  struct mp_status_bar bar;struct mp_status_bar_cache cache={0};struct mp_battery_indicator battery;struct mp_wifi_indicator wifi;struct mp_clock_indicator clock;assert(!mp_status_bar_init(&bar,&mp_theme_default,960,720));mp_battery_indicator_init(&battery);mp_wifi_indicator_init(&wifi);mp_clock_indicator_init(&clock);
  struct mp_status_indicator providers[]={{"battery",&mp_battery_indicator_ops,&battery},{"wifi",&mp_wifi_indicator_ops,&wifi},{"clock",&mp_clock_indicator_ops,&clock}};for(unsigned k=0;k<3;k++)assert(!mp_status_bar_register(&bar,&providers[k],k,0));
  mp_battery_indicator_update(&battery,(struct mp_battery_reading){100,MP_BATTERY_CHARGING},0);mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_CONNECTED,-45},0);mp_clock_indicator_update(&clock,13,30,60000,0);mp_status_bar_tick(&bar,2000,0);assert(mp_status_bar_paint(&bar,&normal,&cache)>=0);capture(out,f,i,a+16);
  for(unsigned h=14;h<=30;h++){mp_battery_indicator_set_text_height(&battery,h);mp_clock_indicator_set_text_height(&clock,h);mp_clock_indicator_set_mode(&clock,1);assert(!mp_status_bar_set_theme(&bar,&mp_theme_default));mp_status_bar_tick(&bar,3000+h,0);assert(battery.percentage_width<=MP_BATTERY_TEXT_WIDTH&&battery.percentage_height<=MP_BATTERY_TEXT_HEIGHT&&clock.text_width<=MP_CLOCK_TEXT_WIDTH);assert(mp_status_bar_paint(&bar,&normal,&cache)>=0);}
  for(unsigned n=0;n<16;n++)assert(a[n]==0xdeadbeef&&a[960*720+16+n]==0xdeadbeef&&b[n]==0xdeadbeef&&b[960*720+16+n]==0xdeadbeef);
  keyboard_pairs();assert(mp_style_cache().bytes<=mp_style_cache().limit);mp_status_bar_cache_dispose(&cache);mp_status_bar_dispose(&bar);pairs++;
 }
 for(unsigned h=1;h<=112;h++)mp_font_width_px("Café Pokémon Łódź Ελληνικά Русский → ✓ — malformed \xc0\xaf",h);
 assert(mp_style_cache().bytes<=1024*1024);assert(!mp_style_configure(0,0));assert(!mp_style_cache().bytes);
 printf("Style choices: %u independent combinations; shared selectors/keyboard/help, UTF-8/fallback, bounded cache, 14–30px percentage/clock, alpha/backdrop, guards and portrait parity passed.\n",pairs);return 0;
}
