/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scene-internal.h"
#include "../../text-wrap.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PREP_SLOTS 24u
#define PREP_PIXELS (256u*1024u)
struct prep_job {uint64_t signature,generation,age;unsigned state,width,height;uint32_t props[MP_SCENE_NODE_WORDS];char text[1024];unsigned char *alpha;};
struct mp_scene_preparation {pthread_mutex_t mutex;pthread_cond_t changed;pthread_t thread;unsigned stopping;uint64_t age;struct prep_job job[PREP_SLOTS];};
static unsigned char *raster(struct prep_job *j){
 mp_ui_bounds b={0,0,(int)j->width,(int)j->height};
 if(j->props[SC_H_MODE]==SC_FIT_CONTENT){struct mp_text_layout natural;mp_text_wrap(j->text,j->width,j->props[SC_FONT],j->props[SC_LINES],j->props[SC_FLAGS]&SC_SENTENCE?MP_TEXT_SENTENCE_ELLIPSIS:j->props[SC_FLAGS]&SC_TEXT_CLIP?MP_TEXT_CLIP:MP_TEXT_ELLIPSIS,&natural);b.height=(int)natural.box_height;if(j->props[SC_FLAGS]&SC_LAST_LINE)b.height-=(int)mp_text_last_line_offset(&natural,j->props[SC_FONT]);if(j->props[SC_FLAGS]&SC_RESERVE_LINES){int reserved=(int)(j->props[SC_LINES]*mp_font_line_height_px(j->props[SC_FONT]));if(b.height<reserved)b.height=reserved;}}
 if(j->props[SC_FLAGS]&SC_LAST_LINE){struct mp_text_layout layout;mp_text_wrap(j->text,j->width,j->props[SC_FONT],j->props[SC_LINES],j->props[SC_FLAGS]&SC_SENTENCE?MP_TEXT_SENTENCE_ELLIPSIS:j->props[SC_FLAGS]&SC_TEXT_CLIP?MP_TEXT_CLIP:MP_TEXT_ELLIPSIS,&layout);b.height+=(int)mp_text_last_line_offset(&layout,j->props[SC_FONT]);}
 if(b.width<=0||b.height<=0||(uint64_t)b.width*b.height>PREP_PIXELS)return NULL;
 size_t count=(size_t)b.width*b.height;uint32_t *rgb=calloc(count,4);unsigned char *alpha=malloc(count);if(!rgb||!alpha){free(rgb);free(alpha);return NULL;}
 mp_scene_paint paint={.opacity=255};paint.value.text=j->text;
 if(!sc_glyph_render(NULL,&paint,j->props,&b,rgb)){free(rgb);free(alpha);return NULL;}
 for(size_t i=0;i<count;i++)alpha[i]=(unsigned char)rgb[i];free(rgb);j->height=(unsigned)b.height;return alpha;
}
static void *worker(void *arg){
 struct mp_scene_preparation *p=arg;
#ifdef __linux__
 (void)pthread_setname_np(pthread_self(),"mp-glyph-prep");
 /* Native font access shares a lock with visible rendering. Inherit the UI
  * thread priority instead of creating a low-priority lock owner. */
#endif
 pthread_mutex_lock(&p->mutex);
 while(!p->stopping){unsigned chosen=PREP_SLOTS;for(unsigned i=0;i<PREP_SLOTS;i++)if(p->job[i].state==1&&(chosen==PREP_SLOTS||p->job[i].age<p->job[chosen].age))chosen=i;
  if(chosen==PREP_SLOTS){pthread_cond_wait(&p->changed,&p->mutex);continue;}
  struct prep_job *j=&p->job[chosen];j->state=2;pthread_mutex_unlock(&p->mutex);unsigned char *alpha=NULL;if(mp_style_get().generation==j->generation)alpha=raster(j);int valid=mp_style_get().generation==j->generation;pthread_mutex_lock(&p->mutex);
  if(alpha&&valid&&!p->stopping){j->alpha=alpha;j->state=3;}else{free(alpha);j->state=0;}
 }
 pthread_mutex_unlock(&p->mutex);return NULL;
}
void sc_preparation_request(mp_ui_scene *s,uint64_t signature,uint64_t generation,const uint32_t *props,const char *text,mp_ui_bounds b){
 if(props[SC_KIND]!=SC_TEXT||b.width<=0||b.height<0||(b.height==0&&props[SC_H_MODE]!=SC_FIT_CONTENT)||(uint64_t)b.width*b.height>PREP_PIXELS)return;
 if(!s->preparation){struct mp_scene_preparation *p=calloc(1,sizeof *p);if(!p)return;if(pthread_mutex_init(&p->mutex,NULL)){free(p);return;}if(pthread_cond_init(&p->changed,NULL)){pthread_mutex_destroy(&p->mutex);free(p);return;}if(pthread_create(&p->thread,NULL,worker,p)){pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p);return;}s->preparation=p;}
 struct mp_scene_preparation *p=s->preparation;pthread_mutex_lock(&p->mutex);unsigned slot=PREP_SLOTS;
 for(unsigned i=0;i<PREP_SLOTS;i++){struct prep_job *j=&p->job[i];if(j->state&&j->signature==signature){pthread_mutex_unlock(&p->mutex);return;}if(!j->state&&slot==PREP_SLOTS)slot=i;}
 if(slot==PREP_SLOTS)for(unsigned i=0;i<PREP_SLOTS;i++)if(p->job[i].state!=2&&(slot==PREP_SLOTS||p->job[i].age<p->job[slot].age))slot=i;
 if(slot<PREP_SLOTS){struct prep_job *j=&p->job[slot];free(j->alpha);memset(j,0,sizeof *j);j->signature=signature;j->generation=generation;j->age=++p->age;j->width=(unsigned)b.width;j->height=(unsigned)b.height;memcpy(j->props,props,sizeof j->props);snprintf(j->text,sizeof j->text,"%s",text);j->state=1;pthread_cond_signal(&p->changed);}
 pthread_mutex_unlock(&p->mutex);
}
unsigned char *sc_preparation_take(mp_ui_scene *s,uint64_t signature,uint64_t generation,unsigned *width,unsigned *height){
 struct mp_scene_preparation *p=s->preparation;if(!p)return NULL;pthread_mutex_lock(&p->mutex);unsigned char *alpha=NULL;
 for(unsigned i=0;i<PREP_SLOTS;i++){struct prep_job *j=&p->job[i];if(j->signature==signature&&j->state==3){if(j->generation==generation){alpha=j->alpha;*width=j->width;*height=j->height;}else free(j->alpha);j->alpha=NULL;j->state=0;break;}}
 pthread_mutex_unlock(&p->mutex);return alpha;
}
void sc_preparation_destroy(mp_ui_scene *s){struct mp_scene_preparation *p=s->preparation;if(!p)return;pthread_mutex_lock(&p->mutex);p->stopping=1;pthread_cond_signal(&p->changed);pthread_mutex_unlock(&p->mutex);pthread_join(p->thread,NULL);for(unsigned i=0;i<PREP_SLOTS;i++)free(p->job[i].alpha);pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->mutex);free(p);s->preparation=NULL;}
