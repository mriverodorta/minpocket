// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
 const char *samples[]={"ABC","gyjpq","Été","Final Fantasy VI","Metroid Fusion"};
 for(unsigned h=14;h<=84;h++){
  unsigned advance=(h*10+6)/7;assert(mp_font_line_height_px(h)==advance);
  for(unsigned i=0;i<5;i++){
   struct mp_home_text_layout t;mp_home_text_wrap(samples[i],2000,h,2,0,&t);
   assert(t.count==1&&t.line_height==advance&&t.height==advance&&t.box_height==advance);
   mp_home_text_wrap("Été\ngyjpq",2000,h,2,0,&t);
   assert(t.count==2&&t.height==2*advance&&t.box_height==2*advance&&mp_home_text_last_line_offset(&t,h)==advance);
  }
 }
 assert(!mp_font_line_height_px(0)&&!mp_font_line_height_px(113));
 struct mp_home_state v;mp_home_view_init(&v);const struct mp_home_layout *l=&mp_home_layout_default;
 assert(l->title_margin_top==90&&l->title_margin_bottom==10&&l->metadata_margin_bottom==10&&l->description_margin_bottom==50&&l->title_anchor_last_line==1);
 int metadata=-1,description=-1,carousel=-1;struct mp_ui_rect group_reference={0};
 for(unsigned game=0;game<5;game++){
  if(game)mp_home_view_key(&v,l,MP_HOME_RIGHT,game*1000);
  mp_home_view_tick(&v,l,960,720,game*1000+500,0);
  struct mp_ui_rect title,meta,desc,row;
  assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_TITLE,&title));assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_META,&meta));assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_DESCRIPTION,&desc));assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_LAYOUT_GAMES,&row));
  assert(title.height==52||title.height==104);assert(title.y==(title.height==52?176:124));assert(title.y+(int)title.height==228);
  assert(meta.y==238&&meta.height==25&&desc.y==273&&desc.height==112);
  struct mp_ui_rect group;assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_LAYOUT_INFO,&group));
  if(!game){metadata=meta.y;description=desc.y;carousel=row.y;group_reference=group;}
  assert(group.y==group_reference.y&&group.height==group_reference.height);
  assert(meta.y==metadata&&desc.y==description&&row.y==carousel);assert(row.y==desc.y+(int)desc.height+50);
 }
 struct mp_home_card cases[]={
  {"caps","TITLE","1994 / SNES / RPG","AAAA\nAAAA\nAAAA\nAAAA",NULL,MP_HOME_OPEN_GAME,0},
  {"descenders","gyjpq","gyjpq","gyjpq\ngyjpq\ngyjpq\ngyjpq",NULL,MP_HOME_OPEN_GAME,0},
  {"accents","Été","Été","Été\nÉté\nÉté\nÉté",NULL,MP_HOME_OPEN_GAME,0}
 };
 struct mp_home_row rows[]={ {"games","Games",cases,3} };assert(!mp_home_view_set_rows(&v,rows,1));
 for(unsigned i=0;i<3;i++){
  v.index[0]=i;struct mp_ui_rect meta,desc;assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_META,&meta));assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_DESCRIPTION,&desc));assert(meta.y==238&&desc.y==273&&desc.height==112);
  struct mp_ui_rect group;assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_LAYOUT_INFO,&group));assert(group.y==group_reference.y&&group.height==group_reference.height);
 }

 static uint32_t pixels[960*720];cases[2].title="Été\ngyjpq";v.index[0]=2;v.font_debug=1;v.debug_target=MP_HOME_FONT_TITLE;
 struct mp_ui_rect title_box;assert(mp_home_debug_bounds(&v,l,960,720,MP_HOME_FONT_TITLE,&title_box));
 struct mp_font_surface surface={pixels,960,720,1,960};mp_home_view_draw(&v,&mp_theme_default,l,&surface,NULL,NULL);
 int top,bottom,first=720;mp_font_ink_bounds_px("Été",36,&top,&bottom);
 for(int y=0;y<300;y++)for(int x=92;x<767;x++)if(pixels[y*960+x]==MP_FONT_DEBUG_RED&&y<first)first=y;
 assert(top<0&&first==title_box.y+top);
 mp_home_view_dispose(&v);puts("Standard text boxes: 71 font sizes, capitals/descenders/accents, fixed one/two-line blocks and identical year/description/carousel positions across five games passed.");
}
