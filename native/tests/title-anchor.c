// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960*720],portrait[960*720];
static void inspect(struct mp_home_state *home,unsigned size,unsigned width,int expected)
{
 const struct mp_home_layout *l=&mp_home_layout_default;home->font_height[MP_HOME_FONT_TITLE]=size;
 struct mp_ui_rect box,meta,description,info;assert(mp_home_debug_bounds(home,l,width,720,MP_HOME_FONT_TITLE,&box));
 char title[256];mp_home_caption_text(home->rows[0].cards[home->index[0]].title,title,sizeof title);
 struct mp_home_text_layout text;mp_home_text_wrap(title,mp_home_title_wrap_width(l,width),size,2,MP_HOME_TEXT_ELLIPSIS,&text);
 unsigned offset=mp_home_text_last_line_offset(&text,size);assert(box.y+(int)offset==expected);
 assert(mp_home_debug_bounds(home,l,width,720,MP_HOME_FONT_META,&meta));assert(meta.y==box.y+(int)box.height+20);
 assert(mp_home_debug_bounds(home,l,width,720,MP_HOME_FONT_DESCRIPTION,&description));assert(description.y==meta.y+(int)meta.height+20);
 assert(mp_home_debug_bounds(home,l,width,720,MP_HOME_LAYOUT_INFO,&info));assert(info.y<=expected);
 if(size==36&&width==960){
  if(home->index[0]==1)assert(text.count==1&&box.y==136);
  if(home->index[0]==2)assert(text.count==2&&box.y==84&&offset==52);
 }
 struct mp_font_surface a={pixels,width,720,1,(ptrdiff_t)width},b={portrait+(width-1)*720,width,720,-720,1};
 home->font_debug=1;home->debug_target=MP_HOME_FONT_TITLE;
 mp_home_view_draw(home,&mp_theme_default,l,&a,NULL,NULL);mp_home_view_draw(home,&mp_theme_default,l,&b,NULL,NULL);
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<width;x++)assert(pixels[y*width+x]==portrait[(width-1-x)*720+y]);
 int found=0,at_cap=0;
 for(int y=expected;y<expected+(int)mp_font_line_height_px(size)&&y<720;y++)for(int x=box.x;x<box.x+(int)box.width&&x<(int)width;x++)
  if(pixels[y*width+x]==MP_FONT_DEBUG_RED){found=1;if(y==expected)at_cap=1;}
 assert(found);if(size==36&&width==960)assert(at_cap);
}
int main(void)
{
 struct mp_home_text_layout clipped;
 mp_home_text_wrap("First title line\nSecond title line.\nNever visible third line",675,36,2,MP_HOME_TEXT_ELLIPSIS,&clipped);
 assert(clipped.count==2&&clipped.truncated&&!clipped.sentence_end&&strstr(clipped.lines[1],"..."));
 assert(!strstr(clipped.lines[1],"Never")&&mp_font_width_px(clipped.lines[1],36)<=675);
 mp_home_text_wrap("A very long game title with many words which cannot possibly fit onto two short lines",240,36,2,MP_HOME_TEXT_ELLIPSIS,&clipped);
 assert(clipped.count==2&&clipped.truncated&&strstr(clipped.lines[1],"..."));
 for(unsigned line=0;line<clipped.count;line++)assert(mp_font_width_px(clipped.lines[line],36)<=240);
 struct mp_home_state home;mp_home_view_init(&home);const struct mp_home_layout *l=&mp_home_layout_default;assert(l->title_anchor_last_line&&home.margin_top[MP_HOME_FONT_TITLE]==50);
 unsigned sizes[]={14,36,42,84};
 for(unsigned game=0;game<5;game++){
  if(game)mp_home_view_key(&home,l,MP_HOME_RIGHT,game*1000);
  mp_home_view_tick(&home,l,960,720,game*1000+500,1);
  for(unsigned size=0;size<4;size++){inspect(&home,sizes[size],960,136);inspect(&home,sizes[size],720,136);}
 }
 home.debug_target=MP_HOME_FONT_TITLE;mp_home_margin_top_adjust(&home,1);inspect(&home,36,960,137);mp_home_margin_top_adjust(&home,-1);
 struct mp_ui_rect a,b;mp_home_debug_bounds(&home,l,960,720,MP_HOME_FONT_META,&a);mp_home_margin_adjust(&home,1);mp_home_debug_bounds(&home,l,960,720,MP_HOME_FONT_META,&b);assert(b.y==a.y+1);
 mp_home_view_dispose(&home);puts("Last-line title anchor: five games, four font sizes, two widths, exact red pixels, 52px line spacing, 20px downstream gaps, modifiers and portrait strides passed.");
}
