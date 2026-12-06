/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SDK_TRANSPORT_H
#define MP_SDK_TRANSPORT_H
#include "../session/protocol.h"
struct mp_transport {
 int fd,foreground,buffer,frame_pending,received_fd;
 unsigned serial,populated; /* SDK 1.14.0-r2: the second surface buffer was faulted in after the first present */
 uint64_t next_heartbeat;
 struct mp_app_surface *surface;
 unsigned system_size;
 unsigned char system_data[1024];
};
int mp_transport_init(struct mp_transport *app);
int mp_transport_service_init(struct mp_transport *app);
int mp_transport_subscribe(struct mp_transport *,const char *topic);
int mp_transport_unsubscribe(struct mp_transport *,const char *topic);
int mp_transport_publish(struct mp_transport *,const char *topic,int value);
int mp_transport_watch(struct mp_transport *,unsigned watch_id,unsigned scope,const char *relative_path);
int mp_transport_unwatch(struct mp_transport *,unsigned watch_id);
int mp_transport_cron(struct mp_transport *,unsigned job_id,const char *expression);
int mp_transport_interval(struct mp_transport *,unsigned job_id,unsigned seconds);
int mp_transport_open_file(struct mp_transport *,unsigned request_id,unsigned scope,const char *relative_path,unsigned mode);
int mp_transport_take_fd(struct mp_transport *);
int mp_transport_tray_text(struct mp_transport *,int icon,const char *text,int visible);
int mp_transport_notify(struct mp_transport *,int type,const char *message,const uint8_t *icon);
int mp_transport_system_request(struct mp_transport *,unsigned id,int operation,int argument,const void *,size_t);
int mp_transport_system_data(struct mp_transport *,void *,size_t);
void mp_transport_close(struct mp_transport *app);
int mp_transport_poll(struct mp_transport *app,struct mp_packet *event,int timeout_ms);
uint32_t *mp_transport_begin_frame(struct mp_transport *app);
int mp_transport_present(struct mp_transport *app);
/* SDK 1.14.0: flags are MP_FRAME_PORTRAIT and/or MP_FRAME_DAMAGE with count (<= MP_FRAME_MAX_RECTS) rectangles. */
int mp_transport_present_frame(struct mp_transport *app,unsigned flags,const struct mp_frame_rect *rects,int count);
int mp_transport_tray(struct mp_transport *app,int icon,int percent,const char *label);
int mp_transport_progress(struct mp_transport *app,int percent,const char *label);
int mp_transport_return_home(struct mp_transport *app);
int mp_transport_audio(struct mp_transport *app,const int16_t stereo[MP_AUDIO_SAMPLES]);
uint64_t mp_transport_now_ms(void);
#endif
