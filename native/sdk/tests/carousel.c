/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include "minpocket-appearance.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned selected,total=5;
static int rgba;static uint32_t pattern[4]={0xff0000ff,0x00ff0080,0x0000ff00,0xffffffff};
static uint32_t colors[]={0x990000,0x009900,0x000099,0x999900,0x990099};
static unsigned count(void *c,const char *s){(void)c;(void)s;return total;}
static unsigned selection(void *c,const char *s){(void)c;(void)s;return selected;}
static int resolve(void *c,const char *b,const char *s,unsigned i,mp_ui_scene_value *v){
 (void)c;(void)b;(void)s;v->image=(mp_ui_scene_image){&colors[i%5],NULL,1,1,MP_UI_SCENE_RGB,1,1};if(rgba)v->image=(mp_ui_scene_image){pattern,NULL,2,2,MP_UI_SCENE_RGBA,1,2};v->action="choose";return 1;
}
static void key(mp_ui_scene *s,const mp_ui_scene_model *model,enum mp_ui_scene_key k){
 mp_ui_scene_event e=mp_ui_scene_input(s,model,k);assert(e.handled);if(e.selection_changed)selected=e.index;
}
int main(int argc,char **argv){
 assert(argc==2||argc==3);mp_ui_scene *s=mp_ui_scene_create();assert(s&&!mp_ui_scene_load(s,argv[1]));
 if(argc==3){const char *names[]={"zero-spacing","zero-width","oversize","duration","too-many"};for(unsigned i=0;i<5;i++){char file[1024];snprintf(file,sizeof file,"%s/%s.mpl",argv[2],names[i]);assert(mp_ui_scene_validate(file));assert(mp_ui_scene_load(s,file));}}
 mp_ui_scene_model model={.resolve=resolve,.count=count,.selection=selection};
 unsigned pixels=320*120;uint32_t *a=calloc(pixels+2,4),*start=calloc(pixels,4),*mid=calloc(pixels,4),*end=calloc(pixels,4),*rot=calloc(pixels+2,4);assert(a&&start&&mid&&end&&rot);
 a[0]=a[pixels+1]=rot[0]=rot[pixels+1]=0xabcdef;mp_ui_canvas canvas={a+1,320,120,1,320};
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});mp_ui_scene_tick(s,1000,1);assert(!mp_ui_scene_draw(s,&model,&canvas));memcpy(start,a+1,pixels*4);
 key(s,&model,MP_UI_SCENE_RIGHT);assert(selected==1);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(!memcmp(start,a+1,pixels*4));assert(mp_ui_scene_wait(s,1000)!=UINT_MAX);
 assert(mp_ui_scene_tick(s,1040,1));assert(!mp_ui_scene_draw(s,&model,&canvas));memcpy(mid,a+1,pixels*4);assert(memcmp(start,mid,pixels*4));
 /* Retargeting changes the anchor, not the visible artwork positions. */
 key(s,&model,MP_UI_SCENE_RIGHT);assert(selected==2);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(!memcmp(mid,a+1,pixels*4));
 key(s,&model,MP_UI_SCENE_LEFT);assert(selected==1);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(!memcmp(mid,a+1,pixels*4));
 assert(mp_ui_scene_tick(s,1400,1));assert(!mp_ui_scene_draw(s,&model,&canvas));memcpy(end,a+1,pixels*4);assert(memcmp(mid,end,pixels*4)&&memcmp(start,end,pixels*4));assert(a[1+60*320+160]==colors[1]);assert(mp_ui_scene_wait(s,1400)==UINT_MAX);
 selected=0;mp_ui_scene_tick(s,1800,0);assert(!mp_ui_scene_draw(s,&model,&canvas));mp_ui_scene_tick(s,1900,1);memcpy(start,a+1,pixels*4);
 key(s,&model,MP_UI_SCENE_LEFT);assert(selected==4);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(!memcmp(start,a+1,pixels*4));mp_ui_scene_tick(s,2200,1);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(a[1+60*320+160]==colors[4]);
 for(unsigned i=0;i<50;i++){uint64_t now=2300+i*80;mp_ui_scene_tick(s,now,1);key(s,&model,i%3?MP_UI_SCENE_RIGHT:MP_UI_SCENE_LEFT);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(selected<5);}
 mp_ui_scene_tick(s,7000,1);assert(!mp_ui_scene_draw(s,&model,&canvas));mp_ui_canvas portrait={rot+1+319*120,320,120,-120,1};for(rgba=0;rgba<2;rgba++){assert(!mp_ui_scene_draw(s,&model,&canvas));assert(!mp_ui_scene_draw(s,&model,&portrait));for(unsigned y=0;y<120;y++)for(unsigned x=0;x<320;x++)assert(a[1+y*320+x]==rot[1+(319-x)*120+y]);}rgba=0;
 mp_ui_appearance_configure((mp_ui_appearance_policy){0,0,1});mp_ui_scene_tick(s,7100,1);key(s,&model,MP_UI_SCENE_RIGHT);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(a[1+60*320+160]==colors[selected]&&mp_ui_scene_wait(s,7100)==UINT_MAX);
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,1,1});mp_ui_scene_tick(s,7200,1);key(s,&model,MP_UI_SCENE_RIGHT);assert(!mp_ui_scene_draw(s,&model,&canvas));assert(a[1+60*320+160]==colors[selected]&&mp_ui_scene_wait(s,7200)==UINT_MAX);
 total=1;selected=0;assert(!mp_ui_scene_draw(s,&model,&canvas));key(s,&model,MP_UI_SCENE_RIGHT);assert(selected==0);total=0;assert(!mp_ui_scene_draw(s,&model,&canvas));
 assert(a[0]==0xabcdef&&a[pixels+1]==0xabcdef&&rot[0]==0xabcdef&&rot[pixels+1]==0xabcdef);mp_ui_scene_destroy(s);free(a);free(start);free(mid);free(end);free(rot);
 puts("Carousel: intermediate pixels, continuous retarget/reversal, wraparound, repeated input, scheduling, disabled/reduced motion, empty/single item and portrait parity passed");
}
