/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SDK_H
#define MINPOCKET_SDK_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MP_SDK_ABI 1u
#define MP_WIDTH 960u
#define MP_HEIGHT 720u
#define MP_PCM_FRAMES 480u
/* ABI 1: opaque, single-thread-owned context. Colors are 0x00RRGGBB.
 * Poll and acknowledge frames before reusing their shared storage. */
typedef struct mp_client mp_client;
typedef struct mp_event {
 uint32_t type,serial;
 int32_t a,b,c;
 char text[64];
} mp_event;
enum mp_event_kind {
 MP_EVENT_INPUT=4, MP_EVENT_FOCUS=5, MP_EVENT_FRAME_DONE=6,
 MP_EVENT_QUIT=9, MP_EVENT_ERROR=13, MP_EVENT_SYSTEM=18,
 MP_EVENT_TIMER=23, MP_EVENT_FILE=25, MP_EVENT_RESULT=27,
 MP_EVENT_SYSTEM_REPLY=30, MP_EVENT_POWER_PREPARE=31, MP_EVENT_POWER_RESUMED=32,
 /* SDK-local redraw/lifecycle event. a=modal active. Never a device button. */
 MP_EVENT_THEME=65538,
 MP_EVENT_STYLE=65537,
 MP_EVENT_MODAL=65536
};
/* MP_EVENT_RESULT.b identifies the submitted command. */
enum mp_command_kind {
 MP_COMMAND_SUBSCRIBE=15, MP_COMMAND_UNSUBSCRIBE=16, MP_COMMAND_PUBLISH=17,
 MP_COMMAND_WATCH=19, MP_COMMAND_UNWATCH=20, MP_COMMAND_CRON=21,
 MP_COMMAND_INTERVAL=22, MP_COMMAND_OPEN_FILE=24
};
enum mp_indicator {MP_INDICATOR_TASK=0,MP_INDICATOR_DOWNLOAD=1,MP_INDICATOR_WARNING=2};
enum {MP_PROGRESS_HIDDEN=-1,MP_PROGRESS_BUSY=-2};
uint32_t mp_client_abi(void);
mp_client *mp_client_open(int headless);
void mp_client_close(mp_client *);
/* 1 = event, 0 = timeout/interruption, -1 = connection/error. */
int mp_client_poll(mp_client *,mp_event *,int timeout_ms);
/* Wait readiness: bit 1=session, bit 2=extra_fd. Poll afterwards services heartbeats. */
int mp_client_wait(mp_client *,int extra_fd,int timeout_ms);
uint64_t mp_client_now_ms(void);
int mp_client_progress(mp_client *,int percent,const char *label);
enum {MP_SCOPE_APP=0,MP_SCOPE_LIBRARY=1,MP_SCOPE_MODULE=2};
enum {MP_OPEN_READ=0,MP_OPEN_WRITE=1,MP_OPEN_APPEND=2,MP_OPEN_LIST=3,MP_OPEN_CANCEL=4,MP_PATH_MAX=1023};
int mp_client_focused(const mp_client *);
/* NULL when hidden or the previous presentation awaits acknowledgement.
 * Storage belongs to the context and expires at close. No concurrent access. */
uint32_t *mp_client_begin_frame(mp_client *);
int mp_client_present(mp_client *);
/* SDK 1.14.0 (MINPOCKET_1_12): present with the area that changed since this app's previous present, so the system
 * copies only that part to the screen. rects are in 960x720 frame coordinates; count 0 means the whole frame; more
 * than MP_PRESENT_MAX_RECTS are merged into their bounding box. MP_PRESENT_PORTRAIT: the buffer holds the frame
 * rotated 270 degrees (720 wide, 960 rows; pixel (x, y) at [(959 - x) * 720 + y]), as minpocketui writes it with
 * MP_UI_ORIENT_270; the system then copies rows instead of rotating. Not with SDK modals: a portrait present while
 * one is shown fails with EINVAL. Returns 0, or -1 like mp_client_present(). */
typedef struct mp_present_rect { int16_t x, y, width, height; } mp_present_rect;
enum { MP_PRESENT_MAX_RECTS = 8, MP_PRESENT_PORTRAIT = 1 };
int mp_client_present_damage(mp_client *, const mp_present_rect *rects, int count, unsigned flags);
int mp_client_clear(mp_client *,uint32_t color);
int mp_client_rect(mp_client *,int x,int y,int width,int height,uint32_t color);
/* Monogram text, UTF-8. Height is capital ink height, from 1 to 112 pixels. */
int mp_client_text(mp_client *,int x,int y,unsigned height,const char *text,uint32_t color);
unsigned mp_client_text_width(const char *text,unsigned height);
int mp_client_home(mp_client *);
int mp_client_tray(mp_client *,int icon,int percent,const char *label);
int mp_client_tray_text(mp_client *,int icon,const char *text,int visible);
enum mp_notification_type {
 MP_NOTIFICATION_NEUTRAL=0, MP_NOTIFICATION_INFO, MP_NOTIFICATION_ALERT,
 MP_NOTIFICATION_WARNING, MP_NOTIFICATION_ERROR
};
enum { MP_NOTIFICATION_TEXT_MAX=384, MP_NOTIFICATION_ICON_SIZE=32 };
/* Queue a transient system toast. icon is NULL or a 32x32 row-major alpha mask.
 * A successful send does not guarantee delivery if the system queue is full. */
int mp_client_notify(mp_client *,enum mp_notification_type,const char *message,const uint8_t *icon);
/* Exactly 480 stereo frames, signed 16-bit, 48 kHz, interleaved L/R. */
/* System replies report a positive errno (or zero) in a, the operation in b,
 * and the payload length in c. serial is the caller's request ID. */
enum mp_system_operation {
 MP_SYSTEM_CLIPBOARD_GET=1, MP_SYSTEM_CLIPBOARD_SET,
 MP_SYSTEM_STORAGE_LIST, MP_SYSTEM_STORAGE_MOUNT, MP_SYSTEM_STORAGE_UNMOUNT, MP_SYSTEM_STORAGE_EJECT,
 MP_SYSTEM_POWER_WATCH, MP_SYSTEM_POWER_ACK, MP_SYSTEM_LOG,
 MP_SYSTEM_NETWORK_STATUS, MP_SYSTEM_NETWORK_PROBE,
 MP_SYSTEM_SECRET_GET, MP_SYSTEM_SECRET_SET, MP_SYSTEM_SECRET_DELETE,
 MP_SYSTEM_RESUME_READY,
 /* Layout v2 games partition: remount read-write or read-only. Foreground app only. The
  * system returns it to read-only once File Manager and File Transfers have both exited. */
 MP_SYSTEM_STORAGE_GAMES_WRITABLE, MP_SYSTEM_STORAGE_GAMES_READONLY,
 /* Ask the system to install a .app (or .runtime) archive. Foreground app only; data is its absolute path under
  * Data, Games or a mounted SD2 volume, read with the application account's permissions. The system shows its own
  * review dialog; the reply arrives after the user's decision and the installation: 0 installed, ECANCELED
  * declined, EBUSY another review runs, EINVAL/ENOENT unusable path or archive, EIO install failure.
  * Launchers without this operation reply ENOTSUP. */
 MP_SYSTEM_INSTALL_REQUEST
};
enum {MP_SYSTEM_DATA_MAX=1024, MP_POWER_SLEEP=1, MP_POWER_SHUTDOWN=2};
enum {MP_NETWORK_OFFLINE=0, MP_NETWORK_LINK=1, MP_NETWORK_ROUTED=2};
int mp_client_system_request(mp_client *,unsigned id,enum mp_system_operation,
                             int argument,const void *data,size_t size);
/* Copies and clears the payload from the last MP_EVENT_SYSTEM_REPLY. */
int mp_client_system_data(mp_client *,void *out,size_t capacity);
int mp_client_audio(mp_client *,const int16_t *samples,size_t frames);
int mp_client_subscribe(mp_client *,const char *topic);
int mp_client_unsubscribe(mp_client *,const char *topic);
int mp_client_publish(mp_client *,const char *topic,int value);
int mp_client_watch(mp_client *,unsigned id,unsigned scope,const char *path);
int mp_client_unwatch(mp_client *,unsigned id);
int mp_client_cron(mp_client *,unsigned id,const char *expression);
int mp_client_interval(mp_client *,unsigned id,unsigned seconds);
int mp_client_open_file(mp_client *,unsigned id,unsigned scope,const char *path,unsigned mode);
/* Asynchronous installed-module request. MP_EVENT_FILE carries the request ID
 * and errno. Take the sealed descriptor before the next poll. No caller path,
 * digest or generation is accepted. One module preparation runs system-wide.
 * Cancellation returns through the same event and must retain the original ID.
 * Continue normal input/focus/Power dispatch while a request is pending. */
int mp_client_open_module(mp_client *,unsigned id,const char *key);
int mp_client_cancel_module(mp_client *,unsigned id);
int mp_client_take_fd(mp_client *);
#ifdef __cplusplus
}
#endif
#endif
