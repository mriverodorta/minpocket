/* SPDX-License-Identifier: GPL-2.0-only */
#include "ui.h"
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>
const char *const ss_filters[]={"All games","Favorite games","No metadata","No game image","No game video","Folders only"};
const char *const ss_content_names[]={"Game names","Ratings","Other metadata","Videos","Fanart","Screenshots","Title screen images","Box covers","Box back covers"};
const uint32_t ss_content_bits[]={MP_SS_NAMES,MP_SS_RATINGS,MP_SS_DETAILS,MP_SS_VIDEOS,MP_SS_FANART,MP_SS_SCREENSHOTS,MP_SS_TITLE_IMAGES,MP_SS_COVERS,MP_SS_BACK_COVERS};
const char *const ss_other_names[]={"Region","Preferred language","Automatic retries","Retry delay","Hash search limit","Replace existing files","Search using file hashes","Search using metadata names","Fallback regions"};
void ss_ui_clear(void *data,unsigned long bytes){volatile unsigned char *p=data;while(bytes--)*p++=0;}
void ss_ui_init(struct ss_ui *u){memset(u,0,sizeof *u);u->options=(struct mp_scrape_options){.content=MP_SS_DEFAULT_CONTENT,.all_systems=1,.retries=3,.retry_seconds=3,.hash_max_mib=384,.hash_search=1,.metadata_names=1,.fallback_regions=1};}
void ss_ui_status(struct ss_ui *u,const struct mp_scrape_status *status){
 int first=!u->ready,connected=u->page==SS_ACCOUNT&&u->status.account!=MP_SS_ACCOUNT_CONNECTED&&status->account==MP_SS_ACCOUNT_CONNECTED;
 u->status=*status;u->status.user[255]=u->status.title[255]=u->status.stage[79]=u->status.message[191]=0;
 if(u->status.system_count>MP_SCRAPER_SYSTEMS)u->status.system_count=MP_SCRAPER_SYSTEMS;
 for(unsigned i=0;i<u->status.system_count;i++)u->status.systems[i].name[39]=0;
 u->options=status->options;u->ready=1;
 if(u->page==SS_JOB&&status->state!=MP_SCRAPE_RUNNING&&status->state!=MP_SCRAPE_PAUSED)u->selected=0;
 /* Reopened while the worker runs a job (T109): open straight on the progress page; Back returns to the start page. */
 if(first&&(status->state==MP_SCRAPE_RUNNING||status->state==MP_SCRAPE_PAUSED)){u->page=SS_JOB;u->selected=0;snprintf(u->user,sizeof u->user,"%s",u->status.user);}
 else if(first||connected){u->page=status->account==MP_SS_ACCOUNT_NONE?SS_ACCOUNT:SS_HOME;u->selected=0;snprintf(u->user,sizeof u->user,"%s",u->status.user);}
 if(status->account==MP_SS_ACCOUNT_ERROR&&u->page==SS_ACCOUNT){ss_ui_clear(u->password,sizeof u->password);}
}
static enum ss_action command(struct ss_ui *u,unsigned command){memset(&u->request,0,sizeof u->request);u->request.magic=MP_SCRAPER_MAGIC;u->request.version=MP_SCRAPER_VERSION;u->request.command=command;u->request.options=u->options;return SS_REQUEST;}
static int selected_system(const struct ss_ui *u,unsigned id){if(u->options.all_systems)return 1;for(unsigned i=0;i<u->options.systems_count;i++)if(u->options.systems[i]==id)return 1;return 0;}
static unsigned cycle(unsigned value,unsigned count,int direction){return direction<0?(value?value-1:count-1):(value+1)%count;}
enum ss_action ss_ui_key(struct ss_ui *u,int code){
 if(!u->ready)return SS_NOTHING;
 int working=u->status.state==MP_SCRAPE_RUNNING||u->status.state==MP_SCRAPE_PAUSED;
 unsigned count=u->page==SS_HOME?6:u->page==SS_ACCOUNT?3:u->page==SS_FILTER?6:u->page==SS_SYSTEMS?u->status.system_count:u->page==SS_CONTENT?MP_SS_CONTENT_COUNT:u->page==SS_OTHER?9:working?2:1;
 if(code==BTN_SOUTH){
  if(u->page==SS_HOME||(u->page==SS_ACCOUNT&&!u->status.user[0]))return SS_LAUNCHER;
  if(u->page==SS_ACCOUNT){ss_ui_clear(u->password,sizeof u->password);snprintf(u->user,sizeof u->user,"%s",u->status.user);}
  u->page=SS_HOME;u->selected=0;u->notice[0]=0;return SS_NOTHING;
 }
 if(code==KEY_UP||code==KEY_DOWN){if(count){if(code==KEY_UP&&u->selected)u->selected--;if(code==KEY_DOWN&&u->selected+1<count)u->selected++;}u->notice[0]=0;return SS_NOTHING;}
 if(u->status.state==MP_SCRAPE_TESTING)return SS_NOTHING;
 if(u->page==SS_SYSTEMS&&(code==BTN_NORTH||code==BTN_WEST)){
  u->options.all_systems=code==BTN_NORTH;u->options.systems_count=0;return command(u,MP_SCRAPE_CONFIGURE);
 }
 int direction=code==KEY_LEFT?-1:1;
 if(code!=BTN_EAST&&!(u->page==SS_OTHER&&(code==KEY_LEFT||code==KEY_RIGHT)))return SS_NOTHING;
 if(u->page==SS_ACCOUNT){
  if(u->selected<2)return u->selected?SS_KEYBOARD_PASSWORD:SS_KEYBOARD_USER;
  enum ss_action result=command(u,MP_SCRAPE_TEST_ACCOUNT);snprintf(u->request.user,sizeof u->request.user,"%s",u->user);snprintf(u->request.password,sizeof u->request.password,"%s",u->password);ss_ui_clear(u->password,sizeof u->password);return result;
 }
 if(u->page==SS_HOME){
  if(u->selected==5){if(working){u->page=SS_JOB;u->selected=0;return SS_NOTHING;}if(!u->status.matching){snprintf(u->notice,sizeof u->notice,"No games match these options.");return SS_NOTHING;}u->page=SS_JOB;u->selected=0;return command(u,MP_SCRAPE_START);}
  if(working){snprintf(u->notice,sizeof u->notice,"Finish or cancel the current job before changing options.");return SS_NOTHING;}
  const enum ss_page pages[]={SS_FILTER,SS_SYSTEMS,SS_CONTENT,SS_OTHER,SS_ACCOUNT};u->page=pages[u->selected];u->selected=u->page==SS_FILTER?u->options.filter:0;return SS_NOTHING;
 }
 if(u->page==SS_JOB){if(u->selected&&!working)return SS_NOTHING;return command(u,u->selected?MP_SCRAPE_CANCEL:u->status.state==MP_SCRAPE_RUNNING?MP_SCRAPE_PAUSE:u->status.state==MP_SCRAPE_PAUSED?MP_SCRAPE_RESUME:MP_SCRAPE_START);}
 if(u->page==SS_FILTER){if(u->selected==MP_SS_FAVORITES||u->selected==MP_SS_FOLDERS){snprintf(u->notice,sizeof u->notice,"This filter needs library support in a later version.");return SS_NOTHING;}u->options.filter=u->selected;u->page=SS_HOME;u->selected=0;return command(u,MP_SCRAPE_CONFIGURE);}
 if(u->page==SS_CONTENT){u->options.content^=ss_content_bits[u->selected];return command(u,MP_SCRAPE_CONFIGURE);}
 if(u->page==SS_SYSTEMS&&count){
  unsigned id=u->status.systems[u->selected].id;int remove=selected_system(u,id);
  if(u->options.all_systems){u->options.all_systems=0;u->options.systems_count=0;for(unsigned i=0;i<count;i++)u->options.systems[u->options.systems_count++]=u->status.systems[i].id;}
  if(remove){for(unsigned i=0;i<u->options.systems_count;i++)if(u->options.systems[i]==id){memmove(u->options.systems+i,u->options.systems+i+1,(u->options.systems_count-i-1)*sizeof(uint32_t));u->options.systems_count--;break;}}
  else if(u->options.systems_count<MP_SCRAPER_SYSTEMS)u->options.systems[u->options.systems_count++]=id;
  return command(u,MP_SCRAPE_CONFIGURE);
 }
 if(u->page==SS_OTHER){
  switch(u->selected){case 0:u->options.region=cycle(u->options.region,4,direction);break;case 1:u->options.language=cycle(u->options.language,5,direction);break;case 2:u->options.retries=cycle(u->options.retries,6,direction);break;case 3:u->options.retry_seconds=cycle(u->options.retry_seconds,31,direction);break;case 4:{unsigned n=u->options.hash_max_mib;u->options.hash_max_mib=direction<0?(n>64?n-64:64):(n<1024?n+64:1024);break;}case 5:u->options.replace^=1;break;case 6:u->options.hash_search^=1;break;case 7:u->options.metadata_names^=1;break;case 8:u->options.fallback_regions^=1;break;}
  return command(u,MP_SCRAPE_CONFIGURE);
 }
 return SS_NOTHING;
}
