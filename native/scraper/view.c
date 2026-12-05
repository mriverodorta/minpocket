#include "../sdk/include/minpocket-controls.h"
/* SPDX-License-Identifier: GPL-2.0-only */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#include "../sdk/include/minpocket-document.h"
#pragma GCC diagnostic pop
#include "ui.h"
#include "../button-prompts-app.h"
#include "../button-prompts-extended.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GROW CLAY_SIZING_GROW(0)
#define FIXED(n) CLAY_SIZING_FIXED(n)
#define BG mp_theme_color(MP_TC_BACKGROUND)
#define INK mp_theme_color(MP_TC_TEXT)
#define MUTED mp_theme_color(MP_TC_MUTED)
#define CYAN mp_theme_color(MP_TC_ACCENT)
#define LINE mp_theme_color(MP_TC_BORDER)
struct item {char text[512],value[256];unsigned kind,focus,checked,disabled;};
struct ss_view {mp_ui_document *document;unsigned failed,used;struct item items[24];};
enum {TITLE,ROW,SWITCH,CHECK,RADIO,FIELD,ACTION,NOTE,PROGRESS};
struct ss_view *ss_view_open(void){struct ss_view *v=calloc(1,sizeof *v);if(v)v->document=mp_ui_document_create(160,256);if(v&&!v->document){free(v);v=NULL;}return v;}
void ss_view_close(struct ss_view *v){if(v){mp_ui_document_destroy(v->document);free(v);}}
static void item(struct ss_view *v,unsigned kind,unsigned height,const char *text,const char *value,int focus,int checked,int disabled){
 if(v->used>=sizeof v->items/sizeof *v->items){v->failed=1;return;}if(kind!=TITLE&&kind!=NOTE&&height>12)height=height*mp_theme_metric(MP_TM_FORM_ROW)/72;struct item *i=&v->items[v->used++];*i=(struct item){.kind=kind,.focus=focus,.checked=checked,.disabled=disabled};snprintf(i->text,sizeof i->text,"%s",text?text:"");snprintf(i->value,sizeof i->value,"%s",value?value:"");
 CLAY({.layout={.sizing={GROW,FIXED(height)}},.custom={.customData=i}}){}
}
static void gap(unsigned h){CLAY({.layout={.sizing={GROW,FIXED(h)}}}){}}
static void text(mp_client *app,int x,int y,unsigned height,const char *value,unsigned width,uint32_t color)
{char buffer[512];snprintf(buffer,sizeof buffer,"%s",value?value:"");size_t n=strlen(buffer);while(n&&mp_client_text_width(buffer,height)>width){do{n--;}while(n&&((unsigned char)buffer[n]&0xc0)==0x80);buffer[n]=0;}mp_client_text(app,x,y,height,buffer,color);}
static void custom(const mp_ui_canvas *canvas,mp_ui_bounds b,void *payload,uint32_t color,void *context)
{(void)color;(void)context;const struct item *i=payload;mp_ui_form_item item={i->kind,i->text,i->value,i->focus,i->checked,i->disabled};mp_ui_form_paint(canvas,b,&item);}
static int has_system(const struct ss_ui *u,unsigned id){if(u->options.all_systems)return 1;for(unsigned i=0;i<u->options.systems_count;i++)if(u->options.systems[i]==id)return 1;return 0;}
static void other_value(const struct ss_ui *u,unsigned i,char value[256],unsigned *toggle,unsigned *checked){
 static const char *regions[]={"USA","Europe","Japan","Worldwide"},*languages[]={"English","Spanish","French","German","Italian"};*toggle=0;*checked=0;
 switch(i){case 0:snprintf(value,256,"%s",regions[u->options.region%4]);break;case 1:snprintf(value,256,"%s",languages[u->options.language%5]);break;case 2:snprintf(value,256,"%u",u->options.retries);break;case 3:snprintf(value,256,"%u seconds",u->options.retry_seconds);break;case 4:snprintf(value,256,"%u MiB",u->options.hash_max_mib);break;default:*toggle=1;*checked=i==5?u->options.replace:i==6?u->options.hash_search:i==7?u->options.metadata_names:u->options.fallback_regions;}
}
int ss_view_draw(struct ss_view *v,const struct ss_ui *u,mp_client *app,uint32_t *pixels){
 if(!v||!u||!pixels)return -1;v->failed=v->used=0;if(mp_ui_document_begin(v->document,MP_WIDTH,MP_HEIGHT))return -1;
 CLAY({.layout={.sizing={FIXED(MP_WIDTH),FIXED(MP_HEIGHT)},.padding={(uint16_t)mp_theme_metric(MP_TM_FORM_PAD),(uint16_t)mp_theme_metric(MP_TM_FORM_PAD),80,76},.layoutDirection=CLAY_TOP_TO_BOTTOM}}){
  if(!u->ready)item(v,TITLE,64,"Loading...",NULL,0,0,0);
  else if(u->page==SS_ACCOUNT){
   item(v,TITLE,64,u->status.user[0]?"Account":"Welcome",NULL,0,0,0);
   item(v,ROW,56,"Connect your ScreenScraper.fr account.",NULL,0,0,0);gap(24);
   item(v,FIELD,80,"Username",u->user[0]?u->user:"Enter username",u->selected==0,0,!u->user[0]);
   item(v,FIELD,80,"Password",u->password[0]||u->status.user[0]?"********":"Enter password",u->selected==1,0,!u->password[0]&&!u->status.user[0]);gap(24);
   item(v,ACTION,64,u->status.account==MP_SS_ACCOUNT_TESTING?"Testing connection...":"Test connection",NULL,u->selected==2,1,0);
  }else if(u->page==SS_HOME){
   item(v,TITLE,64,"Scrape your library",NULL,0,0,0);
   char selected[64],content[64],preferences[256];unsigned toggled,checked;
   if(u->options.all_systems)snprintf(selected,sizeof selected,"All %u systems",u->status.system_count);else snprintf(selected,sizeof selected,"%u selected",u->options.systems_count);
   snprintf(content,sizeof content,"%u selected",(unsigned)__builtin_popcount(u->options.content));other_value(u,0,preferences,&toggled,&checked);
   const char *values[]={ss_filters[u->options.filter<6?u->options.filter:0],selected,content,preferences,u->status.account==MP_SS_ACCOUNT_CONNECTED?"Connected":u->status.account==MP_SS_ACCOUNT_NONE?"Not configured":"Saved"};
   const char *labels[]={"Scrape these games","Scrape these systems","Content settings","Other settings","Account"};
   for(unsigned i=0;i<5;i++)item(v,ROW,72,labels[i],values[i],u->selected==i,0,0);gap(16);
   CLAY({.layout={.sizing={GROW,FIXED(96)},.childAlignment={.y=CLAY_ALIGN_Y_BOTTOM}}}){
    CLAY({.layout={.sizing={GROW,FIXED(96)},.layoutDirection=CLAY_TOP_TO_BOTTOM}}){char summary[96];snprintf(summary,sizeof summary,"%u games",u->status.matching);item(v,ACTION,48,summary,NULL,0,0,0);}
    CLAY({.layout={.sizing={FIXED(300),FIXED(56)}}}){item(v,ACTION,56,u->status.state==MP_SCRAPE_RUNNING||u->status.state==MP_SCRAPE_PAUSED?"View job":"Start scraping",NULL,u->selected==5,1,0);}
   }
  }else if(u->page==SS_FILTER){
   item(v,TITLE,64,"Scrape these games",NULL,0,0,0);for(unsigned i=0;i<6;i++)item(v,RADIO,70,ss_filters[i],NULL,u->selected==i,u->options.filter==i,i==MP_SS_FAVORITES||i==MP_SS_FOLDERS);
  }else if(u->page==SS_SYSTEMS){
   item(v,TITLE,64,"Scrape these systems",NULL,0,0,0);unsigned first=u->selected>5?u->selected-5:0;
   if(!u->status.system_count)item(v,ROW,70,u->status.library_available?"No supported systems found":"Library unavailable",NULL,0,0,0);
   for(unsigned i=first;i<u->status.system_count&&i<first+6;i++){char value[64];snprintf(value,sizeof value,"%u games",u->status.systems[i].count);item(v,CHECK,70,u->status.systems[i].name,value,u->selected==i,has_system(u,u->status.systems[i].id),0);}
  }else if(u->page==SS_CONTENT){
   item(v,TITLE,64,"Content settings",NULL,0,0,0);for(unsigned i=0;i<MP_SS_CONTENT_COUNT;i++)item(v,SWITCH,52,ss_content_names[i],NULL,u->selected==i,!!(u->options.content&ss_content_bits[i]),0);
  }else if(u->page==SS_OTHER){
   item(v,TITLE,64,"Other settings",NULL,0,0,0);unsigned first=u->selected>6?u->selected-6:0;
   for(unsigned i=first;i<9&&i<first+7;i++){char value[256]="";unsigned toggle,checked;other_value(u,i,value,&toggle,&checked);item(v,toggle?SWITCH:ROW,56,ss_other_names[i],value,u->selected==i,checked,0);}
  }else{
   const char *title=u->status.state==MP_SCRAPE_PAUSED?"Scraping paused":u->status.state==MP_SCRAPE_FINISHED?"Scraping complete":u->status.state==MP_SCRAPE_CANCELLED?"Job cancelled":u->status.state==MP_SCRAPE_ERROR?"Scraping needs attention":"Scraping your library";
   item(v,TITLE,64,title,NULL,0,0,0);item(v,ROW,70,u->status.title,NULL,0,0,0);item(v,ROW,60,u->status.stage,NULL,0,0,0);gap(24);
   char value[80];snprintf(value,sizeof value,"%u",u->status.percent);item(v,PROGRESS,12,NULL,value,0,0,0);gap(12);snprintf(value,sizeof value,"%u / %u games",u->status.done,u->status.total);item(v,ROW,60,value,NULL,0,0,0);gap(24);
   item(v,ACTION,60,u->status.state==MP_SCRAPE_RUNNING?"Pause scraping":u->status.state==MP_SCRAPE_PAUSED?"Resume scraping":"Start scraping",NULL,u->selected==0,1,0);
   if(u->status.state==MP_SCRAPE_RUNNING||u->status.state==MP_SCRAPE_PAUSED)item(v,ACTION,60,"Cancel job",NULL,u->selected==1,0,0);
  }
 }
 mp_client_clear(app,BG);mp_ui_canvas canvas={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};if(mp_ui_document_end(v->document,&canvas,custom,NULL))return -1;
 if(u->page==SS_OTHER||(u->status.system_count>6&&u->page==SS_SYSTEMS)){unsigned count=u->page==SS_OTHER?9:u->status.system_count,shown=u->page==SS_OTHER?7:6,h=u->page==SS_OTHER?392:420;int thumb=(int)(h*shown/count),top=(int)((h-thumb)*u->selected/(count-1));mp_client_rect(app,926,144,2,h,LINE);mp_client_rect(app,926,144+top,2,thumb,CYAN);}
 const char *notice=u->notice[0]?u->notice:u->status.message;
 uint32_t notice_color=u->notice[0]||u->status.state==MP_SCRAPE_ERROR||(u->page==SS_ACCOUNT&&u->status.account==MP_SS_ACCOUNT_ERROR)?mp_theme_color(MP_TC_DANGER):u->status.state==MP_SCRAPE_FINISHED?mp_theme_color(MP_TC_SUCCESS):u->status.state==MP_SCRAPE_PAUSED?mp_theme_color(MP_TC_WARNING):MUTED;
 if(notice[0])text(app,32,630,14,notice,896,notice_color);
 struct mp_button_legend legends[4];unsigned count=0;
#define LEGEND(key,label) (struct mp_button_legend){mp_icon_font_mp1_button_##key##_outline,label,NULL}
 if(u->page==SS_SYSTEMS&&u->status.system_count){legends[count++]=LEGEND(x,"Select all");legends[count++]=LEGEND(y,"Select none");}
 legends[count++]=(struct mp_button_legend){mp_ui_controls_back_glyph(),u->page==SS_HOME?"Exit":u->page==SS_ACCOUNT&&!u->status.user[0]?"Cancel":"Back",NULL};
 const char *accept=u->page==SS_CONTENT||u->page==SS_SYSTEMS?"Toggle":u->page==SS_ACCOUNT&&u->selected<2?"Edit":"Choose";
 if(!(u->page==SS_ACCOUNT&&u->status.account==MP_SS_ACCOUNT_TESTING)&&!(u->page==SS_SYSTEMS&&!u->status.system_count))legends[count++]=(struct mp_button_legend){mp_ui_controls_confirm_glyph(),accept,NULL};
 mp_app_button_footer(app,pixels,legends,count,MUTED);
 return v->failed?-1:0;
}
