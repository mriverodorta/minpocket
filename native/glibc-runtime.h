/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GLIBC_RUNTIME_H
#define MP_GLIBC_RUNTIME_H
/* The shared glibc runtime (T023, native/GLIBC-RUNTIME.md). MinPocket programs use musl; the Mali driver and a few
 * vendor/dev tools need glibc. One Debian glibc closure is installed as the store runtime `glibc`, stored only as the
 * compressed read-only image <root>/glibc.erofs, and mounted by `appctl mount` at MP_GLIBC_ROOT before the platform
 * reports ready. Every glibc consumer runs
 *     MP_GLIBC_LOADER --library-path <its own directories>:MP_GLIBC_ROOT PROGRAM ...
 * MP_GLIBC_ROOT is never put in a musl program's library path. */
#include <errno.h>
#include <fcntl.h>
#include <linux/loop.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MP_GLIBC_ROOT "/usr/lib/glibc" /* empty directory in the /usr system image: the mount point */
#define MP_GLIBC_LOADER MP_GLIBC_ROOT "/ld-linux-aarch64.so.1"
#define MP_GLIBC_REGISTRY "/var/lib/minpocket/applications/registry/runtime-glibc.json"
#define MP_GLIBC_STORE_PREFIX "/var/lib/minpocket/applications/runtimes/glibc/1/"
#define MP_GLIBC_STATE "/run/minpocket-glibc.state"
#define MP_GLIBC_EROFS_MAGIC 0xE0F5E1E2u

/* Copies the string value of "key" from json-c output (handles the \/ escapes json-c writes). */
static inline int mp_registry_json_string(const char *text, const char *key, char *out, size_t size)
{
    char pattern[32];
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    const char *p = strstr(text, pattern);
    if (!p || !(p = strchr(p + strlen(pattern), ':')) || !(p = strchr(p, '"')))
        return -1;
    size_t n = 0;
    for (++p; *p && *p != '"'; ++p) {
        if (*p == '\\' && p[1])
            ++p;
        if (n + 1 >= size)
            return -1;
        out[n++] = *p;
    }
    out[n] = 0;
    return *p == '"' && n ? 0 : -1;
}

/* The mount point is empty until the image is mounted, so the loader's presence means "mounted". */
static inline int mp_glibc_ready(void)
{
    return !access(MP_GLIBC_LOADER, X_OK);
}

static inline void mp_glibc_record(const char *result, const char *release, int loop, int direct, int error,
                                   uint64_t begin)
{
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    uint64_t now = (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
    int fd = open(MP_GLIBC_STATE ".new", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    dprintf(fd, "%s release=%s loop=%d direct_io=%d errno=%d begin_ms=%llu mounted_ms=%llu\n", result, release,
            loop, direct, error, (unsigned long long)begin, (unsigned long long)now);
    close(fd);
    (void)rename(MP_GLIBC_STATE ".new", MP_GLIBC_STATE);
}

/* Mount the installed release's image read-only at MP_GLIBC_ROOT (loop with direct I/O: only the decompressed pages
 * are cached). Idempotent. Returns 0 when glibc is available, ENOENT when no glibc runtime is installed. */
static inline int mp_glibc_mount(void)
{
    if (mp_glibc_ready())
        return 0;
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    uint64_t begin = (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
    char text[4096] = {0}, release[64] = "-", root[192], image_path[224], expected[80], found[80] = {0};
    int fd = open(MP_GLIBC_REGISTRY, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        mp_glibc_record("absent", release, -1, 0, errno, begin);
        return ENOENT;
    }
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0 || mp_registry_json_string(text, "version", release, sizeof release) ||
        mp_registry_json_string(text, "root", root, sizeof root) ||
        strspn(release, "abcdefghijklmnopqrstuvwxyz0123456789._-") != strlen(release) ||
        strncmp(root, MP_GLIBC_STORE_PREFIX, strlen(MP_GLIBC_STORE_PREFIX)) ||
        strcmp(root + strlen(MP_GLIBC_STORE_PREFIX), release)) {
        mp_glibc_record("invalid-registry", release, -1, 0, EINVAL, begin);
        return EINVAL;
    }
    snprintf(image_path, sizeof image_path, "%s/glibc.erofs", root);
    int image = open(image_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    uint32_t magic = 0;
    if (image < 0 || fstat(image, &st) || !S_ISREG(st.st_mode) || st.st_uid || (st.st_mode & 0022) ||
        st.st_size < 8192 || st.st_size % 4096 || pread(image, &magic, 4, 1024) != 4 ||
        magic != MP_GLIBC_EROFS_MAGIC) {
        int error = image < 0 ? errno : EBADF;
        if (image >= 0)
            close(image);
        mp_glibc_record("invalid-image", release, -1, 0, error, begin);
        return error;
    }
    int control = open("/dev/loop-control", O_RDWR | O_CLOEXEC), error = EIO, number = -1, direct = 0;
    for (unsigned attempt = 0; control >= 0 && attempt < 4; attempt++) {
        number = ioctl(control, LOOP_CTL_GET_FREE);
        if (number < 0) {
            error = errno;
            break;
        }
        char device[32];
        snprintf(device, sizeof device, "/dev/loop%d", number);
        int loop = open(device, O_RDONLY | O_CLOEXEC); /* a writer would make the kernel refuse the mount */
        if (loop < 0) {
            error = errno;
            continue;
        }
        struct loop_config config;
        memset(&config, 0, sizeof config);
        config.fd = (unsigned)image;
        config.block_size = 4096;
        config.info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR | LO_FLAGS_DIRECT_IO;
        int configured = ioctl(loop, LOOP_CONFIGURE, &config);
        if (configured && errno == EINVAL) {
            config.info.lo_flags &= ~(unsigned)LO_FLAGS_DIRECT_IO;
            config.block_size = 0;
            configured = ioctl(loop, LOOP_CONFIGURE, &config);
        } else if (!configured) {
            direct = 1;
        }
        if (configured) {
            error = errno;
            close(loop);
            if (error == EBUSY)
                continue; /* another process took this device first */
            break;
        }
        /* AUTOCLEAR: the mount holds the device; it detaches when the mount goes away. */
        error = mount(device, MP_GLIBC_ROOT, "erofs", MS_RDONLY | MS_NODEV | MS_NOSUID, NULL) ? errno : 0;
        close(loop);
        break;
    }
    if (control >= 0)
        close(control);
    else
        error = errno;
    close(image);
    /* The image names its release: a registry that points at another release's image is refused. */
    snprintf(expected, sizeof expected, "%s\n", release);
    fd = error ? -1 : open(MP_GLIBC_ROOT "/release", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (!error && (fd < 0 || read(fd, found, sizeof found - 1) <= 0 || strcmp(found, expected) || !mp_glibc_ready())) {
        (void)umount2(MP_GLIBC_ROOT, MNT_DETACH);
        error = EBADF;
    }
    if (fd >= 0)
        close(fd);
    mp_glibc_record(error ? "failed" : "ok", release, number, direct, error, begin);
    return error;
}
#endif
