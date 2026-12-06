// SPDX-License-Identifier: GPL-2.0-only
#include "settings-view.h"
#include "sdk/include/minpocket-keyboard-settings.h"
#include "battery.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t normal[960*720],portrait[960*720];
static struct mp_font_surface surface={normal,960,720,1,960};
static struct mp_sv_snapshot snapshot={.ready=1,.volume=5,.brightness=8,.max_brightness=16,.refresh=60,
 .network_available=1,.wifi=1,.ssh=1,.ssh_running=1,.battery_level=52,.battery_state=MP_BATTERY_DISCHARGING,
 .installed_apps=5,.files_app=1,.keys_app=1,.scraper_app=1,.address="192.0.2.71",.kernel="test-kernel",.timezone="UTC"};
static void draw(struct mp_settings_view *v){mp_sv_draw(v,&snapshot,&mp_theme_default,&surface);}
static struct mp_sv_event key(struct mp_settings_view *v,enum mp_sv_key k,unsigned time){return mp_sv_key(v,&snapshot,k,time);}
static void screenshot(struct mp_settings_view *v,const char *directory,const char *name)
{
 draw(v);if(!directory)return;char path[512];snprintf(path,sizeof path,"%s/%s.rgba",directory,name);
 FILE *f=fopen(path,"wb");assert(f);for(unsigned i=0;i<960*720;i++){uint32_t p=normal[i];unsigned char rgba[]={p>>16,p>>8,p,255};assert(fwrite(rgba,1,4,f)==4);}assert(!fclose(f));
}
static void check_center(unsigned x,unsigned width,unsigned top,unsigned height,uint32_t ink)
{
 int first=720,last=-1;for(unsigned y=top;y<top+height;y++)for(unsigned i=x;i<x+width;i++)if(normal[y*960+i]==ink){if((int)y<first)first=(int)y;if((int)y>last)last=(int)y;}
 assert(last>=first);double center=(first+last)/2.,expected=top+height/2.;assert(center>=expected-1&&center<=expected+1);
}
int main(int argc,char **argv)
{
 const char *out=argc>1?argv[1]:NULL;struct mp_settings_view v;mp_sv_init(&v);assert(v.categories&&v.rail_px==288&&mp_sv_wait(&v,0)==UINT_MAX);
 screenshot(&v,out,"expanded");
 check_center(64,21,0,48,mp_theme_default.colors.status_text);
 uint32_t app_header[960*52];memcpy(app_header,normal,sizeof app_header);
 key(&v,MP_SV_INFO,10);draw(&v);assert(!memcmp(app_header,normal,sizeof app_header));
 assert(normal[51*960+400]==mp_theme_default.status.box.background);
 assert(normal[52*960+400]!=mp_theme_default.status.box.background);key(&v,MP_SV_BACK,20);

 for(unsigned c=0;c<MP_SV_CATEGORIES;c++){
  v.category=c;draw(&v);unsigned y=(unsigned)mp_sv_category_top(c);
  assert(normal[y*960+6]==mp_theme_default.colors.status_text);
  assert(normal[y*960+282]==mp_theme_default.status.box.background);
  check_center(64,204,y,44,mp_theme_default.status.box.frame.recess);
  check_center(14,32,y,44,mp_theme_default.status.box.frame.recess);
 }
 assert(mp_sv_category_top(0)==80&&mp_sv_category_top(11)+44==656);
 v.category=0;key(&v,MP_SV_ACCEPT,1000);assert(!v.categories);mp_sv_tick(&v,1100,1);assert(v.rail_px>60&&v.rail_px<288);
 int interrupted=v.rail_px;key(&v,MP_SV_BACK,1100);assert(v.categories);mp_sv_tick(&v,1120,1);assert(v.rail_px>=interrupted);mp_sv_tick(&v,1500,1);assert(v.rail_px==288&&mp_sv_wait(&v,1500)==UINT_MAX);
 key(&v,MP_SV_RIGHT,1600);mp_sv_tick(&v,1900,1);assert(v.rail_px==60);draw(&v);
 assert(normal[132*960+67]==mp_theme_default.colors.status_text);assert(normal[132*960+954]==mp_theme_default.status.box.background);
 check_center(75,300,132,52,mp_theme_default.status.box.frame.recess);screenshot(&v,out,"collapsed");
 key(&v,MP_SV_INFO,2000);assert(v.modal==MP_SV_INFO_MODAL);draw(&v);assert(v.info_lines>0&&v.info_lines<6);
 mp_ui_bounds short_box=v.info_box;screenshot(&v,out,"info-short");
 key(&v,MP_SV_DOWN,2020);assert(v.selected[0][0]==0);key(&v,MP_SV_BACK,2100);assert(!v.modal&&!v.categories&&v.rail_px==60);
 struct mp_sv_event event=key(&v,MP_SV_RIGHT,2200);assert(event.action==MP_SV_BRIGHTNESS&&event.value==9&&snapshot.brightness==8);
 key(&v,MP_SV_ACCEPT,2300);assert(v.modal==MP_SV_SLIDER_MODAL);key(&v,MP_SV_RIGHT,2310);event=key(&v,MP_SV_BACK,2320);assert(event.action==MP_SV_NONE&&snapshot.brightness==8);
 key(&v,MP_SV_ACCEPT,2400);key(&v,MP_SV_RIGHT,2410);key(&v,MP_SV_DOWN,2420);event=key(&v,MP_SV_ACCEPT,2430);assert(event.action==MP_SV_BRIGHTNESS&&event.value==9);
 key(&v,MP_SV_DOWN,2500);key(&v,MP_SV_INFO,2510);draw(&v);assert(v.info_lines<6&&v.info_box.height>short_box.height);screenshot(&v,out,"info-long");key(&v,MP_SV_BACK,2520);
 key(&v,MP_SV_ACCEPT,2600);assert(v.modal==MP_SV_CHOICE_MODAL);key(&v,MP_SV_DOWN,2610);event=key(&v,MP_SV_ACCEPT,2620);assert(event.action==MP_SV_REFRESH&&event.value==120);
 mp_sv_refresh_preview(&v,120,60,2700);event=key(&v,MP_SV_BACK,2710);assert(event.action==MP_SV_REFRESH&&event.value==120);
 mp_sv_refresh_preview(&v,60,120,2800);key(&v,MP_SV_RIGHT,2810);event=key(&v,MP_SV_ACCEPT,2820);assert(event.action==MP_SV_REFRESH_KEEP&&event.value==120);
 key(&v,MP_SV_DOWN,2900);assert(mp_sv_info(&v,&snapshot));
 event=key(&v,MP_SV_RIGHT,2910);assert(event.action==MP_SV_SCREEN_OFF&&event.value==30);
 event=key(&v,MP_SV_LEFT,2911);assert(event.value==1800);
 key(&v,MP_SV_ACCEPT,2920);assert(v.modal==MP_SV_CHOICE_MODAL);
 key(&v,MP_SV_DOWN,2921);key(&v,MP_SV_DOWN,2922);event=key(&v,MP_SV_ACCEPT,2923);assert(event.value==60&&event.action==MP_SV_SCREEN_OFF);
 /* The extended selector applies each duration and restores its saved focus. */
 const int long_timeouts[]={600,1200,1800};const char *long_labels[]={"10 minutes","20 minutes","30 minutes"};
 for(unsigned i=0;i<3;i++){
  snapshot.screen_off=0;key(&v,MP_SV_ACCEPT,2924);
  for(unsigned j=0;j<5+i;j++)key(&v,MP_SV_DOWN,2925);
  event=key(&v,MP_SV_ACCEPT,2926);assert(event.action==MP_SV_SCREEN_OFF&&event.value==long_timeouts[i]);
  snapshot.screen_off=event.value;struct mp_sv_row durations[MP_SV_ROWS];mp_sv_rows(MP_SV_DISPLAY,0,&snapshot,durations);assert(!strcmp(durations[2].text,long_labels[i]));
  key(&v,MP_SV_ACCEPT,2927);assert(v.choice==5+i);screenshot(&v,out,"timeout-extended");
  key(&v,MP_SV_UP,2928);assert(key(&v,MP_SV_BACK,2929).action==MP_SV_NONE&&snapshot.screen_off==long_timeouts[i]);
 }
 snapshot.screen_off=0;
 key(&v,MP_SV_DOWN,2930);assert(key(&v,MP_SV_ACCEPT,2931).action==MP_SV_DIM_BEFORE_OFF);
 key(&v,MP_SV_DOWN,2940);key(&v,MP_SV_ACCEPT,2941);assert(v.modal==MP_SV_CONFIRM_MODAL&&v.choice==0);screenshot(&v,out,"reset-confirmation");struct mp_text_layout reset_body;mp_text_wrap("50% brightness, 60 Hz, screen off Never, dim enabled.",532,21,3,MP_TEXT_CLIP,&reset_body);assert(!reset_body.truncated&&reset_body.count<=3);assert(key(&v,MP_SV_ACCEPT,2942).action==MP_SV_NONE);
 key(&v,MP_SV_ACCEPT,2950);key(&v,MP_SV_RIGHT,2951);assert(key(&v,MP_SV_ACCEPT,2952).action==MP_SV_RESET_DISPLAY);
 key(&v,MP_SV_DOWN,2960);assert(key(&v,MP_SV_ACCEPT,2961).action==MP_SV_NONE&&!v.advanced);
 struct mp_sv_row display_rows[MP_SV_ROWS];assert(mp_sv_rows(MP_SV_DISPLAY,0,&snapshot,display_rows)==6);
 { /* T129: the lowest step is the dimmest visible level and reads 0%; the top reads 100%. */
  struct mp_sv_snapshot b=snapshot;b.max_brightness=17;struct mp_sv_row rows[MP_SV_ROWS];
  b.brightness=1;mp_sv_rows(MP_SV_DISPLAY,0,&b,rows);assert(rows[0].minimum==1&&!strcmp(rows[0].text,"0%"));
  b.brightness=9;mp_sv_rows(MP_SV_DISPLAY,0,&b,rows);assert(!strcmp(rows[0].text,"50%"));
  b.brightness=17;mp_sv_rows(MP_SV_DISPLAY,0,&b,rows);assert(!strcmp(rows[0].text,"100%"));
 }assert(mp_sv_rows(MP_SV_DISPLAY,1,&snapshot,display_rows)==0);
 /* Power exposes its safety information on the main page without an Advanced row. */
 struct mp_sv_row power_rows[MP_SV_ROWS];assert(mp_sv_rows(MP_SV_POWER,0,&snapshot,power_rows)==5);assert(!mp_sv_rows(MP_SV_POWER,1,&snapshot,power_rows));
 assert(!strcmp(power_rows[3].label,"Critical indication")&&power_rows[3].kind==MP_SV_CHOICE);
 assert(!strcmp(power_rows[4].label,"Voltage protection")&&power_rows[4].kind==MP_SV_READ);
 struct mp_settings_view power;mp_sv_init(&power);power.category=MP_SV_POWER;key(&power,MP_SV_ACCEPT,2970);mp_sv_tick(&power,3270,1);
 for(unsigned i=0;i<5;i++){
  assert(power_rows[i].kind!=MP_SV_ADVANCED);
  assert(power.selected[MP_SV_POWER][0]==i&&!power.advanced);
  if(i==2)assert(power_rows[i].action==MP_SV_POWER_MENU);
  if(i==3){
   const int thresholds[]={5,10,15,20};
   for(unsigned j=0;j<4;j++){
    snapshot.battery_critical=5;key(&power,MP_SV_ACCEPT,3280);assert(power.modal==MP_SV_CHOICE_MODAL);
    for(unsigned step=0;step<j;step++)key(&power,MP_SV_DOWN,3281);
    event=key(&power,MP_SV_ACCEPT,3282);assert(event.action==MP_SV_BATTERY_CRITICAL&&event.value==thresholds[j]);
    snapshot.battery_critical=event.value;key(&power,MP_SV_ACCEPT,3283);assert(power.choice==j);screenshot(&power,out,"critical-choice");
    key(&power,MP_SV_DOWN,3284);assert(key(&power,MP_SV_BACK,3285).action==MP_SV_NONE&&snapshot.battery_critical==thresholds[j]);
   }
   key(&power,MP_SV_INFO,3290);assert(power.modal==MP_SV_INFO_MODAL);key(&power,MP_SV_BACK,3300);
  }
  if(i==4){assert(key(&power,MP_SV_ACCEPT,3284).action==MP_SV_NONE&&!power.modal);key(&power,MP_SV_INFO,3294);assert(power.modal==MP_SV_INFO_MODAL);key(&power,MP_SV_BACK,3304);}
  if(i<4)key(&power,MP_SV_DOWN,3310+i);
 }
 snapshot.battery_critical=5;screenshot(&power,out,"power-main");assert(!power.scroll[MP_SV_POWER][0]);
 /* Network keeps SSH and sleep in the main page, with scoped connection subpages. */
 snapshot.wifi_sleep_available=1;snapshot.wifi_sleep=0;
 struct mp_sv_row network_rows[MP_SV_ROWS];assert(mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows)==8);assert(network_rows[6].kind==MP_SV_SWITCH&&network_rows[6].action==MP_SV_SSH);assert(network_rows[7].kind==MP_SV_SWITCH&&network_rows[7].action==MP_SV_WIFI_SLEEP);assert(!mp_sv_rows(MP_SV_NETWORK,1,&snapshot,network_rows));
 struct mp_settings_view net;mp_sv_init(&net);net.category=MP_SV_NETWORK;key(&net,MP_SV_ACCEPT,3500);mp_sv_tick(&net,3800,1);net.selected[MP_SV_NETWORK][0]=6;
 screenshot(&net,out,"network-running");snapshot.ssh=0;snapshot.ssh_running=0;screenshot(&net,out,"network-off");snapshot.ssh=1;snapshot.ssh_failed=1;snprintf(snapshot.network_error,sizeof snapshot.network_error,"SSH could not start: test listener unavailable.");screenshot(&net,out,"network-error");
 key(&net,MP_SV_DOWN,3820);event=key(&net,MP_SV_ACCEPT,3830);assert(event.action==MP_SV_WIFI_SLEEP&&event.value==1);
 for(unsigned i=0;i<8;i++)key(&net,MP_SV_DOWN,3840+i);assert(net.selected[MP_SV_NETWORK][0]<8&&!net.advanced);
 snapshot.ssh_failed=0;snapshot.network_error[0]=0;snapshot.wifi=0;screenshot(&net,out,"network-wifi-off-no-ssh-error");
 draw(&net);for(unsigned i=0;i<960*720;i++)assert(normal[i]!=MP_THEME_ALERT_RED);
 snapshot.wifi=1;screenshot(&net,out,"network-waiting-no-ssh-error");snapshot.ssh_running=1;
 /* Real Network pages keep ownership and shared controls across scrolling lists. */
 struct mp_net_snapshot network_fixture={.ready=1,.associated=1,.signal=-47,.ap_count=30,.saved_count=30,.ip={.prefix=24}};
 snprintf(network_fixture.ssid,sizeof network_fixture.ssid,"Fixture Wi-Fi");snprintf(network_fixture.hostname,sizeof network_fixture.hostname,"minpocket");snprintf(network_fixture.state,sizeof network_fixture.state,"Connected");snprintf(network_fixture.address,sizeof network_fixture.address,"192.0.2.71");snprintf(network_fixture.gateway,sizeof network_fixture.gateway,"192.0.2.1");snprintf(network_fixture.dns,sizeof network_fixture.dns,"192.0.2.1, 192.0.2.53");snprintf(network_fixture.security,sizeof network_fixture.security,"WPA2-PSK");
 for(unsigned i=0;i<30;i++){snprintf(network_fixture.aps[i].ssid,sizeof network_fixture.aps[i].ssid,"Fixture network %02u",i);network_fixture.aps[i].signal=-40-(int)i;network_fixture.aps[i].security=i==4?MP_NET_UNSUPPORTED:MP_NET_PSK;network_fixture.saved[i]=network_fixture.aps[i];network_fixture.saved[i].automatic=1;}
 snapshot.network=&network_fixture;snapshot.network_profile=0;snapshot.network_security=MP_NET_PSK;snprintf(snapshot.network_ssid,sizeof snapshot.network_ssid,"Fixture Wi-Fi");snapshot.network_ip=(struct mp_net_ip){.manual=1,.prefix=24,.dns_manual=1,.address="192.0.2.71",.gateway="192.0.2.1",.dns1="192.0.2.1",.dns2="192.0.2.53"};
 for(unsigned page=0;page<MP_NET_VIEW_COUNT;page++){
  snapshot.network_page=page;mp_sv_init(&net);net.category=MP_SV_NETWORK;net.categories=0;net.rail_px=60;net.rail.from=net.rail.target=60;
  unsigned count=mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows);assert(count&&count<=MP_SV_ROWS);
  char name[64];snprintf(name,sizeof name,"network-page-%u",page);screenshot(&net,out,name);
  if(page)assert(key(&net,MP_SV_BACK,3860).action==MP_SV_NET_BACK&&!net.categories);
 }
 snapshot.network_page=MP_NET_VIEW_AVAILABLE;snapshot.network_offset=12;assert(mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows)==16);assert(network_rows[2].action==MP_SV_NET_AP0&&!strcmp(network_rows[2].label,"Fixture network 12"));
 snapshot.network_offset=24;assert(mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows)==9);snapshot.network_offset=0;
 snapshot.network_page=MP_NET_VIEW_PROFILE;assert(mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows)==5);assert(network_rows[1].action==MP_SV_NET_AUTOMATIC&&network_rows[2].kind==MP_SV_CHOICE&&network_rows[2].choice_count==11&&network_rows[4].kind==MP_UI_SETTING_CONFIRM);
 snapshot.network_page=MP_NET_VIEW_IP;assert(mp_sv_rows(MP_SV_NETWORK,0,&snapshot,network_rows)==9);snapshot.network_page=0;
 /* Working Controls rows share SDK choices/sliders with precise bounds and cancellation. */
 snapshot.confirm_b=0;snapshot.repeat_delay=400;snapshot.repeat_interval=80;
 struct mp_sv_row controls[MP_SV_ROWS];assert(mp_sv_rows(MP_SV_CONTROLS,0,&snapshot,controls)==6);assert(!mp_sv_rows(MP_SV_CONTROLS,1,&snapshot,controls));
 for(unsigned i=0;i<6;i++)assert(strcmp(controls[i].label,"Shared keyboard")&&strcmp(controls[i].label,"Input ownership")&&controls[i].kind!=MP_SV_ADVANCED);
 struct mp_settings_view ctrl;mp_sv_init(&ctrl);ctrl.category=MP_SV_CONTROLS;key(&ctrl,MP_SV_ACCEPT,3900);mp_sv_tick(&ctrl,4200,1);ctrl.selected[MP_SV_CONTROLS][0]=2;key(&ctrl,MP_SV_DOWN,4210);key(&ctrl,MP_SV_ACCEPT,4220);key(&ctrl,MP_SV_DOWN,4230);event=key(&ctrl,MP_SV_ACCEPT,4240);assert(event.action==MP_SV_CONFIRM_B&&event.value==1);
 snapshot.confirm_b=1;mp_ui_controls_configure((mp_ui_control_policy){1,400,80});screenshot(&ctrl,out,"controls-b-confirms");
 key(&ctrl,MP_SV_ACCEPT,4250);key(&ctrl,MP_SV_UP,4260);assert(key(&ctrl,MP_SV_BACK,4270).action==MP_SV_NONE&&snapshot.confirm_b==1);
 key(&ctrl,MP_SV_DOWN,4280);
 for(int value=500;value<=1100;value+=100){event=key(&ctrl,MP_SV_RIGHT,4290);assert(event.action==MP_SV_REPEAT_DELAY&&event.value==(value>1000?1000:value));snapshot.repeat_delay=event.value;}
 screenshot(&ctrl,out,"controls-delay-max");
 for(int value=900;value>=300;value-=100){event=key(&ctrl,MP_SV_LEFT,4300);assert(event.value==(value<400?400:value));snapshot.repeat_delay=event.value;}
 key(&ctrl,MP_SV_ACCEPT,4310);key(&ctrl,MP_SV_RIGHT,4320);assert(key(&ctrl,MP_SV_BACK,4330).action==MP_SV_NONE&&snapshot.repeat_delay==400);
 key(&ctrl,MP_SV_DOWN,4340);
 for(int value=90;value<=160;value+=10){event=key(&ctrl,MP_SV_RIGHT,4350);assert(event.action==MP_SV_REPEAT_INTERVAL&&event.value==(value>150?150:value));snapshot.repeat_interval=event.value;}
 for(int value=140;value>=40;value-=10){event=key(&ctrl,MP_SV_LEFT,4360);assert(event.value==(value<50?50:value));snapshot.repeat_interval=event.value;}
 key(&ctrl,MP_SV_ACCEPT,4370);key(&ctrl,MP_SV_RIGHT,4380);key(&ctrl,MP_SV_RIGHT,4390);key(&ctrl,MP_SV_RIGHT,4400);key(&ctrl,MP_SV_DOWN,4410);event=key(&ctrl,MP_SV_ACCEPT,4420);assert(event.action==MP_SV_REPEAT_INTERVAL&&event.value==80);
 snapshot.confirm_b=0;snapshot.repeat_delay=400;snapshot.repeat_interval=80;mp_ui_controls_configure((mp_ui_control_policy){0,400,80});screenshot(&ctrl,out,"controls-defaults");
 /* Named Keyboard and Controllers pages reuse shared rows and dialogs. */
 snapshot.keyboard_bindings=MP_KEYBOARD_BINDINGS_DEFAULT;snapshot.controls_page=1;
 assert(mp_sv_rows(MP_SV_CONTROLS,1,&snapshot,controls)==9);
 ctrl.advanced=1;ctrl.selected[MP_SV_CONTROLS][1]=0;
 key(&ctrl,MP_SV_ACCEPT,4500);key(&ctrl,MP_SV_DOWN,4510);event=key(&ctrl,MP_SV_ACCEPT,4520);assert(event.action==MP_SV_KEYBOARD_BINDING0&&event.value==1);
 screenshot(&ctrl,out,"keyboard-settings");
 snapshot.controls_page=2;snapshot.controller_count=1;snapshot.controllers[0]=(mp_controller_info){.id="builtin-mp1",.name="MP1 controls",.player=1};
 assert(mp_sv_rows(MP_SV_CONTROLS,1,&snapshot,controls)==1);
 key(&ctrl,MP_SV_ACCEPT,4530);event=key(&ctrl,MP_SV_ACCEPT,4540);assert(event.action==MP_SV_CONTROLLER0&&event.value==1);screenshot(&ctrl,out,"controllers-settings");
 snapshot.controls_page=0;ctrl.advanced=0;
 /* Working Sound controls and explicit unavailable playback options. */
 snapshot.nav_tone=MP_NAV_SOUND_DEFAULT;snapshot.nav_volume=100;snapshot.nav_sound=0;
 struct mp_settings_view snd;mp_sv_init(&snd);snd.category=MP_SV_SOUND;key(&snd,MP_SV_ACCEPT,4600);mp_sv_tick(&snd,4900,1);
 assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==6); /* T127 removed Preview audio */
 for(unsigned i=0;i<6;i++)assert(controls[i].action!=MP_SV_NAV_TONE&&controls[i].action!=MP_SV_NAV_VOLUME);
 screenshot(&snd,out,"sound-navigation-off");snd.selected[MP_SV_SOUND][0]=2;event=key(&snd,MP_SV_ACCEPT,4901);assert(event.action==MP_SV_NAV_SOUND&&event.value==1);
 snapshot.nav_sound=1;assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==8);assert(controls[3].action==MP_SV_NAV_VOLUME&&controls[3].kind==MP_SV_SLIDER&&controls[3].value==100&&controls[3].step==5);assert(controls[4].action==MP_SV_NAV_TONE);assert(controls[6].kind==MP_UI_SETTING_DISABLED_SWITCH&&controls[7].kind==MP_SV_ADVANCED);assert(snd.selected[MP_SV_SOUND][0]==2);
 snd.selected[MP_SV_SOUND][0]=3;event=key(&snd,MP_SV_LEFT,4902);assert(event.action==MP_SV_NAV_VOLUME&&event.value==95);
 key(&snd,MP_SV_ACCEPT,4903);key(&snd,MP_SV_LEFT,4904);assert(key(&snd,MP_SV_BACK,4905).action==MP_SV_NONE&&snapshot.nav_volume==100);
 key(&snd,MP_SV_ACCEPT,4906);key(&snd,MP_SV_LEFT,4907);key(&snd,MP_SV_DOWN,4908);event=key(&snd,MP_SV_ACCEPT,4909);assert(event.action==MP_SV_NAV_VOLUME&&event.value==95);
 snd.selected[MP_SV_SOUND][0]=1;key(&snd,MP_SV_ACCEPT,4910);key(&snd,MP_SV_DOWN,4920);event=key(&snd,MP_SV_ACCEPT,4930);assert(event.action==MP_SV_SOUND_OUTPUT&&event.value==1);
 snd.selected[MP_SV_SOUND][0]=4;key(&snd,MP_SV_ACCEPT,4931);assert(snd.choice==MP_NAV_SOUND_DEFAULT&&snd.modal_choice_count==MP_NAV_SOUND_COUNT);screenshot(&snd,out,"navigation-picker-firefly");assert(key(&snd,MP_SV_BACK,4932).action==MP_SV_NONE);
 for(int id=0;id<MP_NAV_SOUND_COUNT;id++){snapshot.nav_tone=id;key(&snd,MP_SV_ACCEPT,4933+id*3);event=key(&snd,MP_SV_ACCEPT,4934+id*3);assert(event.action==MP_SV_NAV_TONE&&event.value==id);}
 snapshot.nav_tone=MP_NAV_SOUND_DEFAULT;
 snd.selected[MP_SV_SOUND][0]=6;assert(key(&snd,MP_SV_ACCEPT,4940).action==MP_SV_NONE&&!snd.modal);screenshot(&snd,out,"sound-main");
 snd.selected[MP_SV_SOUND][0]=2;event=key(&snd,MP_SV_ACCEPT,4941);assert(event.action==MP_SV_NAV_SOUND&&!event.value);snapshot.nav_sound=0;assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==6&&snapshot.nav_volume==100&&snapshot.nav_tone==MP_NAV_SOUND_DEFAULT&&snd.selected[MP_SV_SOUND][0]==2);snapshot.nav_sound=1;
 snapshot.notification_tone=MP_NOTIFICATION_SOUND_DEFAULT;snapshot.notification_volume=100;
 snd.selected[MP_SV_SOUND][0]=5;event=key(&snd,MP_SV_ACCEPT,4942);assert(event.action==MP_SV_NOTIFICATION_SOUND&&event.value==1);snapshot.notification_sound=1;
 assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==10&&controls[6].action==MP_SV_NOTIFICATION_VOLUME&&controls[7].action==MP_SV_NOTIFICATION_TONE);
 snd.selected[MP_SV_SOUND][0]=6;event=key(&snd,MP_SV_LEFT,4943);assert(event.action==MP_SV_NOTIFICATION_VOLUME&&event.value==95);key(&snd,MP_SV_ACCEPT,4944);key(&snd,MP_SV_LEFT,4945);assert(key(&snd,MP_SV_BACK,4946).action==MP_SV_NONE&&snapshot.notification_volume==100);
 snd.selected[MP_SV_SOUND][0]=7;key(&snd,MP_SV_ACCEPT,4947);assert(snd.choice==9&&snd.modal_choice_count==10);screenshot(&snd,out,"notification-choice");assert(key(&snd,MP_SV_BACK,4948).action==MP_SV_NONE);
 for(int id=0;id<10;id++){snapshot.notification_tone=id;key(&snd,MP_SV_ACCEPT,5100+id*3);event=key(&snd,MP_SV_ACCEPT,5101+id*3);assert(event.action==MP_SV_NOTIFICATION_TONE&&event.value==id);}
 /* Y previews every highlighted candidate without changing the saved snapshot. */
 snapshot.nav_tone=9;snapshot.notification_tone=9;
 for(unsigned category=0;category<2;category++){
  snd.selected[MP_SV_SOUND][0]=category?7:4;
  key(&snd,MP_SV_ACCEPT,5150);assert(mp_sv_choice_preview_action(&snd)==(category?MP_SV_PREVIEW_NOTIFICATION:MP_SV_PREVIEW_NAV));
  for(int id=9;id>=0;id--){event=key(&snd,MP_SV_INFO,5151);assert(event.action==(category?MP_SV_PREVIEW_NOTIFICATION:MP_SV_PREVIEW_NAV)&&event.value==id&&snd.modal==MP_SV_CHOICE_MODAL);assert(snapshot.nav_tone==9&&snapshot.notification_tone==9);if(id)key(&snd,MP_SV_UP,5152);}
  screenshot(&snd,out,category?"notification-y-preview":"navigation-y-preview");
  key(&snd,MP_SV_BACK,5153);assert(!snd.modal&&mp_sv_choice_preview_action(&snd)==MP_SV_NONE);
 }
 snapshot.notification_tone=MP_NOTIFICATION_SOUND_DEFAULT;screenshot(&snd,out,"notification-controls");
 snd.selected[MP_SV_SOUND][0]=5;event=key(&snd,MP_SV_ACCEPT,5200);assert(event.action==MP_SV_NOTIFICATION_SOUND&&!event.value);snapshot.notification_sound=0;
 assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==8&&snd.selected[MP_SV_SOUND][0]==5&&snapshot.notification_tone==9&&snapshot.notification_volume==100);
 snapshot.nav_sound=0;snapshot.notification_sound=1;assert(mp_sv_rows(MP_SV_SOUND,0,&snapshot,controls)==8&&controls[4].action==MP_SV_NOTIFICATION_VOLUME&&controls[5].action==MP_SV_NOTIFICATION_TONE);snapshot.nav_sound=1;
 snd.selected[MP_SV_SOUND][0]=9;key(&snd,MP_SV_ACCEPT,5300);assert(snd.advanced);assert(mp_sv_rows(MP_SV_SOUND,1,&snapshot,controls)==5&&controls[0].kind==MP_UI_SETTING_DISABLED_SLIDER);
 screenshot(&snd,out,"sound-advanced");snd.selected[MP_SV_SOUND][1]=4;key(&snd,MP_SV_ACCEPT,4960);assert(key(&snd,MP_SV_ACCEPT,4970).action==MP_SV_NONE);
 key(&snd,MP_SV_ACCEPT,4980);key(&snd,MP_SV_RIGHT,4990);assert(key(&snd,MP_SV_ACCEPT,5000).action==MP_SV_RESET_AUDIO);
 snapshot.sound_page=1;snapshot.audio_ready=1;snapshot.audio=(struct mp_audio_state){.version=1,.volume=5,.speaker=1,.headphones=0,.codec_level=255};snd.selected[MP_SV_SOUND][1]=0;screenshot(&snd,out,"sound-diagnostics");assert(key(&snd,MP_SV_BACK,5010).action==MP_SV_AUDIO_DIAGNOSTICS_BACK);snapshot.sound_page=0;
 /* Every shipped description fits without a sixth line or hidden text. */
 for(unsigned c=0;c<MP_SV_CATEGORIES;c++)for(unsigned a=0;a<2;a++){
  struct mp_sv_row rows[MP_SV_ROWS];unsigned n=mp_sv_rows(c,(int)a,&snapshot,rows);assert(n<=MP_SV_ROWS);
  for(unsigned i=0;i<n;i++){
   mp_sv_init(&v);v.category=c;v.advanced=(int)a;v.categories=0;v.rail_px=60;v.rail.from=v.rail.target=60;v.selected[c][a]=i;
   key(&v,MP_SV_INFO,3000);if(rows[i].info&&*rows[i].info){assert(v.modal==MP_SV_INFO_MODAL);draw(&v);assert(v.info_lines>0&&v.info_lines<6);assert(v.info_box.y>=64&&v.info_box.y+(int)v.info_box.height<=720);}else assert(!v.modal);
  }
 }
 mp_sv_init(&v);v.category=MP_SV_GAMES;key(&v,MP_SV_ACCEPT,4000);mp_sv_tick(&v,4300,1);draw(&v);
 uint32_t header[960*52];memcpy(header,normal+80*960,sizeof header);
 for(unsigned i=0;i<10;i++)key(&v,MP_SV_DOWN,4400+i);draw(&v);assert(v.scroll[MP_SV_GAMES][0]>0);assert(!memcmp(header,normal+80*960,sizeof header));screenshot(&v,out,"scrolled");
 /* Same pixels on the MP1 portrait scanout and a normal host surface. */
 struct mp_font_surface rotated={portrait+959*720,960,720,-720,1};
 for(unsigned mode=0;mode<4;mode++){
  mp_sv_init(&v);if(mode){key(&v,MP_SV_ACCEPT,5000);mp_sv_tick(&v,mode==1?5100:5400,1);}if(mode==3)key(&v,MP_SV_INFO,5500);
  draw(&v);mp_sv_draw(&v,&snapshot,&mp_theme_default,&rotated);
  for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(normal[y*960+x]==portrait[(959-x)*720+y]);
 }
 mp_sv_init(&v);key(&v,MP_SV_ACCEPT,6000);mp_sv_tick(&v,6000,0);assert(v.rail_px==60);
 key(&v,MP_SV_BACK,6100);assert(key(&v,MP_SV_BACK,6200).action==MP_SV_EXIT);
 struct mp_sv_snapshot unavailable={.battery_level=-1};struct mp_sv_row rows[MP_SV_ROWS];
 assert(mp_sv_rows(MP_SV_DISPLAY,0,&unavailable,rows)&&rows[0].kind==MP_SV_READ);
 assert(mp_sv_rows(MP_SV_NETWORK,0,&unavailable,rows)&&rows[0].kind==MP_SV_READ);
 puts("Settings view: navigation, interrupted animation, modal ownership, cancel/apply, conditional help, content sizing, sticky scrolling, gutters, ink centering, idle deadlines and portrait parity passed.");return 0;
}
