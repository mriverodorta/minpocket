/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-components.h"
#include <linux/input-event-codes.h>
static int direction(unsigned code){return code==KEY_UP?MP_UI_WORKSPACE_UP:code==KEY_DOWN?MP_UI_WORKSPACE_DOWN:code==KEY_LEFT?MP_UI_WORKSPACE_LEFT:code==KEY_RIGHT?MP_UI_WORKSPACE_RIGHT:-1;}
static int key(const mp_event *event){
 switch(mp_ui_input(event)){
 case MP_UI_KEY_UP:return MP_UI_WORKSPACE_UP;case MP_UI_KEY_DOWN:return MP_UI_WORKSPACE_DOWN;
 case MP_UI_KEY_LEFT:return MP_UI_WORKSPACE_LEFT;case MP_UI_KEY_RIGHT:return MP_UI_WORKSPACE_RIGHT;
 case MP_UI_KEY_ACCEPT:return MP_UI_WORKSPACE_ACCEPT;case MP_UI_KEY_BACK:return MP_UI_WORKSPACE_BACK;
 case MP_UI_KEY_MENU:return MP_UI_WORKSPACE_INFO;default:return -1;
 }
}
mp_ui_component_event mp_ui_workspace_input_choice_action(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,const mp_event *e,uint64_t now,const mp_ui_choice_action *action)
{
 if(!v||!e)return (mp_ui_component_event){0,0};
 if((e->type==MP_EVENT_FOCUS&&!e->a)||e->type==MP_EVENT_MODAL||e->type==MP_EVENT_QUIT){v->repeat_active=0;return (mp_ui_component_event){0,0};}
 if(e->type==MP_EVENT_INPUT&&e->a==EV_KEY){int d=direction(e->b);
  if(d>=0){if(!e->c){if(v->repeat_active&&v->repeat_key==d)v->repeat_active=0;return (mp_ui_component_event){0,0};}
   if(e->c!=1||(v->repeat_active&&v->repeat_key==d))return (mp_ui_component_event){0,0};
   v->repeat_active=1;v->repeat_key=d;v->repeat_due=now+mp_ui_controls_policy().delay_ms;
  }
 }
 int k=key(e);return k<0?(mp_ui_component_event){0,0}:mp_ui_workspace_key_choice_action(v,c,(enum mp_ui_workspace_key)k,now,action);
}
int mp_ui_workspace_update(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,uint64_t now,mp_ui_component_event *event)
{
 if(event){*event=(mp_ui_component_event){0,0};}if(!v)return 0;
 int changed=mp_ui_workspace_tick(v,now,1);
 if(v->repeat_active&&now>=v->repeat_due){v->repeat_due=now+mp_ui_controls_policy().interval_ms;mp_ui_component_event e=mp_ui_workspace_key(v,c,(enum mp_ui_workspace_key)v->repeat_key,now);if(event)*event=e;changed=1;}
 return changed;
}
mp_ui_component_event mp_ui_dialog_input(mp_ui_dialog *d,const mp_event *e,uint64_t now){return d?mp_ui_workspace_input(&d->state,NULL,e,now):(mp_ui_component_event){0,0};}
int mp_ui_dialog_update(mp_ui_dialog *d,uint64_t now,mp_ui_component_event *e){return d?mp_ui_workspace_update(&d->state,NULL,now,e):0;}
unsigned mp_ui_dialog_wait(const mp_ui_dialog *d,uint64_t now){return d?mp_ui_workspace_wait(&d->state,now):0;}

mp_ui_component_event mp_ui_workspace_input(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,const mp_event *e,uint64_t now)
{return mp_ui_workspace_input_choice_action(v,c,e,now,NULL);}
mp_ui_component_event mp_ui_dialog_input_choice_action(mp_ui_dialog *d,const mp_event *e,uint64_t now,const mp_ui_choice_action *action)
{return d?mp_ui_workspace_input_choice_action(&d->state,NULL,e,now,action):(mp_ui_component_event){0,0};}
