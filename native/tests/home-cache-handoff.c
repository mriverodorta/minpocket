/* SPDX-License-Identifier: GPL-2.0-only */
#include "../home-view.h"
#include "../sdk/include/minpocket-scene.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
const struct mp_game_assets *mp_runtime_assets(size_t *count){*count=0;return NULL;}
int main(void){
 struct mp_home_state *v=calloc(1,sizeof *v);assert(v);mp_home_view_init(v);
 size_t count=960*720;uint32_t *cached=malloc(count*4),*pixels=calloc(count,4);assert(cached&&pixels);
 for(size_t i=0;i<count;i++)cached[i]=0x123456;
 v->startup_frame=cached;v->startup_hold=1;v->sdk_layout=1;
 struct mp_font_surface surface={pixels,960,720,720,1};
 mp_home_view_style_changed(v);assert(v->startup_frame==cached);
 struct mp_home_card card={"example","Example","","",NULL,MP_HOME_OPEN_GAME,0};struct mp_home_row row={"games","Games",&card,1};
 assert(!mp_home_view_set_rows(v,&row,1));assert(v->startup_frame==cached);
 assert(mp_home_view_key(v,&mp_home_layout_default,MP_HOME_RIGHT,1000)==MP_HOME_NONE);assert(v->startup_hold&&v->startup_frame==cached);
 mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 for(size_t i=0;i<count;i++)assert(pixels[i]==cached[i]);
 v->startup_live=1;mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);assert(v->startup_hold);
 v->startup_native=1;
 for(unsigned x=0;x<960;x++)for(unsigned y=0;y<720;y++)cached[x*720+y]=(x<<12)|y;
 mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 for(unsigned x=0;x<960;x++)for(unsigned y=0;y<720;y++)assert(pixels[x*720+y]==cached[(959-x)*720+y]);
 struct mp_font_surface rotated={pixels+959*720,960,720,-720,1};
 mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&rotated,NULL,NULL);
 for(size_t i=0;i<count;i++)assert(pixels[i]==cached[i]);
 v->catalog_ready=1;mp_home_view_draw(v,&mp_theme_default,&mp_home_layout_default,&surface,NULL,NULL);
 assert(!v->startup_hold&&!v->startup_frame);assert(pixels[0]!=cached[0]);
 mp_ui_scene_destroy(v->theme_scene);mp_home_view_dispose(v);free(v);free(cached);free(pixels);
 puts("Home cache handoff: style, catalog, input gating, live readiness, native/portable orientation and successful SDK replacement passed");
}
