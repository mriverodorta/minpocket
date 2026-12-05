/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_APP_SERVICES_H
#define MP_APP_SERVICES_H
#include "package.h"
#include "../session/protocol.h"
#include <time.h>
struct mp_services;
struct mp_service_host {void *context;const char *(*owner)(void *,unsigned);unsigned (*permissions)(void *,unsigned);int (*send)(void *,unsigned,struct mp_packet *,int);int (*launch)(void *,const char *);void (*event)(void *,const char *,int);int (*module)(void *,unsigned,uint32_t,const char *,int);};
struct mp_cron {uint64_t minute,hour,day,month,weekday;int day_star,weekday_star;};
int mp_cron_parse(const char *,struct mp_cron *);
int mp_cron_matches(const struct mp_cron *,const struct tm *);
struct mp_services *mp_services_open(struct mp_service_host,const char *data_root);
void mp_services_close(struct mp_services *);
int mp_services_fd(struct mp_services *);
void mp_services_load(struct mp_services *);
void mp_services_configure(struct mp_services *,const struct mp_package *);
int mp_services_packet(struct mp_services *,unsigned,struct mp_packet *,size_t bytes);
void mp_services_tick(struct mp_services *,uint64_t now_ms,time_t wall);
void mp_services_publish(struct mp_services *,const char *,int value);
void mp_services_detach(struct mp_services *,unsigned);
unsigned mp_services_dropped(const struct mp_services *);
#endif
