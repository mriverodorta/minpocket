// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include "status-bar.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include "indicators/clock.h"
#include "indicators/font-size.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960*720],reference[960*720];
int main(void){
 struct mp_home_state home;mp_home_view_init(&home);assert(home.font_height[MP_HOME_FONT_TITLE]==36);
 assert(mp_home_title_wrap_width(&mp_home_layout_default,960)==675);
 assert(mp_home_view_adjust_title(&home,1)&&home.font_height[MP_HOME_FONT_TITLE]==37);
 assert(mp_home_view_adjust_title(&home,-1)&&home.font_height[MP_HOME_FONT_TITLE]==36);
 mp_home_view_adjust_title(&home,-1000);assert(home.font_height[MP_HOME_FONT_TITLE]==14&&!mp_home_view_adjust_title(&home,-1));
 mp_home_view_adjust_title(&home,1000);assert(home.font_height[MP_HOME_FONT_TITLE]==84&&!mp_home_view_adjust_title(&home,1));
 mp_home_view_init(&home);mp_home_view_tick(&home,&mp_home_layout_default,960,720,0,0);
 unsigned mask=mp_home_debug_visible(&home,&mp_home_layout_default,960,720);
 assert(mask&(1u<<MP_HOME_FONT_TITLE));assert(mask&(1u<<MP_HOME_FONT_META));
 assert(!(mask&(1u<<MP_HOME_FONT_NAV))&&!(mask&(1u<<MP_HOME_FONT_BRAND))&& (mask&(1u<<MP_HOME_FONT_BADGE)));
 mask|=(1u<<MP_HOME_FONT_BATTERY)|(1u<<MP_HOME_FONT_CLOCK);
 assert(mp_home_debug_cycle(&home,1,mask)&&home.debug_target==MP_HOME_FONT_META);
 assert(mp_home_font_adjust(&home,1)&&home.font_height[MP_HOME_FONT_META]==18&&home.font_height[MP_HOME_FONT_TITLE]==36);
 assert(mp_home_debug_cycle(&home,-1,mask)&&home.debug_target==MP_HOME_FONT_TITLE);
 assert(mp_home_debug_cycle(&home,-1,mask)&&home.debug_target==MP_HOME_LAYOUT_CONSOLES);
 assert(mp_home_debug_cycle(&home,1,mask)&&home.debug_target==MP_HOME_FONT_TITLE&&home.font_height[MP_HOME_FONT_META]==18);
 mp_home_view_key(&home,&mp_home_layout_default,MP_HOME_LEFT,100);mp_home_view_tick(&home,&mp_home_layout_default,960,720,500,1);
 mask=mp_home_debug_visible(&home,&mp_home_layout_default,960,720);assert(mask&(1u<<MP_HOME_FONT_NAV));assert(mask&(1u<<MP_HOME_FONT_BRAND));
 mp_home_view_key(&home,&mp_home_layout_default,MP_HOME_RIGHT,600);mp_home_view_key(&home,&mp_home_layout_default,MP_HOME_DOWN,1000);mp_home_view_tick(&home,&mp_home_layout_default,960,720,1500,1);
 mask=mp_home_debug_visible(&home,&mp_home_layout_default,960,720);assert(mask&(1u<<MP_HOME_FONT_BADGE));
 for(unsigned role=0;role<MP_HOME_ITEM_COUNT;role++)for(unsigned other=role+1;other<MP_HOME_ITEM_COUNT;other++)assert(strcmp(mp_home_item_key((enum mp_home_item_role)role),mp_home_item_key((enum mp_home_item_role)other)));
 struct mp_theme theme=mp_theme_default;theme.status.layout.max_width=MP_STATUS_MAX_WIDTH;
 const char *order[]={"font-size","margin","battery","wifi","clock"};theme.status.indicator_order_count=5;
 for(unsigned i=0;i<5;i++)theme.status.indicator_order[i]=order[i];
 struct mp_status_bar bar;assert(!mp_status_bar_init(&bar,&theme,960,720));
 struct mp_battery_indicator battery;struct mp_wifi_indicator wifi;struct mp_clock_indicator clock;struct mp_font_size_indicator font={0},margin={0};
 mp_battery_indicator_init(&battery);mp_wifi_indicator_init(&wifi);mp_clock_indicator_init(&clock);
 mp_battery_indicator_set_text_height(&battery,27);mp_clock_indicator_set_text_height(&clock,27);
 struct mp_status_indicator items[]={{"clock",&mp_clock_indicator_ops,&clock},{"battery",&mp_battery_indicator_ops,&battery},{"wifi",&mp_wifi_indicator_ops,&wifi},{"font-size",&mp_font_size_indicator_ops,&font},{"margin",&mp_font_size_indicator_ops,&margin}};
 for(unsigned i=0;i<5;i++)assert(!mp_status_bar_register(&bar,&items[i],i,0));
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_DISCHARGING},100);
 mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_CONNECTED,-45},100);mp_clock_indicator_update(&clock,12,34,60000,100);
 struct mp_status_bar_cache cache={0};struct mp_font_surface surface={pixels,960,720,1,960},fresh_surface={reference,960,720,1,960};
 mp_font_size_update_key(&margin,"M:",10,1,0);
 for(unsigned h=14;h<=84;h++){
  mp_font_size_update(&font,h,1,h*1000);mp_status_bar_tick(&bar,h*1000,0);
  assert(bar.bounds.width==579&&bar.bounds.height==30);
  assert(bar.items[0].box.x<bar.items[1].box.x&&bar.items[1].box.x<bar.items[2].box.x);
  assert(!strcmp(bar.items[0].indicator.id,"font-size")&&!strcmp(bar.items[2].indicator.id,"battery"));
  assert(mp_status_bar_paint(&bar,&surface,&cache)>=0);struct mp_status_bar_cache fresh={0};memset(reference,0,sizeof reference);
  assert(mp_status_bar_paint(&bar,&fresh_surface,&fresh)>=0);assert(!memcmp(pixels,reference,sizeof pixels));mp_status_bar_cache_dispose(&fresh);
 }
 unsigned values[]={0,9,10,99,100,256};
 for(unsigned i=0;i<sizeof values/sizeof values[0];i++){
  mp_font_size_update_key(&margin,"M:",values[i],1,84001+i);mp_status_bar_tick(&bar,84001+i,0);
  assert(margin.cached_height==values[i]&&bar.bounds.width==579);
 }
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){100,MP_BATTERY_DISCHARGING},85000);
 for(unsigned h=14;h<=30;h++){
  mp_battery_indicator_set_text_height(&battery,h);mp_clock_indicator_set_text_height(&clock,h);
  mp_battery_indicator_set_text_selected(&battery,h%2);mp_clock_indicator_set_text_selected(&clock,!(h%2));
  mp_font_size_update_key(&font,"B1",h,1,85000+h);mp_status_bar_tick(&bar,85000+h,0);
  assert(bar.bounds.width<=640&&bar.bounds.height==30);
  assert(battery.label_height==h&&clock.text_height==h);
  assert(battery.cached_selected==(int)(h%2)&&clock.cached_selected==!(h%2));
  assert(mp_status_bar_paint(&bar,&surface,&cache)>=0);struct mp_status_bar_cache fresh={0};memset(reference,0,sizeof reference);
  assert(mp_status_bar_paint(&bar,&fresh_surface,&fresh)>=0);assert(!memcmp(pixels,reference,sizeof pixels));mp_status_bar_cache_dispose(&fresh);
 }
 assert(bar.bounds.width==627);
 unsigned builds=battery.stats.label_builds,clock_builds=clock.stats.label_builds;
 mp_battery_indicator_set_text_selected(&battery,!battery.text_selected);
 mp_clock_indicator_set_text_selected(&clock,!clock.text_selected);
 mp_status_bar_tick(&bar,88000,0);
 assert(battery.stats.label_builds==builds+1&&clock.stats.label_builds==clock_builds+1);
 assert(bar.palette[MP_THEME_DEBUG_TEXT]==MP_FONT_DEBUG_RED);
 mp_home_view_init(&home);mp_home_view_tick(&home,&mp_home_layout_default,960,720,0,0);
 home.font_debug=1;home.debug_target=MP_HOME_FONT_TITLE;
 memset(pixels,0,sizeof pixels);mp_home_view_draw(&home,&theme,&mp_home_layout_default,&surface,NULL,NULL);
 unsigned title_red=0;for(unsigned i=0;i<960*720;i++)title_red+=pixels[i]==MP_FONT_DEBUG_RED;assert(title_red);
 home.debug_target=MP_HOME_FONT_META;memset(reference,0,sizeof reference);
 mp_home_view_draw(&home,&theme,&mp_home_layout_default,&fresh_surface,NULL,NULL);
 unsigned meta_red=0;for(unsigned i=0;i<960*720;i++)meta_red+=reference[i]==MP_FONT_DEBUG_RED;
 assert(meta_red&&memcmp(pixels,reference,sizeof pixels));

 mp_battery_indicator_update(&battery,(struct mp_battery_reading){75,MP_BATTERY_DISCHARGING},89000);
 mp_battery_indicator_set_text_height(&battery,27);mp_clock_indicator_set_text_height(&clock,27);
 mp_font_size_update_key(&margin,"M:",0,0,90000);
 mp_font_size_update(&font,42,0,90000);mp_status_bar_tick(&bar,91000,0);assert(bar.bounds.width==337);
 mp_status_bar_cache_dispose(&cache);mp_status_bar_dispose(&bar);mp_home_view_dispose(&home);
 puts("Role tuner: 675px wrap, X/Y-size bounds, independent size/battery order, cache restoration and hide passed.");
}
