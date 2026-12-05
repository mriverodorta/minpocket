/* SPDX-License-Identifier: GPL-2.0-only */
/* T115: installing a store runtime release re-pins every app, rollback, history and dependent runtime record that
 * pins the same runtime ID (with the new release's transitive pins; app-exec launches pinned versions from history
 * records); the runtime's own history records and unrelated apps stay as they were;
 * the old release is pruned once nothing pins it, and kept while a running process maps it.
 * Synthetic store under MP_TMP_FIXTURE_STORE. */
#define _GNU_SOURCE
#include <assert.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#ifndef MP_TMP_FIXTURE_STORE
#error "MP_TMP_FIXTURE_STORE is required"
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
static char *pin(char *out, size_t size, const char *id, const char *version)
{
 snprintf(out, size, "\"%s\":{\"id\":\"%s\",\"version\":\"%s\",\"root\":\"%s/runtimes/%s/1/%s\",\"sha256\":\"%s-%s\"}",
          id, id, version, STORE, id, version, id, version);
 return out;
}
static void record(const char *file, const char *id, const char *graphics, const char *glibc)
{
 char a[1024], b[1024], text[4096], name[4096];
 snprintf(text, sizeof text, "{\"id\":\"%s\",\"version\":\"1\",\"root\":\"%s/installed/%s/1\",\"requires\":{%s%s%s}}\n", id, STORE, id,
          graphics ? pin(a, sizeof a, "minpocket-graphics", graphics) : "", graphics && glibc ? "," : "",
          glibc ? pin(b, sizeof b, "glibc", glibc) : "");
 path(name, STORE "/registry/%s", file); write_file(name, text);
}
static const char *pinned(const char *file, const char *id)
{
 static char version[64]; char name[4096]; path(name, STORE "/registry/%s", file);
 json_object *r = read_json(name), *requires = field(r, "requires", json_type_object, 1), *p = NULL;
 version[0] = 0;
 if (json_object_object_get_ex(requires, id, &p)) {
  char root[4096]; snprintf(root, sizeof root, "%s/runtimes/%s/1/%s", STORE, id, string(p, "version", 1));
  assert(!strcmp(string(p, "root", 1), root));
  snprintf(version, sizeof version, "%s", string(p, "version", 1));
 }
 json_object_put(r); return version;
}
static void runtime_dir(const char *id, const char *version)
{
 char cmd[4400]; snprintf(cmd, sizeof cmd, "mkdir -p '%s/runtimes/%s/1/%s/lib' && echo lib > '%s/runtimes/%s/1/%s/lib/libmali.so.1'",
                          STORE, id, version, STORE, id, version);
 assert(!system(cmd));
}

int main(void)
{
 char cmd[4200]; snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s/registry' '%s/staging'", STORE, STORE, STORE);
 assert(!system(cmd));
 runtime_dir("minpocket-graphics", "1.2.1-r1"); runtime_dir("minpocket-graphics", "1.3.0-r1");
 runtime_dir("glibc", "2.36-r1"); runtime_dir("glibc", "2.36-r2");
 /* The new graphics release pins a newer glibc; the store's other records still pin the old releases. */
 char a[1024], text[4096], name[4096];
 snprintf(text, sizeof text, "{\"id\":\"minpocket-graphics\",\"version\":\"1.3.0-r1\",\"root\":\"%s/runtimes/minpocket-graphics/1/1.3.0-r1\","
          "\"sha256\":\"minpocket-graphics-1.3.0-r1\",\"requires\":{%s}}\n", STORE, pin(a, sizeof a, "glibc", "2.36-r2"));
 path(name, STORE "/registry/runtime-minpocket-graphics.json"); write_file(name, text);
 record("app-org.example.retro.json", "org.example.retro", "1.2.1-r1", "2.36-r1");
 record("rollback-org.example.retro.json", "org.example.retro", "1.2.1-r1", "2.36-r1");
 record("history-app-org.example.retro-1.json", "org.example.retro", "1.2.1-r1", "2.36-r1");
 record("app-org.example.text.json", "org.example.text", NULL, "2.36-r1");
 record("runtime-org.example.gfxext.json", "org.example.gfxext", "1.2.1-r1", NULL);
 record("history-runtime-minpocket-graphics-1.2.1-r1.json", "minpocket-graphics", NULL, "2.36-r1");
 record("trial-org.example.retro.json", "org.example.retro", NULL, NULL);

 path(name, STORE "/registry/runtime-minpocket-graphics.json");
 json_object *graphics = read_json(name);
 assert(repin_runtime(graphics) == 4);
 assert(!strcmp(pinned("app-org.example.retro.json", "minpocket-graphics"), "1.3.0-r1"));
 assert(!strcmp(pinned("app-org.example.retro.json", "glibc"), "2.36-r2"));          /* transitive pin follows */
 assert(!strcmp(pinned("rollback-org.example.retro.json", "minpocket-graphics"), "1.3.0-r1"));
 assert(!strcmp(pinned("runtime-org.example.gfxext.json", "minpocket-graphics"), "1.3.0-r1"));
 assert(!strcmp(pinned("history-app-org.example.retro-1.json", "minpocket-graphics"), "1.3.0-r1")); /* pinned launches */
 assert(!strcmp(pinned("history-app-org.example.retro-1.json", "glibc"), "2.36-r2"));
 assert(!strcmp(pinned("history-runtime-minpocket-graphics-1.2.1-r1.json", "glibc"), "2.36-r1")); /* own history kept */
 assert(!strcmp(pinned("app-org.example.text.json", "glibc"), "2.36-r1"));           /* no graphics pin: untouched */
 assert(!*pinned("app-org.example.text.json", "minpocket-graphics"));
 assert(repin_runtime(graphics) == 0);                                                /* idempotent */
 json_object_put(graphics);

 /* A running process still maps the old driver: kept and pending; removed after it exits. */
 char old_root[4096], old_lib[4200]; path(old_root, STORE "/runtimes/minpocket-graphics/1/1.2.1-r1");
 snprintf(old_lib, sizeof old_lib, "%s/lib/libmali.so.1", old_root);
 int ready[2]; assert(!pipe(ready)); pid_t pid = fork(); assert(pid >= 0);
 if (!pid) { int fd = open(old_lib, O_RDONLY); if (fd < 0 || mmap(NULL, 4, PROT_READ, MAP_PRIVATE, fd, 0) == MAP_FAILED) _exit(2);
             (void)!write(ready[1], "r", 1); for (;;) pause(); }
 char c; close(ready[1]); assert(read(ready[0], &c, 1) == 1); close(ready[0]);
 store_prune();
 assert(exists(old_root) && exists(PRUNE_PENDING));
 assert(!kill(pid, SIGKILL)); assert(waitpid(pid, NULL, 0) == pid);
 store_prune();
 char old_glibc[4096], new_root[4096]; path(old_glibc, STORE "/runtimes/glibc/1/2.36-r1"); path(new_root, STORE "/runtimes/minpocket-graphics/1/1.3.0-r1");
 assert(!exists(old_root) && exists(new_root));
 assert(exists(old_glibc));                                                           /* org.example.text still pins it */
 assert(!exists(PRUNE_PENDING));
 snprintf(cmd, sizeof cmd, "rm -rf '%s'", STORE); assert(!system(cmd));
 puts("Store runtime re-pin: app, rollback, history and dependent runtime records follow the new release (with its transitive pins), the runtime's own history and unrelated apps unchanged, idempotent, old release kept while mapped and pruned after.");
 return 0;
}
