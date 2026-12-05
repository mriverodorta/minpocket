/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include "minpocket-style.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t artwork[16*16];static unsigned selected;
static unsigned count(void *p,const char *source){(void)p;return !strcmp(source,"shell.navigation")?8:9;}
static unsigned selection(void *p,const char *source){(void)p;(void)source;return selected;}
static int resolve(void *p,const char *binding,const char *source,unsigned index,mp_ui_scene_value *v){(void)p;(void)source;(void)index;
 v->text="A synthetic game title with a long name";v->action="game.open";
 if(strstr(binding,"description"))v->text="Theme files describe nested layout components. The shared SDK places them through Clay. Text stays inside its assigned area when game selection changes.";
 if(strstr(binding,"metadata"))v->text="2002 / Example system / Adventure";
 if(strstr(binding,"image")||strstr(binding,"background"))v->image=(mp_ui_scene_image){artwork,NULL,16,16,MP_UI_SCENE_RGB,1,16};return 1;
}
int main(int argc,char **argv){assert(argc==2);for(unsigned i=0;i<256;i++)artwork[i]=(i%16)*0x0f0000+(i/16)*0x00000f;uint32_t *a=calloc(960*720+2,4),*b=calloc(960*720+2,4);assert(a&&b);mp_ui_scene_model model={.resolve=resolve,.count=count,.selection=selection};unsigned frames=0;
 for(unsigned t=0;t<4;t++)for(unsigned font=0;font<6;font++)for(unsigned icons=0;icons<5;icons++){
  assert(!mp_theme_configure(t));assert(!mp_style_configure(font,icons));
  for(unsigned screen=0;screen<2;screen++){
   mp_ui_scene *scene=mp_ui_scene_create();assert(scene);mp_ui_scene_screen(scene,screen?"apps":"home");char path[512];snprintf(path,sizeof path,"%s/%u.mpl",argv[1],t);assert(!mp_ui_scene_load(scene,path));mp_ui_canvas c={a+1,960,720,1,960},d={b+1+959*720,960,720,-720,1};a[0]=b[0]=a[960*720+1]=b[960*720+1]=0xabcdef;
   selected=font%3;assert(!mp_ui_scene_draw(scene,&model,&c));assert(!mp_ui_scene_draw(scene,&model,&d));for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(a[1+y*960+x]==b[1+(959-x)*720+y]);assert(a[0]==0xabcdef&&b[0]==0xabcdef&&a[960*720+1]==0xabcdef&&b[960*720+1]==0xabcdef);
   for(unsigned n=0;n<12;n++){mp_ui_scene_event e=mp_ui_scene_input(scene,&model,n%2?MP_UI_SCENE_RIGHT:MP_UI_SCENE_DOWN);if(e.selection_changed)selected=e.index;}mp_ui_scene_destroy(scene);frames+=2;
  }
 }
 free(a);free(b);printf("Scene system matrix: 120 theme/font/icon combinations, %u normal/rotated frames, long text and input passed\n",frames);return 0;}
