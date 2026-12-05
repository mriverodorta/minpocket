/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t colors[]={0x229944,0x883399,0x3366aa};
static unsigned count(void *c,const char *s){(void)c;(void)s;return 3;}
static unsigned selection(void *c,const char *s){(void)c;(void)s;return 1;}
static int resolve(void *c,const char *b,const char *s,unsigned i,mp_ui_scene_value *v){(void)c;(void)b;(void)s;v->image=(mp_ui_scene_image){&colors[i%3],NULL,1,1,MP_UI_SCENE_RGB,1,1};return 1;}
int main(int argc,char **argv){assert(argc==2);mp_ui_scene_model m={.resolve=resolve,.count=count,.selection=selection};
 for(unsigned rotated=0;rotated<2;rotated++){
  uint32_t *p=calloc(320*240,4),*reference=calloc(320*240,4);assert(p&&reference);mp_ui_canvas c={p+(rotated?319*240:0),320,240,rotated?-240:1,rotated?1:320};mp_ui_scene *s=mp_ui_scene_create();assert(s&&!mp_ui_scene_load(s,argv[1]));assert(!mp_ui_scene_draw(s,&m,&c));assert(!mp_ui_scene_draw(s,&m,&c));memcpy(reference,p,320*240*4);
  for(unsigned attempt=0;attempt<20;attempt++){
   assert(!mp_ui_scene_screen(s,attempt%2?"games":"menu"));assert(!mp_ui_scene_draw(s,&m,&c));assert(!mp_ui_scene_screen(s,"home"));memset(p,0,320*240*4);assert(!mp_ui_scene_draw(s,&m,&c));assert(!memcmp(reference,p,320*240*4));
  }
  mp_ui_scene_destroy(s);free(reference);free(p);
 }
 puts("Scene return: first Home frame matches full reference after horizontal/vertical menus in both orientations");}
