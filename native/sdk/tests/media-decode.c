/* SPDX-License-Identifier: GPL-2.0-only */
/* Still-image decode check (SDK 1.13, MINPOCKET_1_11) with a fake gst-launch: JPEG header sizes, fitted output
 * sizes, the RGA path, a padded converter stride, the CPU fallback and the later CPU-only jobs, total failure,
 * stopping a running job, argument checks and the missing runtime. The fake records its arguments and writes the
 * requested BGRx frame (bytes 0x10) to descriptor 4. Synthetic files only: JPEG headers without image data. */
#define _GNU_SOURCE
#include "minpocket-media.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

static const char fake[] =
    "#!/bin/sh\n"
    "args=\"$*\"\n"
    "case \"$args\" in *v4l2convert*) kind=hw;; *) kind=sw;; esac\n"
    "printf '%s\\n' \"$args\" > \"$FAKE_DIR/$kind.args\"\n"
    "[ -n \"$FAKE_SLEEP\" ] && sleep \"$FAKE_SLEEP\"\n"
    "case \",$FAKE_FAIL,\" in *,$kind,*) exit 1;; esac\n"
    "w=$(printf '%s\\n' \"$args\" | sed -n 's/.*,width=\\([0-9]*\\),height=\\([0-9]*\\).*/\\1/p')\n"
    "h=$(printf '%s\\n' \"$args\" | sed -n 's/.*,width=\\([0-9]*\\),height=\\([0-9]*\\).*/\\2/p')\n"
    "[ \"$kind\" = hw ] && [ -n \"$FAKE_PAD\" ] && w=$((w + 16))\n"
    "head -c $((w * h * 4)) /dev/zero | tr '\\000' '\\020' > /proc/self/fd/4\n";

/* SOI, APP0 (JFIF), then a start-of-frame marker with the size. */
static int jpeg(const char *path, unsigned marker, unsigned width, unsigned height)
{
    const unsigned char bytes[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0,
                                   0xFF, (unsigned char)marker, 0, 17, 8, (unsigned char)(height >> 8),
                                   (unsigned char)height, (unsigned char)(width >> 8), (unsigned char)width, 3, 1,
                                   0x22, 0, 2, 0x11, 1, 3, 0x11, 1, 0xFF, 0xD9};
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    size_t n = fwrite(bytes, 1, sizeof bytes, f);
    return fclose(f) || n != sizeof bytes ? -1 : 0;
}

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

static int exists(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return !access(path, F_OK);
}

static void forget(const char *dir)
{
    char path[512];
    snprintf(path, sizeof path, "%s/hw.args", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/sw.args", dir);
    unlink(path);
}

static int decode(const char *path, unsigned max_width, unsigned max_height, mp_media_image *image)
{
    mp_media_decode_options options = {max_width, max_height};
    mp_media_decode *d = mp_media_decode_start(path, &options);
    if (!d)
        return -100;
    int result = mp_media_decode_wait(d, 1);
    if (result > 0 && image) {
        if (mp_media_decode_image(d, image))
            result = -101;
        else if (image->pixels[0] != 0x10101010u || image->pixels[image->stride * image->height - 1] != 0x10101010u)
            result = -102;
    } else if (result <= 0 && image && !mp_media_decode_image(d, image)) {
        result = -103;
    }
    mp_media_decode_close(d);
    return result;
}

int main(void)
{
    char dir[] = "/tmp/minpocket-decode-XXXXXX";
    CHECK(mkdtemp(dir));
    char path[512], shot[512], other[512];
    snprintf(path, sizeof path, "%s/bin", dir);
    CHECK(!mkdir(path, 0755));
    snprintf(path, sizeof path, "%s/bin/gst-launch-1.0", dir);
    FILE *f = fopen(path, "w");
    CHECK(f && fputs(fake, f) >= 0 && !fclose(f) && !chmod(path, 0755));
    setenv("MP_GSTREAMER_ROOT", dir, 1);
    setenv("FAKE_DIR", dir, 1);
    unsetenv("MP_MEDIA_DECODE_CPU");

    /* Header sizes (baseline and progressive), not-a-JPEG and missing files. */
    snprintf(shot, sizeof shot, "%s/Metroid Fusion 20261204-083100.jpg", dir);
    CHECK(!jpeg(shot, 0xC0, 960, 720));
    unsigned w = 0, h = 0;
    CHECK(!mp_media_jpeg_size(shot, &w, &h) && w == 960 && h == 720);
    snprintf(other, sizeof other, "%s/progressive.jpg", dir);
    CHECK(!jpeg(other, 0xC2, 961, 721));
    CHECK(!mp_media_jpeg_size(other, &w, &h) && w == 961 && h == 721);
    snprintf(path, sizeof path, "%s/bin/gst-launch-1.0", dir);
    errno = 0;
    CHECK(mp_media_jpeg_size(path, &w, &h) == -1 && errno == EINVAL);
    snprintf(path, sizeof path, "%s/missing.jpg", dir);
    errno = 0;
    CHECK(mp_media_jpeg_size(path, &w, &h) == -1 && errno == ENOENT);
    CHECK(!mp_media_decode_start(path, NULL) && errno == ENOENT);

    /* RGA path: thumbnail fitted into 192 x 144, the quoted path with spaces, BGRx caps and fd 4. */
    mp_media_image image;
    CHECK(decode(shot, 192, 144, &image) == MP_MEDIA_HARDWARE);
    CHECK(image.width == 192 && image.height == 144 && image.stride == 192 && image.rotation == 0);
    CHECK(has(dir, "hw.args", "location=\"") && has(dir, "hw.args", "Metroid Fusion 20261204-083100.jpg\""));
    CHECK(has(dir, "hw.args", "jpegdec ! v4l2convert ! video/x-raw,format=BGRx,width=192,height=144"));
    CHECK(has(dir, "hw.args", "filesink location=/proc/self/fd/4") && !exists(dir, "sw.args"));
    /* Aspect kept, never enlarged, even sizes. */
    CHECK(decode(other, 192, 192, &image) == MP_MEDIA_HARDWARE && image.width == 192 && image.height == 144);
    CHECK(decode(other, 0, 0, &image) == MP_MEDIA_HARDWARE && image.width == 960 && image.height == 720);
    CHECK(decode(shot, 2000, 2000, &image) == MP_MEDIA_HARDWARE && image.width == 960 && image.height == 720);
    /* The converter may pad rows. */
    setenv("FAKE_PAD", "1", 1);
    CHECK(decode(shot, 192, 144, &image) == MP_MEDIA_HARDWARE && image.width == 192 && image.stride == 208);
    unsetenv("FAKE_PAD");

    /* Both paths fail: FAILED, no image. */
    forget(dir);
    setenv("FAKE_FAIL", "hw,sw", 1);
    CHECK(decode(shot, 192, 144, &image) == MP_MEDIA_FAILED);
    CHECK(exists(dir, "hw.args") && exists(dir, "sw.args"));

    /* RGA fails: the CPU path in the same job; later jobs skip the RGA attempt. */
    forget(dir);
    setenv("FAKE_FAIL", "hw", 1);
    CHECK(decode(shot, 192, 144, &image) == MP_MEDIA_SOFTWARE && image.width == 192 && image.height == 144);
    CHECK(has(dir, "sw.args", "jpegdec ! videoscale ! videoconvert ! video/x-raw,format=BGRx,width=192,height=144"));
    forget(dir);
    unsetenv("FAKE_FAIL");
    CHECK(decode(shot, 320, 240, &image) == MP_MEDIA_SOFTWARE && !exists(dir, "hw.args"));

    /* Polling and stopping a running job. */
    setenv("FAKE_SLEEP", "5", 1);
    mp_media_decode *running = mp_media_decode_start(shot, NULL);
    CHECK(running && mp_media_decode_wait(running, 0) == MP_MEDIA_RUNNING);
    CHECK(mp_media_decode_image(running, &image) == -1);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    mp_media_decode_close(running);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    CHECK(t1.tv_sec - t0.tv_sec < 2);
    unsetenv("FAKE_SLEEP");
    CHECK(mp_media_decode_reaped(NULL, 1, 0) == 0 && mp_media_decode_wait(NULL, 0) == MP_MEDIA_FAILED);
    mp_media_decode_close(NULL);

    /* Arguments and runtime. */
    errno = 0;
    CHECK(!mp_media_decode_start("relative.jpg", NULL) && errno == EINVAL);
    snprintf(path, sizeof path, "%s/bad\"name.jpg", dir);
    errno = 0;
    CHECK(!mp_media_decode_start(path, NULL) && errno == EINVAL);
    snprintf(path, sizeof path, "%s/huge.jpg", dir);
    CHECK(!jpeg(path, 0xC0, 9000, 100));
    errno = 0;
    CHECK(!mp_media_decode_start(path, NULL) && errno == EINVAL);
    unlink(path);
    unsetenv("MP_GSTREAMER_ROOT");
    snprintf(path, sizeof path, "%s/no-registry.json", dir);
    setenv("MP_GSTREAMER_REGISTRY", path, 1);
    errno = 0;
    CHECK(!mp_media_decode_start(shot, NULL) && errno == ENOENT);

    forget(dir);
    unlink(shot);
    unlink(other);
    snprintf(path, sizeof path, "%s/bin/gst-launch-1.0", dir);
    unlink(path);
    snprintf(path, sizeof path, "%s/bin", dir);
    rmdir(path);
    rmdir(dir);
    puts("media decode ok");
    return 0;
}
