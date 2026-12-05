/* SPDX-License-Identifier: GPL-2.0-only */
/* Asks the system to install an archive the app found (for example a download in Data/Apps). The system opens its
 * own review dialog over this app; the reply arrives after the user's decision and the installation.
 * Usage inside a managed app: install-request-example /media/Data/Apps/Example.app */
#include "minpocket.h"
#include <errno.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
static const char *outcome(int error)
{
 switch(error){
 case 0:return "Installed.";case ECANCELED:return "Declined.";case EBUSY:return "Another review is open.";
 case EEXIST:return "Already installed.";case ENOENT:return "Missing runtimes.";case ENOSPC:return "Not enough space.";
 case EINVAL:return "Not an installable archive.";case ENOTSUP:return "This system cannot install on request.";
 default:return "Installation failed.";
 }
}
int main(int argc,char **argv)
{
 if(argc!=2)return 2;
 mp_client *app=mp_client_open(0);if(!app)return 1;
 char status[96]="Press A to install the archive.";int dirty=1,waiting=0;
 for(;;){
  mp_event e;int rc=mp_client_poll(app,&e,250);if(rc<0)break;
  if(rc&&e.type==MP_EVENT_QUIT)break;
  if(rc&&e.type==MP_EVENT_FOCUS)dirty=1;
  if(rc&&e.type==MP_EVENT_INPUT&&e.a==EV_KEY&&e.c==1&&!waiting&&e.b==BTN_EAST){
   if(!mp_client_system_request(app,7,MP_SYSTEM_INSTALL_REQUEST,0,argv[1],strlen(argv[1]))){waiting=1;snprintf(status,sizeof status,"Waiting for the system...");}
   dirty=1;
  }
  if(rc&&e.type==MP_EVENT_INPUT&&e.a==EV_KEY&&e.c==1&&!waiting&&e.b==BTN_SOUTH)break;
  if(rc&&e.type==MP_EVENT_SYSTEM_REPLY&&e.serial==7&&e.b==MP_SYSTEM_INSTALL_REQUEST){waiting=0;snprintf(status,sizeof status,"%s",outcome(e.a));dirty=1;}
  uint32_t *pixels=dirty?mp_client_begin_frame(app):NULL;
  if(pixels){mp_client_clear(app,0x24283b);mp_client_text(app,60,110,32,"Install request example",0xc0caf5);mp_client_text(app,60,200,19,argv[1],0x7dcfff);mp_client_text(app,60,280,22,status,0xc0caf5);mp_client_text(app,60,440,19,"A installs. B quits.",0x7aa2f7);if(!mp_client_present(app))dirty=0;}
 }
 mp_client_close(app);return 0;
}
