/* SPDX-License-Identifier: GPL-2.0-only */
#include "../sdk/include/minpocket.h"
#include "../button-prompts-app.h"
#include <stdlib.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
static void text(mp_client *app,int y,unsigned size,const char *message,uint32_t color)
{mp_client_text(app,50,y,size,message,color);}

int main(int argc,char **argv)
{
 (void)argc;const char *id=getenv("MP_APP_ID");if(!id)id=argc>1?argv[1]:"tasks";mp_client *app=mp_client_open(0);if(!app)return 1;
 int progress=-1,dirty=1;unsigned input_count=0;uint64_t started=mp_client_now_ms(),next=0;
 for(;;){
  mp_event event;int rc=mp_client_poll(app,&event,100);if(rc<0)break;
  if(rc){
   if(event.type==MP_EVENT_FOCUS)dirty=1;
   if(event.type==MP_EVENT_QUIT)break;
   if(event.type==MP_EVENT_INPUT&&event.a==EV_KEY&&event.c==1){
    ++input_count;dirty=1;
    if(event.b==BTN_EAST){started=mp_client_now_ms();progress=0;}
    if(event.b==BTN_SOUTH)break;
   }
  }
  uint64_t now=mp_client_now_ms();
  /* A diagnostic timer: progress keeps advancing when hidden. No scraping. */
  if(now>=next){next=now+1000;int value=(int)((now-started)/1000);if(value>100)value=100;
   if(value!=progress){progress=value;mp_client_progress(app,progress,"Tasks");dirty=1;}
  }
  uint32_t *pixels=dirty?mp_client_begin_frame(app):NULL;
  if(pixels){
   for(unsigned i=0;i<(MP_WIDTH*MP_HEIGHT);i++)pixels[i]=0x24283b;
   text(app,100,36,!strcmp(id,"tasks")?"Background tasks":"Session diagnostic",0x7dcfff);
   text(app,180,22,"Activity continues when this app is hidden.",0xc0caf5);
   char label[128];snprintf(label,sizeof label,"Progress %d%%   Controller events %u",progress,input_count);text(app,250,22,label,0x7aa2f7);
   const struct mp_button_legend legends[]={
    {mp_icon_font_mp1_button_a_outline,"Restart task",NULL},
    {mp_icon_font_mp1_button_b_outline,"Close",NULL},
    {mp_icon_font_mp1_button_function_outline,"Double-tap to switch",NULL},
   };
   mp_app_button_footer(app,pixels,legends,3,0xc0caf5);
   for(int y=400;y<422;y++)for(int x=50;x<850;x++)pixels[y*MP_WIDTH+x]=x<50+progress*8?0x7dcfff:0x414868;
   if(!mp_client_present(app))dirty=0;
  }
 }
 mp_client_close(app);return 0;
}
