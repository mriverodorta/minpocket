/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-components.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static uint32_t pixels[960*720],rotated[960*720],backdrop[960*720];
static const mp_ui_choice durations[]={{"Never",0},{"30 seconds",30},{"1 minute",60},{"2 minutes",120},{"5 minutes",300}};
static unsigned source(void *data,unsigned category,int advanced,struct mp_ui_setting_row *rows)
{
 (void)data;(void)category;(void)advanced;
 rows[0]=(struct mp_ui_setting_row){.label="Duration",.info="A shared choice component.",.kind=MP_UI_SETTING_CHOICE,.action=10,.choices=durations,.choice_count=5,.value=0};
 rows[1]=(struct mp_ui_setting_row){.label="Enabled",.kind=MP_UI_SETTING_SWITCH,.action=11,.value=1};
 rows[2]=(struct mp_ui_setting_row){.label="Level",.kind=MP_UI_SETTING_SLIDER,.action=12,.value=50,.minimum=0,.maximum=100,.step=5};
 return 3;
}
static unsigned disabled_source(void *data,unsigned category,int advanced,struct mp_ui_setting_row *rows)
{(void)data;(void)category;(void)advanced;rows[0]=(struct mp_ui_setting_row){.label="Future switch",.info="Not available yet.",.kind=MP_UI_SETTING_DISABLED_SWITCH,.action=90};rows[1]=(struct mp_ui_setting_row){.label="Future volume",.info="Not available yet.",.kind=MP_UI_SETTING_DISABLED_SLIDER,.action=91,.maximum=100,.step=5};return 2;}
int main(void){
 mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
 assert(mp_ui_layout_get_metrics().arena_bytes==0);
 mp_ui_layout_item items[]={{20,0,0},{0,1,0},{0,2,0}};mp_ui_bounds boxes[3];
 assert(mp_ui_layout_arrange((mp_ui_bounds){0,0,300,40},MP_UI_LAYOUT_ROW,5,MP_UI_LAYOUT_START,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_NEAREST,items,3,boxes)==0);
 assert(boxes[0].x==0&&boxes[1].x==25&&boxes[2].x==120&&boxes[2].width==180);
 assert(mp_ui_layout_arrange((mp_ui_bounds){0,0,300,40},-1,0,0,0,0,items,3,boxes)==-1);
 assert(mp_ui_layout_arrange((mp_ui_bounds){0,0,300,40},0,0,0,0,0,items,65,boxes)==-1);
 mp_ui_dialog dialog;
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_CHOICE_MODAL,.title="Duration",.choices=durations,.choice_count=5,.value=60,.accept_action=23,.cancel_action=24}));
 assert(dialog.state.choice==2);
 assert(mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_DOWN,100).action==0);
 mp_ui_component_event event=mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_ACCEPT,110);assert(event.action==23&&event.value==120&&!mp_ui_dialog_active(&dialog));
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_CONFIRM_MODAL,.title="Reset example?",.message="Only changes the example.",.accept="Reset",.accept_action=31,.cancel_action=32}));
 assert(mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_ACCEPT,120).action==32);
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_INFO_MODAL,.title="Information",.message="A shared information component.",.cancel_action=42}));
 assert(mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_DOWN,130).action==0&&mp_ui_dialog_active(&dialog));
 assert(mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_BACK,140).action==42);
 mp_ui_choice many[16];for(unsigned i=0;i<16;i++)many[i]=(mp_ui_choice){"Choice",(int)i};
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_CHOICE_MODAL,.title="Many choices",.choices=many,.choice_count=16,.value=15,.accept_action=71}));
 mp_ui_canvas long_canvas={pixels,960,720,1,960};assert(!mp_ui_dialog_draw(&dialog,NULL,&long_canvas));assert(mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_ACCEPT,150).value==15);
 assert(mp_ui_workspace_category_top(15,16)+36<=656);
 static const mp_ui_category categories[]={{"Example","Shared components.",NULL},{"Second","Another category.",NULL}};
 mp_ui_workspace_config config={.title="SDK example",.categories=categories,.category_count=2,.rows=source,.exit_action=99};
 struct mp_ui_workspace view;mp_ui_workspace_init(&view);
 mp_ui_canvas normal={pixels,960,720,1,960},portrait={rotated+959*720,960,720,-720,1};
 assert(!mp_ui_workspace_draw(&view,&config,NULL,&normal));
 mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,1000);mp_ui_workspace_tick(&view,1300,1);
 assert(!mp_ui_workspace_draw(&view,&config,NULL,&normal));memcpy(backdrop,pixels,sizeof backdrop);
 mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,1310);assert(view.modal==MP_UI_WORKSPACE_CHOICE_MODAL);
 assert(!mp_ui_workspace_draw(&view,&config,NULL,&normal));assert(!mp_ui_workspace_draw(&view,&config,NULL,&portrait));
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_CHOICE_MODAL,.title="Duration",.choices=durations,.choice_count=5,.value=0,.accept_action=10}));
 mp_ui_canvas separate={backdrop,960,720,1,960};assert(!mp_ui_dialog_draw(&dialog,NULL,&separate));assert(!memcmp(backdrop,pixels,sizeof pixels));
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(pixels[y*960+x]==rotated[(959-x)*720+y]);
 event=mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_DOWN,1320);assert(!event.action);event=mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,1330);assert(event.action==10&&event.value==30);
 mp_event press={.type=MP_EVENT_INPUT,.a=1,.b=108,.c=1};
 unsigned before=view.selected[0][0];mp_ui_workspace_input(&view,&config,&press,2000);assert(view.selected[0][0]==before+1);
 mp_ui_workspace_update(&view,&config,2399,&event);assert(view.selected[0][0]==before+1);
 mp_ui_workspace_update(&view,&config,2400,&event);assert(view.selected[0][0]==before+2);
 press.c=0;mp_ui_workspace_input(&view,&config,&press,2401);assert(!view.repeat_active);
 mp_ui_workspace_input(&view,&config,&(mp_event){.type=MP_EVENT_FOCUS,.a=0},2402);assert(!view.repeat_active);
 mp_ui_workspace_notes notes={0};notes.rows[1]=(mp_ui_workspace_note){.text="Running",.color=0x00ff00,.selected_color=0x006600};notes.footer=(mp_ui_workspace_note){.text="Service could not start. This message never receives focus.",.color=0xff0000};
 view.selected[0][0]=1;assert(!mp_ui_workspace_draw_noted(&view,&config,NULL,&normal,&notes));assert(!mp_ui_workspace_draw_noted(&view,&config,NULL,&portrait,&notes));unsigned green=0,red=0;
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++){assert(pixels[y*960+x]==rotated[(959-x)*720+y]);green+=pixels[y*960+x]==0x006600;red+=pixels[y*960+x]==0xff0000;}
 assert(green&&red);for(unsigned i=0;i<10;i++)mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_DOWN,2500+i);assert(view.selected[0][0]<3);
 /* Glyph values use legend masks, selection ink and rotated coordinates. */
 mp_ui_workspace_glyphs glyphs={0};glyphs.rows[0]=mp_ui_controls_confirm_glyph();
 view.selected[0][0]=0;assert(!mp_ui_workspace_draw_glyphs(&view,&config,NULL,&normal,NULL,NULL,&glyphs));
 assert(!mp_ui_workspace_draw_glyphs(&view,&config,NULL,&portrait,NULL,NULL,&glyphs));unsigned glyph_ink=0;
 for(unsigned y=132;y<184;y++)for(unsigned x=914;x<946;x++)glyph_ink+=pixels[y*960+x]==mp_ui_component_default_theme().recess;
 assert(glyph_ink>20);
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(pixels[y*960+x]==rotated[(959-x)*720+y]);
 mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,2600);assert(view.modal==MP_UI_WORKSPACE_CHOICE_MODAL);
 assert(!mp_ui_workspace_draw(&view,&config,NULL,&normal));memcpy(backdrop,pixels,sizeof pixels);
 glyphs.choices[0]=mp_ui_controls_confirm_glyph();glyphs.choices[1]=mp_ui_controls_back_glyph();
 assert(!mp_ui_workspace_draw_glyphs(&view,&config,NULL,&normal,NULL,NULL,&glyphs));assert(memcmp(backdrop,pixels,sizeof pixels));
 assert(!mp_ui_workspace_draw_glyphs(&view,&config,NULL,&portrait,NULL,NULL,&glyphs));
 for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(pixels[y*960+x]==rotated[(959-x)*720+y]);
 event=mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,2610);assert(event.action==10&&event.value==0);
 mp_ui_workspace_config unavailable=config;unavailable.rows=disabled_source;struct mp_ui_workspace disabled;mp_ui_workspace_init(&disabled);disabled.categories=0;disabled.rail_px=60;
 for(unsigned i=0;i<2;i++){disabled.selected[0][0]=i;for(unsigned k=MP_UI_WORKSPACE_LEFT;k<=MP_UI_WORKSPACE_ACCEPT;k++)assert(!mp_ui_workspace_key(&disabled,&unavailable,(enum mp_ui_workspace_key)k,2700).action);assert(!disabled.modal);assert(!mp_ui_workspace_draw(&disabled,&unavailable,NULL,&normal));mp_ui_workspace_key(&disabled,&unavailable,MP_UI_WORKSPACE_INFO,2710);assert(disabled.modal==MP_UI_WORKSPACE_INFO_MODAL);mp_ui_workspace_key(&disabled,&unavailable,MP_UI_WORKSPACE_BACK,2720);}
 /* Optional Y actions preview the highlighted choice without committing it. */
 mp_ui_choice_action preview={81,"Preview"};
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_CHOICE_MODAL,.title="Duration",.choices=durations,.choice_count=5,.value=60,.accept_action=23,.cancel_action=24}));
 mp_ui_dialog_key(&dialog,MP_UI_WORKSPACE_DOWN,2800);
 event=mp_ui_dialog_key_choice_action(&dialog,MP_UI_WORKSPACE_INFO,2810,&preview);
 assert(event.action==81&&event.value==120&&mp_ui_dialog_active(&dialog)&&dialog.state.choice==3);
 assert(!mp_ui_dialog_key_choice_action(&dialog,MP_UI_WORKSPACE_INFO,2811,NULL).action);
 assert(!mp_ui_dialog_key_choice_action(&dialog,MP_UI_WORKSPACE_INFO,2812,&(mp_ui_choice_action){0,"Preview"}).action);
 mp_event y={.type=MP_EVENT_INPUT,.a=1,.b=308,.c=1};
 event=mp_ui_dialog_input_choice_action(&dialog,&y,2820,&preview);assert(event.action==81&&event.value==120);
 y.c=2;assert(!mp_ui_dialog_input_choice_action(&dialog,&y,2821,&preview).action);
 y.c=0;assert(!mp_ui_dialog_input_choice_action(&dialog,&y,2822,&preview).action);
 memset(pixels,0,sizeof pixels);assert(!mp_ui_dialog_draw(&dialog,NULL,&normal));memcpy(backdrop,pixels,sizeof pixels);
 memset(pixels,0,sizeof pixels);assert(!mp_ui_dialog_draw_choice_action(&dialog,NULL,&normal,NULL));assert(!memcmp(backdrop,pixels,sizeof pixels));
 memset(pixels,0,sizeof pixels);assert(!mp_ui_dialog_draw_choice_action(&dialog,NULL,&normal,&preview));assert(memcmp(backdrop,pixels,sizeof pixels));
 memset(rotated,0,sizeof rotated);assert(!mp_ui_dialog_draw_choice_action(&dialog,NULL,&portrait,&preview));
 for(unsigned y0=0;y0<720;y0++)for(unsigned x=0;x<960;x++)assert(pixels[y0*960+x]==rotated[(959-x)*720+y0]);
 event=mp_ui_dialog_key_choice_action(&dialog,MP_UI_WORKSPACE_ACCEPT,2830,&preview);assert(event.action==23&&event.value==120&&!mp_ui_dialog_active(&dialog));
 view.selected[0][0]=0;mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_ACCEPT,2840);
 mp_ui_workspace_key(&view,&config,MP_UI_WORKSPACE_DOWN,2841);
 event=mp_ui_workspace_key_choice_action(&view,&config,MP_UI_WORKSPACE_INFO,2842,&preview);assert(event.action==81&&event.value==30&&view.modal==MP_UI_WORKSPACE_CHOICE_MODAL);
 assert(!mp_ui_workspace_draw_choice_action(&view,&config,NULL,&normal,NULL,NULL,NULL,&preview));
 assert(!mp_ui_workspace_key_choice_action(&view,&config,MP_UI_WORKSPACE_BACK,2843,&preview).action&&!view.modal);
 assert(!mp_ui_dialog_open(&dialog,&(mp_ui_dialog_config){.kind=MP_UI_WORKSPACE_INFO_MODAL,.title="Info",.message="No choice action here."}));
 assert(!mp_ui_dialog_key_choice_action(&dialog,MP_UI_WORKSPACE_INFO,2850,&preview).action);
 clock_t start=clock();for(unsigned i=0;i<40;i++)assert(!mp_ui_workspace_draw(&view,&config,NULL,&normal));double ms=(double)(clock()-start)*1000/CLOCKS_PER_SEC/40;
 mp_ui_layout_metrics metrics=mp_ui_layout_get_metrics();assert(metrics.layouts&&metrics.arena_bytes&&metrics.failures==0);
 printf("Shared Clay components: arena=%zu bytes, layouts=%llu, average workspace draw=%.3f ms; layout, independent dialog events, workspace reuse and portrait parity passed.\n",metrics.arena_bytes,(unsigned long long)metrics.layouts,ms);
 mp_ui_layout_release();return 0;
}
