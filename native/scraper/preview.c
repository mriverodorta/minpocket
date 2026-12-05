/* SPDX-License-Identifier: GPL-2.0-only */
#include "ui.h"
#include "../sdk/include/minpocket-theme.h"
#include "../font.h"
#include "../ui.h"
#include "../sdk/include/minpocket-keyboard.h"
#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct mp_client {uint32_t pixels[MP_WIDTH*MP_HEIGHT];};
static struct mp_client frame;
static int no_accept_legend,no_system_legends,no_cancel_action;
int mp_client_clear(mp_client *app,uint32_t color){for(unsigned i=0;i<MP_WIDTH*MP_HEIGHT;i++)app->pixels[i]=color;return 0;}
int mp_client_rect(mp_client *app,int x,int y,int w,int h,uint32_t color){if(w<0||h<0)return -1;struct mp_font_surface out={app->pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};mp_ui_fill(&out,(struct mp_ui_rect){x,y,(unsigned)w,(unsigned)h},color);return 0;}
int mp_client_text(mp_client *app,int x,int y,unsigned size,const char *text,uint32_t color){
 assert(strcmp(text,"On")&&strcmp(text,"Off")&&strcmp(text,"ScreenScraper"));
 assert(!strstr(text,"PocketKeys")&&!strstr(text,"successful connection completes")&&!strstr(text,"Keep existing files")&&!strstr(text,"Choose one filter"));
 if(no_accept_legend)assert(strcmp(text,"Choose")&&strcmp(text,"Toggle")&&strcmp(text,"Edit"));
 if(no_system_legends)assert(strcmp(text,"Select all")&&strcmp(text,"Select none"));
 if(no_cancel_action)assert(strcmp(text,"Cancel job"));
 if(!strcmp(text,"Metadata and artwork are ready."))assert(color==mp_theme_color(MP_TC_SUCCESS));
 assert(x>=0&&y>=0&&x+(int)mp_font_width_px(text,size)<=(int)MP_WIDTH);
 struct mp_font_surface out={app->pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};mp_font_draw_px(&out,x,y,size,text,color);return 0;
}
unsigned mp_client_text_width(const char *text,unsigned size){return mp_font_width_px(text,size);}
static void save(struct ss_view *view,struct ss_ui *u,const char *directory,const char *name){
 no_system_legends=u->page==SS_SYSTEMS&&!u->status.system_count;no_accept_legend=no_system_legends||(u->page==SS_ACCOUNT&&u->status.account==MP_SS_ACCOUNT_TESTING);
 no_cancel_action=u->page==SS_JOB&&u->status.state!=MP_SCRAPE_RUNNING&&u->status.state!=MP_SCRAPE_PAUSED;
 assert(!ss_view_draw(view,u,&frame,frame.pixels));char path[1024];snprintf(path,sizeof path,"%s/%s.ppm",directory,name);FILE *out=fopen(path,"wb");assert(out);fprintf(out,"P6\n960 720\n255\n");for(unsigned i=0;i<MP_WIDTH*MP_HEIGHT;i++){fputc(frame.pixels[i]>>16&255,out);fputc(frame.pixels[i]>>8&255,out);fputc(frame.pixels[i]&255,out);}assert(!fclose(out));
}
int main(int argc,char **argv){
 assert(argc==2);struct ss_view *view=ss_view_open();assert(view);struct ss_ui u;ss_ui_init(&u);
 struct mp_scrape_status s={.magic=MP_SCRAPER_MAGIC,.version=MP_SCRAPER_VERSION,.state=MP_SCRAPE_READY,.options=u.options,.library_available=1};
 ss_ui_status(&u,&s);assert(u.page==SS_ACCOUNT);save(view,&u,argv[1],"01-account-setup");
 assert(ss_ui_key(&u,BTN_EAST)==SS_KEYBOARD_USER);snprintf(u.user,sizeof u.user,"example-user");snprintf(u.password,sizeof u.password,"fixture-secret");u.selected=2;
 assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.request.command==MP_SCRAPE_TEST_ACCOUNT&&!strcmp(u.request.password,"fixture-secret")&&!u.password[0]);ss_ui_clear(&u.request,sizeof u.request);
 s.account=MP_SS_ACCOUNT_TESTING;s.state=MP_SCRAPE_TESTING;ss_ui_status(&u,&s);save(view,&u,argv[1],"account-testing");
 s.account=MP_SS_ACCOUNT_ERROR;s.state=MP_SCRAPE_READY;snprintf(s.message,sizeof s.message,"Cannot connect. Check Wi-Fi and try again.");ss_ui_status(&u,&s);save(view,&u,argv[1],"account-error");assert(u.page==SS_ACCOUNT);
 s.account=MP_SS_ACCOUNT_TESTING;ss_ui_status(&u,&s);s.account=MP_SS_ACCOUNT_CONNECTED;s.message[0]=0;snprintf(s.user,sizeof s.user,"example-user");s.system_count=6;s.matching=58;s.options.filter=MP_SS_NO_IMAGE;
 unsigned ids[]={3,9,10,12,4,57},counts[]={52,48,36,74,62,40};const char *names[]={"Nintendo NES","Game Boy","Game Boy Color","Game Boy Advance","Super Nintendo","PlayStation"};
 for(unsigned i=0;i<6;i++){s.systems[i].id=ids[i];s.systems[i].count=counts[i];snprintf(s.systems[i].name,sizeof s.systems[i].name,"%s",names[i]);}
 ss_ui_status(&u,&s);assert(u.page==SS_HOME);save(view,&u,argv[1],"02-scrape-home");
 struct ss_ui immediate;ss_ui_init(&immediate);struct mp_scrape_status initial=s;initial.account=MP_SS_ACCOUNT_NONE;ss_ui_status(&immediate,&initial);ss_ui_status(&immediate,&s);assert(immediate.page==SS_HOME);ss_ui_clear(&immediate,sizeof immediate);
 assert(ss_ui_key(&u,BTN_EAST)==SS_NOTHING&&u.page==SS_FILTER);save(view,&u,argv[1],"03-game-filter");u.selected=MP_SS_FAVORITES;assert(ss_ui_key(&u,BTN_EAST)==SS_NOTHING&&u.notice[0]);ss_ui_key(&u,KEY_DOWN);assert(!u.notice[0]&&u.selected==MP_SS_NO_METADATA);assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.options.filter==MP_SS_NO_METADATA);
 u.selected=1;ss_ui_key(&u,BTN_EAST);assert(u.page==SS_SYSTEMS);save(view,&u,argv[1],"04-system-selection");assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&!u.options.all_systems&&u.options.systems_count==5);assert(ss_ui_key(&u,BTN_WEST)==SS_REQUEST&&!u.options.systems_count&&!u.options.all_systems);assert(ss_ui_key(&u,BTN_NORTH)==SS_REQUEST&&u.options.all_systems);
 ss_ui_key(&u,BTN_SOUTH);u.selected=2;ss_ui_key(&u,BTN_EAST);assert(u.page==SS_CONTENT);save(view,&u,argv[1],"05-content-settings");unsigned before=u.options.content;assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.options.content==(before^MP_SS_NAMES));
 u.selected=4;assert(!strcmp(ss_content_names[u.selected],"Fanart"));before=u.options.content;assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.options.content==(before^MP_SS_FANART));assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.options.content==before);save(view,&u,argv[1],"content-fanart-focused");for(unsigned i=4;i<MP_SS_CONTENT_COUNT-1;i++)ss_ui_key(&u,KEY_DOWN);assert(u.selected==MP_SS_CONTENT_COUNT-1);save(view,&u,argv[1],"content-last-option");
 ss_ui_key(&u,BTN_SOUTH);u.selected=3;ss_ui_key(&u,BTN_EAST);assert(u.page==SS_OTHER);save(view,&u,argv[1],"06-other-settings");u.selected=8;save(view,&u,argv[1],"other-settings-scrolled");assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&!u.options.fallback_regions);
 u.page=SS_JOB;u.selected=0;u.status.state=MP_SCRAPE_RUNNING;u.status.percent=21;u.status.done=12;u.status.total=58;snprintf(u.status.title,sizeof u.status.title,"Example game");snprintf(u.status.stage,sizeof u.status.stage,"Downloading artwork");save(view,&u,argv[1],"job-progress");assert(ss_ui_key(&u,BTN_EAST)==SS_REQUEST&&u.request.command==MP_SCRAPE_PAUSE);
 ss_ui_key(&u,BTN_SOUTH);assert(u.page==SS_HOME);u.selected=5;assert(ss_ui_key(&u,BTN_EAST)==SS_NOTHING&&u.page==SS_JOB);
 u.status.state=MP_SCRAPE_FINISHED;u.status.percent=100;u.status.done=u.status.total;snprintf(u.status.stage,sizeof u.status.stage,"Job complete");snprintf(u.status.message,sizeof u.status.message,"Metadata and artwork are ready.");u.selected=1;ss_ui_status(&u,&u.status);assert(u.selected==0);ss_ui_key(&u,KEY_DOWN);assert(u.selected==0);save(view,&u,argv[1],"job-complete");u.selected=1;assert(ss_ui_key(&u,BTN_EAST)==SS_NOTHING);u.status.message[0]=0;
 u.page=SS_SYSTEMS;u.status.system_count=0;save(view,&u,argv[1],"empty-library");
 memset(u.user,'W',255);u.user[255]=0;u.page=SS_ACCOUNT;u.selected=0;save(view,&u,argv[1],"long-account-name");
 ss_view_close(view);ss_ui_clear(&u,sizeof u);puts("Scraper UI: account flow, secret clearing, selection, job actions, empty/long/error states and native renders passed.");return 0;
}
