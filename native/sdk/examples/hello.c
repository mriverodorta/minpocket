/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket.h"
#include <stdio.h>
int main(void)
{
 mp_client *app=mp_client_open(0);if(!app)return 1;
 mp_client_subscribe(app,"system.*");mp_client_tray_text(app,0,"C",1);int dirty=1;
 for(;;){mp_event event;int rc=mp_client_poll(app,&event,250);if(rc<0|| (rc&&event.type==MP_EVENT_QUIT))break;
  if(rc&&event.type==MP_EVENT_FOCUS)dirty=1;
  if(rc&&event.type==MP_EVENT_INPUT){printf("input=%d,%d,%d\n",event.a,event.b,event.c);fflush(stdout);if(event.a==1&&event.b==304&&event.c==1)mp_client_home(app);}
  if(dirty&&mp_client_begin_frame(app)){mp_client_clear(app,0x24283b);mp_client_rect(app,80,120,800,480,0x414868);mp_client_rect(app,120,160,720,80,0x7dcfff);mp_client_rect(app,120,280,480,40,0x7aa2f7);mp_client_rect(app,120,360,640,40,0x9d7cd8);mp_client_text(app,130,185,30,"MinPocket / C",0x24283b);mp_client_text(app,120,460,21,"B returns Home. Double-tap M switches apps.",0xc0caf5);if(!mp_client_present(app))dirty=0;}
 }
 mp_client_close(app);return 0;
}
