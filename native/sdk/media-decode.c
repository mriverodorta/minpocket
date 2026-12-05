/* SPDX-License-Identifier: GPL-2.0-only */
/* Still-image decoding through the GStreamer store runtime (SDK 1.13, MINPOCKET_1_11; see include/minpocket-media.h).
 * The caller reads the JPEG size from the file header, picks the output size and forks one job process; the job runs
 * gst-launch with the RGA path (jpegdec, then v4l2convert scales and converts to BGRx) and, if that fails, the CPU
 * path (videoscale + videoconvert). The pixels land in a memfd the caller maps. Everything the job needs is prepared
 * before the fork, so the job only makes system calls.
 *
 * The runtime lookup follows the same rules as media.c (application: MP_GSTREAMER_ROOT from the runner; OS: the
 * store registry). It is kept here, not shared, while media.c is being changed for T110; merge the two lookups when
 * that work lands. */
#define _GNU_SOURCE
#include "include/minpocket-media.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define DECODE_REGISTRY "/var/lib/minpocket/applications/registry/runtime-gstreamer.json"
#define DECODE_RUNTIMES "/var/lib/minpocket/applications/runtimes/"
#define DECODE_OS_CACHE "/run/minpocket-gstreamer-registry.bin"
enum { DECODE_MAX_SIDE = 8192, DECODE_MAX_OUTPUT = 4096, DECODE_ROOTS = 8, DECODE_ARGS = 24, DECODE_OUTPUT_FD = 4,
       DECODE_MAX_PAD = 64 };
enum { JOB_HARDWARE = 0, JOB_FAILED = 1, JOB_SOFTWARE = 2 };

struct decode_plan {
    char tool[512];
    char text[DECODE_ARGS][4200];
    char *hardware[DECODE_ARGS], *software[DECODE_ARGS];
    char env_text[5][4096];
    char *env[6];
    char **envp;
    unsigned width, height;
    int cpu_only;
};

struct mp_media_decode {
    pid_t pid;
    int result, memfd;
    unsigned width, height, stride;
    void *map;
    size_t bytes;
};

/* After one job needed the CPU path, later jobs in this process skip the RGA attempt (it costs a pipeline start). */
static int cpu_only;

static int registry_roots(const char *file, char roots[DECODE_ROOTS][256], unsigned *count)
{
    int fd = open(file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    static char body[65536];
    ssize_t n = read(fd, body, sizeof body - 1);
    close(fd);
    if (n <= 0)
        return -1;
    body[n] = 0;
    *count = 0;
    for (const char *at = body; (at = strstr(at, "\"root\"")) && *count < DECODE_ROOTS;) {
        at += 6;
        while (*at == ' ' || *at == ':')
            ++at;
        if (*at++ != '"')
            return -1;
        char value[256];
        size_t length = 0;
        for (; *at && *at != '"'; ++at) {
            if (*at == '\\') {
                if (at[1] != '/')
                    return -1;
                ++at;
            }
            if (length + 1 >= sizeof value || (unsigned char)*at < 32)
                return -1;
            value[length++] = *at;
        }
        value[length] = 0;
        if (strncmp(value, DECODE_RUNTIMES, sizeof DECODE_RUNTIMES - 1) || strstr(value, "..") || strchr(value, ':'))
            return -1;
        strcpy(roots[(*count)++], value);
    }
    return *count ? 0 : -1;
}

static int resolve_runtime(struct decode_plan *plan)
{
    const char *root = getenv("MP_GSTREAMER_ROOT");
    if (root && *root) {
        if (snprintf(plan->tool, sizeof plan->tool, "%s/bin/gst-launch-1.0", root) >= (int)sizeof plan->tool)
            return -1;
        plan->envp = environ;
        return access(plan->tool, X_OK);
    }
    const char *registry = getenv("MP_GSTREAMER_REGISTRY");
    char roots[DECODE_ROOTS][256];
    unsigned count = 0;
    if (registry_roots(registry && *registry ? registry : DECODE_REGISTRY, roots, &count))
        return -1;
    const char *gst = NULL;
    for (unsigned i = 0; i < count; ++i)
        if (strstr(roots[i], "/runtimes/gstreamer/"))
            gst = roots[i];
    if (!gst)
        return -1;
    char *libraries = plan->env_text[0];
    int used = snprintf(libraries, sizeof plan->env_text[0], "LD_LIBRARY_PATH=");
    for (unsigned i = 0; i < count; ++i)
        used += snprintf(libraries + used, sizeof plan->env_text[0] - (size_t)used, "%s%s/lib", i ? ":" : "", roots[i]);
    if (used >= (int)sizeof plan->env_text[0])
        return -1;
    snprintf(plan->env_text[1], sizeof plan->env_text[1], "GST_PLUGIN_SYSTEM_PATH=%s/plugins", gst);
    snprintf(plan->env_text[2], sizeof plan->env_text[2], "GST_PLUGIN_SCANNER=%s/libexec/gst-plugin-scanner", gst);
    snprintf(plan->env_text[3], sizeof plan->env_text[3], "GST_REGISTRY=%s", DECODE_OS_CACHE);
    snprintf(plan->env_text[4], sizeof plan->env_text[4], "PATH=/usr/bin:/bin");
    for (unsigned i = 0; i < 5; ++i)
        plan->env[i] = plan->env_text[i];
    plan->env[5] = NULL;
    plan->envp = plan->env;
    if (snprintf(plan->tool, sizeof plan->tool, "%s/bin/gst-launch-1.0", gst) >= (int)sizeof plan->tool)
        return -1;
    return access(plan->tool, X_OK);
}

static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

/* Walks the JPEG markers up to the first start-of-frame (baseline, extended, progressive or lossless). */
int mp_media_jpeg_size(const char *path, unsigned *width, unsigned *height)
{
    if (!path || !width || !height) {
        errno = EINVAL;
        return -1;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    unsigned char head[65536];
    ssize_t n;
    while ((n = read(fd, head, sizeof head)) < 0 && errno == EINTR) {}
    close(fd);
    if (n < 4 || head[0] != 0xFF || head[1] != 0xD8) {
        errno = EINVAL;
        return -1;
    }
    for (size_t at = 2; at + 9 < (size_t)n;) {
        if (head[at] != 0xFF) {
            errno = EINVAL;
            return -1;
        }
        unsigned marker = head[at + 1];
        if (marker == 0xFF) { /* fill byte */
            ++at;
            continue;
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) { /* markers without a length */
            at += 2;
            continue;
        }
        unsigned length = be16(head + at + 2);
        if (length < 2)
            break;
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            unsigned h = be16(head + at + 5), w = be16(head + at + 7);
            if (!w || !h)
                break;
            *width = w;
            *height = h;
            return 0;
        }
        if (marker == 0xD9 || marker == 0xDA)
            break;
        at += 2 + length;
    }
    errno = EINVAL;
    return -1;
}

static char *arg(struct decode_plan *plan, unsigned *next, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
static char *arg(struct decode_plan *plan, unsigned *next, const char *format, ...)
{
    if (*next >= DECODE_ARGS)
        return NULL;
    char *text = plan->text[(*next)++];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof plan->text[0], format, list);
    va_end(list);
    return text;
}

static int build(struct decode_plan *plan, const char *path)
{
    unsigned next = 0, h = 0, s = 0;
    char *common[6], *tail[4];
    unsigned c = 0;
    common[c++] = arg(plan, &next, "gst-launch-1.0");
    common[c++] = arg(plan, &next, "-q");
    common[c++] = arg(plan, &next, "filesrc");
    common[c++] = arg(plan, &next, "location=\"%s\"", path);
    common[c++] = arg(plan, &next, "!");
    common[c++] = arg(plan, &next, "jpegdec");
    tail[0] = arg(plan, &next, "video/x-raw,format=BGRx,width=%u,height=%u", plan->width, plan->height);
    tail[1] = arg(plan, &next, "!");
    tail[2] = arg(plan, &next, "filesink");
    tail[3] = arg(plan, &next, "location=/proc/self/fd/%d", DECODE_OUTPUT_FD);
    char *bang = arg(plan, &next, "!");
    for (unsigned i = 0; i < c; ++i)
        plan->hardware[h++] = plan->software[s++] = common[i];
    plan->hardware[h++] = bang;
    plan->hardware[h++] = arg(plan, &next, "v4l2convert");
    plan->hardware[h++] = bang;
    plan->software[s++] = bang;
    plan->software[s++] = arg(plan, &next, "videoscale");
    plan->software[s++] = bang;
    plan->software[s++] = arg(plan, &next, "videoconvert");
    plan->software[s++] = bang;
    for (unsigned i = 0; i < 4; ++i) {
        plan->hardware[h++] = tail[i];
        plan->software[s++] = tail[i];
    }
    plan->hardware[h] = plan->software[s] = NULL;
    for (unsigned i = 0; i < h; ++i)
        if (!plan->hardware[i])
            return -1;
    for (unsigned i = 0; i < s; ++i)
        if (!plan->software[i])
            return -1;
    return 0;
}

/* A complete result: width x height BGRx rows, optionally padded by the converter (rows of up to 64 more pixels). */
static int row_stride(unsigned width, unsigned height, off_t size, unsigned *stride)
{
    const off_t row = (off_t)height * 4;
    if (size <= 0 || size % row)
        return -1;
    off_t pixels = size / row;
    if (pixels < width || pixels > (off_t)width + DECODE_MAX_PAD)
        return -1;
    *stride = (unsigned)pixels;
    return 0;
}

/* Job side (after fork): system calls only. */
static int run(const struct decode_plan *plan, char *const argv[], int output)
{
    if (ftruncate(output, 0))
        return -1;
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (!pid) {
        if (output == DECODE_OUTPUT_FD ? fcntl(output, F_SETFD, 0) < 0 : dup2(output, DECODE_OUTPUT_FD) < 0)
            _exit(127);
        int quiet = open("/dev/null", O_RDWR);
        if (quiet >= 0) {
            dup2(quiet, 0);
            dup2(quiet, 1);
            if (quiet > DECODE_OUTPUT_FD)
                close(quiet);
        }
        syscall(SYS_close_range, DECODE_OUTPUT_FD + 1, ~0U, 0);
        execve(plan->tool, argv, plan->envp);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -1;
    struct stat st;
    unsigned stride;
    return WIFEXITED(status) && !WEXITSTATUS(status) && !fstat(output, &st) &&
                   !row_stride(plan->width, plan->height, st.st_size, &stride) ? 0 : -1;
}

static void job(const struct decode_plan *plan, int output)
{
    sigset_t all;
    sigemptyset(&all);
    sigprocmask(SIG_SETMASK, &all, NULL);
    setpgid(0, 0); /* mp_media_decode_close() stops the job and its pipeline together */
    setpriority(PRIO_PROCESS, 0, 10);
    if (!plan->cpu_only && !run(plan, plan->hardware, output))
        _exit(JOB_HARDWARE);
    if (!run(plan, plan->software, output))
        _exit(JOB_SOFTWARE);
    (void)ftruncate(output, 0);
    _exit(JOB_FAILED);
}

/* Fits width x height inside the limits (aspect kept, never enlarged) and rounds down to even sizes. */
static void fit(unsigned width, unsigned height, unsigned max_width, unsigned max_height, unsigned *w, unsigned *h)
{
    if (!max_width || max_width > DECODE_MAX_OUTPUT)
        max_width = DECODE_MAX_OUTPUT;
    if (!max_height || max_height > DECODE_MAX_OUTPUT)
        max_height = DECODE_MAX_OUTPUT;
    unsigned long long ow = width, oh = height;
    if (ow > max_width || oh > max_height) {
        if (ow * max_height > oh * max_width) { /* width-limited */
            oh = (oh * max_width + ow / 2) / ow;
            ow = max_width;
        } else {
            ow = (ow * max_height + oh / 2) / oh;
            oh = max_height;
        }
    }
    *w = (unsigned)ow & ~1u;
    *h = (unsigned)oh & ~1u;
}

mp_media_decode *mp_media_decode_start(const char *path, const mp_media_decode_options *options)
{
    unsigned source_width, source_height;
    if (!path || *path != '/' || strpbrk(path, "\"\\\n") || strlen(path) + 16 > sizeof ((struct decode_plan *)0)->text[0]) {
        errno = EINVAL;
        return NULL;
    }
    if (mp_media_jpeg_size(path, &source_width, &source_height))
        return NULL; /* errno from open() or EINVAL */
    if (source_width > DECODE_MAX_SIDE || source_height > DECODE_MAX_SIDE) {
        errno = EINVAL;
        return NULL;
    }
    static struct decode_plan plan; /* prepared here; the forked job keeps its own copy */
    memset(&plan, 0, sizeof plan);
    fit(source_width, source_height, options ? options->max_width : 0, options ? options->max_height : 0, &plan.width,
        &plan.height);
    if (plan.width < 2 || plan.height < 2) {
        errno = EINVAL;
        return NULL;
    }
    const char *force = getenv("MP_MEDIA_DECODE_CPU");
    plan.cpu_only = cpu_only || (force && *force == '1');
    if (resolve_runtime(&plan)) {
        errno = ENOENT;
        return NULL;
    }
    if (build(&plan, path)) {
        errno = EINVAL;
        return NULL;
    }
    mp_media_decode *decode = calloc(1, sizeof *decode);
    if (!decode)
        return NULL;
    decode->memfd = (int)syscall(SYS_memfd_create, "minpocket-decode", MFD_CLOEXEC);
    if (decode->memfd < 0) {
        free(decode);
        return NULL;
    }
    decode->width = plan.width;
    decode->height = plan.height;
    decode->result = MP_MEDIA_RUNNING;
    pid_t pid = fork();
    if (pid < 0) {
        int error = errno;
        close(decode->memfd);
        free(decode);
        errno = error;
        return NULL;
    }
    if (!pid)
        job(&plan, decode->memfd);
    setpgid(pid, pid); /* also set by the job; whichever runs first wins */
    decode->pid = pid;
    return decode;
}

static int finish(mp_media_decode *decode, int status)
{
    decode->pid = 0;
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : JOB_FAILED;
    decode->result = MP_MEDIA_FAILED;
    if (code != JOB_HARDWARE && code != JOB_SOFTWARE)
        return decode->result;
    struct stat st;
    if (fstat(decode->memfd, &st) || row_stride(decode->width, decode->height, st.st_size, &decode->stride))
        return decode->result;
    void *map = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, decode->memfd, 0);
    if (map == MAP_FAILED)
        return decode->result;
    decode->map = map;
    decode->bytes = (size_t)st.st_size;
    if (code == JOB_SOFTWARE)
        cpu_only = 1;
    return decode->result = code == JOB_HARDWARE ? MP_MEDIA_HARDWARE : MP_MEDIA_SOFTWARE;
}

int mp_media_decode_wait(mp_media_decode *decode, int block)
{
    if (!decode)
        return MP_MEDIA_FAILED;
    if (decode->pid <= 0)
        return decode->result;
    int status;
    pid_t done;
    while ((done = waitpid(decode->pid, &status, block ? 0 : WNOHANG)) < 0 && errno == EINTR) {}
    if (!done)
        return MP_MEDIA_RUNNING;
    if (done < 0) {
        decode->pid = 0;
        return decode->result = MP_MEDIA_FAILED;
    }
    return finish(decode, status);
}

int mp_media_decode_reaped(mp_media_decode *decode, pid_t pid, int status)
{
    if (!decode || decode->pid <= 0 || pid != decode->pid)
        return 0;
    finish(decode, status);
    return 1;
}

int mp_media_decode_image(const mp_media_decode *decode, mp_media_image *image)
{
    if (!decode || !image || !decode->map) {
        errno = EINVAL;
        return -1;
    }
    *image = (mp_media_image){decode->map, decode->width, decode->height, decode->stride, 0};
    return 0;
}

void mp_media_decode_close(mp_media_decode *decode)
{
    if (!decode)
        return;
    if (decode->pid > 0) {
        kill(-decode->pid, SIGKILL);
        kill(decode->pid, SIGKILL);
        while (waitpid(decode->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    if (decode->map)
        munmap(decode->map, decode->bytes);
    close(decode->memfd);
    free(decode);
}
