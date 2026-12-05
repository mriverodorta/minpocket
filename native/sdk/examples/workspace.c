/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-components.h"
#include "minpocket-keyboard-settings.h"
#include "minpocket-controllers.h"
#include <stdio.h>
#include <string.h>
enum { DURATION=1,ENABLED,LEVEL,RESET,PREVIEW,EXIT=99 };
struct model {int duration,enabled,level;};
static const mp_ui_choice choices[]={{"Never",0},{"30 seconds",30},{"1 minute",60},{"2 minutes",120},{"5 minutes",300}};
static unsigned rows(void *data,unsigned category,int advanced,struct mp_ui_setting_row *r)
{
 (void)advanced;struct model *m=data;
 if(category){mp_ui_control_policy p=mp_ui_controls_policy();r[0]=(struct mp_ui_setting_row){.label="Confirmation"};snprintf(r[0].text,sizeof r[0].text,"%s confirms",mp_ui_controls_confirm_label());r[1]=(struct mp_ui_setting_row){.label="Repeat delay"};snprintf(r[1].text,sizeof r[1].text,"%u ms",p.delay_ms);r[2]=(struct mp_ui_setting_row){.label="Repeat interval"};snprintf(r[2].text,sizeof r[2].text,"%u ms",p.interval_ms);mp_keyboard_settings k=mp_keyboard_settings_read();r[3]=(struct mp_ui_setting_row){.label="Keyboard delete"};snprintf(r[3].text,sizeof r[3].text,"%s",mp_keyboard_shortcut_label(&k,MP_KS_DELETE));mp_controller_info devices[MP_CONTROLLERS_MAX];int n=mp_ui_controllers_read(devices,MP_CONTROLLERS_MAX);r[4]=(struct mp_ui_setting_row){.label="Detected controllers"};snprintf(r[4].text,sizeof r[4].text,"%d",n<0?0:n);return 5;}
 r[0]=(struct mp_ui_setting_row){.label="Duration",.info="Choose a duration for the example.",.kind=MP_UI_SETTING_CHOICE,.action=DURATION,.value=m->duration,.choices=choices,.choice_count=5};
 snprintf(r[0].text,sizeof r[0].text,"%d seconds",m->duration);
 r[1]=(struct mp_ui_setting_row){.label="Enabled",.kind=MP_UI_SETTING_SWITCH,.action=ENABLED,.value=m->enabled};
 r[2]=(struct mp_ui_setting_row){.label="Level",.kind=MP_UI_SETTING_SLIDER,.action=LEVEL,.value=m->level,.minimum=0,.maximum=100,.step=5};snprintf(r[2].text,sizeof r[2].text,"%d%%",m->level);
 r[3]=(struct mp_ui_setting_row){.label="Reset example",.info="Only resets this example's values.",.kind=MP_UI_SETTING_CONFIRM,.action=RESET,.confirm_title="Reset example?",.confirm_message="Restore this example's default values.",.confirm_accept="Reset"};r[4]=(struct mp_ui_setting_row){.label="Future feature",.info="This feature is not available yet.",.kind=MP_UI_SETTING_DISABLED_SWITCH};return 5;
}
static mp_ui_choice_action preview(const struct mp_ui_workspace *v)
{return (mp_ui_choice_action){v->modal==MP_UI_WORKSPACE_CHOICE_MODAL&&v->choice_action==DURATION?PREVIEW:0,"Preview"};}
static void apply(struct model *m,mp_ui_component_event e){if(e.action==PREVIEW)printf("Preview duration: %d seconds\n",e.value);if(e.action==DURATION)m->duration=e.value;else if(e.action==ENABLED)m->enabled=e.value;else if(e.action==LEVEL)m->level=e.value;else if(e.action==RESET)*m=(struct model){0,1,50};}
int main(void)
{
 static const mp_ui_category categories[]={{"Example","Shared SDK component example.",NULL},{"About",NULL,NULL}};
 struct model model={0,1,50};struct mp_ui_workspace view;mp_ui_workspace_init(&view);
 mp_ui_workspace_config config={.title="SDK components",.categories=categories,.category_count=2,.rows=rows,.data=&model,.exit_action=EXIT};
 mp_client *client=mp_client_open(0);if(!client)return 1;int dirty=1,status=0;
 for(;;){
  uint64_t now=mp_client_now_ms();mp_ui_component_event pending;
  if(mp_ui_workspace_update(&view,&config,now,&pending)){dirty=1;}
  apply(&model,pending);
  if(dirty){uint32_t *pixels=mp_client_begin_frame(client);if(pixels){mp_ui_canvas canvas={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};mp_ui_workspace_notes notes={0};notes.rows[1]=(mp_ui_workspace_note){.text=model.enabled?"Running":NULL,.color=0x9ece6a,.selected_color=0x245c31};mp_ui_workspace_glyphs glyphs={0};if(view.category){mp_keyboard_settings k=mp_keyboard_settings_read();glyphs.rows[3]=mp_keyboard_shortcut_glyph(&k,MP_KS_DELETE);}mp_ui_choice_action action=preview(&view);if(mp_ui_workspace_draw_choice_action(&view,&config,NULL,&canvas,&notes,NULL,&glyphs,&action)||mp_client_present(client)){status=1;break;}dirty=0;}}
  unsigned timeout=mp_ui_workspace_wait(&view,mp_client_now_ms());if(timeout>1000)timeout=1000;
  mp_event event;int ready=mp_client_poll(client,&event,timeout);if(ready<0){status=1;break;}if(!ready)continue;if(event.type==MP_EVENT_QUIT)break;
  if(event.type==MP_EVENT_FOCUS||event.type==MP_EVENT_MODAL)dirty=1;
  mp_ui_choice_action action=preview(&view);mp_ui_component_event result=mp_ui_workspace_input_choice_action(&view,&config,&event,mp_client_now_ms(),&action);
  if(result.action==EXIT){mp_client_home(client);break;}
  apply(&model,result);if(event.type==MP_EVENT_INPUT)dirty=1;
 }
 mp_client_close(client);mp_ui_layout_release();return status;
}
