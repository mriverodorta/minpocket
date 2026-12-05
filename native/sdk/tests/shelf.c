/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include "minpocket-appearance.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned selected,total=170;static uint32_t colors[]={0x990000,0x009900,0x000099,0x999900,0x990099};
static unsigned count(void *c,const char *s){(void)c;(void)s;return total;}
static unsigned selection(void *c,const char *s){(void)c;(void)s;return selected;}
static int resolve(void *c,const char *b,const char *s,unsigned i,mp_ui_scene_value *v){(void)c;(void)b;(void)s;v->image=(mp_ui_scene_image){&colors[i%5],NULL,1,1,MP_UI_SCENE_RGB,1,1};v->action="choose";return 1;}
static void key(mp_ui_scene *s,const mp_ui_scene_model *m,enum mp_ui_scene_key k){mp_ui_scene_event e=mp_ui_scene_input(s,m,k);assert(e.handled);if(e.selection_changed)selected=e.index;}
int main(int argc,char **argv){assert(argc==2);mp_ui_scene *s=mp_ui_scene_create();assert(s&&!mp_ui_scene_load(s,argv[1]));mp_ui_scene_model m={.resolve=resolve,.count=count,.selection=selection};
 unsigned pixels=320*160;uint32_t *a=calloc(pixels+2,4),*before=calloc(pixels,4),*middle=calloc(pixels,4),*rot=calloc(pixels+2,4);assert(a&&before&&middle&&rot);a[0]=a[pixels+1]=rot[0]=rot[pixels+1]=0xabcdef;mp_ui_canvas c={a+1,320,160,1,320};
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});mp_ui_scene_tick(s,1000,1);assert(!mp_ui_scene_draw(s,&m,&c));memcpy(before,a+1,pixels*4);key(s,&m,MP_UI_SCENE_RIGHT);assert(selected==1);assert(!mp_ui_scene_draw(s,&m,&c));assert(!memcmp(before,a+1,pixels*4));assert(mp_ui_scene_wait(s,1000)!=UINT_MAX);
 assert(mp_ui_scene_tick(s,1040,1));assert(!mp_ui_scene_draw(s,&m,&c));memcpy(middle,a+1,pixels*4);assert(memcmp(before,middle,pixels*4));key(s,&m,MP_UI_SCENE_LEFT);assert(selected==0);assert(!mp_ui_scene_draw(s,&m,&c));assert(!memcmp(middle,a+1,pixels*4));
 uint64_t now=1400;mp_ui_scene_tick(s,now,1);assert(!mp_ui_scene_draw(s,&m,&c));unsigned intermediate=0;
 for(unsigned direction=0;direction<2;direction++)for(unsigned i=0;i<169;i++){now+=80;mp_ui_scene_tick(s,now,1);key(s,&m,direction?MP_UI_SCENE_LEFT:MP_UI_SCENE_RIGHT);assert(!mp_ui_scene_draw(s,&m,&c));memcpy(before,a+1,pixels*4);mp_ui_scene_tick(s,now+33,1);assert(!mp_ui_scene_draw(s,&m,&c));intermediate+=memcmp(before,a+1,pixels*4)!=0;assert(selected<total);}
 assert(selected==0&&intermediate>300);now+=500;mp_ui_scene_tick(s,now,1);assert(!mp_ui_scene_draw(s,&m,&c));assert(mp_ui_scene_wait(s,now)==UINT_MAX);
 mp_ui_canvas portrait={rot+1+319*160,320,160,-160,1};assert(!mp_ui_scene_draw(s,&m,&portrait));for(unsigned y=0;y<160;y++)for(unsigned x=0;x<320;x++)assert(a[1+y*320+x]==rot[1+(319-x)*160+y]);
 mp_ui_appearance_configure((mp_ui_appearance_policy){0,0,1});mp_ui_scene_tick(s,now+100,1);key(s,&m,MP_UI_SCENE_RIGHT);assert(!mp_ui_scene_draw(s,&m,&c));assert(mp_ui_scene_wait(s,now+100)==UINT_MAX);total=0;selected=0;assert(!mp_ui_scene_draw(s,&m,&c));assert(a[0]==0xabcdef&&a[pixels+1]==0xabcdef&&rot[0]==0xabcdef&&rot[pixels+1]==0xabcdef);
 mp_ui_scene_destroy(s);free(a);free(before);free(middle);free(rot);puts("Shelf:170-item full bidirectional traversal, intermediate pixels, reversal, held-repeat timing, disabled motion, settled idle and portrait parity passed");}
