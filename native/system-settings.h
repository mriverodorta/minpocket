/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SYSTEM_SETTINGS_H
#define MP_SYSTEM_SETTINGS_H
/* PREVIEW_DELAY: seconds a Home game stays selected before its R2 play legend fades in (0 = previews off).
 * PREVIEW_AUDIO: retired (T127; preview sound is always on). Still parsed and saved so settings files stay
 * compatible; nothing reads it. */
enum mp_setting_key {
 MP_SETTING_VOLUME, MP_SETTING_BRIGHTNESS, MP_SETTING_REFRESH, MP_SETTING_AUDIO_POLICY,
 MP_SETTING_NATIVE_COUNT, MP_SETTING_WIFI=MP_SETTING_NATIVE_COUNT, MP_SETTING_SSH,
 MP_SETTING_SCREEN_OFF, MP_SETTING_DIM_BEFORE_OFF, MP_SETTING_BATTERY_CRITICAL,
 MP_SETTING_WIFI_SLEEP, MP_SETTING_CONFIRM_B, MP_SETTING_REPEAT_DELAY, MP_SETTING_REPEAT_INTERVAL, MP_SETTING_KEYBOARD_BINDINGS, MP_SETTING_SOUND_OUTPUT, MP_SETTING_NAV_SOUND, MP_SETTING_NOTIFICATION_SOUND, MP_SETTING_NAV_TONE, MP_SETTING_NAV_VOLUME, MP_SETTING_NOTIFICATION_TONE, MP_SETTING_NOTIFICATION_VOLUME, MP_SETTING_ANIMATIONS, MP_SETTING_MOTION, MP_SETTING_BUTTON_HINTS, MP_SETTING_BATTERY_PERCENT, MP_SETTING_WIFI_INDICATOR, MP_SETTING_TASK_INDICATORS, MP_SETTING_ART_TRANSITIONS, MP_SETTING_CLOCK_MODE, MP_SETTING_TYPEFACE, MP_SETTING_ICONS, MP_SETTING_THEME, MP_SETTING_PREVIEW_DELAY, MP_SETTING_PREVIEW_AUDIO, MP_SETTING_COUNT
};
struct mp_settings;
const char *mp_setting_name(enum mp_setting_key);
int mp_setting_read(const char *directory,enum mp_setting_key,int *value);
int mp_setting_write(const char *directory,enum mp_setting_key,int value);
/* The worker waits for Data readiness. No filesystem operation runs on the caller. */
struct mp_settings *mp_settings_open(const char *directory,const char *ready_path,
                                     const int defaults[MP_SETTING_NATIVE_COUNT]);
int mp_settings_get(struct mp_settings *,enum mp_setting_key,int *value);
void mp_settings_set(struct mp_settings *,enum mp_setting_key,int value);
int mp_settings_flush(struct mp_settings *);
void mp_settings_request_flush(struct mp_settings *);
int mp_settings_pending(struct mp_settings *);
void mp_settings_close(struct mp_settings *);
#endif
