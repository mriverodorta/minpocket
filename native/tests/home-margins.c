// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960*720],rotated[960*720];
static int red_top(struct mp_home_state *v,enum mp_home_item_role role)
{
 v->debug_target=role;v->font_debug=1;
 struct mp_font_surface dst={pixels,960,720,1,960};mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&dst,NULL,NULL);
 for(unsigned y=0;y<720;y++)for(unsigned x=75;x<820;x++)if(pixels[y*960+x]==MP_FONT_DEBUG_RED)return (int)y;
 return -1;
}
static int card_top(struct mp_home_state *v)
{
 v->debug_target=MP_HOME_FONT_TITLE;v->font_debug=0;
 struct mp_font_surface dst={pixels,960,720,1,960};mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&dst,NULL,NULL);
 for(unsigned y=200;y<720;y++)if(pixels[y*960+100]==mp_theme_default.status.box.frame.highlight)return (int)y;
 return -1;
}
static void width_check(struct mp_home_text_layout *text,unsigned width,unsigned height)
{for(unsigned i=0;i<text->count;i++)assert(mp_font_width_px(text->lines[i],height)<=width);}
static void save(struct mp_home_state *v,const char *folder,const char *name)
{
 struct mp_font_surface dst={pixels,960,720,1,960};v->font_debug=1;
 mp_home_view_tick(v,&mp_home_layout_default,960,720,1000,0);mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&dst,NULL,NULL);
 char path[512];snprintf(path,sizeof path,"%s/%s.rgba",folder,name);FILE *f=fopen(path,"wb");assert(f);
 for(unsigned i=0;i<960*720;i++){uint32_t c=pixels[i];unsigned char rgba[]={c>>16,c>>8,c,255};assert(fwrite(rgba,1,4,f)==4);}assert(!fclose(f));
}
int main(int argc,char **argv)
{
 struct mp_home_text_layout text;
 mp_home_text_wrap("One\nTwo\nThree\nComplete sentence. Tiny next sentence which cannot finish in the available line.",400,14,4,1,&text);
 assert(text.count==4&&text.truncated&&text.sentence_end&&!strcmp(text.lines[3],"Complete sentence."));width_check(&text,400,14);
 mp_home_text_wrap("One\nTwo\nThree\nAn unfinished thought with many more words that cannot finish here",240,14,4,1,&text);
 assert(text.count==4&&text.truncated&&!text.sentence_end&&strstr(text.lines[3],"..."));width_check(&text,240,14);
 mp_home_text_wrap("One\nTwo\nThree\nDr. Example keeps explaining the rest of this long topic",360,14,4,1,&text);
 assert(text.truncated&&!text.sentence_end&&strstr(text.lines[3],"..."));width_check(&text,360,14);
 mp_home_text_wrap("One\nTwo\nThree\n\"Finished.\" Another thought runs well beyond this final line",330,14,4,1,&text);
 assert(text.sentence_end&&!strcmp(text.lines[3],"\"Finished.\""));
 mp_home_text_wrap("One\nTwo\nThree\nDone.",330,14,4,1,&text);assert(!text.truncated&&!strcmp(text.lines[3],"Done."));
 mp_home_text_wrap("Été - a very long sentence without an ending that must truncate cleanly",180,19,2,1,&text);width_check(&text,180,19);
 mp_home_text_wrap("Test",0,19,4,1,&text);assert(!text.count);
 struct mp_home_state home;mp_home_view_init(&home);mp_home_view_tick(&home,&mp_home_layout_default,960,720,0,0);
 int title=red_top(&home,MP_HOME_FONT_TITLE),metadata=red_top(&home,MP_HOME_FONT_META),description=red_top(&home,MP_HOME_FONT_DESCRIPTION),card=card_top(&home);
 assert(title==136&&metadata>title&&description>metadata&&card>description);
 home.debug_target=MP_HOME_FONT_TITLE;assert(mp_home_margin_adjust(&home,1));
 assert(red_top(&home,MP_HOME_FONT_TITLE)==title&&red_top(&home,MP_HOME_FONT_META)==metadata+1&&red_top(&home,MP_HOME_FONT_DESCRIPTION)==description+1&&card_top(&home)==card+1);
 home.debug_target=MP_HOME_FONT_TITLE;mp_home_margin_adjust(&home,-1);home.debug_target=MP_HOME_FONT_META;mp_home_margin_adjust(&home,1);
 assert(red_top(&home,MP_HOME_FONT_META)==metadata&&red_top(&home,MP_HOME_FONT_DESCRIPTION)==description+1&&card_top(&home)==card+1);
 home.debug_target=MP_HOME_FONT_META;mp_home_margin_adjust(&home,-1);home.debug_target=MP_HOME_FONT_DESCRIPTION;mp_home_margin_adjust(&home,1);
 assert(red_top(&home,MP_HOME_FONT_DESCRIPTION)==description&&card_top(&home)==card+1);
 home.debug_target=MP_HOME_FONT_DESCRIPTION;mp_home_margin_adjust(&home,-1);
 int heading=red_top(&home,MP_HOME_FONT_SHELF);home.debug_target=MP_HOME_LAYOUT_GAMES;mp_home_margin_adjust(&home,1);
 assert(red_top(&home,MP_HOME_FONT_SHELF)==heading+1&&card_top(&home)==card);
 home.debug_target=MP_HOME_LAYOUT_GAMES;mp_home_margin_adjust(&home,-1);
 home.debug_target=MP_HOME_FONT_BATTERY;mp_home_margin_adjust(&home,1);assert(red_top(&home,MP_HOME_FONT_TITLE)==title+1);
 home.debug_target=MP_HOME_FONT_BATTERY;mp_home_margin_adjust(&home,-1);
 for(unsigned role=0;role<MP_HOME_ITEM_COUNT;role++){
  unsigned before=home.margin_bottom[role];home.debug_target=(enum mp_home_item_role)role;
  mp_home_margin_adjust(&home,-10000);assert(!home.margin_bottom[role]&&!mp_home_margin_adjust(&home,-1));
  mp_home_margin_adjust(&home,10000);assert(home.margin_bottom[role]==256&&!mp_home_margin_adjust(&home,1));
  mp_home_margin_adjust(&home,(int)before-256);assert(home.margin_bottom[role]==before);
 }
 struct mp_font_surface a={pixels,960,720,1,960},b={rotated+959*720,960,720,-720,1};
 home.debug_target=MP_HOME_FONT_DESCRIPTION;home.font_debug=1;mp_home_margin_adjust(&home,37);
 mp_home_view_tick(&home,&mp_home_layout_default,960,720,1000,0);
 mp_home_view_draw(&home,&mp_theme_default,&mp_home_layout_default,&a,NULL,NULL);mp_home_view_draw(&home,&mp_theme_default,&mp_home_layout_default,&b,NULL,NULL);
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(pixels[y*960+x]==rotated[(959-x)*720+y]);
 mp_home_view_dispose(&home);
 if(argc>1){
  mp_home_view_init(&home);home.debug_target=MP_HOME_FONT_TITLE;mp_home_margin_adjust(&home,1);save(&home,argv[1],"margin-T1-plus");
  mp_home_margin_adjust(&home,-1);home.debug_target=MP_HOME_FONT_META;mp_home_margin_adjust(&home,1);save(&home,argv[1],"margin-C1-plus");
  mp_home_margin_adjust(&home,-1);home.debug_target=MP_HOME_FONT_DESCRIPTION;mp_home_margin_adjust(&home,1);save(&home,argv[1],"margin-D1-plus");
  mp_home_view_dispose(&home);
 }
 puts("Margins: one-pixel downstream flow, independent values, clamps, portrait pixels; synopsis ellipsis and fourth-line sentence boundaries passed.");
}
