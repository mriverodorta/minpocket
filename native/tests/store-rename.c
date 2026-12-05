/* SPDX-License-Identifier: GPL-2.0-only */
/* T075: installing a renamed first-party app (scraper -> org.minpocket.scraper) moves the old app's state to the new
 * ID, removes its registry records, catalog entry and startup caches, and lets store_prune remove its installed
 * versions and history. State the new ID already owns is never overwritten. Other apps are untouched.
 * Synthetic store under MP_TMP_FIXTURE_STORE and data root under MP_APP_DATA_ROOT. */
#define _GNU_SOURCE
#include <assert.h>
#ifndef MP_TMP_FIXTURE_STORE
#error "MP_TMP_FIXTURE_STORE is required"
#endif
#ifndef MP_APP_DATA_ROOT
#error "MP_APP_DATA_ROOT is required"
#endif
#ifndef MP_STARTUP_DIAGNOSTICS
#define MP_STARTUP_DIAGNOSTICS 0
#endif
#include "../library-paths.h"
#define MP_APP_STORE MP_TMP_FIXTURE_STORE
#define main appctl_main_unused
#include "../apps/platform/appctl.c"
#undef main

static void write_file(const char *name, const char *text)
{
 FILE *f = fopen(name, "w"); assert(f); assert(fputs(text, f) >= 0); assert(!fclose(f));
}
static int exists(const char *name) { return !access(name, F_OK); }
static void run(const char *verb, const char *name)
{
 char cmd[8192]; snprintf(cmd, sizeof cmd, "%s '%s'", verb, name); assert(!system(cmd));
}
static void mkdirs(const char *format, const char *id)
{
 char dir[4096]; snprintf(dir, sizeof dir, format, id); run("mkdir -p", dir);
}
static void app(const char *id, const char *version, const char *kind)
{
 char dir[4096], file[4200], text[8192];
 path(dir, STORE "/installed/%s/%s", id, version); run("mkdir -p", dir);
 snprintf(file, sizeof file, "%s/app", dir); write_file(file, "binary");
 snprintf(text, sizeof text, "{\"id\":\"%s\",\"version\":\"%s\",\"root\":\"%s\"}\n", id, version, dir);
 path(file, STORE "/registry/history-app-%s-%s.json", id, version); write_file(file, text);
 if (kind) { path(file, STORE "/registry/%s-%s.json", kind, id); write_file(file, text); }
}
static void fixture(void)
{
 run("rm -rf", STORE); run("rm -rf", MP_APP_DATA_ROOT);
 mkdirs(STORE "/%s", "registry"); mkdirs(STORE "/%s", "staging"); mkdirs(STORE "/%s", "logs");
 mkdirs(STORE "/catalog/%s.entry", "scraper"); mkdirs(STORE "/catalog/%s.entry", "org.example.keep");
 mkdirs(STORE "/user/%s/state", "scraper");
 mkdirs(MP_APP_DATA_ROOT "/System/%s", "Cache/Resume");
 mkdirs(MP_APP_DATA_ROOT "/System/AppData/%s", "scraper"); mkdirs(MP_APP_DATA_ROOT "/System/AppData/%s", "org.example.keep");
 char file[4096];
 app("scraper", "1.5.2", "rollback"); app("scraper", "1.5.3", "app");
 path(file, STORE "/registry/trial-scraper.json"); write_file(file, "{\"id\":\"scraper\",\"version\":\"1.5.3\"}\n");
 path(file, STORE "/catalog/scraper.entry/record"); write_file(file, "id=scraper\n");
 path(file, STORE "/user/scraper/state/job.json"); write_file(file, "progress");
 path(file, STORE "/logs/scraper.log"); write_file(file, "old log");
 path(file, MP_APP_DATA_ROOT "/System/AppData/scraper/options"); write_file(file, "kept");
 path(file, MP_APP_DATA_ROOT "/System/Cache/Resume/scraper@1.5.3.mpsc"); write_file(file, "cache");
 path(file, MP_APP_DATA_ROOT "/System/Cache/Resume/org.example.keep@1.mpsc"); write_file(file, "cache");
 app("org.example.keep", "1", "app");
 path(file, STORE "/catalog/org.example.keep.entry/record"); write_file(file, "id=org.example.keep\n");
 app("org.minpocket.scraper", "1.6.0", "app");
}
int main(void)
{
 char a[4096], b[4096];
 /* Unrelated installs retire nothing. */
 fixture();
 retire_renamed("org.example.keep");
 path(a, STORE "/registry/app-scraper.json"); assert(exists(a));
 /* The new ID moves the old state and retires the old app. */
 retire_renamed("org.minpocket.scraper");
 path(a, STORE "/registry/app-scraper.json"); assert(!exists(a));
 path(a, STORE "/registry/rollback-scraper.json"); assert(!exists(a));
 path(a, STORE "/registry/trial-scraper.json"); assert(!exists(a));
 path(a, STORE "/catalog/scraper.entry"); assert(!exists(a));
 path(a, STORE "/user/scraper"); assert(!exists(a));
 path(a, STORE "/user/org.minpocket.scraper/state/job.json"); assert(exists(a));
 path(a, MP_APP_DATA_ROOT "/System/AppData/scraper"); assert(!exists(a));
 path(a, MP_APP_DATA_ROOT "/System/AppData/org.minpocket.scraper/options"); assert(exists(a));
 path(a, MP_APP_DATA_ROOT "/System/Cache/Resume/scraper@1.5.3.mpsc"); assert(!exists(a));
 path(a, MP_APP_DATA_ROOT "/System/Cache/Resume/org.example.keep@1.mpsc"); assert(exists(a));
 store_prune();
 path(a, STORE "/installed/scraper/1.5.3"); path(b, STORE "/installed/scraper/1.5.2"); assert(!exists(a) && !exists(b));
 path(a, STORE "/installed/scraper"); assert(!exists(a));
 path(a, STORE "/logs/scraper.log"); assert(!exists(a));
 path(a, STORE "/logs/org.minpocket.scraper.log"); assert(exists(a));
 path(a, STORE "/registry/history-app-scraper-1.5.3.json"); assert(!exists(a));
 path(a, STORE "/installed/org.minpocket.scraper/1.6.0"); assert(exists(a));
 path(a, STORE "/installed/org.example.keep/1"); assert(exists(a));
 path(a, STORE "/catalog/org.example.keep.entry/record"); assert(exists(a));
 path(a, MP_APP_DATA_ROOT "/System/AppData/org.example.keep"); assert(exists(a));
 /* Idempotent: a second install of the new ID finds no old app. */
 retire_renamed("org.minpocket.scraper");
 path(a, STORE "/user/org.minpocket.scraper/state/job.json"); assert(exists(a));

 /* State the new ID already owns is kept; the old state stays where it was. */
 fixture();
 path(a, STORE "/user/org.minpocket.scraper"); run("mkdir -p", a);
 path(b, "%s/own", a); write_file(b, "new");
 retire_renamed("org.minpocket.scraper");
 assert(exists(b));
 path(a, STORE "/user/scraper/state/job.json"); assert(exists(a));
 path(a, STORE "/registry/app-scraper.json"); assert(!exists(a));
 path(a, MP_APP_DATA_ROOT "/System/AppData/org.minpocket.scraper/options"); assert(exists(a));

 run("rm -rf", STORE); run("rm -rf", MP_APP_DATA_ROOT);
 puts("Store rename: the new Scraper ID takes over the old state, the old app's records, catalog entry, caches, "
      "versions and history are removed, existing new-ID state and other apps are kept, idempotent.");
 return 0;
}
