/* SPDX-License-Identifier: GPL-2.0-only */
/* Still-image encoding through the GStreamer store runtime (see include/minpocket-media.h). The caller copies its
 * pixels into a memfd and forks one job process; the job runs gst-launch with the hardware pipeline (RGA
 * v4l2convert + v4l2jpegenc) and, if that fails, the CPU pipeline. Everything the job needs is prepared before the
 * fork, so the job only makes system calls (safe in a multithreaded caller such as the launcher). */
#define _GNU_SOURCE
#include "include/minpocket-media.h"
#include "video-frames.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define MEDIA_REGISTRY "/var/lib/minpocket/applications/registry/runtime-gstreamer.json"
#define MEDIA_RUNTIMES "/var/lib/minpocket/applications/runtimes/"
#define MEDIA_OS_CACHE "/run/minpocket-gstreamer-registry.bin"
/* The RGA reports this colorimetry for rawvideoparse's BGRx input; asking for another one fails negotiation. */
#define MEDIA_RGA_COLORIMETRY "2:4:1:1"
enum { MEDIA_MAX_SIDE = 8192, MEDIA_ROOTS = 8, MEDIA_ARGS = 40, MEDIA_SOURCE_FD = 3 };
enum { JOB_HARDWARE = 0, JOB_FAILED = 1, JOB_SOFTWARE = 2 };

struct media_plan {
    char tool[512], part[4096], path[4096];
    char text[MEDIA_ARGS][4200];
    char *hardware[MEDIA_ARGS], *software[MEDIA_ARGS];
    char env_text[5][4096];
    char *env[6];
    char **envp;
    unsigned source_width, source_height, rotation;
    int nv12; /* the source is upright NV12 from the RGA (mp_media_jpeg_start_dmabuf) */
};

/* Root paths recorded by appctl (json-c writes "/" as "\/"). Only store runtime directories are accepted. */
static int registry_roots(const char *file, char roots[MEDIA_ROOTS][256], unsigned *count)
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
    for (const char *at = body; (at = strstr(at, "\"root\"")) && *count < MEDIA_ROOTS;) {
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
        if (strncmp(value, MEDIA_RUNTIMES, sizeof MEDIA_RUNTIMES - 1) || strstr(value, "..") || strchr(value, ':'))
            return -1;
        strcpy(roots[(*count)++], value);
    }
    return *count ? 0 : -1;
}

static int resolve_runtime(struct media_plan *plan)
{
    const char *root = getenv("MP_GSTREAMER_ROOT");
    if (root && *root) { /* application: the runner set the library path and plugin variables */
        if (snprintf(plan->tool, sizeof plan->tool, "%s/bin/gst-launch-1.0", root) >= (int)sizeof plan->tool)
            return -1;
        plan->envp = environ;
        return access(plan->tool, X_OK);
    }
    const char *registry = getenv("MP_GSTREAMER_REGISTRY");
    char roots[MEDIA_ROOTS][256];
    unsigned count = 0;
    if (registry_roots(registry && *registry ? registry : MEDIA_REGISTRY, roots, &count))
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
    snprintf(plan->env_text[3], sizeof plan->env_text[3], "GST_REGISTRY=%s", MEDIA_OS_CACHE);
    snprintf(plan->env_text[4], sizeof plan->env_text[4], "PATH=/usr/bin:/bin");
    for (unsigned i = 0; i < 5; ++i)
        plan->env[i] = plan->env_text[i];
    plan->env[5] = NULL;
    plan->envp = plan->env;
    if (snprintf(plan->tool, sizeof plan->tool, "%s/bin/gst-launch-1.0", gst) >= (int)sizeof plan->tool)
        return -1;
    return access(plan->tool, X_OK);
}

static char *arg(struct media_plan *plan, unsigned *next, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
static char *arg(struct media_plan *plan, unsigned *next, const char *format, ...)
{
    if (*next >= MEDIA_ARGS)
        return NULL;
    char *text = plan->text[(*next)++];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof plan->text[0], format, list);
    va_end(list);
    return text;
}

/* Builds both argument vectors. The source is raw BGRx (XRGB8888 little-endian) on descriptor 3. */
static int build(struct media_plan *plan, const mp_media_image *image, unsigned width, unsigned height,
                 unsigned quality, int software_rotated)
{
    unsigned next = 0, h = 0, s = 0;
    const unsigned turn = image->rotation;
    char *common[12];
    unsigned c = 0;
    common[c++] = arg(plan, &next, "gst-launch-1.0");
    common[c++] = arg(plan, &next, "-q");
    common[c++] = arg(plan, &next, "filesrc");
    common[c++] = arg(plan, &next, "location=/proc/self/fd/%d", MEDIA_SOURCE_FD);
    common[c++] = arg(plan, &next, "!");
    common[c++] = arg(plan, &next, "rawvideoparse");
    common[c++] = arg(plan, &next, "width=%u", image->width);
    common[c++] = arg(plan, &next, "height=%u", image->height);
    common[c++] = arg(plan, &next, "format=bgrx");
    common[c++] = arg(plan, &next, "framerate=0/1");
    common[c++] = arg(plan, &next, "plane-strides=<%u>", image->stride * 4);
    common[c++] = arg(plan, &next, "!");
    for (unsigned i = 0; i < c; ++i)
        plan->hardware[h++] = common[i];
    plan->hardware[h++] = arg(plan, &next, "v4l2convert");
    if (turn)
        plan->hardware[h++] = arg(plan, &next, "extra-controls=c,rotate=%u", turn);
    plan->hardware[h++] = arg(plan, &next, "!");
    plan->hardware[h++] = arg(plan, &next, "video/x-raw,format=NV12,width=%u,height=%u,colorimetry=%s", width,
                              height, MEDIA_RGA_COLORIMETRY);
    plan->hardware[h++] = arg(plan, &next, "!");
    plan->hardware[h++] = arg(plan, &next, "v4l2jpegenc");
    plan->hardware[h++] = arg(plan, &next, "extra-controls=c,compression_quality=%u", quality);
    char *sink[3];
    sink[0] = arg(plan, &next, "!");
    sink[1] = arg(plan, &next, "filesink");
    sink[2] = arg(plan, &next, "location=\"%s\"", plan->part);
    for (unsigned i = 0; i < 3; ++i)
        plan->hardware[h++] = sink[i];
    plan->hardware[h] = NULL;

    /* The CPU path reads a source the job has already turned upright (GStreamer's videoflip is not in the runtime). */
    for (unsigned i = 0; i < c; ++i)
        plan->software[s++] = common[i];
    if (software_rotated) {
        plan->software[6] = arg(plan, &next, "width=%u", plan->source_width);
        plan->software[7] = arg(plan, &next, "height=%u", plan->source_height);
        plan->software[10] = arg(plan, &next, "plane-strides=<%u>", plan->source_width * 4);
    }
    plan->software[s++] = arg(plan, &next, "videoconvert");
    plan->software[s++] = arg(plan, &next, "!");
    plan->software[s++] = arg(plan, &next, "videoscale");
    plan->software[s++] = arg(plan, &next, "!");
    plan->software[s++] = arg(plan, &next, "video/x-raw,format=I420,width=%u,height=%u", width, height);
    plan->software[s++] = arg(plan, &next, "!");
    plan->software[s++] = arg(plan, &next, "jpegenc");
    plan->software[s++] = arg(plan, &next, "quality=%u", quality);
    for (unsigned i = 0; i < 3; ++i)
        plan->software[s++] = sink[i];
    plan->software[s] = NULL;
    for (unsigned i = 0; i < s; ++i)
        if (!plan->software[i])
            return -1;
    for (unsigned i = 0; i < h; ++i)
        if (!plan->hardware[i])
            return -1;
    return 0;
}

/* Job side (after fork): system calls only. */
static int run(const struct media_plan *plan, char *const argv[], int source)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (!pid) {
        /* dup2 onto itself keeps close-on-exec, so clear it when the memfd already is descriptor 3. */
        if (source == MEDIA_SOURCE_FD ? fcntl(source, F_SETFD, 0) < 0 : dup2(source, MEDIA_SOURCE_FD) < 0)
            _exit(127);
        int quiet = open("/dev/null", O_RDWR);
        if (quiet >= 0) {
            dup2(quiet, 0);
            dup2(quiet, 1);
        }
        syscall(SYS_close_range, MEDIA_SOURCE_FD + 1, ~0U, 0);
        execve(plan->tool, argv, plan->envp);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -1;
    struct stat st;
    return WIFEXITED(status) && !WEXITSTATUS(status) && !stat(plan->part, &st) && st.st_size > 0 ? 0 : -1;
}

/* Turns the source upright for the CPU path into a new memfd. */
static int upright(const struct media_plan *plan, int source, unsigned width, unsigned height, unsigned stride)
{
    size_t in_bytes = (size_t)stride * height * 4, out_bytes = (size_t)width * height * 4;
    const uint32_t *in = mmap(NULL, in_bytes, PROT_READ, MAP_SHARED, source, 0);
    if (in == MAP_FAILED)
        return -1;
    int fd = (int)syscall(SYS_memfd_create, "minpocket-media-upright", MFD_CLOEXEC);
    uint32_t *out = MAP_FAILED;
    if (fd >= 0 && !ftruncate(fd, (off_t)out_bytes))
        out = mmap(NULL, out_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (out == MAP_FAILED) {
        munmap((void *)in, in_bytes);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    const unsigned ow = plan->source_width, oh = plan->source_height;
    for (unsigned y = 0; y < oh; ++y)
        for (unsigned x = 0; x < ow; ++x) {
            unsigned sx, sy; /* source pixel shown at (x, y) after a clockwise turn */
            if (plan->rotation == 90) { sx = y; sy = height - 1 - x; }
            else if (plan->rotation == 180) { sx = width - 1 - x; sy = height - 1 - y; }
            else { sx = width - 1 - y; sy = x; }
            out[(size_t)y * ow + x] = in[(size_t)sy * stride + sx];
        }
    munmap(out, out_bytes);
    munmap((void *)in, in_bytes);
    return fd;
}

static void job(const struct media_plan *plan, int source, const mp_media_image *image)
{
    sigset_t all;
    sigemptyset(&all);
    sigprocmask(SIG_SETMASK, &all, NULL);
    setpriority(PRIO_PROCESS, 0, 10);
    if (!run(plan, plan->hardware, source) && !rename(plan->part, plan->path))
        _exit(JOB_HARDWARE);
    if (image && image->rotation) {
        int turned = upright(plan, source, image->width, image->height, image->stride);
        if (turned < 0) {
            unlink(plan->part);
            _exit(JOB_FAILED);
        }
        source = turned;
    }
    if (!run(plan, plan->software, source) && !rename(plan->part, plan->path))
        _exit(JOB_SOFTWARE);
    unlink(plan->part);
    _exit(JOB_FAILED);
}

int mp_media_jpeg_start(const mp_media_image *image, const mp_media_jpeg *options, const char *path,
                        mp_media_job *job_out)
{
    if (!image || !image->pixels || !path || !job_out || !image->width || !image->height ||
        image->width > MEDIA_MAX_SIDE || image->height > MEDIA_MAX_SIDE || image->stride < image->width ||
        image->stride > MEDIA_MAX_SIDE || (image->rotation != 0 && image->rotation != 90 &&
                                           image->rotation != 180 && image->rotation != 270) ||
        *path != '/' || strpbrk(path, "\"\\\n") || strlen(path) + 6 > sizeof ((struct media_plan *)0)->path) {
        errno = EINVAL;
        return -1;
    }
    static struct media_plan plan; /* prepared here; the forked job keeps its own copy */
    memset(&plan, 0, sizeof plan);
    const int sideways = image->rotation == 90 || image->rotation == 270;
    plan.rotation = image->rotation;
    plan.source_width = sideways ? image->height : image->width;
    plan.source_height = sideways ? image->width : image->height;
    unsigned width = options && options->width ? options->width : plan.source_width;
    unsigned height = options && options->height ? options->height : plan.source_height;
    unsigned quality = options && options->quality ? options->quality : 90;
    width &= ~1u;
    height &= ~1u;
    if (width < 2 || height < 2 || width > MEDIA_MAX_SIDE || height > MEDIA_MAX_SIDE || quality > 100) {
        errno = EINVAL;
        return -1;
    }
    strcpy(plan.path, path);
    snprintf(plan.part, sizeof plan.part, "%s.part", path);
    if (resolve_runtime(&plan)) {
        errno = ENOENT;
        return -1;
    }
    if (build(&plan, image, width, height, quality, image->rotation != 0)) {
        errno = EINVAL;
        return -1;
    }
    size_t bytes = (size_t)image->stride * image->height * 4;
    int source = (int)syscall(SYS_memfd_create, "minpocket-media", MFD_CLOEXEC);
    if (source < 0)
        return -1;
    const char *at = (const char *)image->pixels;
    for (size_t done = 0; done < bytes;) {
        ssize_t n = write(source, at + done, bytes - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            close(source);
            return -1;
        }
        done += (size_t)n;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(source);
        return -1;
    }
    if (!pid)
        job(&plan, source, image);
    close(source);
    job_out->pid = pid;
    job_out->result = MP_MEDIA_RUNNING;
    return 0;
}

static int finish(mp_media_job *job, int status)
{
    job->pid = 0;
    job->result = !WIFEXITED(status) ? MP_MEDIA_FAILED
                  : WEXITSTATUS(status) == JOB_HARDWARE ? MP_MEDIA_HARDWARE
                  : WEXITSTATUS(status) == JOB_SOFTWARE ? MP_MEDIA_SOFTWARE
                                                        : MP_MEDIA_FAILED;
    return job->result;
}

int mp_media_job_wait(mp_media_job *job, int block)
{
    if (!job)
        return MP_MEDIA_FAILED;
    if (job->pid <= 0)
        return job->result;
    int status;
    pid_t done;
    while ((done = waitpid(job->pid, &status, block ? 0 : WNOHANG)) < 0 && errno == EINTR) {}
    if (!done)
        return MP_MEDIA_RUNNING;
    if (done < 0) {
        job->pid = 0;
        return job->result = MP_MEDIA_FAILED;
    }
    return finish(job, status);
}

int mp_media_job_reaped(mp_media_job *job, pid_t pid, int status)
{
    if (!job || job->pid <= 0 || pid != job->pid)
        return 0;
    finish(job, status);
    return 1;
}

int mp_media_write_jpeg(const mp_media_image *image, const mp_media_jpeg *options, const char *path)
{
    mp_media_job job;
    if (mp_media_jpeg_start(image, options, path, &job))
        return MP_MEDIA_FAILED;
    return mp_media_job_wait(&job, 1);
}

/* ---- Still images from a dmabuf (SDK 1.11, MINPOCKET_1_9) ------------------------------------------------------
 * The caller's thread hands the buffer to the RGA (V4L2 memory-to-memory, DMABUF import): one pass turns, scales and
 * converts it to NV12 in an RGA buffer, which is copied (about 1 MB, cached) into a memfd. The job then only
 * encodes, so the CPU never reads the uncached source. The RGA is found by its driver name, not by node number. */
#define MEDIA_RGA_DRIVER "rockchip-rga"
static int rga_open(void)
{
    static char found[32];
    for (unsigned i = 0; i < 64; ++i) {
        char node[32];
        if (*found)
            snprintf(node, sizeof node, "%s", found);
        else
            snprintf(node, sizeof node, "/dev/video%u", i);
        int fd = open(node, O_RDWR | O_CLOEXEC | O_NONBLOCK);
        struct v4l2_capability cap;
        if (fd >= 0 && !ioctl(fd, VIDIOC_QUERYCAP, &cap) && !strcmp((const char *)cap.driver, MEDIA_RGA_DRIVER) &&
            (cap.device_caps & V4L2_CAP_VIDEO_M2M_MPLANE)) {
            snprintf(found, sizeof found, "%s", node);
            return fd;
        }
        if (fd >= 0)
            close(fd);
        if (*found) { /* the remembered node changed; search again */
            *found = 0;
            i = (unsigned)-1;
        }
    }
    return -1;
}

static int rga_format(int fd, unsigned type, unsigned format, unsigned width, unsigned height, unsigned pitch,
                      struct v4l2_pix_format_mplane *out)
{
    struct v4l2_format f = {.type = type};
    f.fmt.pix_mp = (struct v4l2_pix_format_mplane){.width = width, .height = height, .pixelformat = format,
                                                   .field = V4L2_FIELD_NONE, .num_planes = 1};
    f.fmt.pix_mp.plane_fmt[0].bytesperline = pitch;
    if (ioctl(fd, VIDIOC_S_FMT, &f) || f.fmt.pix_mp.width != width || f.fmt.pix_mp.height != height ||
        f.fmt.pix_mp.pixelformat != format || f.fmt.pix_mp.num_planes != 1 ||
        (pitch && f.fmt.pix_mp.plane_fmt[0].bytesperline != pitch))
        return -1;
    *out = f.fmt.pix_mp;
    return 0;
}

/* Converts the dmabuf into a new memfd of NV12 (width x height, upright). Returns the memfd or -1. */
static int rga_convert(const mp_media_dmabuf *image, unsigned width, unsigned height, unsigned *stride)
{
    int fd = rga_open(), result = -1;
    if (fd < 0)
        return -1;
    struct v4l2_pix_format_mplane in, out;
    struct v4l2_control turn = {.id = V4L2_CID_ROTATE, .value = (int)image->rotation};
    struct v4l2_requestbuffers sources = {.count = 1, .type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
                                          .memory = V4L2_MEMORY_DMABUF};
    struct v4l2_requestbuffers targets = {.count = 1, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
                                          .memory = V4L2_MEMORY_MMAP};
    struct v4l2_plane source_plane = {0}, target_plane = {0};
    struct v4l2_buffer source = {.type = sources.type, .memory = sources.memory, .m.planes = &source_plane,
                                 .length = 1};
    struct v4l2_buffer target = {.type = targets.type, .memory = targets.memory, .m.planes = &target_plane,
                                 .length = 1};
    void *map = MAP_FAILED;
    size_t mapped = 0;
    const off_t size = lseek(image->fd, 0, SEEK_END);
    if (size < (off_t)image->pitch * image->height ||
        rga_format(fd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_XBGR32, image->width, image->height,
                   image->pitch, &in) ||
        rga_format(fd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, V4L2_PIX_FMT_NV12, width, height, 0, &out) ||
        (image->rotation && ioctl(fd, VIDIOC_S_CTRL, &turn)) || ioctl(fd, VIDIOC_REQBUFS, &sources) ||
        ioctl(fd, VIDIOC_REQBUFS, &targets) || sources.count < 1 || targets.count < 1 ||
        ioctl(fd, VIDIOC_QUERYBUF, &target))
        goto done;
    mapped = target_plane.length;
    map = mmap(NULL, mapped, PROT_READ, MAP_SHARED, fd, target_plane.m.mem_offset);
    if (map == MAP_FAILED)
        goto done;
    source_plane = (struct v4l2_plane){.m.fd = image->fd, .length = (unsigned)size,
                                       .bytesused = in.plane_fmt[0].sizeimage};
    target_plane = (struct v4l2_plane){0};
    int on_out = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, on_cap = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (ioctl(fd, VIDIOC_QBUF, &source) || ioctl(fd, VIDIOC_QBUF, &target) || ioctl(fd, VIDIOC_STREAMON, &on_out) ||
        ioctl(fd, VIDIOC_STREAMON, &on_cap))
        goto done;
    struct pollfd ready = {fd, POLLIN, 0};
    int waited;
    while ((waited = poll(&ready, 1, 1000)) < 0 && errno == EINTR) {}
    target = (struct v4l2_buffer){.type = targets.type, .memory = targets.memory, .m.planes = &target_plane,
                                  .length = 1};
    if (waited != 1 || ioctl(fd, VIDIOC_DQBUF, &target) || (target.flags & V4L2_BUF_FLAG_ERROR))
        goto done;
    const size_t bytes = (size_t)out.plane_fmt[0].bytesperline * height * 3 / 2;
    if (bytes > mapped || target_plane.bytesused < bytes)
        goto done;
    int memory = (int)syscall(SYS_memfd_create, "minpocket-media-nv12", MFD_CLOEXEC);
    if (memory < 0)
        goto done;
    for (size_t written = 0; written < bytes;) {
        ssize_t n = write(memory, (const char *)map + written, bytes - written);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            close(memory);
            goto done;
        }
        written += (size_t)n;
    }
    *stride = out.plane_fmt[0].bytesperline;
    result = memory;
done:
    if (map != MAP_FAILED)
        munmap(map, mapped);
    close(fd); /* stops streaming and frees the RGA buffers */
    return result;
}

static int build_nv12(struct media_plan *plan, unsigned width, unsigned height, unsigned stride, unsigned quality)
{
    unsigned next = 0, h = 0, s = 0;
    char *common[13];
    unsigned c = 0;
    common[c++] = arg(plan, &next, "gst-launch-1.0");
    common[c++] = arg(plan, &next, "-q");
    common[c++] = arg(plan, &next, "filesrc");
    common[c++] = arg(plan, &next, "location=/proc/self/fd/%d", MEDIA_SOURCE_FD);
    common[c++] = arg(plan, &next, "!");
    common[c++] = arg(plan, &next, "rawvideoparse");
    common[c++] = arg(plan, &next, "width=%u", width);
    common[c++] = arg(plan, &next, "height=%u", height);
    common[c++] = arg(plan, &next, "format=nv12");
    common[c++] = arg(plan, &next, "framerate=0/1");
    common[c++] = arg(plan, &next, "plane-strides=<%u,%u>", stride, stride);
    common[c++] = arg(plan, &next, "plane-offsets=<0,%u>", stride * height);
    common[c++] = arg(plan, &next, "colorimetry=%s", MEDIA_RGA_COLORIMETRY);
    for (unsigned i = 0; i < c; ++i)
        plan->hardware[h++] = plan->software[s++] = common[i];
    char *bang = arg(plan, &next, "!");
    plan->hardware[h++] = bang;
    plan->hardware[h++] = arg(plan, &next, "v4l2jpegenc");
    plan->hardware[h++] = arg(plan, &next, "extra-controls=c,compression_quality=%u", quality);
    plan->software[s++] = bang;
    plan->software[s++] = arg(plan, &next, "videoconvert");
    plan->software[s++] = arg(plan, &next, "!");
    plan->software[s++] = arg(plan, &next, "video/x-raw,format=I420");
    plan->software[s++] = arg(plan, &next, "!");
    plan->software[s++] = arg(plan, &next, "jpegenc");
    plan->software[s++] = arg(plan, &next, "quality=%u", quality);
    char *sink[3] = {bang, arg(plan, &next, "filesink"), arg(plan, &next, "location=\"%s\"", plan->part)};
    for (unsigned i = 0; i < 3; ++i)
        plan->hardware[h++] = plan->software[s++] = sink[i];
    plan->hardware[h] = plan->software[s] = NULL;
    for (unsigned i = 0; i < h; ++i)
        if (!plan->hardware[i])
            return -1;
    for (unsigned i = 0; i < s; ++i)
        if (!plan->software[i])
            return -1;
    return 0;
}

int mp_media_jpeg_start_dmabuf(const mp_media_dmabuf *image, const mp_media_jpeg *options, const char *path,
                               mp_media_job *job_out)
{
    if (!image || image->fd < 0 || !path || !job_out || !image->width || !image->height ||
        image->width > MEDIA_MAX_SIDE || image->height > MEDIA_MAX_SIDE || image->pitch < image->width * 4 ||
        image->pitch % 4 || image->pitch > MEDIA_MAX_SIDE * 4 ||
        (image->rotation != 0 && image->rotation != 90 && image->rotation != 180 && image->rotation != 270) ||
        *path != '/' || strpbrk(path, "\"\\\n") || strlen(path) + 6 > sizeof ((struct media_plan *)0)->path) {
        errno = EINVAL;
        return -1;
    }
    static struct media_plan plan;
    memset(&plan, 0, sizeof plan);
    const int sideways = image->rotation == 90 || image->rotation == 270;
    unsigned width = options && options->width ? options->width : sideways ? image->height : image->width;
    unsigned height = options && options->height ? options->height : sideways ? image->width : image->height;
    unsigned quality = options && options->quality ? options->quality : 90;
    width &= ~1u;
    height &= ~1u;
    if (width < 2 || height < 2 || width > MEDIA_MAX_SIDE || height > MEDIA_MAX_SIDE || quality > 100) {
        errno = EINVAL;
        return -1;
    }
    strcpy(plan.path, path);
    snprintf(plan.part, sizeof plan.part, "%s.part", path);
    plan.nv12 = 1;
    if (resolve_runtime(&plan)) {
        errno = ENOENT;
        return -1;
    }
    unsigned stride = 0;
    int source = rga_convert(image, width, height, &stride);
    if (source < 0) {
        errno = ENODEV;
        return -1;
    }
    if (build_nv12(&plan, width, height, stride, quality)) {
        close(source);
        errno = EINVAL;
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(source);
        return -1;
    }
    if (!pid)
        job(&plan, source, NULL);
    close(source);
    job_out->pid = pid;
    job_out->result = MP_MEDIA_RUNNING;
    return 0;
}

/* ---- Video playback ----------------------------------------------------------------------------------------------
 * gst-launch runs playbin with two sink bins: video through the RGA to XRGB8888 on descriptor 4, audio converted to
 * 48 kHz stereo S16 on descriptor 5, both paced by the pipeline clock (sync=true). Its -v output (stdout) reports the
 * negotiated frame size before the first frame. Each complete frame lands in one of two memfds. */
enum { VIDEO_FD = 4, AUDIO_FD = 5, VIDEO_RING = 48000 * 2, VIDEO_LINE = 1024 };
#define VIDEO_CAPS_MARK "GstFdSink:mpvideo.GstPad:sink: caps = "

struct mp_media_video {
    struct media_plan plan;
    char *argv[MEDIA_ARGS];
    char path[1100];
    mp_media_video_options options;
    unsigned flags;
    int dmabuf;               /* 1 while the helper plays (frames stay in the decoder's dmabufs) */
    char helper[sizeof ((struct media_plan *)0)->tool];
    int frame_fd;             /* newest dmabuf frame (owned), -1 when none */
    mp_media_video_dmabuf frame;
    pid_t pid;
    int control, video, audio, ended, frames_this_run;
    int copy_frames; /* 1 after the zero-copy RGA import failed once: v4l2convert copies each frame instead */
    char *sink;      /* the video-sink argument, rewritten for that fallback */
    unsigned width, height, sequence;
    size_t frame_bytes, filled;
    int memfd[2], front, back;
    uint32_t *map[2];
    char line[VIDEO_LINE];
    size_t line_length;
    int line_overflow;
    unsigned char partial[4];
    size_t partial_length;
    int16_t ring[VIDEO_RING];
    size_t ring_read, ring_count;
};

static int uri_from_path(char *out, size_t size, const char *path)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t used = (size_t)snprintf(out, size, "uri=file://");
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p) {
        if (used + 4 >= size)
            return -1;
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("/-._~", *p))
            out[used++] = (char)*p;
        else {
            out[used++] = '%';
            out[used++] = hex[*p >> 4];
            out[used++] = hex[*p & 15];
        }
    }
    out[used] = 0;
    return 0;
}

/* The RGA imports the decoder's frames by dmabuf (T110: kernel rga-buf fix + GStreamer single-plane NV12), so no
 * CPU copy happens before the RGA. Older systems without those fixes fail before the first frame; the player then
 * runs once more with v4l2convert's default (copying) input. */
static void video_sink(mp_media_video *v)
{
    snprintf(v->sink, sizeof v->plan.text[0],
             "video-sink=v4l2convert%s ! video/x-raw,format=BGRx,width=[2,%u],height=[2,%u],"
             "pixel-aspect-ratio=1/1 ! fdsink name=mpvideo fd=%d sync=true",
             v->copy_frames ? "" : " output-io-mode=dmabuf-import", v->options.max_width, v->options.max_height,
             VIDEO_FD);
}

static int video_build(mp_media_video *v, const char *path)
{
    unsigned next = 0, a = 0;
    struct media_plan *plan = &v->plan;
    v->argv[a++] = arg(plan, &next, "gst-launch-1.0");
    v->argv[a++] = arg(plan, &next, "-v");
    v->argv[a++] = arg(plan, &next, "playbin");
    char *uri = plan->text[next++];
    if (uri_from_path(uri, sizeof plan->text[0], path))
        return -1;
    v->argv[a++] = uri;
    v->argv[a++] = arg(plan, &next, "flags=%u", v->options.audio ? 3u : 1u); /* video (+ audio), no subtitles */
    v->sink = v->argv[a++] = arg(plan, &next, "%s", "");
    if (v->sink)
        video_sink(v);
    if (v->options.audio)
        v->argv[a++] = arg(plan, &next,
                           "audio-sink=audioconvert ! audioresample ! "
                           "audio/x-raw,format=S16LE,rate=48000,channels=2,layout=interleaved ! "
                           "fdsink name=mpaudio fd=%d sync=true", AUDIO_FD);
    v->argv[a] = NULL;
    for (unsigned i = 0; i < a; ++i)
        if (!v->argv[i])
            return -1;
    return 0;
}

/* SDK 1.12 dmabuf mode: libexec/minpocket-video-frames (video-frames.h) plays the file. */
static int video_build_helper(mp_media_video *v)
{
    unsigned next = 0, a = 0;
    struct media_plan *plan = &v->plan;
    v->argv[a++] = arg(plan, &next, "%s", v->helper);
    char *uri = plan->text[next++];
    if (uri_from_path(uri, sizeof plan->text[0], v->path))
        return -1;
    v->argv[a++] = uri + 4; /* "file://..." without "uri=" */
    v->argv[a++] = arg(plan, &next, "%s", v->options.audio ? "1" : "0");
    v->argv[a] = NULL;
    for (unsigned i = 0; i < a; ++i)
        if (!v->argv[i])
            return -1;
    return 0;
}

static void video_close_pipes(mp_media_video *v)
{
    if (v->control >= 0)
        close(v->control);
    if (v->video >= 0)
        close(v->video);
    if (v->audio >= 0)
        close(v->audio);
    v->control = v->video = v->audio = -1;
}

static int video_spawn(mp_media_video *v)
{
    int control[2], video[2], audio[2] = {-1, -1};
    if (pipe2(control, O_CLOEXEC))
        return -1;
    if (v->dmabuf ? socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, video) : pipe2(video, O_CLOEXEC)) {
        close(control[0]);
        close(control[1]);
        return -1;
    }
    if (v->options.audio && pipe2(audio, O_CLOEXEC)) {
        close(control[0]);
        close(control[1]);
        close(video[0]);
        close(video[1]);
        return -1;
    }
    /* Room for one whole frame keeps the reader to a few wakeups per frame (best effort). */
    if (!v->dmabuf)
        (void)fcntl(video[1], F_SETPIPE_SZ, 2 * 1024 * 1024);
    pid_t pid = fork();
    if (pid < 0) {
        for (int *p = control; p < control + 2; ++p)
            close(*p);
        close(video[0]);
        close(video[1]);
        if (audio[0] >= 0) {
            close(audio[0]);
            close(audio[1]);
        }
        return -1;
    }
    if (!pid) {
        sigset_t all;
        sigemptyset(&all);
        sigprocmask(SIG_SETMASK, &all, NULL);
        int c = fcntl(control[1], F_DUPFD, 10), w = fcntl(video[1], F_DUPFD, 10);
        int s = audio[1] >= 0 ? fcntl(audio[1], F_DUPFD, 10) : open("/dev/null", O_WRONLY);
        int quiet = open("/dev/null", O_RDWR);
        if (c < 0 || w < 0 || s < 0 || quiet < 0 || dup2(quiet, 0) < 0 || dup2(v->dmabuf ? quiet : c, 1) < 0 ||
            dup2(quiet, 2) < 0 ||
            dup2(w, VIDEO_FD) < 0 || dup2(s, AUDIO_FD) < 0)
            _exit(127);
        syscall(SYS_close_range, AUDIO_FD + 1, ~0U, 0);
        execve(v->dmabuf ? v->helper : v->plan.tool, v->argv, v->plan.envp);
        _exit(127);
    }
    close(control[1]);
    close(video[1]);
    if (audio[1] >= 0)
        close(audio[1]);
    if (v->dmabuf) { /* the helper reports nothing on stdout: frames carry their own size */
        close(control[0]);
        control[0] = -1;
    }
    v->control = control[0];
    v->video = video[0];
    v->audio = audio[0];
    for (int fd = 0; fd < 3; ++fd) {
        int d = fd == 0 ? v->control : fd == 1 ? v->video : v->audio;
        if (d >= 0)
            (void)fcntl(d, F_SETFL, fcntl(d, F_GETFL) | O_NONBLOCK);
    }
    v->pid = pid;
    v->filled = 0;
    v->frames_this_run = 0;
    v->partial_length = 0;
    v->line_length = 0;
    v->line_overflow = 0;
    return 0;
}

static int parse_dimension(const char *line, const char *key, unsigned *out)
{
    const char *at = strstr(line, key);
    if (!at)
        return -1;
    char *end;
    unsigned long value = strtoul(at + strlen(key), &end, 10);
    if (end == at + strlen(key) || !value || value > MEDIA_MAX_SIDE)
        return -1;
    *out = (unsigned)value;
    return 0;
}

static int video_buffers(mp_media_video *v, unsigned width, unsigned height)
{
    size_t bytes = (size_t)width * height * 4;
    for (int i = 0; i < 2; ++i) {
        v->memfd[i] = (int)syscall(SYS_memfd_create, "minpocket-video-frame", MFD_CLOEXEC);
        if (v->memfd[i] < 0 || ftruncate(v->memfd[i], (off_t)bytes))
            return -1;
        void *map = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, v->memfd[i], 0);
        if (map == MAP_FAILED)
            return -1;
        v->map[i] = map;
    }
    v->width = width;
    v->height = height;
    v->frame_bytes = bytes;
    return 0;
}

static void video_line(mp_media_video *v, const char *line)
{
    const char *caps = strstr(line, VIDEO_CAPS_MARK);
    unsigned width, height;
    if (v->width || !caps || parse_dimension(caps, "width=(int)", &width) ||
        parse_dimension(caps, "height=(int)", &height))
        return;
    if (video_buffers(v, width, height))
        v->ended = 1;
}

/* Returns 0 at end of file, 1 when the descriptor is drained for now. */
static int video_read_control(mp_media_video *v)
{
    char buffer[4096];
    for (;;) {
        ssize_t n = read(v->control, buffer, sizeof buffer);
        if (n < 0)
            return errno == EINTR ? 1 : errno == EAGAIN ? 1 : 0;
        if (!n)
            return 0;
        for (ssize_t i = 0; i < n; ++i) {
            if (buffer[i] == '\n') {
                v->line[v->line_length] = 0;
                if (!v->line_overflow)
                    video_line(v, v->line);
                v->line_length = 0;
                v->line_overflow = 0;
            } else if (v->line_length + 1 < sizeof v->line)
                v->line[v->line_length++] = buffer[i];
            else
                v->line_overflow = 1;
        }
    }
}

static int video_read_frames(mp_media_video *v, int *fresh)
{
    for (;;) {
        ssize_t n = read(v->video, (char *)v->map[v->back] + v->filled, v->frame_bytes - v->filled);
        if (n < 0)
            return errno == EINTR || errno == EAGAIN ? 1 : 0;
        if (!n)
            return 0;
        v->filled += (size_t)n;
        if (v->filled == v->frame_bytes) {
            v->front = v->back;
            v->back = !v->front;
            v->filled = 0;
            ++v->sequence;
            ++v->frames_this_run;
            *fresh = 1;
        }
    }
}

/* A frame record the GPU can import as it is: NV12 inside the dmabuf it came with. */
static int dmabuf_frame_valid(const struct mp_video_frames_message *m, int fd)
{
    if (m->magic != MP_VIDEO_FRAMES_MAGIC || m->version != MP_VIDEO_FRAMES_VERSION || m->size != sizeof *m ||
        m->fourcc != MP_MEDIA_FOURCC_NV12 || m->width < 2 || m->height < 2 || m->width > MP_VIDEO_FRAMES_MAX_WIDTH ||
        m->height > MP_VIDEO_FRAMES_MAX_HEIGHT || m->pitch[0] < m->width || m->pitch[1] < m->width ||
        m->matrix > 1 || m->full_range > 1)
        return 0;
    off_t size = lseek(fd, 0, SEEK_END);
    uint64_t luma = (uint64_t)m->offset[0] + (uint64_t)m->pitch[0] * m->height,
             chroma = (uint64_t)m->offset[1] + (uint64_t)m->pitch[1] * ((m->height + 1) / 2);
    return size > 0 && luma <= (uint64_t)size && chroma <= (uint64_t)size;
}

/* Keeps the newest frame (and its dmabuf); older queued frames are closed unseen. */
static int video_read_dmabufs(mp_media_video *v, int *fresh)
{
    for (;;) {
        struct mp_video_frames_message m;
        char control[CMSG_SPACE(sizeof(int) * 2)];
        struct iovec iov = {&m, sizeof m};
        struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control,
                             .msg_controllen = sizeof control};
        ssize_t n = recvmsg(v->video, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0)
            return errno == EINTR || errno == EAGAIN ? 1 : 0;
        if (!n)
            return 0;
        int fd = -1, extra = 0;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t i = 0; i < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); ++i) {
                    int got;
                    memcpy(&got, CMSG_DATA(c) + i * sizeof(int), sizeof got);
                    if (fd < 0)
                        fd = got;
                    else {
                        close(got);
                        extra = 1;
                    }
                }
        if (fd < 0 || extra || n != (ssize_t)sizeof m || (msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) ||
            !dmabuf_frame_valid(&m, fd)) {
            if (fd >= 0)
                close(fd);
            if (v->pid > 0)
                kill(v->pid, SIGKILL); /* a broken helper: end this run */
            return 0;
        }
        if (v->frame_fd >= 0)
            close(v->frame_fd);
        v->frame_fd = fd;
        v->frame = (mp_media_video_dmabuf){fd, m.fourcc, m.width, m.height, {m.offset[0], m.offset[1]},
                                           {m.pitch[0], m.pitch[1]}, m.matrix, m.full_range, 0};
        v->front = -1; /* the newest frame is this one, not a pixel buffer */
        ++v->sequence;
        v->frame.sequence = v->sequence;
        ++v->frames_this_run;
        *fresh = 1;
    }
}

static void ring_push(mp_media_video *v, const int16_t *samples, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (v->ring_count == VIDEO_RING) { /* the caller fell behind: drop the oldest frame */
            v->ring_read = (v->ring_read + 2) % VIDEO_RING;
            v->ring_count -= 2;
        }
        v->ring[(v->ring_read + v->ring_count++) % VIDEO_RING] = samples[i];
    }
}

static int video_read_audio(mp_media_video *v)
{
    unsigned char buffer[16384];
    for (;;) {
        memcpy(buffer, v->partial, v->partial_length);
        ssize_t n = read(v->audio, buffer + v->partial_length, sizeof buffer - v->partial_length);
        if (n < 0)
            return errno == EINTR || errno == EAGAIN ? 1 : 0;
        if (!n)
            return 0;
        size_t bytes = v->partial_length + (size_t)n, whole = bytes / 4 * 4;
        int16_t samples[sizeof buffer / 2];
        memcpy(samples, buffer, whole);
        ring_push(v, samples, whole / 2);
        v->partial_length = bytes - whole;
        memcpy(v->partial, buffer + whole, v->partial_length);
    }
}

static int video_child_gone(mp_media_video *v)
{
    if (v->pid <= 0)
        return 1;
    int status;
    pid_t done = waitpid(v->pid, &status, WNOHANG);
    if (done == v->pid || (done < 0 && errno == ECHILD)) {
        v->pid = 0;
        return 1;
    }
    return 0;
}

mp_media_video *mp_media_video_open(const char *path, const mp_media_video_options *options)
{
    return mp_media_video_open_with(path, options, 0);
}

mp_media_video *mp_media_video_open_with(const char *path, const mp_media_video_options *options, unsigned flags)
{
    if (!path || *path != '/' || strlen(path) > 1024 || (flags & ~(unsigned)MP_MEDIA_VIDEO_DMABUF)) {
        errno = EINVAL;
        return NULL;
    }
    mp_media_video *v = calloc(1, sizeof *v);
    if (!v)
        return NULL;
    v->control = v->video = v->audio = v->memfd[0] = v->memfd[1] = v->front = v->frame_fd = -1;
    v->flags = flags;
    snprintf(v->path, sizeof v->path, "%s", path);
    v->back = 0;
    if (options)
        v->options = *options;
    if (!v->options.max_width)
        v->options.max_width = 960;
    if (!v->options.max_height)
        v->options.max_height = 720;
    if (v->options.max_width < 2 || v->options.max_height < 2 || v->options.max_width > MEDIA_MAX_SIDE ||
        v->options.max_height > MEDIA_MAX_SIDE) {
        free(v);
        errno = EINVAL;
        return NULL;
    }
    if (access(path, R_OK) || resolve_runtime(&v->plan)) {
        free(v);
        errno = ENOENT;
        return NULL;
    }
    /* dmabuf mode needs the helper of GStreamer runtime 1.28.9-r7 or later; older runtimes play the RGA path. */
    if ((flags & MP_MEDIA_VIDEO_DMABUF) && !getenv("MP_MEDIA_VIDEO_NO_DMABUF")) {
        char *bin = strstr(v->plan.tool, "/bin/gst-launch-1.0");
        if (bin && snprintf(v->helper, sizeof v->helper, "%.*s/libexec/minpocket-video-frames", (int)(bin - v->plan.tool),
                            v->plan.tool) < (int)sizeof v->helper && !access(v->helper, X_OK))
            v->dmabuf = 1;
    }
    if ((v->dmabuf ? video_build_helper(v) : video_build(v, path)) || video_spawn(v)) {
        int saved = errno ? errno : EINVAL;
        free(v);
        errno = saved;
        return NULL;
    }
    return v;
}

unsigned mp_media_video_descriptors(const mp_media_video *v, int fds[3])
{
    unsigned n = 0;
    if (!v || v->ended)
        return 0;
    if (v->control >= 0)
        fds[n++] = v->control;
    if (v->video >= 0 && (v->width || v->dmabuf)) /* pipe data waits until the size is known */
        fds[n++] = v->video;
    if (v->audio >= 0)
        fds[n++] = v->audio;
    return n;
}

int mp_media_video_update(mp_media_video *v)
{
    if (!v || v->ended)
        return MP_MEDIA_VIDEO_ENDED;
    int fresh = 0;
    if (v->control >= 0 && !video_read_control(v)) {
        close(v->control);
        v->control = -1;
    }
    if (v->ended)
        return MP_MEDIA_VIDEO_ENDED;
    if (v->control < 0 && !v->width && !v->dmabuf && v->video >= 0) { /* finished without reporting a size */
        close(v->video);
        v->video = -1;
    }
    if (v->video >= 0 && v->dmabuf && !video_read_dmabufs(v, &fresh)) {
        close(v->video);
        v->video = -1;
    }
    if (v->video >= 0 && !v->dmabuf && v->width && !video_read_frames(v, &fresh)) {
        close(v->video);
        v->video = -1;
    }
    if (v->audio >= 0 && !video_read_audio(v)) {
        close(v->audio);
        v->audio = -1;
    }
    if (v->control < 0 && v->video < 0 && v->audio < 0 && video_child_gone(v)) {
        /* No frame from the dmabuf helper (not an H.264 hardware decode, or an old kernel/driver): play the file
         * through the RGA path instead, which converts to pixels. */
        if (!v->frames_this_run && v->dmabuf) {
            v->dmabuf = 0;
            if (!video_build(v, v->path) && !video_spawn(v))
                return fresh ? MP_MEDIA_VIDEO_FRAME : MP_MEDIA_VIDEO_WAITING;
        }
        /* No frame with the zero-copy import: retry once with the copying input before giving up. */
        if (!v->frames_this_run && !v->copy_frames) {
            v->copy_frames = 1;
            video_sink(v);
            if (!video_spawn(v))
                return fresh ? MP_MEDIA_VIDEO_FRAME : MP_MEDIA_VIDEO_WAITING;
        }
        /* Finished. Loop only after a run that showed frames, so a broken file cannot respawn forever. */
        if (!v->options.loop || !v->frames_this_run || video_spawn(v)) {
            v->ended = 1;
            return fresh ? MP_MEDIA_VIDEO_FRAME : MP_MEDIA_VIDEO_ENDED;
        }
    }
    return fresh ? MP_MEDIA_VIDEO_FRAME : MP_MEDIA_VIDEO_WAITING;
}

int mp_media_video_latest_dmabuf(const mp_media_video *v, mp_media_video_dmabuf *frame)
{
    if (!v || !frame || v->frame_fd < 0 || v->front >= 0)
        return -1;
    *frame = v->frame;
    return 0;
}

int mp_media_video_latest(const mp_media_video *v, mp_media_video_frame *frame)
{
    if (!v || !frame || v->front < 0)
        return -1;
    *frame = (mp_media_video_frame){v->map[v->front], v->width, v->height, v->memfd[v->front], 0, v->sequence};
    return 0;
}

size_t mp_media_video_audio(mp_media_video *v, int16_t *samples, size_t frames)
{
    if (!v)
        return 0;
    size_t available = v->ring_count / 2;
    if (frames > available)
        frames = available;
    for (size_t i = 0; i < frames * 2; ++i) {
        if (samples)
            samples[i] = v->ring[v->ring_read];
        v->ring_read = (v->ring_read + 1) % VIDEO_RING;
    }
    v->ring_count -= frames * 2;
    return frames;
}

size_t mp_media_video_audio_frames(const mp_media_video *v)
{
    return v ? v->ring_count / 2 : 0;
}

int mp_media_video_reaped(mp_media_video *v, pid_t pid, int status)
{
    (void)status;
    if (!v || v->pid <= 0 || pid != v->pid)
        return 0;
    v->pid = 0;
    return 1;
}

void mp_media_video_close(mp_media_video *v)
{
    if (!v)
        return;
    if (v->pid > 0) {
        kill(v->pid, SIGKILL);
        while (waitpid(v->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    video_close_pipes(v);
    if (v->frame_fd >= 0)
        close(v->frame_fd);
    for (int i = 0; i < 2; ++i) {
        if (v->map[i])
            munmap(v->map[i], v->frame_bytes);
        if (v->memfd[i] >= 0)
            close(v->memfd[i]);
    }
    free(v);
}
