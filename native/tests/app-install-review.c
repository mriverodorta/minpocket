/* SPDX-License-Identifier: GPL-2.0-only */
/* T046: pre-install inspection, the Data/Apps pending report, missing-runtime detection with offline packs, and the
 * reviewed install (digest must match what the user saw; missing runtimes come from RuntimePacks).
 * Synthetic store and archives under MP_TMP_FIXTURE_STORE (archives built by check-install-review.sh). Root only:
 * archives are opened with the application account's permissions (setfsuid 2000). */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/wait.h>
#ifndef MP_TMP_FIXTURE_STORE
#error "MP_TMP_FIXTURE_STORE is required"
#endif
#ifndef MP_STARTUP_DIAGNOSTICS
#define MP_STARTUP_DIAGNOSTICS 0
#endif
#define MP_APP_STORE MP_TMP_FIXTURE_STORE "/store"
#define MP_PENDING_APPS_DIR MP_TMP_FIXTURE_STORE "/data/Apps"
#define MP_PENDING_PACKS_DIR MP_TMP_FIXTURE_STORE "/data/System/RuntimePacks"
#define MP_PENDING_REPORT MP_TMP_FIXTURE_STORE "/pending-apps"
#include "../library-paths.h"
#define main appctl_main_unused
#include "../apps/platform/appctl.c"
#undef main

static void write_file(const char *name, const char *text)
{FILE *f = fopen(name, "w"); assert(f); assert(fputs(text, f) >= 0); assert(!fclose(f));}
static char *slurp(const char *name)
{static char text[65536]; FILE *f = fopen(name, "r"); assert(f); size_t n = fread(text, 1, sizeof text - 1, f); fclose(f); text[n] = 0; return text;}
static int exists(const char *name) { return !access(name, F_OK); }
/* Runs FN in a child (fail() exits); returns the exit status and captures stdout into OUT. */
static int child(void (*fn)(void *), void *arg, char *out, size_t size)
{
 int link[2]; assert(!pipe(link)); fflush(stdout); pid_t pid = fork(); assert(pid >= 0);
 if (!pid) { close(link[0]); dup2(link[1], 1); fn(arg); fflush(stdout); _exit(0); }
 close(link[1]); size_t used = 0; ssize_t n;
 while ((n = read(link[0], out + used, size - 1 - used)) > 0) used += (size_t)n;
 out[used] = 0; close(link[0]); int status; assert(waitpid(pid, &status, 0) == pid);
 return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}
static void run_inspect(void *file) { inspect_block(stdout, file, strrchr(file, '/') + 1); }
struct checked { const char *file, *sha; };
static void run_checked(void *arg) { struct checked *c = arg; install_checked(c->file, c->sha); }
static void field_value(const char *block, const char *key, char *out, size_t size)
{
 char want[64]; snprintf(want, sizeof want, "%s=", key); const char *at = strstr(block, want); assert(at);
 at += strlen(want); size_t n = strcspn(at, "\n"); assert(n < size); memcpy(out, at, n); out[n] = 0;
}

int main(void)
{
 platform_json_init();
 const char *dirs[] = {"installed", "runtimes", "registry", "staging", "catalog"};
 for (unsigned i = 0; i < 5; i++) { char d[4096]; path(d, STORE "/%s", dirs[i]); directory(d, 0755); }
 write_file(STORE "/registry/runtime-minpocket-sdk.json",
  "{\"id\":\"minpocket-sdk\",\"version\":\"1.7.0-r3\",\"root\":\"/usr\",\"sha256\":\"00\"}\n");
 write_file(STORE "/registry/app-org.example.done.json", "{\"id\":\"org.example.done\",\"version\":\"2.0.0\",\"root\":\"" STORE "/installed/org.example.done/2.0.0\"}\n");
 char text[16384];

 /* Satisfied requirement, new app. */
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/Viewer.app", text, sizeof text));
 assert(strstr(text, "id=org.example.viewer\n") && strstr(text, "state=new\n") && !strstr(text, "missing="));
 assert(strstr(text, "name=Example Viewer\n") && strstr(text, "expanded_bytes="));
 /* Missing runtime with an offline pack; another missing without one. */
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/Python.app", text, sizeof text));
 assert(strstr(text, "missing=python3.12 1.0.0 python.runtime\n"));
 char sha[80]; field_value(text, "sha256", sha, sizeof sha); assert(strlen(sha) == 64);
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/Lua.app", text, sizeof text));
 assert(strstr(text, "missing=lua5.4 9.0.0 -\n"));                 /* the pack is too old */
 /* Not a ZIP: reported, not fatal. */
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/Broken.app", text, sizeof text));
 assert(strstr(text, "state=invalid\n") && strstr(text, "error="));
 /* Root-only archive: the app account cannot read it, so neither can a request on its behalf. */
 assert(!child(run_inspect, MP_TMP_FIXTURE_STORE "/private/Secret.app", text, sizeof text));
 assert(strstr(text, "state=invalid\n") && strstr(text, "Cannot read the archive"));

 /* Pending report: installed-at-same-version and invalid handling. */
 assert(!child((void (*)(void *))pending_report, NULL, text, sizeof text));
 char *report = slurp(MP_PENDING_REPORT);
 assert(!strncmp(report, "format=1\n", 9));
 assert(strstr(report, "file=Viewer.app\n") && strstr(report, "file=Python.app\n") && strstr(report, "file=Broken.app\n"));
 assert(!strstr(report, "file=Done.app\n"));                           /* already installed at 2.0.0 */

 /* A reviewed install refuses content that differs from the reviewed digest. */
 struct checked wrong = {MP_PENDING_APPS_DIR "/Python.app", "0000000000000000000000000000000000000000000000000000000000000000"};
 assert(child(run_checked, &wrong, text, sizeof text) == 1);
 assert(!exists(STORE "/registry/app-org.example.python.json"));
 /* The reviewed digest installs the offline python pack first, then the app. */
 struct checked right = {MP_PENDING_APPS_DIR "/Python.app", sha};
 assert(!child(run_checked, &right, text, sizeof text));
 assert(exists(STORE "/registry/runtime-python3.12.json") && exists(STORE "/registry/app-org.example.python.json"));
 assert(exists(STORE "/installed/org.example.python/1.0.0/launch.py") && exists(STORE "/catalog/org.example.python.entry/record"));
 /* Without a pack the reviewed install stops before writing anything. */
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/Lua.app", text, sizeof text)); field_value(text, "sha256", sha, sizeof sha);
 struct checked lua = {MP_PENDING_APPS_DIR "/Lua.app", sha};
 assert(child(run_checked, &lua, text, sizeof text) == 1 && !exists(STORE "/registry/app-org.example.lua.json"));
 /* sdl2-v1 display: a ui app that requires the sdl2 runtime installs with its offline pack. */
 assert(!child(run_inspect, MP_PENDING_APPS_DIR "/SDL.app", text, sizeof text));
 assert(strstr(text, "missing=sdl2 - sdl2.runtime\n")); field_value(text, "sha256", sha, sizeof sha);
 struct checked sdl = {MP_PENDING_APPS_DIR "/SDL.app", sha};
 assert(!child(run_checked, &sdl, text, sizeof text));
 assert(exists(STORE "/registry/runtime-sdl2.json") && exists(STORE "/registry/app-org.example.sdl.json"));
 /* Without the sdl2 requirement, or as a service, sdl2-v1 is refused. */
 const char *bad[] = {MP_TMP_FIXTURE_STORE "/bad/NoRuntime.app", MP_TMP_FIXTURE_STORE "/bad/Service.app"};
 const char *bad_id[] = {STORE "/registry/app-org.example.sdlbare.json", STORE "/registry/app-org.example.sdlservice.json"};
 for (unsigned i = 0; i < 2; i++) {
  char bad_sha[80]; assert(!child(run_inspect, (void *)bad[i], text, sizeof text)); field_value(text, "sha256", bad_sha, sizeof bad_sha);
  struct checked c = {bad[i], bad_sha}; assert(child(run_checked, &c, text, sizeof text) == 1 && !exists(bad_id[i]));
 }
 /* After installation the app is no longer pending. */
 assert(!child((void (*)(void *))pending_report, NULL, text, sizeof text));
 report = slurp(MP_PENDING_REPORT); assert(!strstr(report, "file=Python.app\n") && strstr(report, "file=Lua.app\n"));
 puts("Install review: inspection, missing runtimes with offline packs, pending report, digest-checked install, sdl2-v1 apps with the sdl2 pack, app-account reads.");
 return 0;
}
