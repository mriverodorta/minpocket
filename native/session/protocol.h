/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_PROTOCOL_H
#define MP_SESSION_PROTOCOL_H
#include <stdint.h>
#include <stddef.h>
#define MP_SESSION_MAGIC 0x4d505331u
#define MP_SESSION_VERSION 1
#define MP_SESSION_MAX 8
#define MP_APP_WIDTH 960
#define MP_APP_HEIGHT 720
#define MP_APP_PIXELS (MP_APP_WIDTH * MP_APP_HEIGHT)
/* Native AV is granted only to the installed system RetroArch identity. */
#define MP_DIRECT_DRM_FD 6
#define MP_DIRECT_AV_GROUP 2001
/* Hardware media blocks (V4L2 RGA, VPU decoder, JPEG encoder and their media controllers): root:MP_MEDIA_GROUP 0660,
 * granted by the app runner only to applications that require the gstreamer runtime (SDK media API). */
#define MP_MEDIA_GROUP 2002
#define MP_AUDIO_FRAMES 480
#define MP_AUDIO_SAMPLES (MP_AUDIO_FRAMES * 2)
/* MP_AUDIO_HOME_PCM: Home preview sound from the launcher (one packet of MP_AUDIO_FRAMES, already faded). a=1 with
 * no samples (header only) discards what is queued. Mixed like interface sounds: never during direct game audio
 * or the Mute-all policy. */
enum mp_packet_type { MP_APP_HELLO=1, MP_APP_HEARTBEAT, MP_APP_FRAME, MP_APP_INPUT,
 MP_APP_FOCUS, MP_APP_ACK, MP_APP_PROGRESS, MP_APP_PCM, MP_APP_QUIT,
 MP_AUDIO_POLICY, MP_AUDIO_REPORT, MP_WATCHDOG_BEAT, MP_APP_ERROR, MP_APP_RETURN_HOME,
 MP_APP_SUBSCRIBE, MP_APP_UNSUBSCRIBE, MP_APP_PUBLISH, MP_APP_EVENT,
 MP_APP_WATCH, MP_APP_UNWATCH, MP_APP_CRON, MP_APP_INTERVAL, MP_APP_TIMER,
 MP_APP_FILE_OPEN, MP_APP_FILE_RESULT, MP_APP_TRAY_TEXT, MP_APP_SERVICE_RESULT, MP_APP_NOTIFY,
 MP_APP_SYSTEM_REQUEST, MP_APP_SYSTEM_REPLY, MP_APP_POWER_PREPARE, MP_APP_POWER_RESUMED, MP_AUDIO_VOLUME, MP_AUDIO_SETTINGS, MP_AUDIO_EFFECT, MP_AUDIO_PREVIEW, MP_APP_RESIDENT_READY, MP_APP_RESIDENT_ACTIVATE, MP_APP_RESIDENT_FINISHED, MP_APP_RESIDENT_CANCEL,
 MP_AUDIO_HOME_PCM,
 /* Background jobs (T109). MP_APP_WORKER: app-exec -> session, before the app's HELLO, a = worker pid, with two
  * descriptors (SCM_RIGHTS): the app's end of the app <-> worker channel and the session's end of the job channel.
  * The job channel (fd MP_WORKER_JOB_FD in the worker) carries MP_WORKER_JOB (worker -> session: c = 1 active /
  * 0 ended, a = percent or MP_TRAY_INDETERMINATE, b = mp_tray_icon, text = label) and MP_WORKER_STOP
  * (session -> worker: the user asked to stop the job). */
 MP_APP_WORKER, MP_WORKER_JOB, MP_WORKER_STOP };
#ifndef MP_WORKER_JOB_FD
#define MP_WORKER_JOB_FD 4
#endif
enum {MP_FILE_OWN=0,MP_FILE_LIBRARY=1,MP_FILE_MODULE=2,MP_FILE_READ=0,MP_FILE_WRITE=1,MP_FILE_APPEND=2,MP_FILE_LIST=3,MP_FILE_CANCEL=4,MP_SERVICE_PATH_MAX=1023};
enum {MP_HELLO_UI=0,MP_HELLO_SERVICE=1};
enum mp_app_state { MP_APP_CLOSED=0, MP_APP_BACKGROUND, MP_APP_FOREGROUND, MP_APP_SUSPENDED, MP_APP_STOPPING };
enum { MP_TRAY_HIDDEN=-1, MP_TRAY_INDETERMINATE=-2 };
enum mp_tray_icon { MP_TRAY_TASK=0, MP_TRAY_DOWNLOAD, MP_TRAY_WARNING };
enum mp_audio_policy { MP_AUDIO_EXCLUSIVE=0, MP_AUDIO_MIX, MP_AUDIO_MUTED };
/* MP_APP_FRAME: a = buffer index. SDK 1.14.0 adds, in b, MP_FRAME_DAMAGE (c rectangles of struct mp_frame_rect in
 * text, in 960x720 coordinates: what changed since the app's previous frame) and MP_FRAME_PORTRAIT (the buffer holds
 * the frame rotated 270 degrees, 720 wide and 960 rows: pixel (x, y) at [(959 - x) * 720 + y], the scanout's own
 * layout). Older clients send b = 0: a whole landscape frame. */
enum { MP_FRAME_PORTRAIT=1, MP_FRAME_DAMAGE=2, MP_FRAME_MAX_RECTS=8 };
struct mp_frame_rect { int16_t x,y,width,height; };
struct mp_packet {
 uint32_t magic,version,type,serial;
 int32_t a,b,c;
 char text[64];
 int16_t audio[MP_AUDIO_SAMPLES];
};
#define MP_PACKET_HEADER offsetof(struct mp_packet,audio)
_Static_assert(MP_FRAME_MAX_RECTS*sizeof(struct mp_frame_rect)<=sizeof(((struct mp_packet *)0)->text),"frame damage fits the packet text");
struct mp_app_surface { uint32_t pixels[2][MP_APP_PIXELS]; };
struct mp_app_descriptor {
 const char *id,*title,*executable;
 int emulator,background_audio;
};
#endif
