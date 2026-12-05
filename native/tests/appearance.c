/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../settings-view.h"
#include "../system-settings.h"
#include "../indicators/clock.h"
#include "../indicators/battery.h"
#include "../sdk/include/minpocket-appearance.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static int find(struct mp_sv_row *r,unsigned n,unsigned action)
{for(unsigned i=0;i<n;i++)if(r[i].action==action)return (int)i;return -1;}
static unsigned fixture_rows(void *data,unsigned category,int advanced,struct mp_ui_setting_row *rows)
{(void)data;(void)category;(void)advanced;rows[0]=(struct mp_ui_setting_row){.label="Fixture",.kind=MP_UI_SETTING_READ};return 1;}
int main(void)
{
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});assert(mp_ui_appearance_duration(220,1)==220&&mp_ui_button_hints());
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,1,0});assert(!mp_ui_appearance_duration(220,1)&&mp_ui_appearance_duration(160,0)==160&&!mp_ui_button_hints());
 mp_ui_appearance_configure((mp_ui_appearance_policy){0,0,1});assert(!mp_ui_appearance_duration(160,0));mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});
 mp_ui_category category={.label="Fixture"};mp_ui_workspace_config config={.title="Fixture",.categories=&category,.category_count=1,.rows=fixture_rows};struct mp_ui_workspace workspace;mp_ui_workspace_init(&workspace);
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,1,1});mp_ui_workspace_key(&workspace,&config,MP_UI_WORKSPACE_ACCEPT,100);mp_ui_workspace_tick(&workspace,100,1);assert(workspace.rail_px==60);
 mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});mp_ui_workspace_key(&workspace,&config,MP_UI_WORKSPACE_BACK,200);mp_ui_workspace_tick(&workspace,250,1);assert(workspace.rail_px>60&&workspace.rail_px<288);
 mp_ui_appearance_configure((mp_ui_appearance_policy){0,0,1});mp_ui_workspace_tick(&workspace,251,1);assert(workspace.rail_px==288);mp_ui_appearance_configure((mp_ui_appearance_policy){1,0,1});mp_ui_workspace_tick(&workspace,252,1);assert(workspace.rail_px==288);
 struct mp_sv_snapshot s={.ready=1,.animations=1,.button_hints=1,.battery_percent=1,.wifi_indicator=1,.task_indicators=1,.clock_mode=2};struct mp_sv_row rows[MP_SV_ROWS];unsigned n=mp_sv_appearance_rows(0,&s,rows);
 assert(n==11&&find(rows,n,MP_SV_CLOCK_MODE)<0&&find(rows,n,MP_SV_OPEN_CLOCK)<0);assert(find(rows,n,MP_SV_MOTION)>=0&&rows[n-1].kind==MP_UI_SETTING_CONFIRM);
 {int pd=find(rows,n,MP_SV_PREVIEW_DELAY);assert(pd>=0&&rows[pd].kind==MP_SV_CHOICE&&rows[pd].choice_count==6&&!strcmp(rows[pd].text,"Off"));
  s.preview_delay=5;n=mp_sv_appearance_rows(0,&s,rows);pd=find(rows,n,MP_SV_PREVIEW_DELAY);assert(!strcmp(rows[pd].text,"After 5 seconds")&&rows[pd].value==5);
  n=mp_sv_sound_rows(0,&s,rows);int pa=find(rows,n,MP_SV_PREVIEW_AUDIO);assert(pa>=0&&rows[pa].kind==MP_SV_SWITCH&&rows[pa].value==0);}
 s.animations=0;n=mp_sv_appearance_rows(0,&s,rows);assert(n==10&&find(rows,n,MP_SV_MOTION)<0);int art=find(rows,n,MP_SV_ART_TRANSITIONS);assert(art>=0&&rows[art].kind==MP_SV_READ);
 n=mp_sv_appearance_rows(1,&s,rows);assert(n==4&&rows[3].kind==MP_SV_READ&&!strcmp(rows[3].text,"Always visible"));n=mp_sv_clock_rows(&s,rows);assert(n==3&&rows[0].choice_count==3&&rows[0].choices[0].value==0&&rows[0].choices[2].value==2);
 struct mp_clock_indicator clock;mp_clock_indicator_init(&clock);struct mp_ui_clock timing;struct mp_indicator_frame frame;struct mp_indicator_metrics metrics;
 mp_clock_indicator_set_mode(&clock,1);const struct {int h,m;const char *text;} cases[]={{0,0,"12:00 AM"},{12,0,"12:00 PM"},{13,5,"01:05 PM"},{23,59,"11:59 PM"}};
 for(unsigned i=0;i<4;i++){mp_clock_indicator_update(&clock,cases[i].h,cases[i].m,60000,1000+i);mp_ui_clock_begin(&timing,1000+i,1);mp_clock_indicator_ops.tick(&clock,&mp_theme_default,&timing,&frame);assert(!strcmp(clock.label,cases[i].text));assert(!mp_clock_indicator_ops.measure(&clock,&mp_theme_default,&metrics));assert(metrics.width<=metrics.max_width&&metrics.max_width<=MP_CLOCK_TEXT_WIDTH);}
 for(unsigned minute=0;minute<1440;minute++){
  mp_clock_indicator_set_mode(&clock,1);mp_clock_indicator_update(&clock,(int)(minute/60),(int)(minute%60),60000,10000+(uint64_t)minute*60000);mp_ui_clock_begin(&timing,10000+(uint64_t)minute*60000,1);mp_clock_indicator_ops.tick(&clock,&mp_theme_default,&timing,&frame);
  char expected[9];unsigned hour=minute/60;snprintf(expected,sizeof expected,"%02u:%02u %s",hour%12?hour%12:12,minute%60,hour<12?"AM":"PM");assert(!strcmp(clock.label,expected));unsigned builds=clock.stats.label_builds;mp_ui_clock_begin(&timing,timing.now_ms+1000,1);mp_clock_indicator_ops.tick(&clock,&mp_theme_default,&timing,&frame);assert(clock.stats.label_builds==builds);
 }
 mp_clock_indicator_set_mode(&clock,2);mp_clock_indicator_ops.tick(&clock,&mp_theme_default,&timing,&frame);assert(!strcmp(clock.label,"23:59"));
 struct mp_battery_indicator battery;mp_battery_indicator_init(&battery);mp_battery_indicator_update(&battery,(struct mp_battery_reading){70,MP_BATTERY_DISCHARGING},0);
 assert(!mp_battery_indicator_ops.measure(&battery,&mp_theme_default,&metrics));unsigned normal=metrics.width;mp_battery_indicator_show_percentage(&battery,0);assert(!mp_battery_indicator_ops.measure(&battery,&mp_theme_default,&metrics));unsigned icon=metrics.width;assert(icon>0&&icon<normal);
 mp_battery_indicator_set_critical_percent(&battery,20,10);mp_battery_indicator_update(&battery,(struct mp_battery_reading){15,MP_BATTERY_DISCHARGING},20);assert(!mp_battery_indicator_ops.measure(&battery,&mp_theme_default,&metrics)&&metrics.width>icon&&battery.critical);
 mp_ui_clock_begin(&timing,20,0);mp_battery_indicator_ops.tick(&battery,&mp_theme_default,&timing,&frame);assert(frame.visible&&battery.frame==0&&battery.percentage_width>0&&mp_ui_clock_wait(&timing,20)==UINT_MAX);
 char directory[]="/tmp/minpocket-appearance.XXXXXX";assert(mkdtemp(directory));const int defaults[MP_SETTING_NATIVE_COUNT]={75,8,60,0};struct mp_settings *settings=mp_settings_open(directory,NULL,defaults);assert(settings&&!mp_settings_flush(settings));int value;
 for(int key=MP_SETTING_ANIMATIONS;key<=MP_SETTING_THEME;key++){assert(!mp_settings_get(settings,key,&value));int expected=key==MP_SETTING_MOTION||key==MP_SETTING_ART_TRANSITIONS||key==MP_SETTING_TYPEFACE||key==MP_SETTING_ICONS||key==MP_SETTING_THEME?0:key==MP_SETTING_CLOCK_MODE?2:1;assert(value==expected);mp_settings_set(settings,key,key==MP_SETTING_CLOCK_MODE?1:!expected);assert(mp_setting_write(directory,key,key==MP_SETTING_TYPEFACE?MP_STYLE_FONT_MAX:key==MP_SETTING_ICONS?MP_STYLE_ICON_MAX:key==MP_SETTING_THEME?(int)MP_THEME_MAX:3));}
 /* Home video previews: 3 s delay and muted by default; only listed delays are stored. */
 assert(!mp_settings_get(settings,MP_SETTING_PREVIEW_DELAY,&value)&&value==3);assert(!mp_settings_get(settings,MP_SETTING_PREVIEW_AUDIO,&value)&&value==0);
 assert(mp_setting_write(directory,MP_SETTING_PREVIEW_DELAY,4)&&mp_setting_write(directory,MP_SETTING_PREVIEW_AUDIO,2));
 mp_settings_set(settings,MP_SETTING_PREVIEW_DELAY,10);mp_settings_set(settings,MP_SETTING_PREVIEW_AUDIO,1);
 assert(!mp_settings_flush(settings));mp_settings_close(settings);settings=mp_settings_open(directory,NULL,defaults);assert(settings&&!mp_settings_flush(settings));assert(!mp_settings_get(settings,MP_SETTING_CLOCK_MODE,&value)&&value==1);assert(!mp_settings_get(settings,MP_SETTING_PREVIEW_DELAY,&value)&&value==10);assert(!mp_settings_get(settings,MP_SETTING_PREVIEW_AUDIO,&value)&&value==1);assert(!mp_settings_get(settings,MP_SETTING_VOLUME,&value)&&value==75);assert(!mp_settings_get(settings,MP_SETTING_BATTERY_CRITICAL,&value)&&value==5);mp_settings_close(settings);
 for(int key=0;key<MP_SETTING_COUNT;key++){char path[512];snprintf(path,sizeof path,"%s/%s",directory,mp_setting_name(key));unlink(path);}assert(!rmdir(directory));
 puts("Appearance: conditional controls, shared policy, durable defaults, clock boundaries, bounded tray metrics and forced critical percentage passed.");return 0;
}
