/* SPDX-License-Identifier: GPL-2.0-only */
/* The root launcher loads the ordinary SDK scene interpreter only after its
 * display milestones. This bridge contains no layout or navigation templates. */
#define _POSIX_C_SOURCE 200809L
#include "sdk/include/minpocket-scene.h"
#include "sdk/include/minpocket-appearance.h"
#include "sdk/include/minpocket-controls.h"
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
/* The shared SDK and UI libraries of the /usr system image, by soname: no release pins. */
#ifndef MP_SCENE_SDK_PATH
#define MP_SCENE_SDK_PATH "/usr/lib/libminpocket.so.1"
#endif
#ifndef MP_SCENE_UI_PATH
#define MP_SCENE_UI_PATH "/usr/lib/libminpocket-ui.so.1"
#endif
static void *base,*ui;static uint64_t retry;static unsigned selected=UINT_MAX,font=UINT_MAX,icons=UINT_MAX;
static int (*theme_configure)(unsigned);static int (*style_configure)(unsigned,unsigned);
static void (*appearance_configure)(mp_ui_appearance_policy);static void (*controls_configure)(mp_ui_control_policy);
static void report(const char *message){static char previous[256];if(!message)message="Loaded shared SDK scene runtime";if(!strcmp(previous,message))return;snprintf(previous,sizeof previous,"%s",message);FILE *f=fopen("/run/minpocket-scene-runtime","w");if(f){fprintf(f,"%s\n",message);fclose(f);}}
static void *runtime(void){
 if(!ui){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);uint64_t now=(uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;if(now<retry)return NULL;retry=now+250;
  if(!base)base=dlopen(MP_SCENE_SDK_PATH,RTLD_NOW|RTLD_GLOBAL);
  if(!base){report(dlerror());return NULL;}
  ui=dlopen(MP_SCENE_UI_PATH,RTLD_NOW|RTLD_LOCAL);if(!ui){report(dlerror());return NULL;}report(NULL);
  theme_configure=dlsym(base,"mp_theme_configure");style_configure=dlsym(base,"mp_style_configure");appearance_configure=dlsym(ui,"mp_ui_appearance_configure");controls_configure=dlsym(ui,"mp_ui_controls_configure");
 }
 if(theme_configure&&selected!=mp_theme_get()->id){unsigned next=mp_theme_get()->id;if(!theme_configure(next))selected=next;}
 mp_style_selection style=mp_style_get();if(style_configure&&(font!=style.font||icons!=style.icons)&&!style_configure(style.font,style.icons)){font=style.font;icons=style.icons;}
 if(appearance_configure)appearance_configure(mp_ui_appearance());
 if(controls_configure)controls_configure(mp_ui_controls_policy());
 return ui;
}
#define FN(name) static __typeof__(&name) fn;if(!fn){void *handle=runtime();if(handle)fn=dlsym(handle,#name);}else (void)runtime()
mp_ui_scene *mp_ui_scene_create(void){FN(mp_ui_scene_create);return fn?fn():NULL;}
void mp_ui_scene_destroy(mp_ui_scene *s){FN(mp_ui_scene_destroy);if(fn)fn(s);}
int mp_ui_scene_screen(mp_ui_scene *s,const char *n){FN(mp_ui_scene_screen);return fn?fn(s,n):-1;}
int mp_ui_scene_sync(mp_ui_scene *s,uint64_t now){FN(mp_ui_scene_sync);return fn?fn(s,now):-1;}
int mp_ui_scene_tick(mp_ui_scene *s,uint64_t now,int animate){if(!s)return 0;FN(mp_ui_scene_tick);return fn?fn(s,now,animate):0;}
unsigned mp_ui_scene_wait(const mp_ui_scene *s,uint64_t now){if(!s)return UINT_MAX;FN(mp_ui_scene_wait);return fn?fn(s,now):UINT_MAX;}
uint64_t mp_ui_scene_revision(const mp_ui_scene *s){if(!s)return 0;FN(mp_ui_scene_revision);return fn?fn(s):0;}
unsigned mp_ui_scene_prepare(mp_ui_scene *s,const mp_ui_scene_model *m,unsigned ms){if(!s)return 0;FN(mp_ui_scene_prepare);return fn?fn(s,m,ms):0;}
int mp_ui_scene_draw(mp_ui_scene *s,const mp_ui_scene_model *m,const mp_ui_canvas *c){FN(mp_ui_scene_draw);return fn?fn(s,m,c):-1;}
int mp_ui_scene_draw_live(mp_ui_scene *s,const mp_ui_scene_model *m,const mp_ui_canvas *c){FN(mp_ui_scene_draw_live);return fn?fn(s,m,c):-1;}
mp_ui_scene_event mp_ui_scene_input(mp_ui_scene *s,const mp_ui_scene_model *m,enum mp_ui_scene_key k){FN(mp_ui_scene_input);return fn?fn(s,m,k):(mp_ui_scene_event){0};}
int mp_ui_scene_focus_source(mp_ui_scene *s,const char *source){FN(mp_ui_scene_focus_source);return fn?fn(s,source):-1;}
const char *mp_ui_scene_current_screen(const mp_ui_scene *s){FN(mp_ui_scene_current_screen);return fn?fn(s):"";}
const char *mp_ui_scene_focused_source(const mp_ui_scene *s){FN(mp_ui_scene_focused_source);return fn?fn(s):"";}
mp_ui_component_event mp_ui_workspace_scene_key(mp_ui_scene *scene,struct mp_ui_workspace *v,const mp_ui_workspace_config *c,enum mp_ui_workspace_key k,uint64_t now,const mp_ui_choice_action *choice){FN(mp_ui_workspace_scene_key);return fn?fn(scene,v,c,k,now,choice):mp_ui_workspace_key_choice_action(v,c,k,now,choice);}
int mp_ui_workspace_scene_draw(mp_ui_scene *scene,struct mp_ui_workspace *v,const mp_ui_workspace_config *c,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_notes *notes,const char *page,const mp_ui_workspace_glyphs *glyphs,const mp_ui_choice_action *choice){FN(mp_ui_workspace_scene_draw);return fn?fn(scene,v,c,t,canvas,notes,page,glyphs,choice):mp_ui_workspace_draw_choice_action(v,c,t,canvas,notes,page,glyphs,choice);}
/* Legacy SDK components use this same late Clay host. The bootstrap renderer
 * never calls arrange/panel. Reading milestone counters must not load it. */
int mp_ui_layout_arrange(mp_ui_bounds b,enum mp_ui_layout_axis axis,unsigned gap,enum mp_ui_layout_align main,enum mp_ui_layout_align cross,enum mp_ui_layout_snap snap,const mp_ui_layout_item *items,unsigned count,mp_ui_bounds *out){FN(mp_ui_layout_arrange);return fn?fn(b,axis,gap,main,cross,snap,items,count,out):-1;}
mp_ui_layout_metrics mp_ui_layout_get_metrics(void){if(!ui)return (mp_ui_layout_metrics){0};FN(mp_ui_layout_get_metrics);return fn?fn():(mp_ui_layout_metrics){0};}
void mp_ui_layout_release(void){if(!ui)return;FN(mp_ui_layout_release);if(fn)fn();}
void mp_ui_panel_paint(const mp_ui_canvas *c,mp_ui_bounds b,uint32_t color,unsigned radius){FN(mp_ui_panel_paint);if(fn)fn(c,b,color,radius);}

int mp_scene_runtime_ready(void){return runtime()!=NULL;}
void mp_scene_runtime_dma_target(int fd,unsigned fb,unsigned pitch){
 static void (*set)(int,unsigned,unsigned);void *handle=runtime();if(!set&&handle)set=dlsym(handle,"mp_ui_scene_dma_target");if(set)set(fd,fb,pitch);
}
