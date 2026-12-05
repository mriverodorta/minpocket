// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "home-view.h"
#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static uint32_t a[960*720],b[960*720];
static unsigned comparisons;
static void drain(struct mp_home_state *v)
{
 for(unsigned i=0;i<300;i++){
  struct mp_asset_stats stats;mp_asset_cache_stats(v->assets,&stats);assert(stats.bytes<=stats.budget);
  if(!stats.pending)return;
  struct pollfd p={mp_asset_cache_fd(v->assets),POLLIN,0};(void)poll(&p,1,20);char data[64];while(read(p.fd,data,sizeof data)>0){}
 }
 assert(!"Prepared assets did not finish");
}
static void compare(struct mp_home_state *v,const struct mp_home_layout *layout,const struct mp_theme *theme,unsigned width,unsigned height)
{
 for(unsigned portrait=0;portrait<2;portrait++){
  memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
  struct mp_font_surface direct={portrait?a+(width-1)*height:a,width,height,portrait?-(ptrdiff_t)height:1,portrait?1:(ptrdiff_t)width};
  struct mp_font_surface prepared={portrait?b+(width-1)*height:b,width,height,direct.x_stride,direct.y_stride};
  struct mp_asset_cache *cache=v->assets;v->assets=NULL;mp_home_view_draw(v,theme,layout,&direct,NULL,NULL);v->assets=cache;
  mp_home_view_draw(v,theme,layout,&prepared,NULL,NULL);
  for(unsigned i=0;i<sizeof a/sizeof a[0];i++){
   assert(a[i]>>24==b[i]>>24);
   for(unsigned shift=0;shift<24;shift+=8)assert(abs((int)(a[i]>>shift&255)-(int)(b[i]>>shift&255))<=2);
  }
  ++comparisons;
 }
}
int main(int argc,char **argv)
{
 assert(argc==2);struct mp_home_state v;mp_home_view_init(&v);v.font_debug=1;
 const struct mp_home_layout *l=&mp_home_layout_default;assert(mp_home_artwork_width(l,960)==960&&720*l->artwork_height_percent/100==720);
 assert(!mp_home_assets_start(&v,argv[1],NULL,NULL));mp_home_view_tick(&v,l,960,720,0,0);mp_home_view_prepare_cache(&v,&mp_theme_default,l);drain(&v);
 for(unsigned game=0;game<5;game++){
  if(game)mp_home_view_key(&v,l,MP_HOME_RIGHT,game*1000);
  unsigned offsets[]={0,37,109,181,500};
  for(unsigned i=0;i<5;i++){
   mp_home_view_tick(&v,l,960,720,game*1000+offsets[i],1);mp_home_view_prepare_cache(&v,&mp_theme_default,l);drain(&v);compare(&v,l,&mp_theme_default,960,720);
  }
 }
 v.debug_target=MP_HOME_FONT_CARD;v.margin_top[MP_HOME_FONT_CARD]=31;v.margin_bottom[MP_HOME_FONT_CARD]=57;compare(&v,l,&mp_theme_default,960,720);
 struct mp_theme changed=mp_theme_default;changed.status.box.background=0x19332f;mp_home_view_prepare_cache(&v,&changed,l);drain(&v);compare(&v,l,&changed,960,720);
 mp_home_view_key(&v,l,MP_HOME_LEFT,8000);mp_home_view_tick(&v,l,960,720,8100,1);compare(&v,l,&changed,960,720);
 mp_home_view_key(&v,l,MP_HOME_DOWN,9000);mp_home_view_tick(&v,l,960,720,9500,1);compare(&v,l,&changed,960,720);
 mp_home_view_tick(&v,l,720,480,10000,0);mp_home_view_prepare_cache(&v,&changed,l);drain(&v);compare(&v,l,&changed,720,480);
 struct mp_asset_stats stats;mp_asset_cache_stats(v.assets,&stats);assert(stats.hits>0&&stats.disk_hits>0&&stats.evictions>0&&stats.bytes<=stats.budget);
 mp_home_view_dispose(&v);printf("%u prepared/native full-buffer comparisons passed: all games, motion, captions, theme keys, clipping, portrait, LRU and viewport changes.\n",comparisons);
}
