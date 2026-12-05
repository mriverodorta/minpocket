/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-style.h"
#include "minpocket-font.h"
#include "minpocket-scene.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned mapped_faces(void){FILE *f=fopen("/proc/self/maps","r");assert(f);char line[2048];unsigned n=0;while(fgets(line,sizeof line,f))n+=strstr(line,"/resources/font-")!=NULL;fclose(f);return n;}
int main(int argc,char **argv){
 assert(argc==2);assert(!mp_style_configure(0,0));
 int found=0;for(unsigned i=0;i<mp_style_font_count();i++)found|=mp_style_font_at(i)==34;
 assert(found&&mp_style_font_at(1000)==UINT32_MAX&&mp_style_icon_at(1000)==UINT32_MAX);
 assert(!strcmp(mp_style_font_name(34),"Fixture Inter"));
 assert(!mp_style_configure(34,33));mp_style_selection s=mp_style_get();assert(s.font==34&&s.icons==33);
 assert(mp_font_width_px("Bundled font",24)>0);
 const uint8_t *mask=mp_style_icon(MP_ICON_HOME,32);assert(mask);unsigned sum=0;for(unsigned i=0;i<1024;i++)sum+=mask[i];assert(sum);
 const uint8_t *critical=mp_style_icon(MP_ICON_BATTERY_EMPTY,48);assert(critical);
 assert(mp_style_configure(32,33)<0);assert(mp_style_get().font==34&&mp_style_get().icons==33);
 unsigned mapped=mapped_faces();assert(mp_style_configure(35,5)<0);assert(mapped_faces()==mapped);
 assert(mp_style_configure(34,100)<0);assert(mp_style_get().font==34);
 /* Malformed catalog excludes slot 15. A failed load preserves both values. */
 for(unsigned i=0;i<mp_style_font_count();i++)assert(mp_style_font_at(i)!=36);
 uint32_t *pixels=calloc(960*720,4);assert(pixels);mp_ui_canvas canvas={pixels,960,720,1,960};
 mp_ui_scene *scene=mp_ui_scene_create();char path[1024];snprintf(path,sizeof path,"%s/14/layout.mpl",argv[1]);assert(scene&&!mp_ui_scene_load(scene,path));
 mp_ui_scene_model model={0};assert(!mp_ui_scene_draw(scene,&model,&canvas));assert(pixels[24*960+24]==0xff0000);assert(pixels[24*960+84]==0xff501e);
 mp_ui_scene_destroy(scene);free(pixels);
 assert(!mp_style_configure(0,0));assert(mask[0]<=255&&critical[0]<=255); /* borrowed masks remain mapped */
 assert(!mp_style_configure(34,33));assert(mp_font_width_px("Reload",24)>0);
 puts("Theme resources: catalogs, stable independent IDs, font reload, icon-font/SVG/PNG masks, safety fallback and scene tint passed.");return 0;
}
