// SPDX-License-Identifier: GPL-2.0-only
/* A card may be ready while its separately prefetched background is missing. */
#include "home-view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint32_t image[]={0x6b3d5d,0x34665b,0x43315d,0x4d6e7a};
static const struct mp_game_art art[]={
 {2,2,(const uint8_t *)image,NULL},{2,2,(const uint8_t *)image,NULL}
};
static int missing=1;
const struct mp_game_art *mp_game_background(const struct mp_game_art *a)
{return missing&&a==&art[1]?NULL:a;}
const char *mp_game_art_identity(const struct mp_game_art *a)
{return a?"1111111111111111111111111111111111111111111111111111111111111111":NULL;}
const struct mp_game_assets *mp_game_asset_catalog(size_t *count)
{*count=0;return NULL;}

static uint32_t reused[960*720],fresh[960*720];
static void compare(struct mp_home_state *v,unsigned portrait)
{
 struct mp_font_surface a={portrait?reused+959*720:reused,960,720,portrait?-720:1,portrait?1:960};
 struct mp_font_surface b={portrait?fresh+959*720:fresh,960,720,a.x_stride,a.y_stride};
 for(unsigned i=0;i<960*720;i++)fresh[i]=0x123456;
 mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&a,NULL,NULL);
 mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&b,NULL,NULL);
 /* Every current pixel must be independent of previous framebuffer contents. */
 assert(!memcmp(reused,fresh,sizeof reused));
}
int main(void)
{
 const struct mp_home_card cards[]={
  {"previous","PREVIOUS GAME TITLE","2001 / System A",
   "Previous description contains several lines of text. These letters must disappear when the selected game changes.",
   &art[0],MP_HOME_OPEN_GAME,0},
  {"next","NEXT GAME","2002 / System B","New description.",&art[1],MP_HOME_OPEN_GAME,0}
 };
 const struct mp_home_row row={"games","Games",cards,2};
 const struct mp_home_layout *l=&mp_home_layout_default;
 for(unsigned portrait=0;portrait<2;portrait++){
  struct mp_home_state v;mp_home_view_init(&v);
  assert(!mp_home_view_set_rows(&v,&row,1));
  mp_home_view_tick(&v,l,960,720,0,0);compare(&v,portrait);
  missing=1;
  for(unsigned step=0;step<24;step++){
   unsigned now=80+step*37;
   mp_home_view_key(&v,l,step%2?MP_HOME_LEFT:MP_HOME_RIGHT,now);
   mp_home_view_tick(&v,l,960,720,now+16,1);compare(&v,portrait);
  }
  mp_home_view_key(&v,l,MP_HOME_RIGHT,1100);
  mp_home_view_tick(&v,l,960,720,1116,1);compare(&v,portrait);
  missing=0;compare(&v,portrait); /* Background arrival also replaces all old pixels. */
  mp_home_view_dispose(&v);
 }
 puts("Home backgrounds: 48 rapid retargets, missing/ready artwork, reused/fresh frames and both framebuffer orientations passed.");
 return 0;
}
