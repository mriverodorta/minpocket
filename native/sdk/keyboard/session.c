/* SPDX-License-Identifier: GPL-2.0-only */
#include "internal.h"
#include "../include/minpocket-controls.h"
#include "../modal.h"
#include <errno.h>
#include <linux/input.h>
#include <stdlib.h>
#include <string.h>
struct binding {
 mp_keyboard *keyboard;
 mp_client *client;
 unsigned serial,paste;
 mp_keyboard_clipboard_fn previous;
 void *previous_context;
};
static int clipboard(void *context,const char *text)
{
 struct binding *b=context;
 /* Keep shared-runtime request IDs outside the ordinary app request range. */
 unsigned serial=0x80000000u|(++b->serial&0x7fffffffu);
 int rc=mp_client_system_request(b->client,serial,text?MP_SYSTEM_CLIPBOARD_SET:MP_SYSTEM_CLIPBOARD_GET,0,text,text?strlen(text):0);
 if(!rc&&!text)b->paste=serial;
 return rc;
}
static int active(void *context){return mp_keyboard_active(((struct binding *)context)->keyboard);}
static int event(void *context,const mp_event *e,uint64_t now)
{
 struct binding *b=context;
 if(e->type==MP_EVENT_SYSTEM_REPLY&&(e->serial&0x80000000u)&&
    (e->b==MP_SYSTEM_CLIPBOARD_GET||e->b==MP_SYSTEM_CLIPBOARD_SET)){
  if(e->b==MP_SYSTEM_CLIPBOARD_GET&&e->serial==b->paste){
   char text[MP_SYSTEM_DATA_MAX+1];int n=mp_client_system_data(b->client,text,sizeof text-1);
   if(!e->a&&n>=0){text[n]=0;mp_keyboard_paste(b->keyboard,text);}else mp_keyboard_paste(b->keyboard,NULL);
   volatile char *p=text;for(size_t i=0;i<sizeof text;i++)p[i]=0;
   b->paste=0;
  }
  return 1;
 }
 (void)mp_keyboard_handle_event(b->keyboard,e,now);
 return 0;
}
static int wait(void *context,uint64_t now){return mp_keyboard_wait(((struct binding *)context)->keyboard,now);}
static int tick(void *context,uint64_t now){return mp_keyboard_tick(((struct binding *)context)->keyboard,now);}
static void draw(void *context,uint32_t *pixels){mp_keyboard_draw(((struct binding *)context)->keyboard,pixels);}
static void suspend(void *context){mp_keyboard_suspend(((struct binding *)context)->keyboard);}
static void detached(void *context)
{
 struct binding *b=context;mp_keyboard *k=b->keyboard;
 mp_keyboard_suspend(k);mp_keyboard_clipboard(k,b->previous,b->previous_context);
 k->binding=NULL;k->unbind=NULL;free(b);
}
static void unbind(void *context){struct binding *b=context;(void)mp_client_modal_set(b->client,NULL,NULL);}
int mp_keyboard_attach(mp_keyboard *k,mp_client *client)
{
 if(!k||!client||k->binding){errno=EINVAL;return -1;}
 struct binding *b=calloc(1,sizeof *b);if(!b)return -1;
 b->keyboard=k;b->client=client;b->previous=k->shared_clipboard;b->previous_context=k->clipboard_context;
 static const struct mp_modal_ops ops={active,event,wait,tick,draw,suspend,detached};
 if(mp_client_modal_set(client,&ops,b)){free(b);return -1;}
 k->binding=b;k->unbind=unbind;mp_keyboard_clipboard(k,clipboard,b);return 0;
}
