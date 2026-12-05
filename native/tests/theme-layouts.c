/* SPDX-License-Identifier: GPL-2.0-only */
#include "home-view.h"
#include "settings-view.h"
#include "sdk/include/minpocket-document.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
const struct mp_game_assets *mp_runtime_assets(size_t *count){*count=0;return NULL;}
static uint32_t normal[960*720+32],rotated[960*720+32];
static uint8_t pattern[160*100];static const uint32_t colors[]={0x204e66,0x67b4c4,0xeac885,0xb46c77};
static const struct mp_game_art art={160,100,pattern,colors};
static void capture(const char *directory,unsigned id,const char *name)
{if(!directory)return;char path[512];snprintf(path,sizeof path,"%s/%u-%s.ppm",directory,id,name);FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n960 720\n255\n");for(unsigned i=0;i<960*720;i++){uint32_t c=normal[16+i];fputc(c>>16&255,f);fputc(c>>8&255,f);fputc(c&255,f);}assert(!fclose(f));}
int main(int argc,char **argv)
{
 for(unsigned y=0;y<100;y++)for(unsigned x=0;x<160;x++)pattern[y*160+x]=(x/20+y/20)%4;
 struct mp_home_card cards[17];char names[17][80];for(unsigned i=0;i<17;i++){snprintf(names[i],sizeof names[i],"Example game %u: A long title with accents Étoile",i+1);cards[i]=(struct mp_home_card){"fixture",names[i],"1995 / Example console / Adventure","Explore a synthetic library fixture. Themes should keep content readable while changing layout.",&art,MP_HOME_OPEN_GAME,0};}
 struct mp_home_row rows[]={{"games","Recently added",cards,17},{"consoles","Consoles",cards,2}};
 for(unsigned t=0;t<4;t++){
  assert(!mp_theme_configure(t));struct mp_home_state v;mp_home_view_init(&v);assert(!mp_home_view_set_rows(&v,rows,2));v.sdk_layout=1;
  struct mp_home_layout layout=mp_home_layout_default;layout.rail_width=mp_theme_metric(MP_TM_WORKSPACE_RAIL);layout.menu_width=mp_theme_metric(MP_TM_WORKSPACE_MENU);
  for(unsigned n=0;n<16;n++)normal[n]=normal[960*720+16+n]=rotated[n]=rotated[960*720+16+n]=0xdeadbeef;
  struct mp_font_surface a={normal+16,960,720,1,960},b={rotated+16+959*720,960,720,-720,1};
  for(unsigned step=0;step<36;step++){
   if(step)mp_home_view_key(&v,&layout,step%3==0?MP_HOME_DOWN:MP_HOME_RIGHT,1000+step*300);
   mp_home_view_tick(&v,&layout,960,720,1250+step*300,0);mp_home_view_draw(&v,mp_theme_active(),&layout,&a,NULL,NULL);mp_home_view_draw(&v,mp_theme_active(),&layout,&b,NULL,NULL);
   for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(normal[16+y*960+x]==rotated[16+(959-x)*720+y]);
  }
  mp_home_view_init(&v);mp_home_view_set_rows(&v,rows,2);v.sdk_layout=1;mp_home_view_tick(&v,&layout,960,720,0,0);mp_home_view_draw(&v,mp_theme_active(),&layout,&a,NULL,NULL);capture(argc>1?argv[1]:NULL,t,"home");
  if(!t){
   uint32_t *frame=malloc(960*720*4);assert(frame);
   for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)frame[x*720+y]=normal[16+y*960+x];
   v.startup_frame=frame;snprintf(v.startup_id,sizeof v.startup_id,"%s",v.rows[0].cards[0].id);
   memset(normal+16,0,960*720*4);mp_home_view_draw(&v,mp_theme_active(),&layout,&a,NULL,NULL);
   for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(normal[16+y*960+x]==frame[x*720+y]);
   mp_home_view_key(&v,&layout,MP_HOME_RIGHT,500);assert(!v.startup_frame);free(frame);
  }
  unsigned art_pixels=0;for(unsigned n=0;n<960*720;n++)for(unsigned c=0;c<4;c++)art_pixels+=normal[16+n]==colors[c];assert(art_pixels>1000);
  struct mp_settings_view settings;mp_sv_init(&settings);settings.category=MP_SV_APPEARANCE;settings.categories=0;settings.rail_px=settings.rail.from=settings.rail.target=(int)mp_theme_metric(MP_TM_WORKSPACE_RAIL);
  struct mp_sv_snapshot state={.ready=1,.theme=(int)t,.animations=1,.button_hints=1,.battery_percent=1,.wifi_indicator=1,.task_indicators=1,.clock_mode=2};mp_sv_draw(&settings,&state,mp_theme_active(),&a);mp_sv_draw(&settings,&state,mp_theme_active(),&b);
  for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(normal[16+y*960+x]==rotated[16+(959-x)*720+y]);capture(argc>1?argv[1]:NULL,t,"settings");
  for(unsigned n=0;n<16;n++)assert(normal[n]==0xdeadbeef&&normal[960*720+16+n]==0xdeadbeef&&rotated[n]==0xdeadbeef&&rotated[960*720+16+n]==0xdeadbeef);
  for(unsigned font=0;font<MP_STYLE_FONT_COUNT;font++)for(unsigned icons=0;icons<MP_STYLE_ICON_COUNT;icons++){
   assert(!mp_style_configure(font,icons));mp_home_view_style_changed(&v);mp_home_view_draw(&v,mp_theme_active(),&layout,&a,NULL,NULL);
   state.typeface=(int)font;state.icons=(int)icons;mp_sv_draw(&settings,&state,mp_theme_active(),&a);mp_sv_draw(&settings,&state,mp_theme_active(),&b);
   for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(normal[16+y*960+x]==rotated[16+(959-x)*720+y]);
   if(font==mp_theme_get()->recommended_font&&icons==mp_theme_get()->recommended_icons)capture(argc>1?argv[1]:NULL,t,"recommended-settings");
  }
  assert(!mp_style_configure(0,0));mp_home_view_dispose(&v);
 }
 assert(!mp_theme_configure(0));puts("Four themes and all 120 font/icon combinations: shared Clay Home, carousel/list/grid navigation, Settings, long text, portrait parity and guard bounds passed.");return 0;
}
