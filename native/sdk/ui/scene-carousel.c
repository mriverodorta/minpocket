/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-internal.h"
#include "../include/minpocket-appearance.h"
#include <limits.h>
static void schedule(mp_ui_scene *s,struct mp_ui_motion *m,struct mp_ui_clock *clock){
 mp_ui_motion_schedule(m,clock);
 if(clock->next_ms<s->motion_next)s->motion_next=clock->next_ms;
}
void sc_carousel_select(mp_ui_scene *s,unsigned n,unsigned old,unsigned selected,unsigned count,int direction){
 struct mp_scene_carousel *c=&s->carousel[n];const uint32_t *p=sc_node(s,n);
 struct mp_ui_clock clock;mp_ui_clock_begin(&clock,s->motion_now,s->animate&&mp_ui_appearance_duration(1,1));
 int steps=(int)selected-(int)old;
 if(p[SC_FLAGS]&SC_WRAP){
  if(direction>0&&steps<0)steps+=(int)count;
  if(direction<0&&steps>0)steps-=(int)count;
 }
 int64_t from=(c->ready?mp_ui_motion_value(&c->motion,&clock):0)+(int64_t)steps*p[SC_CAROUSEL_SPACING];
 if(from>INT_MAX/4)from=INT_MAX/4;if(from<-INT_MAX/4)from=-INT_MAX/4;
 unsigned duration=clock.animate?mp_ui_appearance_duration(p[SC_CAROUSEL_DURATION],1):0;
 c->motion=(struct mp_ui_motion){.from=duration?(int)from:0,.target=0,.duration_ms=duration,.start_ms=s->motion_now,.easing=MP_EASE_OUT_CUBIC};
 c->offset=c->motion.from;c->selected=selected;c->count=count;c->ready=1;
 schedule(s,&c->motion,&clock);
}
void sc_carousel_observe(mp_ui_scene *s,unsigned n,unsigned selected,unsigned count){
 struct mp_scene_carousel *c=&s->carousel[n];
 if(!c->ready||c->count!=count){*c=(struct mp_scene_carousel){.ready=1,.selected=selected,.count=count};return;}
 if(c->selected!=selected){
  int steps=(int)selected-(int)c->selected;
  if((sc_node(s,n)[SC_FLAGS]&SC_WRAP)&&count>1){
   if(steps>(int)count/2)steps-=(int)count;
   if(steps<-(int)count/2)steps+=(int)count;
  }
  sc_carousel_select(s,n,c->selected,selected,count,steps<0?-1:1);
 }
}
int sc_carousel_tick(mp_ui_scene *s,unsigned n,struct mp_ui_clock *clock){
 struct mp_scene_carousel *c=&s->carousel[n];
 if(s->graph->owner[n]!=s->screen){c->ready=0;c->offset=0;c->motion=(struct mp_ui_motion){0};return 0;}
 if(!c->ready)return 0;
 if(!clock->animate)c->motion=(struct mp_ui_motion){0};
 int value=mp_ui_motion_value(&c->motion,clock),changed=value!=c->offset;c->offset=value;
 schedule(s,&c->motion,clock);return changed;
}
