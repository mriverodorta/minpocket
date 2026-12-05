/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCRAPER_H
#define MP_SCRAPER_H
#include "protocol.h"
#include "../home-cache-format.h"
#include "../library-paths.h"
#include <json-c/json.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <time.h>
#ifndef SS_ROOT
#define SS_ROOT MP_DATA_ROOT
#endif
#ifndef SS_CA_STORE
#define SS_CA_STORE "/etc/ssl/certs/ca-certificates.crt" /* /usr system image (system-image.h) */
#endif
struct ss_buffer {unsigned char *data;size_t size,limit;};
struct ss_context {
 pthread_mutex_t mutex;pthread_cond_t condition;pthread_t thread;
 atomic_int quit,cancel,paused,running;
 struct mp_scrape_status status;
 char user[256],password[256];
 atomic_long quota_until;unsigned long max_day,used_day;
 int offline_only; /* Job-thread policy for cached artwork rebuilds. */
 uint64_t last_request_ms;unsigned request_delay_ms;
 char failure[96]; /* Last ss_fetch failure (curl error or HTTP status; never credentials), for messages and the log. */
 struct mp_scrape_options options;
 unsigned operation;
};
void ss_options_default(struct mp_scrape_options *);
int ss_options_valid(const struct mp_scrape_options *);
int ss_options_load(struct mp_scrape_options *);
int ss_options_save(const struct mp_scrape_options *);
unsigned ss_system_for(const struct mp_disk_game *);
const char *ss_system_name(unsigned);
int ss_game_selected(const struct mp_scrape_options *,const struct mp_disk_game *);
void ss_summary(struct ss_context *);
const char *ss_region(const struct ss_context *);
const char *ss_language(const struct ss_context *);
int ss_credentials_read(struct ss_context *);
int ss_credentials_save(struct ss_context *);
int ss_account_check(struct ss_context *);
uint32_t ss_crc32(const void *,size_t);
int ss_atomic(const char *,const void *,size_t);
int ss_mkdir(const char *);
int ss_token(const char *);
int ss_safe_rom(const char *);
int ss_catalog(struct mp_disk_game **,unsigned *);
int ss_update_game(const struct mp_disk_game *);
int ss_sweep_assets(void);
json_object *ss_json_file(const char *,size_t);
const char *ss_string(json_object *,const char *);
json_object *ss_field(json_object *,const char *);
unsigned long ss_number(json_object *,const char *);
void ss_message(struct ss_context *,const char *,const char *,const char *);
int ss_checkpoint(struct ss_context *);
int ss_url_allowed(const char *);
int ss_fetch(struct ss_context *,const char *,const char *,const char *,unsigned,struct ss_buffer *);
int ss_game_request(struct ss_context *,const struct mp_disk_game *,unsigned,unsigned,struct ss_buffer *);
int ss_account(struct ss_context *);
int ss_image(const void *,size_t,const char *,char identity[65]);
int ss_image_scaled(const void *,size_t,const char *,char identity[65],unsigned,unsigned);
int ss_prepare(const char *,const char *,int);
void *ss_job(void *);
#endif
