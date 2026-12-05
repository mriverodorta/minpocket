/* SPDX-License-Identifier: GPL-2.0-only */
/* Media component check with a fake gst-launch: hardware path, CPU fallback (with the upright copy for a rotated
 * source), total failure, argument validation and the missing-runtime error. The fake records its arguments and the
 * bytes it read from the source descriptor. For playbin it plays a 4x2 clip: the -v caps line, two frames ('A' and
 * 'B' bytes) and 1000.5 frames of PCM, then exits (FAKE_VIDEO=empty: no frames). */
#define _GNU_SOURCE
#include "minpocket-media.h"
#include "../video-frames.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

static const char fake[] =
    "#!/bin/sh\n"
    "args=\"$*\"\n"
    "case \"$args\" in *playbin*)\n"
    "  printf '%s\\n' \"$args\" > \"$FAKE_DIR/video.args\"; echo run >> \"$FAKE_DIR/video.runs\"\n"
    "  [ \"$FAKE_VIDEO\" = empty ] && exit 1\n"
    "  case \"$FAKE_VIDEO:$args\" in noimport:*dmabuf-import*) exit 1;; esac\n"
    "  printf '/GstPlayBin:playbin0/GstFdSink:mpvideo.GstPad:sink: caps = video/x-raw, format=(string)BGRx, "
    "width=(int)4, height=(int)2, pixel-aspect-ratio=(fraction)1/1\\n'\n"
    "  head -c 32 /dev/zero | tr '\\0' A >&4; head -c 32 /dev/zero | tr '\\0' B >&4\n"
    "  head -c 4002 /dev/zero | tr '\\0' '\\001' >&5\n"
    "  exit 0;;\n"
    "esac\n"
    "out=$(printf '%s\\n' \"$@\" | sed -n 's/^location=\"\\(.*\\)\"$/\\1/p')\n"
    "case \"$args\" in *v4l2jpegenc*) kind=hw;; *) kind=sw;; esac\n"
    "printf '%s\\n' \"$args\" > \"$FAKE_DIR/$kind.args\"\n"
    "cat /proc/self/fd/3 > \"$FAKE_DIR/$kind.source\"\n"
    "case \",$FAKE_FAIL,\" in *,$kind,*) exit 1;; esac\n"
    "printf 'JPEG' > \"$out\"\n";

static int has(const char *dir, const char *name, const char *text)
{
    char path[512], body[4096] = {0};
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    size_t n = fread(body, 1, sizeof body - 1, f);
    fclose(f);
    body[n] = 0;
    return strstr(body, text) != NULL;
}

static long size_of(const char *dir, const char *name)
{
    char path[512];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return stat(path, &st) ? -1 : (long)st.st_size;
}

/* Polls the player until it ends (or 5 s pass); counts frame updates. */
static int drive(mp_media_video *video, unsigned *frames)
{
    for (int i = 0; i < 500; ++i) {
        int fds[3];
        struct pollfd p[3];
        unsigned n = mp_media_video_descriptors(video, fds);
        for (unsigned k = 0; k < n; ++k)
            p[k] = (struct pollfd){fds[k], POLLIN, 0};
        (void)poll(p, n, 10);
        int state = mp_media_video_update(video);
        if (state == MP_MEDIA_VIDEO_FRAME)
            ++*frames;
        if (state == MP_MEDIA_VIDEO_ENDED)
            return 0;
    }
    return -1;
}

static int lines(const char *dir, const char *name)
{
    char path[512], text[256];
    int count = 0;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "r");
    while (f && fgets(text, sizeof text, f))
        ++count;
    if (f)
        fclose(f);
    return count;
}

/* Fake libexec/minpocket-video-frames (this binary under that name): records its arguments, sends two 4x2 NV12
 * frames in one memfd "dmabuf" (FAKE_HELPER=none: exits with MP_VIDEO_FRAMES_NO_DMABUF before any frame). */
static int fake_helper(int argc, char **argv)
{
    const char *dir = getenv("FAKE_DIR");
    char path[512];
    snprintf(path, sizeof path, "%s/helper.args", dir ? dir : "/tmp");
    FILE *f = fopen(path, "w");
    for (int i = 1; f && i < argc; ++i)
        fprintf(f, "%s\n", argv[i]);
    if (f)
        fclose(f);
    snprintf(path, sizeof path, "%s/helper.runs", dir ? dir : "/tmp");
    if ((f = fopen(path, "a"))) {
        fputs("run\n", f);
        fclose(f);
    }
    const char *mode = getenv("FAKE_HELPER");
    if (mode && !strcmp(mode, "none"))
        return MP_VIDEO_FRAMES_NO_DMABUF;
    int frame = (int)syscall(SYS_memfd_create, "fake-nv12", 0);
    if (frame < 0 || ftruncate(frame, 4096))
        return 1;
    for (uint32_t sequence = 1; sequence <= 2; ++sequence) {
        struct mp_video_frames_message m = {MP_VIDEO_FRAMES_MAGIC, MP_VIDEO_FRAMES_VERSION, sizeof m, 4, 2,
                                            MP_MEDIA_FOURCC_NV12, {0, 64}, {64, 64}, 1, 0, sequence, 0, 4096};
        char control[CMSG_SPACE(sizeof(int))] = {0};
        struct iovec iov = {&m, sizeof m};
        struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &frame, sizeof frame);
        if (sendmsg(MP_VIDEO_FRAMES_FD, &msg, MSG_NOSIGNAL) != (ssize_t)sizeof m)
            return 1;
    }
    if (mode && !strcmp(mode, "bad")) { /* a frame outside its buffer ends the run */
        struct mp_video_frames_message m = {MP_VIDEO_FRAMES_MAGIC, MP_VIDEO_FRAMES_VERSION, sizeof m, 4, 2,
                                            MP_MEDIA_FOURCC_NV12, {0, 8192}, {64, 64}, 0, 0, 3, 0, 4096};
        char control[CMSG_SPACE(sizeof(int))] = {0};
        struct iovec iov = {&m, sizeof m};
        struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &frame, sizeof frame);
        (void)sendmsg(MP_VIDEO_FRAMES_FD, &msg, MSG_NOSIGNAL);
        pause(); /* the SDK kills nothing until close; it must stop reading this run on its own */
    }
    if (argc > 2 && !strcmp(argv[2], "1")) {
        static const char pcm[4000] = {1};
        if (write(MP_VIDEO_FRAMES_AUDIO_FD, pcm, sizeof pcm) != (ssize_t)sizeof pcm)
            return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *name = strrchr(argv[0], '/');
    if (!strcmp(name ? name + 1 : argv[0], "minpocket-video-frames"))
        return fake_helper(argc, argv);
    char dir[] = "/tmp/minpocket-media-XXXXXX", bin[64], tool[96], out[96], part[128];
    CHECK(mkdtemp(dir));
    snprintf(bin, sizeof bin, "%s/bin", dir);
    snprintf(tool, sizeof tool, "%s/gst-launch-1.0", bin);
    snprintf(out, sizeof out, "%s/shot one.jpg", dir);
    snprintf(part, sizeof part, "%s.part", out);
    CHECK(!mkdir(bin, 0700));
    FILE *f = fopen(tool, "w");
    CHECK(f && fputs(fake, f) >= 0 && !fclose(f) && !chmod(tool, 0700));
    setenv("FAKE_DIR", dir, 1);

    /* A 4x2 source with stride 6, so padding and rotation are visible in the bytes. */
    uint32_t pixels[6 * 2];
    for (unsigned i = 0; i < 12; ++i)
        pixels[i] = 0x100 + i;
    mp_media_image image = {pixels, 4, 2, 6, 0};

    unsetenv("MP_GSTREAMER_ROOT");
    setenv("MP_GSTREAMER_REGISTRY", "/nonexistent/registry.json", 1);
    mp_media_job job;
    errno = 0;
    CHECK(mp_media_jpeg_start(&image, NULL, out, &job) == -1 && errno == ENOENT);
    setenv("MP_GSTREAMER_ROOT", dir, 1);

    /* Hardware path. */
    CHECK(mp_media_write_jpeg(&image, &(mp_media_jpeg){0, 0, 75}, out) == MP_MEDIA_HARDWARE);
    CHECK(size_of(dir, "shot one.jpg") == 4 && access(part, F_OK) && access(out, F_OK) == 0);
    CHECK(has(dir, "hw.args", "width=4 height=2 format=bgrx") && has(dir, "hw.args", "plane-strides=<24>"));
    CHECK(has(dir, "hw.args", "format=NV12,width=4,height=2") && has(dir, "hw.args", "compression_quality=75"));
    CHECK(!has(dir, "hw.args", "rotate=") && size_of(dir, "hw.source") == 6 * 2 * 4);

    /* Hardware fails: the CPU path gets an upright, tightly packed copy of a 90-degree source. */
    unlink(out);
    setenv("FAKE_FAIL", "hw", 1);
    image.rotation = 90;
    CHECK(mp_media_jpeg_start(&image, &(mp_media_jpeg){0, 0, 0}, out, &job) == 0 && job.pid > 0);
    CHECK(mp_media_job_wait(&job, 1) == MP_MEDIA_SOFTWARE && mp_media_job_wait(&job, 0) == MP_MEDIA_SOFTWARE);
    CHECK(size_of(dir, "shot one.jpg") == 4 && access(part, F_OK));
    CHECK(has(dir, "hw.args", "rotate=90") && has(dir, "hw.args", "format=NV12,width=2,height=4"));
    CHECK(has(dir, "sw.args", "width=2 height=4 format=bgrx") && has(dir, "sw.args", "plane-strides=<8>"));
    CHECK(has(dir, "sw.args", "format=I420,width=2,height=4") && has(dir, "sw.args", "quality=90"));
    {
        char path[512];
        uint32_t upright[8];
        snprintf(path, sizeof path, "%s/sw.source", dir);
        FILE *s = fopen(path, "rb");
        CHECK(s && fread(upright, 4, 8, s) == 8 && !fclose(s));
        /* Clockwise: row y of the output is column y of the source, read bottom to top. */
        const uint32_t expected[8] = {0x106, 0x100, 0x107, 0x101, 0x108, 0x102, 0x109, 0x103};
        CHECK(!memcmp(upright, expected, sizeof expected));
    }

    /* Both fail: no file, no partial file. */
    unlink(out);
    setenv("FAKE_FAIL", "hw,sw", 1);
    CHECK(mp_media_write_jpeg(&image, NULL, out) == MP_MEDIA_FAILED);
    CHECK(access(out, F_OK) && access(part, F_OK));

    /* Reaped by the host. */
    unsetenv("FAKE_FAIL");
    image.rotation = 0;
    CHECK(mp_media_jpeg_start(&image, NULL, out, &job) == 0);
    int status;
    CHECK(waitpid(job.pid, &status, 0) == job.pid);
    CHECK(!mp_media_job_reaped(&job, job.pid + 100000, status));
    CHECK(mp_media_job_reaped(&job, job.pid, status) == 1 && job.result == MP_MEDIA_HARDWARE && !job.pid);

    /* Invalid arguments. */
    mp_media_image bad = image;
    bad.rotation = 45;
    CHECK(mp_media_jpeg_start(&bad, NULL, out, &job) == -1 && errno == EINVAL);
    bad = image;
    bad.stride = 2;
    CHECK(mp_media_jpeg_start(&bad, NULL, out, &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start(&image, NULL, "relative.jpg", &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start(&image, NULL, "/tmp/a\"b.jpg", &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start(&image, &(mp_media_jpeg){0, 0, 101}, out, &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start(&image, &(mp_media_jpeg){1, 1, 0}, out, &job) == -1 && errno == EINVAL);

    /* dmabuf sources (SDK 1.11): argument checks; without an RGA (any host) the call reports ENODEV and writes
     * nothing, so the caller falls back to mp_media_jpeg_start(). */
    int buffer = open("/dev/null", O_RDONLY | O_CLOEXEC);
    CHECK(buffer >= 0);
    mp_media_dmabuf dmabuf = {buffer, 8, 4, 32, 90};
    mp_media_dmabuf wrong = dmabuf;
    wrong.fd = -1;
    CHECK(mp_media_jpeg_start_dmabuf(&wrong, NULL, out, &job) == -1 && errno == EINVAL);
    wrong = dmabuf;
    wrong.pitch = 16;
    CHECK(mp_media_jpeg_start_dmabuf(&wrong, NULL, out, &job) == -1 && errno == EINVAL);
    wrong = dmabuf;
    wrong.rotation = 45;
    CHECK(mp_media_jpeg_start_dmabuf(&wrong, NULL, out, &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start_dmabuf(&dmabuf, NULL, "relative.jpg", &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start_dmabuf(&dmabuf, &(mp_media_jpeg){0, 0, 101}, out, &job) == -1 && errno == EINVAL);
    CHECK(mp_media_jpeg_start_dmabuf(NULL, NULL, out, &job) == -1 && errno == EINVAL);
    unlink(out);
    CHECK(mp_media_jpeg_start_dmabuf(&dmabuf, NULL, out, &job) == -1 && errno == ENODEV);
    CHECK(access(out, F_OK) && access(part, F_OK));
    close(buffer);

    /* Video: frame size from the caps line, double-buffered frames, PCM with a dropped partial frame. */
    char clip[128];
    snprintf(clip, sizeof clip, "%s/clip one#.mp4", dir);
    f = fopen(clip, "w");
    CHECK(f && fputs("x", f) >= 0 && !fclose(f));
    mp_media_video *video = mp_media_video_open(clip, &(mp_media_video_options){320, 240, 1, 0});
    CHECK(video);
    mp_media_video_frame frame;
    CHECK(mp_media_video_latest(video, &frame) == -1);
    unsigned updates = 0;
    CHECK(drive(video, &updates) == 0 && updates >= 1);
    CHECK(mp_media_video_latest(video, &frame) == 0 && frame.width == 4 && frame.height == 2 && frame.sequence == 2);
    CHECK(frame.pixels[0] == 0x42424242u && frame.pixels[7] == 0x42424242u && frame.fd >= 0 && frame.offset == 0);
    {
        uint32_t mapped[8];
        CHECK(pread(frame.fd, mapped, sizeof mapped, 0) == (ssize_t)sizeof mapped && mapped[3] == 0x42424242u);
    }
    CHECK(mp_media_video_audio_frames(video) == 1000);
    int16_t pcm[2 * 600];
    CHECK(mp_media_video_audio(video, pcm, 600) == 600 && pcm[0] == 0x0101 && pcm[1199] == 0x0101);
    CHECK(mp_media_video_audio(video, NULL, 1000) == 400 && mp_media_video_audio_frames(video) == 0);
    CHECK(has(dir, "video.args", "uri=file://") && has(dir, "video.args", "/clip%20one%23.mp4"));
    CHECK(has(dir, "video.args", "flags=3") && has(dir, "video.args", "width=[2,320],height=[2,240]"));
    CHECK(has(dir, "video.args", "fdsink name=mpvideo fd=4") && has(dir, "video.args", "fdsink name=mpaudio fd=5"));
    CHECK(has(dir, "video.args", "video-sink=v4l2convert output-io-mode=dmabuf-import ! "));
    CHECK(mp_media_video_update(video) == MP_MEDIA_VIDEO_ENDED && mp_media_video_descriptors(video, (int[3]){0}) == 0);
    mp_media_video_close(video);

    /* Loop: a run with frames restarts; silent playback asks for video only. */
    char runs[160];
    snprintf(runs, sizeof runs, "%s/video.runs", dir);
    unlink(runs);
    video = mp_media_video_open(clip, &(mp_media_video_options){0, 0, 0, 1});
    CHECK(video);
    updates = 0;
    for (int i = 0; i < 300 && lines(dir, "video.runs") < 3; ++i) {
        int fds[3];
        struct pollfd p[3];
        unsigned n = mp_media_video_descriptors(video, fds);
        for (unsigned k = 0; k < n; ++k)
            p[k] = (struct pollfd){fds[k], POLLIN, 0};
        (void)poll(p, n, 10);
        CHECK(mp_media_video_update(video) != MP_MEDIA_VIDEO_ENDED);
    }
    CHECK(lines(dir, "video.runs") >= 3 && has(dir, "video.args", "flags=1") && !has(dir, "video.args", "mpaudio"));
    CHECK(has(dir, "video.args", "width=[2,960],height=[2,720]") && mp_media_video_audio_frames(video) == 0);
    mp_media_video_close(video);

    /* A file that yields no frames ends without looping. */
    unlink(runs);
    setenv("FAKE_VIDEO", "empty", 1);
    video = mp_media_video_open(clip, &(mp_media_video_options){0, 0, 1, 1});
    CHECK(video);
    updates = 0;
    CHECK(drive(video, &updates) == 0 && !updates && lines(dir, "video.runs") == 2); /* import, then copy */
    CHECK(mp_media_video_latest(video, &frame) == -1);
    mp_media_video_close(video);

    /* T110: when the zero-copy RGA import fails before a frame, the player runs once more with copied frames. */
    unlink(runs);
    setenv("FAKE_VIDEO", "noimport", 1);
    video = mp_media_video_open(clip, &(mp_media_video_options){0, 0, 0, 0});
    CHECK(video);
    updates = 0;
    CHECK(drive(video, &updates) == 0 && updates >= 1 && lines(dir, "video.runs") == 2);
    CHECK(has(dir, "video.args", "video-sink=v4l2convert ! ") && !has(dir, "video.args", "dmabuf-import"));
    CHECK(mp_media_video_latest(video, &frame) == 0 && frame.width == 4);
    mp_media_video_close(video);
    unsetenv("FAKE_VIDEO");

    /* SDK 1.12 dmabuf mode, before the runtime has the helper: the RGA path plays (pixels, no dmabuf frame). */
    unlink(runs);
    video = mp_media_video_open_with(clip, NULL, MP_MEDIA_VIDEO_DMABUF);
    CHECK(video);
    updates = 0;
    CHECK(drive(video, &updates) == 0 && updates >= 1 && lines(dir, "video.runs") == 1);
    mp_media_video_dmabuf nv12;
    CHECK(mp_media_video_latest_dmabuf(video, &nv12) == -1 && mp_media_video_latest(video, &frame) == 0);
    mp_media_video_close(video);

    /* With the helper (libexec/minpocket-video-frames): frames arrive as NV12 dmabufs; no pixels, no gst-launch. */
    char libexec[160], helper[200], self[512];
    snprintf(libexec, sizeof libexec, "%s/libexec", dir);
    snprintf(helper, sizeof helper, "%s/minpocket-video-frames", libexec);
    ssize_t self_length = readlink("/proc/self/exe", self, sizeof self - 1);
    CHECK(self_length > 0 && !mkdir(libexec, 0700));
    self[self_length] = 0;
    CHECK(!symlink(self, helper));
    unlink(runs);
    video = mp_media_video_open_with(clip, &(mp_media_video_options){0, 0, 1, 0}, MP_MEDIA_VIDEO_DMABUF);
    CHECK(video);
    updates = 0;
    CHECK(drive(video, &updates) == 0 && updates >= 1 && lines(dir, "video.runs") == 0 && lines(dir, "helper.runs") == 1);
    CHECK(mp_media_video_latest(video, &frame) == -1 && mp_media_video_latest_dmabuf(video, &nv12) == 0);
    CHECK(nv12.fd >= 0 && nv12.fourcc == MP_MEDIA_FOURCC_NV12 && nv12.width == 4 && nv12.height == 2);
    CHECK(nv12.offset[1] == 64 && nv12.pitch[0] == 64 && nv12.matrix == 1 && !nv12.full_range && nv12.sequence == 2);
    CHECK(has(dir, "helper.args", "file://") && has(dir, "helper.args", "/clip%20one%23.mp4\n1\n"));
    CHECK(mp_media_video_audio_frames(video) == 1000);
    mp_media_video_close(video);

    /* No dmabuf from the decoder: the same player continues through the RGA path. */
    unlink(runs);
    setenv("FAKE_HELPER", "none", 1);
    video = mp_media_video_open_with(clip, NULL, MP_MEDIA_VIDEO_DMABUF);
    CHECK(video);
    updates = 0;
    CHECK(drive(video, &updates) == 0 && updates >= 1 && lines(dir, "video.runs") == 1);
    CHECK(mp_media_video_latest_dmabuf(video, &nv12) == -1 && mp_media_video_latest(video, &frame) == 0);
    mp_media_video_close(video);

    /* A frame record outside its buffer ends the helper's run; the frames before it stay. */
    setenv("FAKE_HELPER", "bad", 1);
    video = mp_media_video_open_with(clip, NULL, MP_MEDIA_VIDEO_DMABUF);
    CHECK(video);
    for (int i = 0; i < 100 && mp_media_video_latest_dmabuf(video, &nv12); ++i) {
        (void)poll(NULL, 0, 10);
        (void)mp_media_video_update(video);
    }
    for (int i = 0; i < 20; ++i) {
        (void)poll(NULL, 0, 5);
        (void)mp_media_video_update(video);
    }
    CHECK(mp_media_video_latest_dmabuf(video, &nv12) == 0 && nv12.sequence == 2 &&
          mp_media_video_descriptors(video, (int[3]){0}) == 0);
    mp_media_video_close(video);

    /* MP_MEDIA_VIDEO_NO_DMABUF forces the RGA path even with the helper. */
    unsetenv("FAKE_HELPER");
    unlink(runs);
    setenv("MP_MEDIA_VIDEO_NO_DMABUF", "1", 1);
    video = mp_media_video_open_with(clip, NULL, MP_MEDIA_VIDEO_DMABUF);
    CHECK(video && drive(video, &updates) == 0 && lines(dir, "video.runs") == 1);
    mp_media_video_close(video);
    unsetenv("MP_MEDIA_VIDEO_NO_DMABUF");
    CHECK(!mp_media_video_open_with(clip, NULL, 2) && errno == EINVAL);
    CHECK(mp_media_video_latest_dmabuf(NULL, &nv12) == -1);

    /* Invalid video arguments and missing files. */
    errno = 0;
    CHECK(!mp_media_video_open("relative.mp4", NULL) && errno == EINVAL);
    CHECK(!mp_media_video_open(clip, &(mp_media_video_options){1, 0, 0, 0}) && errno == EINVAL);
    snprintf(runs, sizeof runs, "%s/missing.mp4", dir);
    CHECK(!mp_media_video_open(runs, NULL) && errno == ENOENT);
    mp_media_video_close(NULL);

    char command[600];
    snprintf(command, sizeof command, "rm -rf '%s'", dir);
    CHECK(!system(command));
    puts("media: ok");
    return 0;
}
