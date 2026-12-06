/* SPDX-License-Identifier: GPL-2.0-only */
/* The default (non-lease) CPU worker's handoff boost (T136): the policy maximum for 2 s, not ended by idle, not
 * lowered by a navigation hint, then the user's floor back; a navigation boost still ends at once on idle.
 * Runs as root (the worker refuses otherwise) against plain fixture files. */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static char dir[] = "/tmp/mp-handoff-XXXXXX", cpu_min[64], cpu_max[64], gpu_min[64], lock_path[64];
#define MP_UI_CPU_POLICY cpu_min
#define MP_UI_CPU_MAX_POLICY cpu_max
#define MP_UI_GPU_POLICY gpu_min
#define MP_UI_CPU_LOCK lock_path
#include "../ui-performance.c"
static void put(const char *path, unsigned v) { FILE *f = fopen(path, "w"); assert(f); fprintf(f, "%u\n", v); fclose(f); }
static unsigned get(const char *path) { unsigned v = 0; FILE *f = fopen(path, "r"); assert(f); assert(fscanf(f, "%u", &v) == 1); fclose(f); return v; }
static void ms(unsigned n) { struct timespec t = {n / 1000, (long)(n % 1000) * 1000000L}; nanosleep(&t, NULL); }
int main(void)
{
    if (geteuid()) { puts("ui-performance-handoff: SKIP (needs root)"); return 0; }
    assert(mkdtemp(dir));
    snprintf(cpu_min, sizeof cpu_min, "%s/cpu-min", dir); snprintf(cpu_max, sizeof cpu_max, "%s/cpu-max", dir);
    snprintf(gpu_min, sizeof gpu_min, "%s/gpu-min", dir); snprintf(lock_path, sizeof lock_path, "%s/lock", dir);
    put(cpu_min, 408000); put(cpu_max, 1800000); put(gpu_min, 200000000);
    int pair[2]; assert(!socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pair));
    pid_t child = fork(); assert(child >= 0);
    if (!child) { dup2(pair[1], 3); _exit(mp_ui_performance_worker()); }
    unsigned char handoff = 3, idle = 0, nav = 1;
    send(pair[0], &handoff, 1, 0); ms(80);
    assert(get(cpu_min) == 1800000 && get(gpu_min) == 400000000);
    send(pair[0], &idle, 1, 0); ms(80);
    assert(get(cpu_min) == 1800000);                     /* idle does not end a handoff boost */
    send(pair[0], &nav, 1, 0); ms(80);
    assert(get(cpu_min) == 1800000);                     /* a navigation hint does not lower it */
    ms(1300); assert(get(cpu_min) == 1800000);           /* ~1.5 s: still on */
    ms(800);                                             /* ~2.3 s: over */
    assert(get(cpu_min) == 408000 && get(gpu_min) == 200000000);
    send(pair[0], &nav, 1, 0); ms(80);
    assert(get(cpu_min) == 1104000);
    send(pair[0], &idle, 1, 0); ms(80);
    assert(get(cpu_min) == 408000);                      /* a navigation boost still ends at once */
    close(pair[0]); int status; waitpid(child, &status, 0);
    assert(WIFEXITED(status) && !WEXITSTATUS(status));
    assert(get(cpu_min) == 408000 && get(gpu_min) == 200000000);
    puts("ui-performance-handoff: OK");
    return 0;
}
