/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-internal.h"
#include "../include/minpocket-appearance.h"
#include <limits.h>
static void schedule(mp_ui_scene *s,struct mp_ui_motion *m,struct mp_ui_clock *c){mp_ui_motion_schedule(m,c);if(c->next_ms<s->motion_next)s->motion_next=c->next_ms;}
void sc_shelf_observe(mp_ui_scene *s,unsigned n,unsigned selected,unsigned count,int focused,int width){
 struct mp_scene_shelf *v=&s->shelf[n];const uint32_t *p=sc_node(s,n);struct mp_ui_clock c;mp_ui_clock_begin(&c,s->motion_now,s->animate&&mp_ui_appearance_duration(1,1));
 unsigned visible=width>0?(unsigned)width/p[SC_SHELF_SPACING]:1;if(!visible)visible=1;
 unsigned first=selected>=visible?selected-visible+1:0;int target=(int)(first*p[SC_SHELF_SPACING]);
 if(!v->ready){v->scroll=(struct mp_ui_motion){.from=target,.target=target,.easing=MP_EASE_OUT_CUBIC};v->offset=target;}
 else if(v->scroll.target!=target)mp_ui_motion_to(&v->scroll,target,mp_ui_appearance_duration(p[SC_SHELF_DURATION],1),&c);
 for(unsigned i=0;i<16;i++)if(v->focus[i].used){int want=focused&&v->focus[i].index==selected?1000:0;if(v->focus[i].motion.target!=want)mp_ui_motion_to(&v->focus[i].motion,want,mp_ui_appearance_duration(p[SC_SHELF_DURATION],1),&c);}
 unsigned slot=selected%16;
 if(!v->focus[slot].used||v->focus[slot].index!=selected){v->focus[slot].used=1;v->focus[slot].index=selected;int from=!v->ready&&focused?1000:0;v->focus[slot].value=from;v->focus[slot].motion=(struct mp_ui_motion){.from=from,.target=from,.easing=MP_EASE_OUT_CUBIC};if(focused&&from!=1000)mp_ui_motion_to(&v->focus[slot].motion,1000,mp_ui_appearance_duration(p[SC_SHELF_DURATION],1),&c);}
 v->ready=1;v->selected=selected;v->count=count;v->focused=(unsigned)focused;(void)sc_shelf_tick(s,n,&c);
}
int sc_shelf_growth(mp_ui_scene *s,unsigned n,unsigned index){struct mp_scene_shelf *v=&s->shelf[n];unsigned slot=index%16;return v->focus[slot].used&&v->focus[slot].index==index?v->focus[slot].value:0;}
int sc_shelf_tick(mp_ui_scene *s,unsigned n,struct mp_ui_clock *c){
 struct mp_scene_shelf *v=&s->shelf[n];if(!v->ready)return 0;
 if(s->graph->owner[n]!=s->screen){v->ready=0;return 0;}
 int changed=0,value=mp_ui_motion_value(&v->scroll,c);if(value!=v->offset){v->offset=value;changed=1;}schedule(s,&v->scroll,c);
 for(unsigned i=0;i<16;i++)if(v->focus[i].used){value=mp_ui_motion_value(&v->focus[i].motion,c);if(value!=v->focus[i].value){v->focus[i].value=value;changed=1;}schedule(s,&v->focus[i].motion,c);}
 return changed;
}

void sc_stack_observe(mp_ui_scene *s,unsigned n){
 struct mp_scene_shelf *v=&s->shelf[n];const uint32_t *p=sc_node(s,n);unsigned selected=MP_SCENE_NONE;
 for(unsigned child=n+1;child<s->graph->end[n];child=s->graph->end[child])if(sc_descendant(s,child)){selected=child;break;}
 if(!v->ready){v->scroll=(struct mp_ui_motion){.easing=MP_EASE_OUT_CUBIC};v->ready=1;v->selected=selected;}
 if(v->selected!=selected){int target=selected==MP_SCENE_NONE?0:s->bounds[selected].y-s->bounds[n].y-(int)p[SC_PAD_T]+v->offset;if(target<0)target=0;struct mp_ui_clock c;mp_ui_clock_begin(&c,s->motion_now,s->animate);mp_ui_motion_to(&v->scroll,target,mp_ui_appearance_duration(p[SC_FONT],1),&c);v->selected=selected;schedule(s,&v->scroll,&c);}
}
