/* SPDX-License-Identifier: GPL-2.0-only */
#include "../home-view.c"
#include <assert.h>
#include <stdio.h>
const struct mp_game_assets *mp_runtime_assets(size_t *count){*count=0;return NULL;}
int main(int argc,char **argv){
 assert(argc==2);struct mp_home_card cards[5];
 for(unsigned i=0;i<5;i++)cards[i]=(struct mp_home_card){"example","Example","","",NULL,MP_HOME_OPEN_GAME,0};
 struct mp_home_row row={"systems","Systems",cards,5};struct mp_home_state v={.sdk_layout=1,.rows=&row,.count=1};
 v.theme_scene=mp_ui_scene_create();assert(v.theme_scene&&!mp_ui_scene_load(v.theme_scene,argv[1]));
 uint32_t *pixels=calloc(320*120,4);assert(pixels);mp_ui_canvas canvas={pixels,320,120,1,320};mp_ui_scene_model model=home_theme_model(&v);
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});mp_ui_scene_tick(v.theme_scene,1000,1);assert(!mp_ui_scene_draw(v.theme_scene,&model,&canvas));
 assert(mp_home_view_key(&v,&mp_home_layout_default,MP_HOME_RIGHT,5000)==MP_HOME_NONE);
 assert(v.index[0]==1&&v.theme_now==5000);assert(mp_ui_scene_wait(v.theme_scene,5000)!=UINT_MAX);
 assert(mp_ui_scene_tick(v.theme_scene,5040,1));assert(mp_ui_scene_wait(v.theme_scene,5040)!=UINT_MAX);
 assert(mp_ui_scene_tick(v.theme_scene,5300,1));assert(mp_ui_scene_wait(v.theme_scene,5300)==UINT_MAX);
 mp_ui_scene_destroy(v.theme_scene);free(pixels);puts("Home carousel: input after a four-second idle starts motion at event time and schedules intermediate frames");
}
