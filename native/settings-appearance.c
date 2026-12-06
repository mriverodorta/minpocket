#include "sdk/include/minpocket-theme.h"
/* SPDX-License-Identifier: GPL-2.0-only */
#include "settings-view.h"
#include <stdio.h>
static mp_ui_choice fonts[MP_UI_WORKSPACE_ROWS],icons[MP_UI_WORKSPACE_ROWS];
static unsigned style_pages[2];
static unsigned style_choices(int glyphs,unsigned page,mp_ui_choice *choices)
{
 unsigned count=glyphs?mp_style_icon_count():mp_style_font_count(),pages=(count+13)/14,n=0;
 if(page>=pages)page=0;
 for(unsigned i=page*14;i<count&&i<(page+1)*14;i++){
  unsigned id=glyphs?mp_style_icon_at(i):mp_style_font_at(i);
  choices[n++]=(mp_ui_choice){glyphs?mp_style_icon_name(id):mp_style_font_name(id),(int)id};
 }
 if(page)choices[n++]=(mp_ui_choice){"Previous page",-2-(int)(page-1)};
 if(page+1<pages)choices[n++]=(mp_ui_choice){"Next page",-2-(int)(page+1)};
 return n;
}
int mp_sv_style_page(struct mp_settings_view *v,unsigned action,int value)
{
 if(value>=0||value < -5||(action!=MP_SV_TYPEFACE&&action!=MP_SV_ICONS))return 0;
 int glyphs=action==MP_SV_ICONS;unsigned page=(unsigned)(-2-value);style_pages[glyphs]=page;
 v->modal_choice_count=style_choices(glyphs,page,v->modal_choices);v->modal=MP_SV_CHOICE_MODAL;v->choice_action=action;v->choice=0;
 snprintf(v->info_title,sizeof v->info_title,"%s",glyphs?"Icons":"Typeface");return 1;
}
static const mp_ui_choice motions[]={{"Normal",0},{"Reduced",1}};
static const mp_ui_choice transitions[]={{"Standard",0},{"Instant",1}};
static const mp_ui_choice preview_delays[]={{"Off",0},{"After 1 second",1},{"After 2 seconds",2},{"After 3 seconds",3},{"After 5 seconds",5},{"After 10 seconds",10}};
static const mp_ui_choice clocks[]={{"Hidden",0},{"12-hour",1},{"24-hour",2}};
static struct mp_sv_row *add(struct mp_sv_row *r,unsigned *n,const char *label,const char *text,const char *info,enum mp_ui_setting_kind kind,unsigned action,int value)
{struct mp_sv_row *out=&r[(*n)++];*out=(struct mp_sv_row){.label=label,.info=info,.kind=kind,.action=action,.value=value};snprintf(out->text,sizeof out->text,"%s",text?text:"");return out;}
unsigned mp_sv_appearance_rows(int advanced,const struct mp_sv_snapshot *s,struct mp_sv_row r[MP_SV_ROWS])
{
 unsigned n=0;struct mp_sv_row *v;
#define READ(label,text,info) add(r,&n,label,text,info,MP_SV_READ,0,0)
#define SWITCH(label,info,action,value) add(r,&n,label,"",info,s->ready?MP_SV_SWITCH:MP_SV_READ,action,value)
 if(advanced){
  SWITCH("Battery percentage","Hide normal readings. Critical charge always shows the red percentage and battery warning.",MP_SV_BATTERY_PERCENT,s->battery_percent);
  SWITCH("Wi-Fi indicator","Show the Wi-Fi icon. This does not change the connection or Wi-Fi sleep.",MP_SV_WIFI_INDICATOR,s->wifi_indicator);
  SWITCH("Task indicators","Show background-task icons and progress. Tasks continue when their indicators are hidden.",MP_SV_TASK_INDICATORS,s->task_indicators);
  READ("Critical alerts","Always visible","Appearance preferences cannot hide critical battery warnings or disable voltage protection.");return n;
 }
 static mp_ui_choice themes[MP_THEME_MAX];unsigned count=mp_theme_count();for(unsigned i=0;i<count;i++){unsigned id=mp_theme_at(i);themes[i]=(mp_ui_choice){mp_theme_name(id),(int)id};}
 v=add(r,&n,"Theme",mp_theme_name((unsigned)s->theme),"Change colors, shared components and screen layouts. Typeface and Icons keep your choices.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_THEME,s->theme);v->choices=themes;v->choice_count=count;
 v=add(r,&n,"Typeface",mp_style_font_name((unsigned)s->typeface),"Choose the system text font. Icons keep their own selection.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_TYPEFACE,s->typeface);v->choices=fonts;v->choice_count=style_choices(0,style_pages[0],fonts);
 v=add(r,&n,"Icons",mp_style_icon_name((unsigned)s->icons),"Choose system icons independently of the font. Battery slots and controls keep their meaning.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_ICONS,s->icons);v->choices=icons;v->choice_count=style_choices(1,style_pages[1],icons);
 SWITCH("Animations","Enable interface transitions. Turning this off keeps a static critical battery warning.",MP_SV_ANIMATIONS,s->animations);
 if(s->animations){v=add(r,&n,"Motion",s->motion?"Reduced":"Normal","Reduced motion removes sliding and resizing. Non-spatial feedback stays available.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_MOTION,s->motion);v->choices=motions;v->choice_count=2;}
 SWITCH("Button hints","Show standard menu and keyboard button legends. Explicit keyboard help and modal actions remain available.",MP_SV_BUTTON_HINTS,s->button_hints);
 add(r,&n,"Status bar","Configure","Choose optional status indicators. Clock settings are under System, Clock.",s->ready?MP_SV_OPEN:MP_SV_READ,MP_SV_STATUS_BAR,0);
 v=add(r,&n,"Artwork transitions",s->art_transitions?"Instant":"Standard","Choose animated or immediate card artwork and caption transitions. Animations must be enabled.",s->ready&&s->animations?MP_SV_CHOICE:MP_SV_READ,MP_SV_ART_TRANSITIONS,s->art_transitions);v->choices=transitions;v->choice_count=2;
 {const char *delay="After 3 seconds";for(unsigned i=0;i<6;i++)if(preview_delays[i].value==s->preview_delay)delay=preview_delays[i].label;
  v=add(r,&n,"Video previews",delay,"Show R2 Play on Home after a game with a preview video stays selected this long. The video starts only when you press R2. Off hides it.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_PREVIEW_DELAY,s->preview_delay);v->choices=preview_delays;v->choice_count=6;}
 add(r,&n,"Apply theme defaults","Apply","Use this theme’s recommended typeface and icon set.",s->ready?MP_SV_OPEN:MP_SV_READ,MP_SV_THEME_DEFAULTS,0);
 v=add(r,&n,"Restore appearance","Restore","Restore typeface, icons, motion, hints, video previews and optional indicators. Clock, Display, Sound and battery protection stay unchanged.",s->ready?MP_UI_SETTING_CONFIRM:MP_SV_READ,MP_SV_RESET_APPEARANCE,0);v->confirm_title="Restore appearance?";v->confirm_message="Restore Appearance defaults, including 3-second video previews. Clock settings stay unchanged.";v->confirm_accept="Restore";return n;
#undef READ
#undef SWITCH
}
unsigned mp_sv_clock_rows(const struct mp_sv_snapshot *s,struct mp_sv_row r[MP_SV_ROWS])
{
 unsigned n=0;struct mp_sv_row *v=add(r,&n,"Clock display",s->clock_mode==0?"Hidden":s->clock_mode==1?"12-hour":"24-hour","Choose the status clock format. Hidden does not stop the system clock.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_CLOCK_MODE,s->clock_mode);v->choices=clocks;v->choice_count=3;
 add(r,&n,"Timezone",s->timezone[0]?s->timezone:"System local time","The clock uses the existing system timezone.",MP_SV_READ,0,0);
 v=add(r,&n,"Restore clock","Restore","Restore the 24-hour status clock. Time and timezone stay unchanged.",s->ready?MP_UI_SETTING_CONFIRM:MP_SV_READ,MP_SV_RESET_CLOCK,0);v->confirm_title="Restore clock display?";v->confirm_message="Show the status clock in 24-hour format. Time and timezone stay unchanged.";v->confirm_accept="Restore";return n;
}
