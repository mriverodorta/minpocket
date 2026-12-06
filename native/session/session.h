/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_H
#define MP_SESSION_H
#include "protocol.h"
#include "sound-policy.h"
#include "../sdk/include/minpocket-keyboard.h"
#include "../font.h"
#include "../sdk/include/minpocket.h"
#include <linux/input.h>
#include <poll.h>
#include <sys/types.h>
struct mp_session;
struct mp_status_bar;
struct mp_ui_rect;
struct mp_settings;
struct mp_session_direct_av {
    void *context;
    int (*open)(void *, int *volume_fd);
    int (*focus)(void *, int);
    void (*close)(void *);
};
/* The reader returns one bit per axis whose current value it obtained. */
typedef unsigned (*mp_session_joystick_focus)(void *context, int active, int32_t *axes);
/* Allocate and initialize only after the second confirmed display refresh. */
struct mp_session *mp_session_start(uint64_t second_refresh_ns,
                                    mp_session_joystick_focus joystick, void *context);
void mp_session_enable_direct_av(struct mp_session *, const struct mp_session_direct_av *);
int mp_session_audio_state(const struct mp_session *,struct mp_audio_state *);
void mp_session_settings(struct mp_session *,struct mp_settings *);
uint64_t mp_session_volume_change(const struct mp_session *, int *volume);
/* 1 when M is held (and marks it used, so its release opens nothing): the caller handles the pair. */
int mp_session_mode_combo(struct mp_session *);
int mp_session_open(struct mp_session *,const char *id);
unsigned mp_session_installed_count(const struct mp_session *);
int mp_session_installed(const struct mp_session *,const char *id);
int mp_session_open_gba(struct mp_session *,const char *rom);
int mp_session_open_game(struct mp_session *,const char *rom);
void mp_session_prepare_game(struct mp_session *,const char *rom);
int mp_session_register(struct mp_session *,const struct mp_app_descriptor *);
int mp_session_pollfds(struct mp_session *,struct pollfd *,int capacity);
void mp_session_render_health(struct mp_session *,int healthy);
int mp_session_tick(struct mp_session *,uint64_t now_ms);
void mp_session_sync_joystick(struct mp_session *);
void mp_session_capture_input(struct mp_session *,int capture);
int mp_session_text_entry(struct mp_session *,const struct mp_keyboard_field *,unsigned,const char *,const char *,mp_keyboard_accept_fn,void *);
int mp_session_text_active(const struct mp_session *);
unsigned mp_session_text_wait(const struct mp_session *,uint64_t);
void mp_session_paint_text(struct mp_session *,const struct mp_font_surface *);
int mp_session_input(struct mp_session *,const struct input_event *);
/* Optional feedback flag does not change event routing or ownership. */
int mp_session_input_with_feedback(struct mp_session *,const struct input_event *,int navigation_feedback);
void mp_session_sound_preview(struct mp_session *,unsigned effect,int sound);
/* Home preview sound: one packet of MP_AUDIO_FRAMES stereo S16 frames (faded by the caller); NULL discards what
 * the audio service has queued. Returns -1 when Home is not the foreground or the packet was not sent. */
int mp_session_home_audio(struct mp_session *,const int16_t *samples);
/* Feedback for launcher-owned timer repeats; never synthesize another input. */
void mp_session_navigation_repeat(struct mp_session *);
int mp_session_grab(struct mp_session *,int fd);
int mp_session_presenting(const struct mp_session *);
int mp_session_presenting_emulator(const struct mp_session *);
int mp_session_launcher_mode(const struct mp_session *,uint64_t *pressed_ms);
int mp_session_switcher(const struct mp_session *);
/* A system modal (the power dialog) that must be visible over a direct-display game. open=1 pauses the direct
 * game in the foreground (focus moves to the launcher, the game stays the shutdown checkpoint target);
 * open=0 refocuses that game. Returns 0 when nothing needed to change. */
int mp_session_system_modal(struct mp_session *,int open);
void mp_session_paint(struct mp_session *,const struct mp_font_surface *);
/* SDK 1.14.0 damage-aware presents. mp_session_frame_mark(): the foreground slot and its frame count, to keep with a
 * screen buffer painted from it. mp_session_paint_since(): copies only what the foreground app changed after that
 * mark into a buffer that holds that frame; 0 when that is not known (another app, an emulator, a frame without
 * damage, too old), so the caller paints everything. bounds: what was copied, in frame coordinates. */
unsigned mp_session_frame_mark(const struct mp_session *,unsigned *slot);
int mp_session_paint_since(struct mp_session *,const struct mp_font_surface *,unsigned slot,unsigned frames,
                           struct mp_ui_rect *bounds);
void mp_session_paint_switcher(struct mp_session *,const struct mp_font_surface *);
struct mp_task_view;
/* The switcher's tasks (up to capacity) and the selected one, for drawing it elsewhere (UI 2, T124 M5); 0 when the
 * switcher is closed. The strings stay valid until the session's next input or event. */
unsigned mp_session_switcher_tasks(struct mp_session *,struct mp_task_view *,unsigned capacity,unsigned *selected);
int mp_session_notifications_visible(const struct mp_session *);
unsigned mp_session_notifications_wait(const struct mp_session *,uint64_t now_ms);
void mp_session_paint_notifications(const struct mp_session *,const struct mp_font_surface *,struct mp_ui_rect tray);
/* Hands every queued notification to take (oldest first) and empties the queue: the system overlay (UI 2, T124)
 * shows them instead of the session's own drawing. Returns how many were handed over. */
struct mp_notification_entry;
unsigned mp_session_take_notifications(struct mp_session *,void (*take)(void *,const struct mp_notification_entry *),void *context);
void mp_session_notify(struct mp_session *,enum mp_notification_type,const char *message);
/* M + R1 was pressed: returns 1 once per press and writes a file-name-safe label for the screen in front (game ROM
 * name, app name or "Home"). The launcher captures and encodes the frame (SDK mp_media_jpeg_start). */
int mp_session_screenshot_request(struct mp_session *,char *label,size_t size);
void mp_session_power_critical(struct mp_session *,uint64_t now);
void mp_session_power_begin(struct mp_session *,int action,uint64_t now);
int mp_session_power_error(struct mp_session *,uint64_t now);
int mp_session_checkpoint_armed(const struct mp_session *);
void mp_session_expect_boot_resume(struct mp_session *,int);
/* Report the launcher's primary event descriptor after discovery, or -1 before
 * removal. The session opens a separate non-grabbing key-query client. */
void mp_session_primary_input(struct mp_session *,int fd);
int mp_session_boot_resuming(const struct mp_session *);
int mp_session_power_ready(struct mp_session *,uint64_t now);
void mp_session_power_end(struct mp_session *,int resumed);
void mp_session_prepare_poweroff(struct mp_session *);
/* True only when managed applications and storage administration have exited. */
int mp_session_storage_idle(const struct mp_session *);
void mp_session_painted(struct mp_session *);
void mp_session_frame_submitted(struct mp_session *);
int mp_session_child(struct mp_session *,pid_t pid,int status);
int mp_session_can_restart(const struct mp_session *);
int mp_session_tray_icon(const struct mp_session *);
int mp_session_tray(const struct mp_session *,char *label,size_t capacity);
void mp_session_status_bar(struct mp_session *,struct mp_status_bar *,uint64_t);
void mp_session_update_indicators(struct mp_session *,uint64_t);
void mp_session_paint_apps(struct mp_session *,const struct mp_font_surface *,unsigned *selection);
int mp_session_apps_key(struct mp_session *,unsigned *selection,int horizontal,int vertical,int activate);
void mp_session_emit(struct mp_session *,const char *topic,int value);
#endif
