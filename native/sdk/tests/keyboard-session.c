/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../include/minpocket-keyboard.h"
#include "../include/minpocket-controls.h"
#include "../include/minpocket-keyboard-settings.h"
#include "../../session/protocol.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
static int peer;
static unsigned app_buttons,accepted_count;
static char accepted_text[256];
static mp_client *client;
static mp_keyboard *keyboard;
static const char *accepted(void *context,const char *const *values,unsigned count)
{(void)context;assert(count==1);accepted_count++;snprintf(accepted_text,sizeof accepted_text,"%s",values[0]);return NULL;}
static void emit(unsigned type,int a,int b,int c)
{
 struct mp_packet packet={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=type,.a=a,.b=b,.c=c};
 assert(send(peer,&packet,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);
}
static void drain(void)
{
 mp_event event;int rc;unsigned count=0;
 while((rc=mp_client_poll(client,&event,0))==1){assert(++count<512);if(event.type==MP_EVENT_INPUT)app_buttons++;}
 assert(!rc);
}
static void delay(unsigned ms)
{struct timespec t={ms/1000,(long)(ms%1000)*1000000};while(nanosleep(&t,&t))assert(errno==EINTR);}
static void down(int code){emit(MP_APP_INPUT,EV_KEY,code,1);drain();}
static void up(int code){emit(MP_APP_INPUT,EV_KEY,code,0);drain();}
static void tap(int code){down(code);up(code);}
static void open_field(const char *value)
{
 accepted_count=0;accepted_text[0]=0;
 struct mp_keyboard_field field={"Text",value,MP_KEYBOARD_TEXT,false};
 assert(mp_keyboard_open(keyboard,&field,1,NULL,NULL,accepted,NULL,NULL));drain();
}
static void finish(const char *expected)
{tap(BTN_START);assert(!mp_keyboard_active(keyboard)&&accepted_count==1&&!strcmp(accepted_text,expected));assert(!app_buttons);}
int main(void)
{
 mp_keyboard_settings_configure(MP_KEYBOARD_BINDINGS_DEFAULT);
 mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK,0,pair));
 int session=fcntl(pair[0],F_DUPFD_CLOEXEC,10);peer=fcntl(pair[1],F_DUPFD_CLOEXEC,10);assert(session>=10&&peer>=10);
 close(pair[0]);close(pair[1]);assert(dup2(session,3)==3);close(session);
 int memory=memfd_create("keyboard-session",0);assert(memory>=0);assert(!ftruncate(memory,sizeof(struct mp_app_surface)));
 struct mp_app_surface *surface=mmap(NULL,sizeof *surface,PROT_READ|PROT_WRITE,MAP_SHARED,memory,0);assert(surface!=MAP_FAILED);
 if(memory!=4){assert(dup2(memory,4)==4);close(memory);}
 client=mp_client_open(0);assert(client);emit(MP_APP_FOCUS,1,0,0);drain();
 keyboard=mp_keyboard_create();assert(keyboard&&!mp_keyboard_attach(keyboard,client)&&mp_keyboard_attached(keyboard));
 mp_keyboard *second=mp_keyboard_create();assert(second&&mp_keyboard_attach(second,client)<0);mp_keyboard_destroy(second);

 /* No app forwarding, keyboard ticking, drawing, or keyboard-specific timeout. */
 open_field("");delay(600);tap(KEY_RIGHT);emit(MP_APP_INPUT,EV_KEY,KEY_RIGHT,2);drain();tap(BTN_EAST);finish("w");
 open_field("");tap(KEY_DOWN);delay(600);tap(BTN_EAST);finish("a");
 open_field("");down(KEY_RIGHT);delay(450);
 for(unsigned i=0;i<100;i++)emit(MP_APP_ACK,0,0,0);
 emit(MP_APP_INPUT,EV_KEY,KEY_RIGHT,0);drain();tap(BTN_EAST);finish("w");
 open_field("");down(KEY_RIGHT);delay(420);drain();delay(90);drain();up(KEY_RIGHT);tap(BTN_EAST);finish("r");
 open_field("");tap(KEY_DOWN);down(BTN_EAST);
 /* An ordinary SDK wait wakes for the keyboard's deadline. */
 uint64_t before=mp_client_now_ms();assert(mp_client_wait(client,-1,1000)>=0);drain();
 if(mp_client_now_ms()-before<400){delay(410);drain();}
 up(BTN_EAST);tap(BTN_EAST);finish("á");

 /* Rendering belongs to the SDK and does not require an app overlay call. */
 open_field("");uint32_t *pixels=mp_client_begin_frame(client);assert(pixels);
 for(unsigned i=0;i<MP_APP_PIXELS;i++)pixels[i]=0x123456;
 assert(!mp_client_present(client));unsigned changed=0;
 for(unsigned i=0;i<MP_APP_PIXELS;i++)changed+=pixels[i]!=0x123456;
 assert(changed>100000);emit(MP_APP_ACK,0,0,0);drain();
 down(KEY_RIGHT);emit(MP_APP_FOCUS,0,0,0);drain();delay(450);drain();emit(MP_APP_FOCUS,1,0,0);drain();up(KEY_RIGHT);tap(BTN_EAST);finish("w");

 /* Clipboard requests and replies remain inside the shared keyboard binding. */
 open_field("Start");down(BTN_TL2);delay(310);drain();tap(BTN_SOUTH);up(BTN_TL2);
 struct mp_packet request;ssize_t n;unsigned serial=0;
 while((n=recv(peer,&request,sizeof request,MSG_DONTWAIT))>0)
  if(request.type==MP_APP_SYSTEM_REQUEST&&request.a==MP_SYSTEM_CLIPBOARD_GET)serial=request.serial;
 assert(serial&0x80000000u);
 struct mp_packet reply={.magic=MP_SESSION_MAGIC,.version=MP_SESSION_VERSION,.type=MP_APP_SYSTEM_REPLY,.serial=serial,.b=MP_SYSTEM_CLIPBOARD_GET,.c=5};
 memcpy(reply.text," here",5);assert(send(peer,&reply,MP_PACKET_HEADER,0)==MP_PACKET_HEADER);drain();finish("Start here");

 open_field("");down(BTN_SOUTH);assert(!mp_keyboard_active(keyboard));up(BTN_SOUTH);assert(!app_buttons);
 tap(BTN_NORTH);assert(app_buttons==2);app_buttons=0;
 /* B-confirm and configured holds remain exclusively owned by the shared keyboard. */
 mp_ui_controls_configure((mp_ui_control_policy){1,1000,150});
 open_field("");down(KEY_RIGHT);delay(900);drain();up(KEY_RIGHT);tap(BTN_SOUTH);finish("w");
 open_field("");tap(BTN_EAST);assert(!mp_keyboard_active(keyboard)&&!accepted_count&&!app_buttons);
 mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
 /* System keyboard shortcuts apply in the shared SDK without app forwarding. */
 mp_keyboard_settings_configure(mp_keyboard_settings_swap(MP_KEYBOARD_BINDINGS_DEFAULT,MP_KS_DELETE,5));
 open_field("x");tap(BTN_TR2);tap(BTN_NORTH);finish(" ");
 open_field("x");mp_keyboard_settings_configure(MP_KEYBOARD_BINDINGS_DEFAULT);
 tap(BTN_TR2);finish(""); /* An open keyboard retains its binding snapshot. */
 open_field("x");tap(BTN_NORTH);finish("");
 /* Both destruction orders release the binding without dangling callbacks. */
 mp_keyboard_destroy(keyboard);keyboard=mp_keyboard_create();assert(!mp_keyboard_attach(keyboard,client));
 mp_client_close(client);assert(!mp_keyboard_attached(keyboard));mp_keyboard_destroy(keyboard);
 close(peer);assert(!munmap(surface,sizeof *surface));
 puts("PocketKeys modal SDK: exclusive input, queued releases, real holds, focus recovery, painting, clipboard and lifecycle passed.");
 return 0;
}
