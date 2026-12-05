// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "status.h"
#include "storage-layout.h"
#include <fcntl.h>
#include <glob.h>
#include <inttypes.h>
#include <libfdisk/libfdisk.h>
#include <linux/blkpg.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SECTOR 512
#define DATA_TYPE "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7"

static void status(const char *value)
{
    mp1_write_status("/run/minpocket-data.status", value);
}

static int open_sd(char *disk, size_t length)
{
    const char *pattern = "/sys/bus/platform/devices/fe2b0000.mmc/mmc_host/"
                          "mmc*/mmc*:*/block/mmcblk*/mmcblk*p2";
    for (unsigned i = 0; i < 50; ++i) {
        glob_t paths = {0};
        int fd = -1;
        if (!glob(pattern, 0, NULL, &paths) && paths.gl_pathc == 1) {
            const char *name = strrchr(paths.gl_pathv[0], '/') + 1;
            int written = snprintf(disk, length, "/dev/%.*s", (int)strlen(name) - 2, name);
            if (written > 0 && (size_t)written < length)
                fd = open(disk, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
        }
        globfree(&paths);
        if (fd >= 0)
            return fd;
        usleep(100000);
    }
    return -1;
}

static int partition_matches(struct fdisk_context *context, size_t index,
                             const char *name, const char *type, uint64_t start,
                             uint64_t size)
{
    struct fdisk_partition *part = NULL;
    if (fdisk_get_partition(context, index, &part) || !part)
        return 0;
    const char *label = fdisk_partition_get_name(part);
    struct fdisk_parttype *kind = fdisk_partition_get_type(part);
    const char *guid = kind ? fdisk_parttype_get_string(kind) : NULL;
    int matches = label && !strcmp(label, name) && guid && !strcasecmp(guid, type) &&
                  fdisk_partition_get_start(part) == start &&
                  (!size || fdisk_partition_get_size(part) == size);
    fdisk_unref_partition(part);
    return matches;
}

static int add_entry(struct fdisk_context *context, size_t index, uint64_t start,
                     uint64_t sectors, const char *name)
{
    struct fdisk_partition *part = fdisk_new_partition();
    if (!part)
        return -1;
    struct fdisk_parttype *type = fdisk_label_get_parttype_from_string(
        fdisk_get_label(context, "gpt"), DATA_TYPE);
    int ret = -1;
    if (type && !fdisk_partition_set_partno(part, index) &&
        !fdisk_partition_set_start(part, start) &&
        !fdisk_partition_set_size(part, sectors) &&
        !fdisk_partition_size_explicit(part, 1) &&
        !fdisk_partition_set_name(part, name) &&
        !fdisk_partition_set_type(part, type)) {
        size_t actual;
        if (!fdisk_add_partition(context, part, &actual) && actual == index &&
            partition_matches(context, index, name, DATA_TYPE, start, sectors))
            ret = 0;
    }
    fdisk_unref_partition(part);
    return ret;
}

static int format_data(int whole, const char *disk, int number, uint64_t bytes, const char *label)
{
    char partition[72];
    int written = snprintf(partition, sizeof partition, "%sp%d", disk, number);
    if (written < 0 || (size_t)written >= sizeof partition)
        return -1;

    int fd = -1;
    for (unsigned i = 0; i < 50 && fd < 0; ++i) {
        fd = open(partition, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            usleep(20000);
    }
    if (fd < 0)
        return -1;
    struct stat st;
    uint64_t actual, disk_seq, part_seq;
    int valid = !fstat(fd, &st) && S_ISBLK(st.st_mode) &&
                !ioctl(fd, BLKGETSIZE64, &actual) && actual == bytes &&
                !ioctl(whole, BLKGETDISKSEQ, &disk_seq) &&
                !ioctl(fd, BLKGETDISKSEQ, &part_seq) && part_seq == disk_seq;
    if (!valid) {
        close(fd);
        return -1;
    }

    pid_t child = fork();
    if (!child) {
        if (fcntl(fd, F_SETFD, 0) == -1)
            _exit(127);
        char pinned[32];
        snprintf(pinned, sizeof pinned, "/proc/self/fd/%d", fd);
        execl("/sbin/mkfs.exfat", "mkfs.exfat", "-L", label, pinned, (char *)NULL);
        _exit(127);
    }
    close(fd);
    if (child < 0)
        return -1;
    int result;
    return waitpid(child, &result, 0) == child && WIFEXITED(result) && !WEXITSTATUS(result) ? 0 : -1;
}

/* Layout v2: read the GPT into the shared table form. */
static int v2_layout(struct fdisk_context *context, int *games)
{
    struct fdisk_table *table = NULL;
    if (fdisk_get_partitions(context, &table) || !table)
        return 0;
    size_t count = fdisk_table_get_nents(table);
    fdisk_unref_table(table);
    if (count != MP_STORAGE_V3_FIXED && count != MP_STORAGE_V3_FIXED + 1)
        return 0;
    struct mp_storage_part parts[MP_STORAGE_V3_FIXED + 1];
    struct fdisk_partition *held[MP_STORAGE_V3_FIXED + 1] = {0};
    int ok = 1;
    for (size_t i = 0; i < count && ok; ++i) {
        if (fdisk_get_partition(context, i, &held[i]) || !held[i]) { ok = 0; break; }
        struct fdisk_parttype *kind = fdisk_partition_get_type(held[i]);
        parts[i] = (struct mp_storage_part){fdisk_partition_get_name(held[i]),
                                            kind ? fdisk_parttype_get_string(kind) : "",
                                            fdisk_partition_get_start(held[i]),
                                            fdisk_partition_get_size(held[i])};
    }
    ok = ok && mp_storage_v3_match(parts, count, games);
    for (size_t i = 0; i < count; ++i)
        if (held[i]) fdisk_unref_partition(held[i]);
    return ok;
}

/* Todo 2.3: the games partition is read-only from boot, so it is dirty only after a power loss while
 * File Manager had it writable, or when another system left it so. The kernel never clears a dirty
 * flag it found at mount; only fsck does. Check the boot sector's VolumeDirty bit (one 512-byte
 * read) and repair before anything mounts the partition. A clean card costs nothing more. */
static void repair_games(const char *disk)
{
    char device[64];
    if (snprintf(device, sizeof device, "%sp%u", disk, (unsigned)MP_STORAGE_V3_FIXED + 1) >= (int)sizeof device)
        return;
    unsigned char sector[512];
    int fd = open(device, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return;
    ssize_t got = pread(fd, sector, sizeof sector, 0);
    close(fd);
    if (got != (ssize_t)sizeof sector || memcmp(sector + 3, "EXFAT   ", 8) || !((sector[106] | sector[107] << 8) & 2))
        return;
    struct timespec begin, end;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    pid_t child = fork();
    if (!child) {
        execl("/sbin/fsck.exfat", "fsck.exfat", "-p", device, (char *)NULL);
        _exit(127);
    }
    int result = -1;
    if (child > 0)
        (void)waitpid(child, &result, 0);
    clock_gettime(CLOCK_MONOTONIC, &end);
    long ms = (end.tv_sec - begin.tv_sec) * 1000 + (end.tv_nsec - begin.tv_nsec) / 1000000;
    int log = open("/run/minpocket-games-repair", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (log >= 0) {
        dprintf(log, "dirty=1 fsck_exit=%d ms=%ld\n", child > 0 && WIFEXITED(result) ? WEXITSTATUS(result) : -1, ms);
        close(log);
    }
}

/* v2 never formats apps/data (the image builder creates them). On an SD card with room
 * after `data`, add the exFAT `games` partition: format it before publishing its GPT entry. */
static int provision_v2(struct fdisk_context *context, int fd, const char *disk, int games)
{
    int marker = open(MP_STORAGE_V3_MARKER, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (marker < 0 || close(marker))
        return -1;
    uint64_t last = fdisk_get_last_lba(context);
    uint64_t capacity = fdisk_get_nsectors(context);
    if (games || capacity < 34 || last + 1 < MP_STORAGE_V3_GAMES_START + MP_STORAGE_V3_GAMES_MIN ||
        last != capacity - 34) {
        if (games)
            repair_games(disk);
        status("existing");
        return 0;
    }
    uint64_t sectors = last - MP_STORAGE_V3_GAMES_START + 1;
    status("initializing");
    if (fdisk_write_disklabel(context) || fsync(fd) ||
        add_entry(context, MP_STORAGE_V3_FIXED, MP_STORAGE_V3_GAMES_START, sectors, "games"))
        return -1;
    struct blkpg_partition part = {
        .start = (int64_t)MP_STORAGE_V3_GAMES_START * SECTOR,
        .length = (int64_t)sectors * SECTOR,
        .pno = (int)MP_STORAGE_V3_FIXED + 1,
    };
    struct blkpg_ioctl_arg command = {
        .op = BLKPG_ADD_PARTITION, .datalen = sizeof part, .data = &part,
    };
    if (ioctl(fd, BLKPG, &command))
        return -1;
    if (format_data(fd, disk, part.pno, sectors * SECTOR, "Games")) {
        command.op = BLKPG_DEL_PARTITION;
        ioctl(fd, BLKPG, &command);
        return -1;
    }
    if (fdisk_write_disklabel(context) || fsync(fd))
        return -1;
    status("initialized");
    return 0;
}

/* Layout v2 only (layout v1 retired 2026-12-01). */
static int provision(struct fdisk_context *context, int fd, const char *disk)
{
    int games;
    if (fdisk_is_label(context, GPT) && fdisk_get_sector_size(context) == SECTOR &&
        v2_layout(context, &games))
        return provision_v2(context, fd, disk, games);
    return -1;
}

int main(void)
{
    char disk[64];
    int fd = open_sd(disk, sizeof disk);
    /* Keep the lock across GPT inspection, formatting, and the final GPT write.
     * A second invocation must not overwrite the active worker's status. */
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB)) {
        int error = errno;
        close(fd);
        if (error == EWOULDBLOCK) {
            fprintf(stderr, "Data setup already running\n");
            return 0;
        }
        status("failed");
        return 1;
    }
    struct fdisk_context *context = fdisk_new_context();
    struct stat st;
    int ret = -1;
    if (context && fd >= 0 && !fstat(fd, &st) && S_ISBLK(st.st_mode)) {
        fdisk_disable_dialogs(context, 1);
        if (!fdisk_assign_device_by_fd(context, fd, disk, 0))
            ret = provision(context, fd, disk);
    }
    if (context)
        fdisk_unref_context(context);
    if (fd >= 0)
        close(fd);
    if (ret)
        status("failed");
    return ret != 0;
}
