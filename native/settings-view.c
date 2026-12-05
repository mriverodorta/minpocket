// SPDX-License-Identifier: GPL-2.0-only
#include "settings-view.h"
#include "sdk/include/minpocket-scene.h"
static mp_ui_scene *settings_scene;
#include "pixelarticons-font.generated.h"
#include "button-prompts-extended.h"
#include "sdk/include/minpocket-keyboard-settings.h"
#include "brand.h"
#include "session/navigation-sounds.h"
#include "session/notification-sounds.h"
#define MP_NOTICE_CHOICE(id,label) {label,MP_NOTIFICATION_SOUND_##id},
static const mp_ui_choice notification_choices[]={MP_NOTIFICATION_SOUNDS(MP_NOTICE_CHOICE)};
#undef MP_NOTICE_CHOICE
#define MP_NAV_CHOICE(id,label) {label,MP_NAV_SOUND_##id},
static const mp_ui_choice navigation_choices[]={MP_NAVIGATION_SOUNDS(MP_NAV_CHOICE)};
#undef MP_NAV_CHOICE
#include <stdio.h>
/* Settings owns content and application actions. The SDK owns its UI. */
static const uint8_t *const icons[]={mp_icon_font_monitor,mp_icon_font_volume_2,mp_icon_font_power,
 mp_icon_font_wifi,mp_icon_font_gamepad,mp_icon_font_album,mp_icon_font_book_open,mp_icon_font_grid_3x3,
 mp_icon_font_tools,mp_icon_font_folder,mp_icon_font_globe,mp_icon_font_sliders_vertical};
static const mp_ui_choice refresh_choices[]={{"60 Hz",60},{"120 Hz",120}};
static const mp_ui_choice output_choices[]={{"Automatic",0},{"Speakers",1},{"Headphones",2}};
static const mp_ui_choice audio_choices[]={{"Foreground only",0},{"Mix audio",1},{"Mute all",2}};
static const mp_ui_choice critical_choices[]={{"5% or less",5},{"10% or less",10},{"15% or less",15},{"20% or less",20}};
static const mp_ui_choice player_choices[]={{"Player 1",1},{"Player 2",2},{"Player 3",3},{"Player 4",4},{"Player 5",5},{"Player 6",6},{"Player 7",7},{"Player 8",8}};
static const mp_ui_choice confirm_choices[]={{"A confirms",0},{"B confirms",1}};
static const mp_ui_choice timeout_choices[]={{"Never",0},{"30 seconds",30},{"1 minute",60},{"2 minutes",120},{"5 minutes",300},{"10 minutes",600},{"20 minutes",1200},{"30 minutes",1800}};
static unsigned rows(void *data,unsigned category,int advanced,struct mp_ui_setting_row *out)
{
 unsigned n=mp_sv_rows(category,advanced,data,out);
 for(unsigned i=0;i<n;i++){
  struct mp_ui_setting_row *r=&out[i];
  if(r->action>=MP_SV_CONTROLLER0&&r->action<MP_SV_CONTROLLER0+MP_CONTROLLERS_MAX){r->choices=player_choices;r->choice_count=((const struct mp_sv_snapshot *)data)->controller_count;}
  else if(r->action==MP_SV_REFRESH){r->choices=refresh_choices;r->choice_count=2;}
  else if(r->action==MP_SV_NOTIFICATION_TONE){r->choices=notification_choices;r->choice_count=MP_NOTIFICATION_SOUND_COUNT;}
  else if(r->action==MP_SV_NAV_TONE){r->choices=navigation_choices;r->choice_count=MP_NAV_SOUND_COUNT;}
  else if(r->action==MP_SV_SOUND_OUTPUT){r->choices=output_choices;r->choice_count=3;}
  else if(r->action==MP_SV_AUDIO_POLICY){r->choices=audio_choices;r->choice_count=3;}
  else if(r->action==MP_SV_SCREEN_OFF){r->choices=timeout_choices;r->choice_count=sizeof timeout_choices/sizeof timeout_choices[0];}
  else if(r->action==MP_SV_BATTERY_CRITICAL){r->choices=critical_choices;r->choice_count=sizeof critical_choices/sizeof critical_choices[0];}
  else if(r->action==MP_SV_CONFIRM_B){r->choices=confirm_choices;r->choice_count=2;}
  else if(r->action==MP_SV_RESET_DISPLAY&&r->kind==MP_SV_OPEN){r->kind=MP_UI_SETTING_CONFIRM;r->confirm_accept="Reset";r->confirm_title="Reset display settings?";r->confirm_message="50% brightness, 60 Hz, screen off Never, dim enabled.";}
 }
 return n;
}
static mp_ui_workspace_config config(const struct mp_sv_snapshot *snapshot,mp_ui_category *categories)
{
 for(unsigned i=0;i<MP_SV_CATEGORIES;i++)categories[i]=(mp_ui_category){mp_sv_category_name(i),mp_sv_category_info(i),icons[i]};
 return (mp_ui_workspace_config){.title="Settings",.brand_rgba=mp_brand_rail,.brand_width=MP_BRAND_RAIL_WIDTH,.brand_height=MP_BRAND_RAIL_HEIGHT,.categories=categories,.category_count=MP_SV_CATEGORIES,.rows=rows,.data=(void *)snapshot,.exit_action=MP_SV_EXIT};
}
enum mp_sv_action mp_sv_choice_preview_action(const struct mp_settings_view *v)
{
 if(!v||v->modal!=MP_SV_CHOICE_MODAL)return MP_SV_NONE;
 if(v->category==MP_SV_APPEARANCE&&v->choice_action==MP_SV_THEME)return MP_SV_PREVIEW_THEME;
 if(v->category!=MP_SV_SOUND)return MP_SV_NONE;
 return v->choice_action==MP_SV_NAV_TONE?MP_SV_PREVIEW_NAV:v->choice_action==MP_SV_NOTIFICATION_TONE?MP_SV_PREVIEW_NOTIFICATION:MP_SV_NONE;
}
static mp_ui_choice_action preview_action(const struct mp_settings_view *v)
{return (mp_ui_choice_action){mp_sv_choice_preview_action(v),"Preview"};}
void mp_sv_init(struct mp_settings_view *v){mp_ui_workspace_init(v);if(settings_scene){mp_ui_scene_screen(settings_scene,"settings");mp_ui_scene_focus_source(settings_scene,"settings.categories");}}
int mp_sv_tick(struct mp_settings_view *v,uint64_t now,int animate){int changed=mp_ui_workspace_tick(v,now,animate);if(settings_scene)changed|=mp_ui_scene_tick(settings_scene,now,animate);return changed;}
unsigned mp_sv_wait(const struct mp_settings_view *v,uint64_t now){unsigned wait=mp_ui_workspace_wait(v,now),scene=mp_ui_scene_wait(settings_scene,now);return scene<wait?scene:wait;}
const char *mp_sv_info(const struct mp_settings_view *v,const struct mp_sv_snapshot *s){mp_ui_category categories[MP_SV_CATEGORIES];mp_ui_workspace_config c=config(s,categories);return mp_ui_workspace_info(v,&c);}
struct mp_sv_event mp_sv_key(struct mp_settings_view *v,const struct mp_sv_snapshot *s,enum mp_sv_key key,uint64_t now)
{
 if(v->category==MP_SV_NETWORK&&s->network_page&&!v->categories&&!v->modal&&key==MP_SV_BACK)return (struct mp_sv_event){MP_SV_NET_BACK,0};
 if(v->category==MP_SV_SOUND&&v->advanced&&s->sound_page==1&&!v->modal&&key==MP_SV_BACK)return (struct mp_sv_event){MP_SV_AUDIO_DIAGNOSTICS_BACK,0};
 mp_ui_category categories[MP_SV_CATEGORIES];mp_ui_workspace_config c=config(s,categories);mp_ui_choice_action preview=preview_action(v);mp_ui_component_event e=mp_ui_workspace_scene_key(settings_scene,v,&c,(enum mp_ui_workspace_key)key,now,&preview);return (struct mp_sv_event){(enum mp_sv_action)e.action,e.value};
}
void mp_sv_refresh_preview(struct mp_settings_view *v,int previous,int next,uint64_t now){char title[96];snprintf(title,sizeof title,"Keep %d Hz?",next);mp_ui_workspace_preview(v,title,previous,next,MP_SV_REFRESH,MP_SV_REFRESH_KEEP,now);}
void mp_sv_draw(struct mp_settings_view *v,const struct mp_sv_snapshot *s,const struct mp_theme *t,const struct mp_font_surface *surface)
{
 mp_ui_category categories[MP_SV_CATEGORIES];mp_ui_workspace_config c=config(s,categories);
 mp_ui_component_theme theme=mp_ui_component_default_theme();
 mp_ui_canvas canvas={surface->pixels,surface->width,surface->height,surface->x_stride,surface->y_stride};
 mp_ui_workspace_notes notes={0};
 if(v->category==MP_SV_APPEARANCE&&s->appearance_error[0])notes.footer=(mp_ui_workspace_note){.text=s->appearance_error,.color=MP_THEME_ALERT_RED};
 if(v->category==MP_SV_NETWORK&&!v->advanced){
  if(!s->network_page&&s->network_available&&s->ssh&&(s->ssh_running||s->ssh_failed))notes.rows[6]=(mp_ui_workspace_note){.text=s->ssh_running?"Running":"Error",.color=s->ssh_running?UINT32_C(0x9ece6a):MP_THEME_ALERT_RED,.selected_color=s->ssh_running?UINT32_C(0x245c31):UINT32_C(0x8a1838)};
  if(s->network&&s->network->busy)notes.footer=(mp_ui_workspace_note){.text="Working...",.color=t->colors.muted};
  if(s->network&&s->network->error[0])notes.footer=(mp_ui_workspace_note){.text=s->network->error,.color=MP_THEME_ALERT_RED};
  if(s->network_error[0])notes.footer=(mp_ui_workspace_note){.text=s->network_error,.color=MP_THEME_ALERT_RED};
 }
 if(v->category==MP_SV_CONTROLS&&v->advanced&&s->controls_page==2&&s->controller_error[0])notes.footer=(mp_ui_workspace_note){.text=s->controller_error,.color=MP_THEME_ALERT_RED};
 if(v->category==MP_SV_SOUND&&s->audio_ready&&s->audio.route_error)notes.footer=(mp_ui_workspace_note){.text="Could not apply the audio output. Check Audio diagnostics.",.color=MP_THEME_ALERT_RED};
 const char *page=v->category==MP_SV_APPEARANCE&&v->advanced?"Status bar":v->category==MP_SV_SYSTEM&&v->advanced?"Clock":v->category==MP_SV_NETWORK?mp_sv_network_title(s):v->category==MP_SV_SOUND&&v->advanced&&s->sound_page==1?"Audio diagnostics":v->category==MP_SV_CONTROLS&&v->advanced?(s->controls_page==1?"Keyboard":"Controllers"):NULL;
 mp_ui_workspace_glyphs glyphs={0};
 if(v->category==MP_SV_CONTROLS&&v->advanced&&s->controls_page==1){
  mp_keyboard_settings keys;if(mp_keyboard_settings_decode((unsigned)s->keyboard_bindings,&keys))mp_keyboard_settings_decode(MP_KEYBOARD_BINDINGS_DEFAULT,&keys);
  for(unsigned i=0;i<MP_KS_COUNT;i++)glyphs.rows[i]=mp_keyboard_shortcut_glyph(&keys,i);
  glyphs.rows[MP_KS_COUNT]=mp_icon_font_mp1_button_select_outline;
  if(v->modal==MP_UI_WORKSPACE_CHOICE_MODAL&&v->choice_action>=MP_SV_KEYBOARD_BINDING0&&v->choice_action<MP_SV_KEYBOARD_BINDING0+MP_KS_COUNT){
   for(unsigned i=0;i<MP_KS_COUNT;i++){keys.button[MP_KS_DELETE]=i;glyphs.choices[i]=mp_keyboard_shortcut_glyph(&keys,MP_KS_DELETE);}
  }
 }
 mp_ui_choice_action preview=preview_action(v);
 if(!settings_scene){settings_scene=mp_ui_scene_create();if(settings_scene)mp_ui_scene_screen(settings_scene,"settings");}
 if(settings_scene){mp_ui_scene_sync(settings_scene,v->now_ms);mp_ui_scene_tick(settings_scene,v->now_ms,1);}
 if(settings_scene)(void)mp_ui_workspace_scene_draw(settings_scene,v,&c,&theme,&canvas,&notes,page,&glyphs,&preview);
 else (void)mp_ui_workspace_draw_choice_action(v,&c,&theme,&canvas,&notes,page,&glyphs,&preview);
}
int mp_sv_row_top(unsigned i){return mp_ui_workspace_row_top(i);}
int mp_sv_category_top(unsigned i){return mp_ui_workspace_category_top(i,MP_SV_CATEGORIES);}
