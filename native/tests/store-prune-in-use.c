/* SPDX-License-Identifier: GPL-2.0-only */
/* Store pruning keeps versions a running process still uses (cwd, executable or mapping under the version root),
 * or a runtime-image backing locked by a live mapper (T046), records the pending prune, and removes them once the process is gone. Stale install staging is cleared. Synthetic store under MP_TMP_FIXTURE_STORE. */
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
/* Child that keeps using `dir`: as its working directory, or through a mapping of `dir`/lib.so. */
static pid_t user(const char *dir, int mapping)
{
 int ready[2]; assert(!pipe(ready));
 pid_t pid = fork(); assert(pid >= 0);
 if (!pid) {
  char lib[4096]; snprintf(lib, sizeof lib, "%s/lib.so", dir);
  if (mapping) {
   int fd = open(lib, O_RDONLY); if (fd < 0) _exit(2);
   if (mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0) == MAP_FAILED) _exit(3);
   close(fd);
  } else if (chdir(dir)) _exit(4);
  (void)!write(ready[1], "r", 1);
  for (;;) pause();
 }
 char c; close(ready[1]); assert(read(ready[0], &c, 1) == 1); close(ready[0]);
 return pid;
}
/* Child that holds a shared lock on `file`, as the runtime-image producer does for a mapped backing. */
static pid_t image_user(const char *file)
{
 int ready[2]; assert(!pipe(ready));
 pid_t pid = fork(); assert(pid >= 0);
 if (!pid) {
  int fd = open(file, O_RDONLY); if (fd < 0 || flock(fd, LOCK_SH)) _exit(5);
  if (chdir("/")) _exit(6);
  (void)!write(ready[1], "r", 1);
  for (;;) pause();
 }
 char c; close(ready[1]); assert(read(ready[0], &c, 1) == 1); close(ready[0]);
 return pid;
}
static void stop(pid_t pid) { assert(!kill(pid, SIGKILL)); assert(waitpid(pid, NULL, 0) == pid); }

int main(void)
{
 char cmd[4200]; snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s/registry' '%s/runtimes' '%s/staging/install-stale/root' '%s/staging/install-current'", STORE, STORE, STORE, STORE, STORE);
 assert(!system(cmd));
 char stale[4096], current[4096], stale_file[4200];
 path(stale, STORE "/staging/install-stale"); path(current, STORE "/staging/install-current");
 snprintf(stale_file, sizeof stale_file, "%s/root/file", stale); write_file(stale_file, "left by a power loss");
 path(cleanup_path, "%s", current);          /* this run's own work folder */
 clear_stale_staging();
 assert(!exists(stale) && exists(current));  /* interrupted install removed, own work kept */
 cleanup_path[0] = 0;
 const char *versions[] = {"1", "2", "3", "4", "5"};
 for (unsigned i = 0; i < 5; i++) {
  char dir[4096], lib[4200], history[4096];
  path(dir, STORE "/installed/org.example.app/%s", versions[i]);
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir); assert(!system(cmd));
  snprintf(lib, sizeof lib, "%s/lib.so", dir); write_file(lib, "library");
  path(history, STORE "/registry/history-app-org.example.app-%s.json", versions[i]); write_file(history, "{}\n");
 }
 /* Version 5 declares a runtime image whose backing a live mapper still holds (no cwd, exe or mapping). */
 char v5_image[4200], v5_tree[4200], v5_history[4096];
 snprintf(v5_image, sizeof v5_image, "%s/installed/org.example.app/5/image.sqfs", STORE); write_file(v5_image, "data");
 snprintf(v5_tree, sizeof v5_tree, "%s/installed/org.example.app/5/image.verity", STORE); write_file(v5_tree, "tree");
 path(v5_history, STORE "/registry/history-app-org.example.app-5.json");
 write_file(v5_history, "{\"manifest\":{\"runtime_images\":{\"format\":1,\"profiles\":{\"default\":{\"images\":[{\"data\":\"image.sqfs\",\"tree\":\"image.verity\"}]}}}}}\n");
 char record[4096], text[4400];
 path(record, STORE "/registry/app-org.example.app.json");
 snprintf(text, sizeof text, "{\"id\":\"org.example.app\",\"version\":\"2\",\"root\":\"%s/installed/org.example.app/2\"}\n", STORE);
 write_file(record, text);

 char v1[4096], v2[4096], v3[4096], v4[4096];
 path(v1, STORE "/installed/org.example.app/1"); path(v2, STORE "/installed/org.example.app/2");
 path(v3, STORE "/installed/org.example.app/3"); path(v4, STORE "/installed/org.example.app/4");
 char v5[4096]; path(v5, STORE "/installed/org.example.app/5");
 pid_t cwd_user = user(v3, 0), map_user = user(v4, 1), image_holder = image_user(v5_tree);

 store_prune();
 assert(!exists(v1));                      /* superseded and unused: removed */
 assert(exists(v2));                       /* active */
 assert(exists(v3) && exists(v4));          /* superseded but in use: kept */
 assert(exists(v5) && exists(v5_history));  /* runtime-image backing locked by a live mapper: kept */
 assert(exists(PRUNE_PENDING));
 assert(boot_writes_needed());             /* the next boot's write window finishes the prune */

 stop(cwd_user); stop(map_user);
 store_prune();
 assert(!exists(v3) && !exists(v4) && exists(v2));
 assert(exists(v5) && exists(PRUNE_PENDING)); /* still locked */
 stop(image_holder);
 store_prune();
 assert(!exists(v5) && !exists(v5_history));
 assert(!exists(PRUNE_PENDING));
 char history[4096]; path(history, STORE "/registry/history-app-org.example.app-3.json"); assert(!exists(history));
 snprintf(cmd, sizeof cmd, "rm -rf '%s'", STORE); assert(!system(cmd));
 puts("Store prune: stale staging cleared (own work kept), unused versions removed, in-use versions (cwd, mapping, locked runtime-image backing) kept and pending, removed after exit.");
 return 0;
}
