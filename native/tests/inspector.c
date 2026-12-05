// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include "status-bar.h"
#include "indicators/inspector.h"
#include "indicators/battery.h"
#include "indicators/wifi.h"
#include "indicators/clock.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960*720],rotated[960*720];
static struct mp_ui_rect text_pixels(struct mp_home_state *home,enum mp_home_item_role role,struct mp_ui_rect range)
{
 home->debug_target=role;home->font_debug=1;struct mp_font_surface surface={pixels,960,720,1,960};
 mp_home_view_draw(home,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 int first=720,last=-1;
 for(int y=range.y;y<range.y+(int)range.height&&y<720;y++)for(int x=range.x;x<range.x+(int)range.width&&x<960;x++)
  if(y>=0&&x>=0&&pixels[y*960+x]==MP_FONT_DEBUG_RED){if(y<first)first=y;if(y>last)last=y;}
 assert(last>=first);return (struct mp_ui_rect){0,first,0,(unsigned)(last-first+1)};
}
static void save(struct mp_home_state *home,const char *folder,const char *name)
{
 struct mp_font_surface surface={pixels,960,720,1,960};home->font_debug=1;mp_home_view_tick(home,&mp_home_layout_default,960,720,20000,0);mp_home_view_draw(home,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 char path[512];snprintf(path,sizeof path,"%s/%s.rgba",folder,name);FILE *f=fopen(path,"wb");assert(f);
 for(unsigned i=0;i<960*720;i++){uint32_t c=pixels[i];unsigned char rgba[]={c>>16,c>>8,c,255};assert(fwrite(rgba,1,4,f)==4);}assert(!fclose(f));
}
int main(int argc,char **argv)
{
 struct mp_home_state home;mp_home_view_init(&home);const struct mp_home_layout *l=&mp_home_layout_default;
 assert(home.margin_bottom[MP_HOME_FONT_TITLE]==20&&home.margin_bottom[MP_HOME_FONT_META]==20);
 for(unsigned game=0;game<5;game++){
  if(game)mp_home_view_key(&home,l,MP_HOME_RIGHT,game*1000);
  mp_home_view_tick(&home,l,960,720,game*1000+500,1);
  struct mp_ui_rect title,metadata,description;
  assert(mp_home_debug_bounds(&home,l,960,720,MP_HOME_FONT_TITLE,&title));assert(mp_home_debug_bounds(&home,l,960,720,MP_HOME_FONT_META,&metadata));assert(mp_home_debug_bounds(&home,l,960,720,MP_HOME_FONT_DESCRIPTION,&description));
  assert(metadata.y-(title.y+(int)title.height)==20);assert(description.y-(metadata.y+(int)metadata.height)==20);
  struct mp_ui_rect actual=text_pixels(&home,MP_HOME_FONT_TITLE,title);assert(actual.y>=title.y&&actual.height<=title.height);
  actual=text_pixels(&home,MP_HOME_FONT_META,metadata);assert(actual.y>=metadata.y&&actual.height<=metadata.height);
  if(game==2){char split[256];mp_home_caption_text(home.rows[0].cards[game].title,split,sizeof split);assert(!strcmp(split,"Golden Sun\nThe Lost Age"));}
 }
 home.debug_target=MP_HOME_FONT_TITLE;unsigned font=home.font_height[home.debug_target];
 mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,1);mp_home_debug_adjust(&home,1);assert(home.margin_top[home.debug_target]==l->title_margin_top+1&&home.font_height[home.debug_target]==font);mp_home_debug_adjust(&home,-1);
 mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,0);mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,1);mp_home_debug_adjust(&home,1);assert(home.margin_bottom[home.debug_target]==21&&home.font_height[home.debug_target]==font);mp_home_debug_adjust(&home,-1);
 mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,0);mp_home_debug_adjust(&home,1);assert(home.font_height[home.debug_target]==font+1);mp_home_debug_adjust(&home,-1);
 for(unsigned key=MP_HOME_LAYOUT_INFO;key<MP_HOME_ITEM_COUNT;key++){
  home.debug_target=(enum mp_home_item_role)key;assert(!mp_home_item_has_font(home.debug_target));assert(!mp_home_debug_adjust(&home,1)&&!home.font_height[key]);
  mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,1);mp_home_debug_adjust(&home,1);assert(home.margin_top[key]==1);mp_home_debug_adjust(&home,-1);mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,0);
 }
 mp_home_view_dispose(&home);mp_home_view_init(&home);mp_home_view_tick(&home,l,960,720,0,0);home.debug_target=MP_HOME_LAYOUT_GAMES;home.font_debug=1;
 struct mp_ui_rect before,after;mp_home_debug_bounds(&home,l,960,720,MP_HOME_LAYOUT_GAMES,&before);
 mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,1);mp_home_debug_adjust(&home,1);mp_home_debug_bounds(&home,l,960,720,MP_HOME_LAYOUT_GAMES,&after);assert(after.y==before.y+1);
 struct mp_font_surface a={pixels,960,720,1,960},b={rotated+959*720,960,720,-720,1};mp_home_view_draw(&home,&mp_theme_default,l,&a,NULL,NULL);mp_home_view_draw(&home,&mp_theme_default,l,&b,NULL,NULL);
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(pixels[y*960+x]==rotated[(959-x)*720+y]);
 mp_home_view_dispose(&home);
 struct mp_theme theme=mp_theme_default;theme.status.layout.max_width=640;const char *order[]={"inspector","battery","wifi","clock"};theme.status.indicator_order_count=4;for(unsigned i=0;i<4;i++)theme.status.indicator_order[i]=order[i];
 struct mp_status_bar bar;assert(!mp_status_bar_init(&bar,&theme,960,720));struct mp_inspector_indicator inspector={0};struct mp_battery_indicator battery;struct mp_wifi_indicator wifi;struct mp_clock_indicator clock;
 mp_battery_indicator_init(&battery);mp_wifi_indicator_init(&wifi);mp_clock_indicator_init(&clock);mp_battery_indicator_set_text_height(&battery,27);mp_clock_indicator_set_text_height(&clock,27);
 struct mp_status_indicator providers[]={{"inspector",&mp_inspector_indicator_ops,&inspector},{"battery",&mp_battery_indicator_ops,&battery},{"wifi",&mp_wifi_indicator_ops,&wifi},{"clock",&mp_clock_indicator_ops,&clock}};
 for(unsigned i=0;i<4;i++)assert(!mp_status_bar_register(&bar,&providers[i],i,0));
 mp_battery_indicator_update(&battery,(struct mp_battery_reading){100,MP_BATTERY_DISCHARGING},0);mp_wifi_indicator_update(&wifi,(struct mp_wifi_reading){MP_WIFI_CONNECTED,-45},0);mp_clock_indicator_update(&clock,12,34,60000,0);
 assert(!mp_status_bar_set_item_margins(&bar,"battery",0,46));assert(!mp_status_bar_set_item_margins(&bar,"clock",0,46));
 for(unsigned kind=0;kind<2;kind++)for(unsigned modifier=0;modifier<4;modifier++){
  mp_inspector_update(&inspector,kind?"G1":"T1",!kind,kind?0:36,256,256,modifier,1,1000+modifier);mp_status_bar_tick(&bar,1000+modifier,0);
  assert(bar.bounds.width<=640&&bar.bounds.height==76&&inspector.width<=224);assert(!mp_status_bar_set_item_margins(&bar,"battery",0,46));
  struct mp_status_bar_cache cache={0};assert(mp_status_bar_paint(&bar,&a,&cache)>=0);mp_status_bar_cache_dispose(&cache);
 }
 assert(!mp_status_bar_set_item_margins(&bar,"battery",1,46));mp_status_bar_tick(&bar,2000,0);assert(bar.bounds.height==77);
 struct mp_ui_rect box;assert(!mp_status_bar_item_layout(&bar,"battery",&box)&&box.height==77);
 assert(mp_status_bar_set_item_margins(&bar,"battery",256,256)==MP_STATUS_OVERFLOW);assert(!mp_status_bar_item_layout(&bar,"battery",&box)&&box.height==77);
 assert(mp_status_bar_set_item_margins(&bar,"battery",257,0)==MP_STATUS_INVALID);
 mp_status_bar_dispose(&bar);
 if(argc>1){
  mp_home_view_init(&home);home.debug_target=MP_HOME_FONT_TITLE;mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,1);mp_home_debug_adjust(&home,1);mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,0);save(&home,argv[1],"T1-top-plus");
  mp_home_margin_top_adjust(&home,-1);mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,1);mp_home_debug_adjust(&home,1);mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,0);save(&home,argv[1],"T1-bottom-plus");
  mp_home_margin_adjust(&home,-1);home.debug_target=MP_HOME_LAYOUT_GAMES;save(&home,argv[1],"G1-default");
  mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,1);mp_home_debug_adjust(&home,1);mp_home_debug_modifier(&home,MP_HOME_MOD_TOP,0);save(&home,argv[1],"G1-top-plus");
  mp_home_margin_top_adjust(&home,-1);mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,1);mp_home_debug_adjust(&home,1);mp_home_debug_modifier(&home,MP_HOME_MOD_BOTTOM,0);save(&home,argv[1],"G1-bottom-plus");
  mp_home_view_dispose(&home);
 }
 puts("Inspector: exact 20px line-box gaps for all five titles, modifier release, non-text flow, outlines, compact readout and atomic status margins passed.");
}
