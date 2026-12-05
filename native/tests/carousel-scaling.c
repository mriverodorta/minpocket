// SPDX-License-Identifier: GPL-2.0-only
#include "home-view.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960*720],reference[960*720];
static void maps(const struct mp_home_state *v)
{
 for(unsigned i=0;i<MP_HOME_SCALE_MAPS;i++){
  const struct mp_home_scale_map *m=&v->scale_maps[i];if(!m->width)continue;
  assert(m->width<=MP_HOME_SCALE_EDGE&&m->height<=MP_HOME_SCALE_EDGE);
  for(unsigned x=0;x<m->width;x++)assert(m->x[x]==(uint64_t)x*m->source_width/m->width);
  for(unsigned y=0;y<m->height;y++)assert(m->row[y]==((uint64_t)y*m->source_height/m->height)*m->source_width);
 }
}
int main(void)
{
 struct mp_home_state v;mp_home_view_init(&v);struct mp_home_layout l=mp_home_layout_default;
 struct mp_font_surface dst={pixels+959*720,960,720,-720,1};
 mp_home_view_draw(&v,&mp_theme_default,&l,&dst,NULL,NULL);assert(v.scale_builds>0&&v.scale_hits>0);maps(&v);
 unsigned builds=v.scale_builds,hits=v.scale_hits;memcpy(reference,pixels,sizeof pixels);
 mp_home_view_draw(&v,&mp_theme_default,&l,&dst,NULL,NULL);assert(v.scale_builds==builds&&v.scale_hits>hits&&!memcmp(pixels,reference,sizeof pixels));
 for(unsigned game=0;game<4;game++){
  mp_home_view_key(&v,&l,MP_HOME_RIGHT,1000+game*1000);mp_home_view_tick(&v,&l,960,720,1500+game*1000,1);
  mp_home_view_draw(&v,&mp_theme_default,&l,&dst,NULL,NULL);maps(&v);
 }
 assert(v.scale_builds>builds);builds=v.scale_builds;
 mp_home_view_tick(&v,&l,300,480,6000,0);struct mp_font_surface small={pixels,300,480,1,300};
 mp_home_view_draw(&v,&mp_theme_default,&l,&small,NULL,NULL);maps(&v);assert(v.scale_builds>builds);
 mp_home_view_dispose(&v);mp_home_view_init(&v);l.card_width=600;l.card_height=500;
 mp_home_view_draw(&v,&mp_theme_default,&l,&dst,NULL,NULL);assert(!v.scale_builds);
 mp_home_view_dispose(&v);
 puts("Carousel maps: exact sampling, reuse across frames, key changes, six-slot bounds and oversized fallback passed.");
}
