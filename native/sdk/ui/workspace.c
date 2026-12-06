#include "../include/minpocket-controls.h"
#include "../include/minpocket-appearance.h"
// SPDX-License-Identifier: GPL-2.0-only
#include "../include/minpocket-components.h"
#include "../include/minpocket-document.h"
#include "../../text-wrap.h"
#include "../../ui.h"
#include "../../pixelarticons-font.generated.h"
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include "../../pixel.h"
#include "../../scene.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { BOTTOM=656,HEADER_CENTER=24,HEADER_BOTTOM=52 };
#define TOP ((int)mp_theme_metric(MP_TM_WORKSPACE_TOP))
#define ROW_TOP (TOP+52)
#define ROW_HEIGHT ((int)mp_theme_metric(MP_TM_WORKSPACE_ROW))
#define ROW_STEP (ROW_HEIGHT+(int)mp_theme_metric(MP_TM_WORKSPACE_GAP))
#define GUTTER 6
#define PAD ((int)mp_theme_metric(MP_TM_WORKSPACE_PAD))
#define RAIL ((int)mp_theme_metric(MP_TM_WORKSPACE_RAIL))
#define MENU ((int)mp_theme_metric(MP_TM_WORKSPACE_MENU))
static void panel(const struct mp_paint *p,struct mp_ui_rect b,uint32_t color)
{mp_ui_canvas c={p->surface.pixels,p->surface.width,p->surface.height,p->surface.x_stride,p->surface.y_stride};mp_ui_panel_paint(&c,(mp_ui_bounds){b.x-p->x,b.y-p->y,(int)b.width,(int)b.height},color,mp_theme_metric(MP_TM_CORNER));}

static void image(const struct mp_paint *paint,int x,int y,unsigned width,unsigned height,const uint32_t *rgba)
{
 struct mp_paint clipped;if(!mp_paint_clip(paint,(struct mp_ui_rect){x,y,width,height},&clipped))return;
 for(unsigned col=0;col<clipped.surface.width;col++)for(unsigned row=0;row<clipped.surface.height;row++){
  uint32_t pixel=rgba[((unsigned)(clipped.y-y)+row)*width+(unsigned)(clipped.x-x)+col];unsigned alpha=pixel&255;if(!alpha)continue;
  uint32_t *dst=clipped.surface.pixels+(ptrdiff_t)col*clipped.surface.x_stride+(ptrdiff_t)row*clipped.surface.y_stride;*dst=alpha==255?pixel>>8:mp_pixel_blend(*dst,pixel>>8,alpha);
 }
}
static int clamp(int n,int lo,int hi){return n<lo?lo:n>hi?hi:n;}
static int stepped(int n,int step,int direction,int lo,int hi){int64_t value=(int64_t)n+(int64_t)step*direction;return value<lo?lo:value>hi?hi:(int)value;}
static int arranged(mp_ui_bounds box,enum mp_ui_layout_axis axis,unsigned gap,
 enum mp_ui_layout_align main,const mp_ui_layout_item *items,unsigned count,mp_ui_bounds *out)
{return mp_ui_layout_arrange(box,axis,gap,main,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_NEAREST,items,count,out);}
int mp_ui_workspace_row_top(unsigned i){
 if(i>=MP_UI_WORKSPACE_VISIBLE)return -1;
 mp_ui_layout_item items[MP_UI_WORKSPACE_VISIBLE];mp_ui_bounds boxes[MP_UI_WORKSPACE_VISIBLE];
 for(unsigned j=0;j<MP_UI_WORKSPACE_VISIBLE;j++)items[j]=(mp_ui_layout_item){ROW_HEIGHT,0,0};
 if(arranged((mp_ui_bounds){0,ROW_TOP,960,BOTTOM-ROW_TOP},MP_UI_LAYOUT_COLUMN,(unsigned)mp_theme_metric(MP_TM_WORKSPACE_GAP),MP_UI_LAYOUT_START,items,MP_UI_WORKSPACE_VISIBLE,boxes))return -1;
 return boxes[i].y;
}
static unsigned category_height(unsigned count){return count&&count*44>(unsigned)(BOTTOM-TOP)?(BOTTOM-TOP)/count:44;}
int mp_ui_workspace_category_top(unsigned i,unsigned count){
 if(!count||count>MP_UI_WORKSPACE_CATEGORIES||i>=count)return -1;
 mp_ui_layout_item items[32];mp_ui_bounds boxes[32];
 for(unsigned j=0;j<count*2-1;j++)items[j]=(mp_ui_layout_item){j%2?0:category_height(count),1,0};
 if(arranged((mp_ui_bounds){0,TOP,60,BOTTOM-TOP},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,items,count*2-1,boxes))return -1;
 return boxes[i*2].y;
}
static mp_ui_bounds panel_bounds(int width,int height){
 mp_ui_bounds b={0};mp_ui_layout_item item={(unsigned)height,0,(unsigned)width};
 if(mp_ui_layout_arrange((mp_ui_bounds){0,0,960,720},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_FLOOR,&item,1,&b))return (mp_ui_bounds){0};
 return b;
}
static void rail_to(struct mp_ui_workspace *v,int categories,uint64_t now)
{struct mp_ui_clock clock;mp_ui_clock_begin(&clock,now,1);v->categories=categories;mp_ui_motion_to(&v->rail,categories?MENU:RAIL,mp_ui_appearance_duration(220,1),&clock);}
void mp_ui_workspace_init(struct mp_ui_workspace *v)
{memset(v,0,sizeof *v);v->categories=1;v->rail_px=MENU;v->rail.from=v->rail.target=MENU;}
static unsigned provided_rows(const mp_ui_workspace_config *s,unsigned category,int advanced,struct mp_ui_setting_row *rows)
{
 memset(rows,0,MP_UI_WORKSPACE_ROWS*sizeof *rows);unsigned n=s->rows(s->data,category,advanced,rows);if(n>MP_UI_WORKSPACE_ROWS)n=MP_UI_WORKSPACE_ROWS;
 for(unsigned i=0;i<n;i++){
  struct mp_ui_setting_row *r=&rows[i];if(!r->label)r->label="";
  if((unsigned)r->kind>MP_UI_SETTING_DISABLED_SLIDER)r->kind=MP_UI_SETTING_READ;
  if((r->kind==MP_UI_SETTING_SLIDER||r->kind==MP_UI_SETTING_DISABLED_SLIDER)&&(r->minimum<0||r->maximum>65535||r->minimum>r->maximum||r->step<1||r->value<r->minimum||r->value>r->maximum))r->kind=MP_UI_SETTING_READ;
  if(r->kind==MP_UI_SETTING_CHOICE){if(!r->choices||!r->choice_count||r->choice_count>MP_UI_WORKSPACE_ROWS)r->kind=MP_UI_SETTING_READ;else for(unsigned j=0;j<r->choice_count;j++)if(!r->choices[j].label)r->kind=MP_UI_SETTING_READ;}
 }
 return n;
}
static unsigned current_rows(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,struct mp_ui_setting_row *rows)
{
 unsigned n=provided_rows(s,v->category,v->advanced,rows),*selected=&v->selected[v->category][v->advanced],*scroll=&v->scroll[v->category][v->advanced];
 if(n>MP_UI_WORKSPACE_ROWS)n=MP_UI_WORKSPACE_ROWS;
 if(!n){*selected=*scroll=0;return 0;}if(*selected>=n)*selected=n-1;
 if(*selected<*scroll)*scroll=*selected;
 if(*selected>=*scroll+MP_UI_WORKSPACE_VISIBLE)*scroll=*selected-MP_UI_WORKSPACE_VISIBLE+1;
 if(n<=MP_UI_WORKSPACE_VISIBLE)*scroll=0;else if(*scroll>n-MP_UI_WORKSPACE_VISIBLE)*scroll=n-MP_UI_WORKSPACE_VISIBLE;return n;
}
int mp_ui_workspace_tick(struct mp_ui_workspace *v,uint64_t now,int animate)
{
 int desired=v->categories?MENU:RAIL;if(v->rail.target!=desired){struct mp_ui_clock change;mp_ui_clock_begin(&change,now,1);mp_ui_motion_to(&v->rail,desired,mp_ui_appearance_duration(220,1),&change);}
 struct mp_ui_clock clock;mp_ui_clock_begin(&clock,now,animate&&mp_ui_appearance_duration(1,1));if(!clock.animate){v->rail.from=v->rail.target;v->rail.duration_ms=0;}int rail=mp_ui_motion_value(&v->rail,&clock),changed=rail!=v->rail_px;
 if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL&&now/1000!=v->now_ms/1000)changed=1;
 v->rail_px=rail;v->now_ms=now;return changed;
}
unsigned mp_ui_workspace_wait(const struct mp_ui_workspace *v,uint64_t now)
{
 struct mp_ui_clock clock;struct mp_ui_motion motion=v->rail;mp_ui_clock_begin(&clock,now,mp_ui_appearance_duration(1,1));mp_ui_motion_schedule(&motion,&clock);
 if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL)mp_ui_clock_request(&clock,1000-(unsigned)(now%1000));
 if(v->repeat_active)mp_ui_clock_request(&clock,v->repeat_due>now?(unsigned)(v->repeat_due-now):0);
 return mp_ui_clock_wait(&clock,now);
}
const char *mp_ui_workspace_info(const struct mp_ui_workspace *v,const mp_ui_workspace_config *s)
{
 if(v->categories)return s->categories[v->category].info;
 struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS];unsigned n=provided_rows(s,v->category,v->advanced,rows),i=v->selected[v->category][v->advanced];
 return i<n?rows[i].info:NULL;
}
static void open_info(struct mp_ui_workspace *v,const mp_ui_workspace_config *s)
{
 const char *info=mp_ui_workspace_info(v,s);if(!info||!*info)return;const char *title=s->categories[v->category].label;
 struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS];if(!v->categories){unsigned n=current_rows(v,s,rows),i=v->selected[v->category][v->advanced];if(i<n)title=rows[i].label;}
 snprintf(v->info_title,sizeof v->info_title,"%s",title);snprintf(v->info_body,sizeof v->info_body,"%s",info);v->modal=MP_UI_WORKSPACE_INFO_MODAL;v->repeat_active=0;
}
static unsigned choice_count(const struct mp_ui_workspace *v){return v->modal_choice_count;}
static unsigned choice_index(const struct mp_ui_setting_row *r){for(unsigned i=0;i<r->choice_count;i++)if(r->choices[i].value==r->value)return i;return 0;}
static int choice_value(const struct mp_ui_workspace *v,unsigned i){return i<v->modal_choice_count?v->modal_choices[i].value:0;}
static const char *choice_label(const struct mp_ui_workspace *v,unsigned i){return i<v->modal_choice_count?v->modal_choices[i].label:"";}
static int choice_action_active(const struct mp_ui_workspace *v,const mp_ui_choice_action *action)
{return v&&v->modal==MP_UI_WORKSPACE_CHOICE_MODAL&&v->modal_choice_count<=MP_UI_WORKSPACE_ROWS&&v->choice<v->modal_choice_count&&action&&action->action&&action->label&&*action->label&&strlen(action->label)<=32;}
mp_ui_component_event mp_ui_workspace_key_choice_action(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,enum mp_ui_workspace_key key,uint64_t now,const mp_ui_choice_action *action)
{
 if(key==MP_UI_WORKSPACE_INFO&&choice_action_active(v,action)){(void)mp_ui_workspace_tick(v,now,1);return (mp_ui_component_event){action->action,choice_value(v,v->choice)};}
 return mp_ui_workspace_key(v,c,key,now);
}
static mp_ui_component_event modal_key(struct mp_ui_workspace *v,enum mp_ui_workspace_key key,uint64_t now)
{
 (void)mp_ui_workspace_tick(v,now,1);mp_ui_component_event event={0,0};
 if(v->modal==MP_UI_WORKSPACE_INFO_MODAL){if(key==MP_UI_WORKSPACE_BACK||key==MP_UI_WORKSPACE_ACCEPT||key==MP_UI_WORKSPACE_INFO){v->modal=MP_UI_WORKSPACE_NO_MODAL;v->repeat_active=0;event.action=v->dialog_cancel_action;}return event;}
 if(v->modal){
  unsigned count=v->modal==MP_UI_WORKSPACE_CHOICE_MODAL?choice_count(v):2u;
  if(v->modal==MP_UI_WORKSPACE_SLIDER_MODAL&&(key==MP_UI_WORKSPACE_LEFT||key==MP_UI_WORKSPACE_RIGHT)){v->edit_value=stepped(v->edit_value,v->edit_step,key==MP_UI_WORKSPACE_RIGHT?1:-1,v->edit_min,v->edit_max);return event;}
  if(key==MP_UI_WORKSPACE_UP||key==MP_UI_WORKSPACE_LEFT)v->choice=v->choice?v->choice-1:count-1;
  if(key==MP_UI_WORKSPACE_DOWN||key==MP_UI_WORKSPACE_RIGHT)v->choice=(v->choice+1)%count;
  if(key==MP_UI_WORKSPACE_BACK){event.action=v->dialog_cancel_action;if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL)event=(mp_ui_component_event){v->preview_cancel_action,v->previous_value};v->modal=MP_UI_WORKSPACE_NO_MODAL;v->repeat_active=0;}
  else if(key==MP_UI_WORKSPACE_ACCEPT){
   if(v->modal==MP_UI_WORKSPACE_CHOICE_MODAL)event=(mp_ui_component_event){v->choice_action,choice_value(v,v->choice)};
   else if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL)event=(mp_ui_component_event){v->choice?v->preview_keep_action:v->preview_cancel_action,v->choice?v->pending_value:v->previous_value};
   else if(v->choice)event=(mp_ui_component_event){v->choice_action,v->edit_value};
   else event.action=v->dialog_cancel_action;
   v->modal=MP_UI_WORKSPACE_NO_MODAL;v->repeat_active=0;
  }return event;
 }
 return event;
}
mp_ui_component_event mp_ui_workspace_key(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,enum mp_ui_workspace_key key,uint64_t now)
{
 mp_ui_component_event event={0,0};
 if(!v)return event;
 (void)mp_ui_workspace_tick(v,now,1);if(v->modal)return modal_key(v,key,now);
 if(!s||!s->rows||!s->categories||!s->category_count||s->category_count>MP_UI_WORKSPACE_CATEGORIES||v->category>=s->category_count)return event;
 if(key==MP_UI_WORKSPACE_INFO){open_info(v,s);return event;}
 if(v->categories){
  if(key==MP_UI_WORKSPACE_UP&&v->category)--v->category;
  if(key==MP_UI_WORKSPACE_DOWN&&v->category+1<s->category_count)++v->category;
  if(key==MP_UI_WORKSPACE_ACCEPT||key==MP_UI_WORKSPACE_RIGHT)rail_to(v,0,now);
  if(key==MP_UI_WORKSPACE_BACK)event.action=s->exit_action;
  v->advanced=0;return event;
 }
 if(key==MP_UI_WORKSPACE_BACK){if(v->advanced)v->advanced=0;else rail_to(v,1,now);return event;}
 struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS];unsigned n=current_rows(v,s,rows),*selected=&v->selected[v->category][v->advanced];if(!n)return event;
 if(key==MP_UI_WORKSPACE_UP&&*selected)--*selected;
 if(key==MP_UI_WORKSPACE_DOWN&&*selected+1<n)++*selected;
 struct mp_ui_setting_row *r=&rows[*selected];int direction=key==MP_UI_WORKSPACE_RIGHT?1:key==MP_UI_WORKSPACE_LEFT?-1:0;
 if(direction){
  if(r->kind==MP_UI_SETTING_SLIDER)event=(mp_ui_component_event){r->action,stepped(r->value,r->step,direction,r->minimum,r->maximum)};
  if(r->kind==MP_UI_SETTING_SWITCH)event=(mp_ui_component_event){r->action,direction>0};
  if(r->kind==MP_UI_SETTING_CHOICE&&r->choices&&r->choice_count)event=(mp_ui_component_event){r->action,r->choices[(choice_index(r)+r->choice_count+direction)%r->choice_count].value};
 }else if(key==MP_UI_WORKSPACE_ACCEPT){
  if(r->kind==MP_UI_SETTING_ADVANCED)v->advanced=1;
  else if(r->kind==MP_UI_SETTING_SLIDER){v->modal=MP_UI_WORKSPACE_SLIDER_MODAL;v->choice=0;v->choice_action=r->action;v->edit_value=r->value;v->edit_min=r->minimum;v->edit_max=r->maximum;v->edit_step=r->step;snprintf(v->accept_label,sizeof v->accept_label,"Apply");snprintf(v->info_title,sizeof v->info_title,"%s",r->label);}
  else if(r->kind==MP_UI_SETTING_CHOICE&&r->choices&&r->choice_count&&r->choice_count<=MP_UI_WORKSPACE_ROWS){v->modal_choice_count=r->choice_count;memcpy(v->modal_choices,r->choices,r->choice_count*sizeof *r->choices);v->modal=MP_UI_WORKSPACE_CHOICE_MODAL;v->choice_action=r->action;v->choice=choice_index(r);snprintf(v->info_title,sizeof v->info_title,"%s",r->label);}
  else if(r->kind==MP_UI_SETTING_SWITCH)event=(mp_ui_component_event){r->action,!r->value};
  else if(r->kind==MP_UI_SETTING_CONFIRM){v->modal=MP_UI_WORKSPACE_CONFIRM_MODAL;v->choice=0;v->choice_action=r->action;v->edit_value=0;snprintf(v->accept_label,sizeof v->accept_label,"%s",r->confirm_accept?r->confirm_accept:"Apply");snprintf(v->info_title,sizeof v->info_title,"%s",r->confirm_title?r->confirm_title:r->label);snprintf(v->info_body,sizeof v->info_body,"%s",r->confirm_message?r->confirm_message:"");}
  else if(r->kind==MP_UI_SETTING_OPEN)event=(mp_ui_component_event){r->action,0};
 }
 if(v->modal)v->repeat_active=0;
 (void)current_rows(v,s,rows);return event;
}
void mp_ui_workspace_preview(struct mp_ui_workspace *v,const char *title,int previous,int next,uint32_t cancel_action,uint32_t keep_action,uint64_t now)
{v->previous_value=previous;v->pending_value=next;v->preview_until=now+8000;v->modal=MP_UI_WORKSPACE_PREVIEW_MODAL;v->choice=0;v->now_ms=now;v->preview_cancel_action=cancel_action;v->preview_keep_action=keep_action;snprintf(v->preview_title,sizeof v->preview_title,"%s",title);}
static void centered(const struct mp_paint *p,const char *text,int x,int cy,unsigned size,uint32_t ink)
{int top,bottom;mp_font_ink_bounds_px(text,size,&top,&bottom);int y=cy-(top+bottom)/2;mp_font_draw_px(&p->surface,x-p->x,y-p->y,size,text,ink);}
static void icon_center(const struct mp_paint *p,const uint8_t *icon,int x,int cy,uint32_t ink)
{
 if(!icon)return;
 icon=mp_style_resolve_icon(icon);
 int top=31,bottom=0;for(unsigned i=0;i<32*32;i++)if(icon[i]>24){if((int)(i/32)<top)top=(int)(i/32);if((int)(i/32)>bottom)bottom=(int)(i/32);}
 mp_button_glyph(&p->surface,x-p->x,cy-(top+bottom+1)/2-p->y,icon,ink);
}
static void fit(const char *s,unsigned px,unsigned max,char *out,size_t bytes)
{
 snprintf(out,bytes,"%s",s?s:"");if(mp_font_width_px(out,px)<=max)return;
 size_t n=strlen(out);while(n){do{--n;}while(n&&((unsigned char)out[n]&0xc0)==0x80);out[n]=0;if(n+4<bytes){strcpy(out+n,"...");if(mp_font_width_px(out,px)<=max)return;out[n]=0;}}
 out[0]=0;
}
static void footer(const struct mp_paint *p,const struct mp_button_legend *defs,unsigned count,uint32_t ink)
{
 if(!count)return;
 mp_ui_layout_item items[3];mp_ui_bounds boxes[3];
 for(unsigned i=0;i<count;i++)items[i]=(mp_ui_layout_item){mp_font_width_px(defs[i].label,21)+66,0,32};
 if(arranged((mp_ui_bounds){0,676,954,32},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_END,items,count,boxes))return;
 for(unsigned i=0;i<count;i++){mp_ui_layout_item parts[]={{24,0,0},{32,0,32},{10,0,0},{mp_font_width_px(defs[i].label,21),0,0}};mp_ui_bounds b[4];
  if(arranged(boxes[i],MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,parts,4,b))return;
  icon_center(p,defs[i].glyph,b[1].x,b[1].y+16,ink);centered(p,defs[i].label,b[3].x,b[3].y+b[3].height/2,21,ink);
 }
}
static void choice_action_footer(const struct mp_ui_workspace *v,const struct mp_paint *p,const mp_ui_component_theme *t,const mp_ui_choice_action *action)
{
 if(!choice_action_active(v,action))return;
 mp_paint_fill(p,(struct mp_ui_rect){0,664,960,56},t->background);
 mp_paint_fill_alpha(p,(struct mp_ui_rect){0,664,960,56},t->recess,232);
 struct mp_button_legend labels[]={{mp_icon_font_mp1_button_y_outline,action->label,NULL},{mp_ui_controls_confirm_glyph(),"Select",NULL},{mp_ui_controls_back_glyph(),"Cancel",NULL}};
 footer(p,labels,3,t->muted);
}
static void info_dialog(struct mp_ui_workspace *v,const struct mp_paint *p,const mp_ui_component_theme *t)
{
 unsigned length=(unsigned)strlen(v->info_body),target=length>90?3:length>45?2:1;
 unsigned w=(unsigned)clamp((int)(mp_font_width_px(v->info_body,24)/target+48),400,820);
 unsigned title_width=mp_font_width_px(v->info_title,30)+48;if(title_width>w)w=title_width>820?820:title_width;
 struct mp_text_layout title,body;mp_text_wrap(v->info_title,w-48,30,2,MP_TEXT_ELLIPSIS,&title);mp_text_wrap(v->info_body,w-48,24,5,MP_TEXT_CLIP,&body);
 if(body.truncated){w=820;mp_text_wrap(v->info_body,w-48,24,5,MP_TEXT_CLIP,&body);}
 unsigned h=24+title.ink_height+16+body.ink_height+24+40+16;mp_ui_bounds panel=panel_bounds((int)w,(int)h);if(!panel.width)return;int x=panel.x,y=panel.y;
 v->info_box=(mp_ui_bounds){x,y,w,h};v->info_lines=body.count;
 mp_paint_fill_alpha(p,(struct mp_ui_rect){0,HEADER_BOTTOM,960,720-HEADER_BOTTOM},t->recess,232);
 mp_paint_fill(p,(struct mp_ui_rect){x,y,w,h},t->panel);mp_paint_fill(p,(struct mp_ui_rect){x,y,w,2},t->divider);
 mp_paint_fill(p,(struct mp_ui_rect){x,y+(int)h-2,w,2},t->divider);
 mp_ui_layout_item blocks[]={{24,0,0},{title.ink_height,0,0},{16,0,0},{body.ink_height,0,0},{24,0,0},{40,0,0},{16,0,0}};mp_ui_bounds content[7];
 if(arranged((mp_ui_bounds){x+24,y,(int)w-48,(int)h},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,blocks,7,content))return;
 for(unsigned i=0;i<title.count;i++)mp_font_draw_px(&p->surface,content[1].x,content[1].y-title.ink_top+(int)(i*title.line_height),30,title.lines[i],t->text);
 for(unsigned i=0;i<body.count;i++)mp_font_draw_px(&p->surface,content[3].x,content[3].y-body.ink_top+(int)(i*body.line_height),24,body.lines[i],t->muted);
 const char *label="Close";unsigned text_width=mp_font_width_px(label,21);mp_ui_layout_item close[]={{32,0,32},{10,0,0},{text_width,0,0}};mp_ui_bounds close_box[3];
 if(arranged(content[5],MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_END,close,3,close_box))return;
 int cy=close_box[1].y+close_box[1].height/2;
 icon_center(p,mp_ui_controls_back_glyph(),close_box[0].x,cy,t->text);centered(p,label,close_box[2].x,cy,21,t->text);

}
static void edit_dialog(struct mp_ui_workspace *v,const struct mp_paint *p,const mp_ui_component_theme *t,const mp_ui_workspace_glyphs *glyphs)
{
 unsigned count=v->modal==MP_UI_WORKSPACE_CHOICE_MODAL?choice_count(v):2u;
 unsigned visible=count>8?8:count,first=v->choice>=visible?v->choice-visible+1:0;if(count>visible&&first>count-visible)first=count-visible;
 int w=580,h=v->modal==MP_UI_WORKSPACE_CHOICE_MODAL?100+(int)visible*58:280;mp_ui_bounds panel=panel_bounds(w,h);if(!panel.width)return;int x=panel.x,y=panel.y;
 mp_paint_fill_alpha(p,(struct mp_ui_rect){0,HEADER_BOTTOM,960,720-HEADER_BOTTOM},t->recess,232);
 mp_paint_fill(p,(struct mp_ui_rect){x,y,(unsigned)w,(unsigned)h},t->panel);
 char title[96];if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL)snprintf(title,sizeof title,"%s",v->preview_title);else snprintf(title,sizeof title,"%s",v->info_title);
 mp_ui_layout_item heading[]={{14,0,0},{52,0,0}};mp_ui_bounds heading_box[2];
 if(arranged((mp_ui_bounds){x+24,y,w-48,h},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,heading,2,heading_box))return;
 centered(p,title,heading_box[1].x,heading_box[1].y+heading_box[1].height/2,27,t->text);
 if(v->modal==MP_UI_WORKSPACE_CHOICE_MODAL){
 mp_ui_layout_item rows[MP_UI_WORKSPACE_ROWS]={0};mp_ui_bounds row_boxes[MP_UI_WORKSPACE_ROWS];for(unsigned i=0;i<visible;i++)rows[i]=(mp_ui_layout_item){52,0,0};
 if(arranged((mp_ui_bounds){x+16,y+74,w-32,h-74},MP_UI_LAYOUT_COLUMN,6,MP_UI_LAYOUT_START,rows,visible,row_boxes))return;
 for(unsigned i=0;i<visible;i++){int cy=row_boxes[i].y+row_boxes[i].height/2;int active=i+first==v->choice;
  if(active)mp_paint_fill(p,(struct mp_ui_rect){row_boxes[i].x,row_boxes[i].y,row_boxes[i].width,row_boxes[i].height},mp_theme_get()->id?mp_theme_color(MP_TC_FOCUS_BG):t->text);
  if(glyphs&&glyphs->choices[i+first])icon_center(p,glyphs->choices[i+first],x+24,cy,active?t->recess:t->text);
  else centered(p,choice_label(v,i+first),x+24,cy,21,active?t->recess:t->text);
 }return;}
 char value[160];if(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL){uint64_t left=v->preview_until>v->now_ms?v->preview_until-v->now_ms:0;snprintf(value,sizeof value,"Reverting in %u seconds.",(unsigned)((left+999)/1000));}
 else if(v->modal==MP_UI_WORKSPACE_CONFIRM_MODAL)snprintf(value,sizeof value,"%s",v->info_body);
 else{int range=v->edit_max-v->edit_min,percentage=range>0?((v->edit_value-v->edit_min)*100+range/2)/range:100;snprintf(value,sizeof value,"%d%%",percentage);}
 if(v->modal==MP_UI_WORKSPACE_CONFIRM_MODAL){
  struct mp_text_layout body;mp_text_wrap(value,(unsigned)w-48,21,3,MP_TEXT_ELLIPSIS,&body);
  for(unsigned i=0;i<body.count;i++)mp_font_draw_px(&p->surface,x+24,y+90-body.ink_top+(int)(i*body.line_height),21,body.lines[i],t->muted);
 }else centered(p,value,x+24,y+118,27,t->muted);
 mp_ui_layout_item buttons[]={{0,1,52},{0,1,52}};mp_ui_bounds button_boxes[2];
 if(arranged((mp_ui_bounds){x+16,y+h-74,w-32,52},MP_UI_LAYOUT_ROW,16,MP_UI_LAYOUT_START,buttons,2,button_boxes))return;
 for(unsigned i=0;i<2;i++){int bx=button_boxes[i].x,cy=button_boxes[i].y+button_boxes[i].height/2;const char *label=i?(v->modal==MP_UI_WORKSPACE_PREVIEW_MODAL?"Keep":v->accept_label[0]?v->accept_label:"Apply"):"Cancel";
  if(i==v->choice)mp_paint_fill(p,(struct mp_ui_rect){bx,cy-26,266,52},t->text);
  centered(p,label,bx+(266-(int)mp_font_width_px(label,21))/2,cy,21,i==v->choice?t->recess:t->text);
 }
}
int mp_ui_workspace_draw_choice_action(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_notes *notes,const char *page_title,const mp_ui_workspace_glyphs *glyphs,const mp_ui_choice_action *action)
{
 if(!v||!s||!s->categories||!s->rows||!s->category_count||s->category_count>MP_UI_WORKSPACE_CATEGORIES||v->category>=s->category_count||!canvas||!canvas->pixels||canvas->width!=960||canvas->height!=720)return -1;
 struct mp_font_surface target={canvas->pixels,canvas->width,canvas->height,canvas->x_stride,canvas->y_stride};
 mp_ui_component_theme defaults=mp_ui_component_default_theme();if(!t)t=&defaults;
 struct mp_paint p={.surface=target},clip;uint32_t ink=t->text,muted=t->muted,cyan=t->accent,dark=t->recess,selection=mp_theme_get()->id?mp_theme_color(MP_TC_FOCUS_BG):ink;
 mp_paint_fill(&p,(struct mp_ui_rect){0,0,960,720},t->background);
 mp_ui_layout_item head[]={{32,0,s->brand_height?s->brand_height:31},{18,0,0},{0,1,30}};mp_ui_bounds header[3];
 if(arranged((mp_ui_bounds){14,0,566,48},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,head,3,header))return -1;
 if(s->brand_rgba)image(&p,header[0].x,header[0].y,s->brand_width,s->brand_height,s->brand_rgba);
 int cap_top,cap_bottom;mp_font_ink_bounds_px("H",30,&cap_top,&cap_bottom);(void)cap_bottom;
 char title[160];fit(s->title,30,(unsigned)header[2].width,title,sizeof title);
 mp_font_draw_px(&p.surface,header[2].x,header[2].y-cap_top,30,title,ink);
 int rail=v->rail_px;mp_ui_layout_item split[]={{(unsigned)rail,0,0},{1,0,0},{GUTTER,0,0},{0,1,0},{GUTTER,0,0}};mp_ui_bounds panes[5];
 if(arranged((mp_ui_bounds){0,TOP,960,BOTTOM-TOP},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,split,5,panes))return -1;
 int x=panes[3].x,w=panes[3].width;
 if(mp_paint_clip(&p,(struct mp_ui_rect){0,TOP,(unsigned)rail,BOTTOM-TOP},&clip))for(unsigned i=0;i<s->category_count;i++){
  int height=(int)category_height(s->category_count);int y=mp_ui_workspace_category_top(i,s->category_count),cy=y+height/2,active=i==v->category&&v->categories;
  if(active)panel(&clip,(struct mp_ui_rect){GUTTER,y,(unsigned)rail-GUTTER*2,(unsigned)height},selection);
  icon_center(&clip,s->categories[i].icon,14,cy,active?dark:i==v->category?cyan:muted);
  if(rail>72)centered(&clip,s->categories[i].label,64,cy,21,active?dark:ink);
 }
 mp_paint_fill(&p,(struct mp_ui_rect){rail,TOP,1,BOTTOM-TOP},t->divider);
 mp_ui_layout_item section[]={{PAD,0,0},{32,0,32},{12,0,0},{0,1,0},{PAD,0,0}};mp_ui_bounds section_boxes[5];
 if(arranged((mp_ui_bounds){x,TOP,w,44},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,section,5,section_boxes))return -1;
 icon_center(&p,s->categories[v->category].icon,section_boxes[1].x,section_boxes[1].y+16,muted);
 char label[160];fit(page_title?page_title:v->advanced?"Advanced":s->categories[v->category].label,27,(unsigned)w-60,label,sizeof label);centered(&p,label,section_boxes[3].x,section_boxes[3].y+section_boxes[3].height/2,27,muted);
 struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS];unsigned n=current_rows(v,s,rows),selected=v->selected[v->category][v->advanced],scroll=v->scroll[v->category][v->advanced];
 int has_footer=notes&&notes->footer.text&&*notes->footer.text;unsigned visible=has_footer?7:MP_UI_WORKSPACE_VISIBLE;int content_bottom=has_footer?578:BOTTOM;
 if(selected>=scroll+visible)scroll=selected-visible+1;
 if(selected<scroll)scroll=selected;
 if(n<=visible)scroll=0;else if(scroll>n-visible)scroll=n-visible;v->scroll[v->category][v->advanced]=scroll;
 if(mp_paint_clip(&p,(struct mp_ui_rect){x,ROW_TOP,(unsigned)w,content_bottom-ROW_TOP},&clip))for(unsigned i=scroll;i<n&&i<scroll+visible;i++){
  int y=mp_ui_workspace_row_top(i-scroll);if(mp_ui_setting_paint(canvas,(mp_ui_bounds){x,y,w,ROW_HEIGHT},&rows[i],t,!v->categories&&i==selected,notes?&notes->rows[i]:NULL,glyphs?glyphs->rows[i]:NULL))return -1;
 }
 if(n>visible){unsigned track=content_bottom-ROW_TOP,thumb=track*visible/n;int y=ROW_TOP+(int)((track-thumb)*scroll/(n-visible));mp_paint_fill(&p,(struct mp_ui_rect){958,ROW_TOP,2,track},t->divider);mp_paint_fill(&p,(struct mp_ui_rect){958,y,2,thumb},muted);}
 if(has_footer){mp_ui_layout_item item={72,0,0};mp_ui_bounds box;if(arranged((mp_ui_bounds){x+PAD,584,(unsigned)w-PAD*2,72},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_START,&item,1,&box))return -1;struct mp_text_layout body;mp_text_wrap(notes->footer.text,box.width,21,3,MP_TEXT_ELLIPSIS,&body);for(unsigned i=0;i<body.count;i++)centered(&p,body.lines[i],box.x,box.y+12+(int)i*24,21,notes->footer.color?notes->footer.color:muted);}
 struct mp_button_legend legends[3];unsigned count=0;const char *help=mp_ui_workspace_info(v,s);
 if(help&&*help)legends[count++]=(struct mp_button_legend){mp_icon_font_mp1_button_y_outline,"Info",NULL};
 if(v->categories||(n&&rows[selected].kind!=MP_UI_SETTING_READ&&!mp_ui_setting_disabled(rows[selected].kind)))legends[count++]=(struct mp_button_legend){mp_ui_controls_confirm_glyph(),v->categories?"Open":rows[selected].kind==MP_UI_SETTING_SWITCH?"Toggle":rows[selected].kind==MP_UI_SETTING_OPEN||rows[selected].kind==MP_UI_SETTING_ADVANCED||rows[selected].kind==MP_UI_SETTING_CONFIRM?"Open":"Change",NULL};
 legends[count++]=(struct mp_button_legend){mp_ui_controls_back_glyph(),"Back",NULL};if(mp_ui_button_hints())footer(&p,legends,count,muted);
 if(v->modal==MP_UI_WORKSPACE_INFO_MODAL)info_dialog(v,&p,t);else if(v->modal)edit_dialog(v,&p,t,glyphs);
 choice_action_footer(v,&p,t,action);
 return 0;
}

int mp_ui_workspace_draw_glyphs(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_notes *notes,const char *page_title,const mp_ui_workspace_glyphs *glyphs)
{return mp_ui_workspace_draw_choice_action(v,s,t,canvas,notes,page_title,glyphs,NULL);}

int mp_ui_workspace_draw_page(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_notes *notes,const char *page_title)
{return mp_ui_workspace_draw_glyphs(v,s,t,canvas,notes,page_title,NULL);}

int mp_ui_workspace_draw_noted(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_notes *notes)
{return mp_ui_workspace_draw_page(v,s,t,canvas,notes,NULL);}

int mp_ui_workspace_draw(struct mp_ui_workspace *v,const mp_ui_workspace_config *s,const mp_ui_component_theme *t,const mp_ui_canvas *canvas)
{return mp_ui_workspace_draw_noted(v,s,t,canvas,NULL);}

mp_ui_component_theme mp_ui_component_default_theme(void){const uint32_t *c=mp_theme_get()->colors;return (mp_ui_component_theme){c[MP_TC_BACKGROUND],c[MP_TC_PANEL],c[MP_TC_TEXT],c[MP_TC_TITLE],c[MP_TC_ACCENT],c[MP_TC_BORDER],c[MP_TC_TRACK],c[MP_TC_FOCUS_TEXT]};}

int mp_ui_dialog_open(mp_ui_dialog *dialog,const mp_ui_dialog_config *c)
{
 if(!dialog||!c||!c->title||c->kind==MP_UI_WORKSPACE_NO_MODAL||(unsigned)c->kind>MP_UI_WORKSPACE_CONFIRM_MODAL||c->kind==MP_UI_WORKSPACE_PREVIEW_MODAL)return -1;
 if(c->kind==MP_UI_WORKSPACE_CHOICE_MODAL){if(!c->choices||!c->choice_count||c->choice_count>MP_UI_WORKSPACE_ROWS)return -1;for(unsigned i=0;i<c->choice_count;i++)if(!c->choices[i].label||!*c->choices[i].label)return -1;}
 if(strlen(c->title)>=96||(c->message&&strlen(c->message)>=160)||(c->accept&&strlen(c->accept)>=32))return -1;
 if(c->kind==MP_UI_WORKSPACE_SLIDER_MODAL&&(c->minimum<0||c->maximum>65535||c->minimum>c->maximum||c->step<1||c->value<c->minimum||c->value>c->maximum))return -1;
 mp_ui_workspace_init(&dialog->state);struct mp_ui_workspace *v=&dialog->state;v->modal=c->kind;v->choice_action=c->accept_action;v->dialog_cancel_action=c->cancel_action;
 v->edit_value=c->value;v->edit_min=c->minimum;v->edit_max=c->maximum;v->edit_step=c->step;
 snprintf(v->info_title,sizeof v->info_title,"%s",c->title);snprintf(v->info_body,sizeof v->info_body,"%s",c->message?c->message:"");snprintf(v->accept_label,sizeof v->accept_label,"%s",c->accept?c->accept:"Apply");
 if(c->kind==MP_UI_WORKSPACE_CHOICE_MODAL){v->modal_choice_count=c->choice_count;memcpy(v->modal_choices,c->choices,c->choice_count*sizeof *c->choices);for(unsigned i=0;i<c->choice_count;i++)if(c->choices[i].value==c->value)v->choice=i;}
 return 0;
}
mp_ui_component_event mp_ui_dialog_key(mp_ui_dialog *d,enum mp_ui_workspace_key key,uint64_t now){return d&&d->state.modal?modal_key(&d->state,key,now):(mp_ui_component_event){0,0};}
int mp_ui_dialog_active(const mp_ui_dialog *d){return d&&d->state.modal;}
int mp_ui_dialog_draw_choice_action(mp_ui_dialog *d,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_choice_action *action)
{
 if(!d||!d->state.modal||!canvas||!canvas->pixels||canvas->width!=960||canvas->height!=720)return -1;
 mp_ui_component_theme defaults=mp_ui_component_default_theme();if(!t)t=&defaults;
 struct mp_paint p={.surface={canvas->pixels,canvas->width,canvas->height,canvas->x_stride,canvas->y_stride}};
 if(d->state.modal==MP_UI_WORKSPACE_INFO_MODAL)info_dialog(&d->state,&p,t);else edit_dialog(&d->state,&p,t,NULL);choice_action_footer(&d->state,&p,t,action);return 0;
}

int mp_ui_dialog_draw(mp_ui_dialog *d,const mp_ui_component_theme *t,const mp_ui_canvas *canvas)
{return mp_ui_dialog_draw_choice_action(d,t,canvas,NULL);}
mp_ui_component_event mp_ui_dialog_key_choice_action(mp_ui_dialog *d,enum mp_ui_workspace_key key,uint64_t now,const mp_ui_choice_action *action)
{return d&&d->state.modal?mp_ui_workspace_key_choice_action(&d->state,NULL,key,now,action):(mp_ui_component_event){0,0};}

int mp_ui_setting_paint(const mp_ui_canvas *canvas,mp_ui_bounds bounds,const struct mp_ui_setting_row *r,const mp_ui_component_theme *t,int active,const mp_ui_workspace_note *note,const uint8_t *value_glyph)
{
 if(!canvas||!canvas->pixels||!r||bounds.width<32||bounds.height<1)return -1;
 mp_ui_component_theme defaults=mp_ui_component_default_theme();if(!t)t=&defaults;
 struct mp_font_surface target={canvas->pixels,canvas->width,canvas->height,canvas->x_stride,canvas->y_stride};struct mp_paint p={.surface=target},clip;
 if(!mp_paint_clip(&p,(struct mp_ui_rect){bounds.x,bounds.y,(unsigned)bounds.width,(unsigned)bounds.height},&clip))return 0;
 int x=bounds.x,y=bounds.y,w=bounds.width,row_height=bounds.height,cy=y+row_height/2;char label[160];
 uint32_t ink=t->text,muted=t->muted,cyan=t->accent,dark=t->recess,selection=mp_theme_get()->id?mp_theme_color(MP_TC_FOCUS_BG):ink;
 int disabled=mp_ui_setting_disabled(r->kind);enum mp_ui_setting_kind kind=r->kind==MP_UI_SETTING_DISABLED_SWITCH?MP_UI_SETTING_SWITCH:r->kind==MP_UI_SETTING_DISABLED_SLIDER?MP_UI_SETTING_SLIDER:r->kind;uint32_t disabled_ink=active?mp_pixel_blend(dark,ink,80):mp_pixel_blend(muted,t->background,100);uint32_t color=disabled?disabled_ink:active?dark:ink,value_color=disabled?disabled_ink:active?dark:muted;
  if(active)panel(&clip,(struct mp_ui_rect){x,y,(unsigned)w,row_height},selection);
  
  int reserve=value_glyph?48:kind==MP_UI_SETTING_SWITCH?82:kind==MP_UI_SETTING_SLIDER?clamp(176+(int)mp_font_width_px(r->text,21),246,380):clamp((int)mp_font_width_px(r->text,21)+40,40,330);
  unsigned note_width=note&&note->text&&kind==MP_UI_SETTING_SWITCH?mp_font_width_px(note->text,21):0;
  if(note_width)reserve+=clamp((int)note_width,0,w/2)+16;
  mp_ui_layout_item row_parts[]={{PAD,0,0},{0,1,0},{(unsigned)reserve,0,0},{PAD,0,0}};mp_ui_bounds row_boxes[4];
  if(arranged((mp_ui_bounds){x,y,w,row_height},MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,row_parts,4,row_boxes))return -1;
  fit(r->label,21,(unsigned)clamp(row_boxes[1].width,32,w),label,sizeof label);centered(&clip,label,row_boxes[1].x,cy,21,color);
  if(kind==MP_UI_SETTING_SWITCH){mp_ui_layout_item track={66,0,28};mp_ui_bounds track_box;
   if(arranged(row_boxes[2],MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_END,&track,1,&track_box))return -1;
   int sx=track_box.x;mp_paint_fill(&clip,(struct mp_ui_rect){sx,cy-14,66,28},active?t->divider:t->panel);mp_ui_layout_item knob={24,0,20};mp_ui_bounds knob_box;
   if(note_width){fit(note->text,21,(unsigned)reserve-98,label,sizeof label);uint32_t note_ink=active&&note->selected_color?note->selected_color:note->color?note->color:muted;centered(&clip,label,sx-16-(int)mp_font_width_px(label,21),cy,21,note_ink);}
   if(arranged((mp_ui_bounds){sx+4,cy-14,58,28},MP_UI_LAYOUT_ROW,0,r->value?MP_UI_LAYOUT_END:MP_UI_LAYOUT_START,&knob,1,&knob_box))return -1;
   mp_paint_fill(&clip,(struct mp_ui_rect){knob_box.x,knob_box.y,knob_box.width,knob_box.height},disabled?disabled_ink:r->value?cyan:muted);}
  else if(kind==MP_UI_SETTING_SLIDER){mp_ui_layout_item slider[]={{16,0,0},{144,0,6},{0,1,0},{mp_font_width_px(r->text,21),0,0}};mp_ui_bounds slider_boxes[4];
   if(arranged(row_boxes[2],MP_UI_LAYOUT_ROW,0,MP_UI_LAYOUT_START,slider,4,slider_boxes))return -1;
   int sx=slider_boxes[1].x,range=r->maximum-r->minimum,length=range>0?(r->value-r->minimum)*144/range:144; /* fill from the minimum (T129) */mp_paint_fill(&clip,(struct mp_ui_rect){sx,cy-3,144,6},t->track);if(length>0)mp_paint_fill(&clip,(struct mp_ui_rect){sx,cy-3,(unsigned)length,6},disabled?disabled_ink:active?dark:cyan);mp_paint_fill(&clip,(struct mp_ui_rect){sx+length-3,cy-8,6,16},disabled?disabled_ink:active?dark:cyan);centered(&clip,r->text,slider_boxes[3].x,cy,21,color);}
  else if(value_glyph)icon_center(&clip,value_glyph,x+w-PAD-32,cy,value_color);
  else{int arrow=r->kind==MP_UI_SETTING_OPEN||r->kind==MP_UI_SETTING_ADVANCED||r->kind==MP_UI_SETTING_CONFIRM;fit(r->text,21,(unsigned)(reserve-16),label,sizeof label);centered(&clip,label,x+w-PAD-(arrow?30:0)-(int)mp_font_width_px(label,21),cy,21,value_color);if(arrow)centered(&clip,">",x+w-PAD-(int)mp_font_width_px(">",21),cy,21,value_color);}
 return 0;
}

int mp_ui_workspace_draw_overlays(struct mp_ui_workspace *v,const mp_ui_component_theme *t,const mp_ui_canvas *canvas,const mp_ui_workspace_glyphs *glyphs,const mp_ui_choice_action *action){
 if(!v||!canvas||!canvas->pixels)return -1;
 mp_ui_component_theme defaults=mp_ui_component_default_theme();if(!t)t=&defaults;
 struct mp_paint p={.surface={canvas->pixels,canvas->width,canvas->height,canvas->x_stride,canvas->y_stride}};
 if(v->modal==MP_UI_WORKSPACE_INFO_MODAL)info_dialog(v,&p,t);else if(v->modal)edit_dialog(v,&p,t,glyphs);choice_action_footer(v,&p,t,action);return 0;
}
