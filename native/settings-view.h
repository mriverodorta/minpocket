// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_SETTINGS_VIEW_H
#define MP_SETTINGS_VIEW_H
#include "theme.h"
#include "session/sound-policy.h"
#include "sdk/include/minpocket-controllers.h"
#include "text-wrap.h"
#include "sdk/include/minpocket-components.h"
#include "network-settings.h"

enum mp_sv_category { MP_SV_DISPLAY,MP_SV_SOUND,MP_SV_POWER,MP_SV_NETWORK,
 MP_SV_CONTROLS,MP_SV_APPEARANCE,MP_SV_LIBRARY,MP_SV_GAMES,MP_SV_APPS,
 MP_SV_STORAGE,MP_SV_LANGUAGE,MP_SV_SYSTEM,MP_SV_CATEGORIES };
#define MP_SV_READ MP_UI_SETTING_READ
#define MP_SV_SLIDER MP_UI_SETTING_SLIDER
#define MP_SV_SWITCH MP_UI_SETTING_SWITCH
#define MP_SV_CHOICE MP_UI_SETTING_CHOICE
#define MP_SV_OPEN MP_UI_SETTING_OPEN
#define MP_SV_ADVANCED MP_UI_SETTING_ADVANCED
enum mp_sv_action { MP_SV_NONE,MP_SV_EXIT,MP_SV_BRIGHTNESS,MP_SV_VOLUME,MP_SV_REFRESH,
 MP_SV_REFRESH_KEEP,MP_SV_AUDIO_POLICY,MP_SV_WIFI,MP_SV_SSH,MP_SV_POWER_MENU,MP_SV_OPEN_APPS,
 MP_SV_OPEN_FILES,MP_SV_OPEN_KEYS,MP_SV_OPEN_SCRAPER,MP_SV_SCREEN_OFF,MP_SV_DIM_BEFORE_OFF,MP_SV_RESET_DISPLAY,MP_SV_BATTERY_CRITICAL,MP_SV_WIFI_SLEEP,MP_SV_CONFIRM_B,MP_SV_REPEAT_DELAY,MP_SV_REPEAT_INTERVAL,MP_SV_OPEN_KEYBOARD,MP_SV_OPEN_CONTROLLERS,MP_SV_RESET_KEYBOARD,MP_SV_KEYBOARD_BINDING0=32,MP_SV_CONTROLLER0=64,MP_SV_SOUND_OUTPUT=80,MP_SV_NAV_SOUND,MP_SV_NOTIFICATION_SOUND,MP_SV_AUDIO_DIAGNOSTICS,MP_SV_AUDIO_DIAGNOSTICS_BACK,MP_SV_RESET_AUDIO,MP_SV_NAV_TONE,MP_SV_NAV_VOLUME,MP_SV_NOTIFICATION_TONE,MP_SV_NOTIFICATION_VOLUME,MP_SV_PREVIEW_NAV,MP_SV_PREVIEW_NOTIFICATION,MP_SV_PREVIEW_AUDIO,
 MP_SV_NET_AVAILABLE=128,MP_SV_NET_SAVED,MP_SV_NET_DETAILS,MP_SV_NET_HOSTNAME,MP_SV_NET_IP_OPEN,MP_SV_NET_BACK,MP_SV_NET_SCAN,MP_SV_NET_MANUAL,MP_SV_NET_NEXT,MP_SV_NET_PREVIOUS,MP_SV_NET_SSID,MP_SV_NET_SECURITY,MP_SV_NET_JOIN,MP_SV_NET_CONNECT,MP_SV_NET_AUTOMATIC,MP_SV_NET_PRIORITY,MP_SV_NET_PASSWORD,MP_SV_NET_FORGET,MP_SV_NET_DIAGNOSTICS_OPEN,MP_SV_NET_DIAGNOSTICS_RUN,MP_SV_NET_IP_MODE,MP_SV_NET_DNS_MODE,MP_SV_NET_IP_EDIT,MP_SV_NET_IP_APPLY,MP_SV_NET_IP_KEEP,MP_SV_NET_IP_REVERT,MP_SV_NET_SAVE,MP_SV_NET_AP0=160,MP_SV_NET_SAVED0=176, MP_SV_ANIMATIONS=200, MP_SV_MOTION, MP_SV_BUTTON_HINTS, MP_SV_STATUS_BAR, MP_SV_BATTERY_PERCENT, MP_SV_WIFI_INDICATOR, MP_SV_TASK_INDICATORS, MP_SV_ART_TRANSITIONS, MP_SV_RESET_APPEARANCE, MP_SV_OPEN_CLOCK, MP_SV_CLOCK_MODE, MP_SV_RESET_CLOCK, MP_SV_TYPEFACE, MP_SV_ICONS, MP_SV_THEME, MP_SV_PREVIEW_THEME, MP_SV_THEME_DEFAULTS, MP_SV_PREVIEW_DELAY };
enum mp_sv_key { MP_SV_UP,MP_SV_DOWN,MP_SV_LEFT,MP_SV_RIGHT,MP_SV_ACCEPT,MP_SV_BACK,MP_SV_INFO };
#define MP_SV_NO_MODAL MP_UI_WORKSPACE_NO_MODAL
#define MP_SV_INFO_MODAL MP_UI_WORKSPACE_INFO_MODAL
#define MP_SV_CHOICE_MODAL MP_UI_WORKSPACE_CHOICE_MODAL
#define MP_SV_REFRESH_MODAL MP_UI_WORKSPACE_PREVIEW_MODAL
#define MP_SV_SLIDER_MODAL MP_UI_WORKSPACE_SLIDER_MODAL
#define MP_SV_CONFIRM_MODAL MP_UI_WORKSPACE_CONFIRM_MODAL
enum { MP_SV_ROWS=16,MP_SV_VISIBLE=9 };
#define mp_sv_row mp_ui_setting_row
enum mp_net_view_page {MP_NET_VIEW_MAIN,MP_NET_VIEW_AVAILABLE,MP_NET_VIEW_MANUAL,MP_NET_VIEW_SAVED,MP_NET_VIEW_PROFILE,MP_NET_VIEW_DETAILS,MP_NET_VIEW_IP,MP_NET_VIEW_DIAGNOSTICS,MP_NET_VIEW_COUNT};
struct mp_sv_snapshot {
 const struct mp_net_snapshot *network;unsigned network_revision,network_page,network_offset,network_profile;int network_security;char network_ssid[MP_NET_SSID];struct mp_net_ip network_ip;
 int ready,volume,brightness,max_brightness,refresh,audio_policy,screen_off,dim_before_off;
 int network_available,wifi,ssh,ssh_running,ssh_failed,battery_level,battery_state,battery_critical;
 int wifi_sleep_available,wifi_sleep,wifi_sleep_applied;char network_error[320];
 int sound_output,nav_sound,nav_tone,nav_volume,notification_sound,notification_tone,notification_volume,sound_page,audio_ready;struct mp_audio_state audio;
 int typeface,icons,theme;char appearance_error[160];
 int animations,motion,button_hints,battery_percent,wifi_indicator,task_indicators,art_transitions,clock_mode,preview_delay,preview_audio;
 int confirm_b,repeat_delay,repeat_interval,keyboard_bindings,controls_page;
 unsigned controller_count;mp_controller_info controllers[MP_CONTROLLERS_MAX];char controller_error[128];
 unsigned installed_apps;int files_app,keys_app,scraper_app;
 char address[32],kernel[80],timezone[48];
 int storage_present,storage_level;char storage_wear[32],storage_state[32],storage_trim[32]; /* eMMC todo 8.3 */
};
unsigned mp_sv_appearance_rows(int,const struct mp_sv_snapshot *,struct mp_sv_row [MP_SV_ROWS]);
unsigned mp_sv_clock_rows(const struct mp_sv_snapshot *,struct mp_sv_row [MP_SV_ROWS]);
unsigned mp_sv_network_rows(int,const struct mp_sv_snapshot *,struct mp_sv_row [MP_SV_ROWS]);
const char *mp_sv_network_title(const struct mp_sv_snapshot *);
struct mp_sv_event {enum mp_sv_action action;int value;};
#define mp_settings_view mp_ui_workspace
const char *mp_sv_category_name(unsigned);
const char *mp_sv_category_info(unsigned);
unsigned mp_sv_sound_rows(int advanced,const struct mp_sv_snapshot *,struct mp_sv_row rows[MP_SV_ROWS]);
unsigned mp_sv_rows(unsigned category,int advanced,const struct mp_sv_snapshot *,struct mp_sv_row rows[MP_SV_ROWS]);
enum mp_sv_action mp_sv_choice_preview_action(const struct mp_settings_view *);
int mp_sv_style_page(struct mp_settings_view *,unsigned action,int value);
void mp_sv_init(struct mp_settings_view *);
int mp_sv_tick(struct mp_settings_view *,uint64_t now,int animate);
unsigned mp_sv_wait(const struct mp_settings_view *,uint64_t now);
struct mp_sv_event mp_sv_key(struct mp_settings_view *,const struct mp_sv_snapshot *,enum mp_sv_key,uint64_t now);
const char *mp_sv_info(const struct mp_settings_view *,const struct mp_sv_snapshot *);
void mp_sv_refresh_preview(struct mp_settings_view *,int previous,int next,uint64_t now);
void mp_sv_draw(struct mp_settings_view *,const struct mp_sv_snapshot *,const struct mp_theme *,const struct mp_font_surface *);
int mp_sv_row_top(unsigned visible_index);
int mp_sv_category_top(unsigned category);
#endif
