/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "cache-slot.h"
#include "storage-layout.h"
#include "crc32.h"
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

static char read_slot(const char *path)
{
    char value[4] = {0};
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return 0;
    if (read(fd, value, sizeof value - 1) < 0)
        value[0] = 0;
    close(fd);
    return value[0] == 'a' || value[0] == 'b' ? value[0] : 0;
}

char mp_cache_slot_active(void)
{
    return read_slot(MP_CACHE_SLOT_SELECTOR) == 'b' ? 'b' : 'a';
}

char mp_cache_slot_mounted(void)
{
    char state[48] = {0}, slot = 0, failed = 0;
    int fd = open(MP_CACHE_SLOT_STATE, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return 0;
    if (read(fd, state, sizeof state - 1) < 0)
        state[0] = 0;
    close(fd);
    if (sscanf(state, "ok %c", &slot) == 1 || sscanf(state, "fallback %c %c", &failed, &slot) == 2)
        return slot == 'a' || slot == 'b' ? slot : 0;
    return 0;
}

char mp_cache_slot_trial(void)
{
    return read_slot(MP_CACHE_SLOT_TRIAL);
}

int mp_cache_slot_device(char slot, char *device, unsigned length)
{
    const char *name = slot == 'b' ? "cache_b" : "cache_a";
    const struct mp_storage_part *expected = mp_storage_v3_find(name);
    return !expected || mp_storage_sd_partition(name, expected, device, length) ? ENOENT : 0;
}

static int mounted(void)
{
    struct statfs fs;
    return !statfs(MP_CACHE_SLOT_ROOT, &fs) && (unsigned long)fs.f_type == MP_CACHE_SLOT_EROFS_MAGIC;
}

static int valid_manifest(void)
{
    char text[256] = {0};
    int fd = open(MP_CACHE_SLOT_ROOT "/slot.json", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return 0;
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    const char *check = n > 0 ? strstr(text, "\"check_crc32\": ") : NULL;
    if (text[0] != '{' || !strstr(text, "\"format\": 1") || !strstr(text, "\"graphics\": \"") || !check)
        return 0;
    unsigned long want = strtoul(check + 15, NULL, 10);
    static unsigned char data[65536];
    fd = open(MP_CACHE_SLOT_ROOT "/check.bin", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return 0;
    ssize_t got = read(fd, data, sizeof data);
    close(fd);
    return got == (ssize_t)sizeof data && mp_crc32_ieee(data, sizeof data) == (uint32_t)want;
}

static int mount_slot(char slot)
{
    char device[80];
    if (mp_cache_slot_device(slot, device, sizeof device))
        return ENOENT;
    if (mkdir(MP_CACHE_SLOT_ROOT, 0755) && errno != EEXIST)
        return errno;
    /* A raw slot without an EROFS image (never written, or a bad update) fails with EINVAL. */
    if (mount(device, MP_CACHE_SLOT_ROOT, "erofs", MS_RDONLY | MS_NODEV | MS_NOSUID, NULL))
        return mounted() ? 0 : errno ? errno : EIO;
    /* Every slot carries /slot.json. Reading it (not just finding its name) decompresses slot data,
     * so an image whose header survived but whose contents are damaged is rejected here. */
    if (!valid_manifest()) {
        (void)umount2(MP_CACHE_SLOT_ROOT, MNT_DETACH);
        return EBADF;
    }
    return 0;
}

static void record(const char *line)
{
    int fd = open(MP_CACHE_SLOT_STATE ".new", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    dprintf(fd, "%s\n", line);
    close(fd);
    (void)rename(MP_CACHE_SLOT_STATE ".new", MP_CACHE_SLOT_STATE);
}

int mp_cache_slot_mount(void)
{
    if (mounted())
        return 0;
    char active = mp_cache_slot_active(), trial = mp_cache_slot_trial(), line[48];
    int error = mount_slot(active);
    if (!error) {
        snprintf(line, sizeof line, "ok %c", active);
        record(line);
        return 0;
    }
    if (error == ENOENT)
        return error;
    /* A slot on trial that does not mount: use the slot it replaced; appctl restores the selector. */
    if (trial && trial != active && !mount_slot(trial)) {
        snprintf(line, sizeof line, "fallback %c %c errno=%d", active, trial, error);
        record(line);
        return 0;
    }
    snprintf(line, sizeof line, "none %c errno=%d", active, error);
    record(line);
    return error;
}
