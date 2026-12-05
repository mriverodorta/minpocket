/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_COMMON_H
#define MP_PLATFORM_COMMON_H
/* Helpers shared by appctl (package manager) and minpocket-app-exec (app launcher). */
#include <json-c/json.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "../../system-image.h"

#ifndef MP_APP_STORE
#define MP_APP_STORE "/var/lib/minpocket/applications"
#endif
#define STORE MP_APP_STORE
#define GIB (1024ULL*1024*1024)
#define MIB (1024ULL*1024)
#define MAX_EXPANDED (2ULL*GIB)
#define APP_UID 2000

__attribute__((noreturn,format(printf,1,2))) void fail(const char *format,...);
__attribute__((format(printf,2,3))) void path(char *out,const char *format,...);
void directory(const char *name,mode_t mode);
int token(const char *s,size_t max);
int version_string(const char *s);
int relative(const char *s,int dot);
uint64_t now_ms(void);
void full_write(int fd,const void *data,size_t bytes);
void sync_parent(const char *name);
void atomic_json(const char *name,json_object *value);
json_object *read_json_fd(int fd,const char *name,int authority);
json_object *read_json(const char *name);
json_object *field(json_object *o,const char *key,enum json_type type,int required);
const char *string(json_object *o,const char *key,int required);
void keys(json_object *o,const char *allowed);
/* Fails unless `application storage` is the mounted ext4 store. */
void store_ready(void);
/* Resolve NAME inside ROOT (no escape, regular file or directory) into RESOLVED (4096 bytes). */
void regular_inside(const char *root,const char *name,int directory_only,char *resolved);
/* The manifest uses the session protocol (display, audio, tray, events, ...). */
int integrated(json_object *m);
/* Call first in main: json-c otherwise seeds its string hash from /dev/urandom, which early in boot makes the
 * kernel generate entropy by spinning this process's CPU until the pool is ready (measured 2026-12-01: ~140 ms
 * of CPU in the boot mount). The deterministic hash is fine for the system's own registry and manifests. */
void platform_json_init(void);
/* The runtime.json of a pinned runtime: inside a store runtime, or the OS descriptor for root /usr. */
void runtime_manifest(char *out,const char *id,const char *root);
#endif
