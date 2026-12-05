/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "system-image.h"
#include "startup-trace.h"
#include "home-cache-format.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/dm-ioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define PARTITION "/sys/bus/platform/devices/fe2b0000.mmc/mmc_host/mmc*/mmc*:*/block/mmcblk*/mmcblk*p6"
#define DM_NAME "minpocket-usr"
#define DM_NODE "/dev/minpocket-usr"
#define EROFS_MAGIC 0xE0F5E1E2u

static unsigned long long sysfs_number(const char *directory, const char *name)
{
    char path[512];
    unsigned long long value = 0;
    snprintf(path, sizeof path, "%s/%s", directory, name);
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%llu", &value) != 1)
            value = 0;
        fclose(f);
    }
    return value;
}

/* Layout v3 stage 1: `system_a` (p6) holds the /usr EROFS image at offset 0. Slot B and dm-verity come later (T082/T083). */
static int find_window(dev_t *device, uint64_t *start)
{
    glob_t paths = {0};
    if (glob(PARTITION, 0, NULL, &paths) || paths.gl_pathc != 1) {
        globfree(&paths);
        errno = ENODEV;
        return -1;
    }
    const char *sys = paths.gl_pathv[0];
    unsigned long long sectors = sysfs_number(sys, "size"), first = sysfs_number(sys, "start");
    char path[512], line[128];
    int named = 0;
    snprintf(path, sizeof path, "%s/uevent", sys);
    FILE *f = fopen(path, "r");
    if (f) {
        while (fgets(line, sizeof line, f))
            named |= !strcmp(line, "PARTNAME=system_a\n");
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/dev", sys);
    unsigned major_number = 0, minor_number = 0;
    f = fopen(path, "r");
    int numbered = f && fscanf(f, "%u:%u", &major_number, &minor_number) == 2;
    if (f)
        fclose(f);
    globfree(&paths);
    if (!named || !numbered || first != 319488 || sectors != MP_SYSTEM_WINDOW_BYTES / 512) {
        errno = ENODEV;
        return -1;
    }
    *device = makedev(major_number, minor_number);
    *start = 0;
    return 0;
}

static struct dm_ioctl *request(unsigned char *buffer, size_t size)
{
    memset(buffer, 0, size);
    struct dm_ioctl *io = (void *)buffer;
    io->version[0] = DM_VERSION_MAJOR;
    io->version[1] = DM_VERSION_MINOR;
    io->version[2] = DM_VERSION_PATCHLEVEL;
    io->data_size = (uint32_t)size;
    io->data_start = (sizeof *io + 7u) & ~7u;
    snprintf(io->name, sizeof io->name, "%s", DM_NAME);
    io->flags = DM_READONLY_FLAG;
    return io;
}

/* Read-only dm-linear device over the window. Reuses the device from an earlier attempt this boot. */
static int map_window(dev_t partition, uint64_t start, dev_t *mapped)
{
    int control = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
    if (control < 0) {
        (void)mkdir("/dev/mapper", 0755);
        if (mknod("/dev/mapper/control", S_IFCHR | 0600, makedev(10, 236)) && errno != EEXIST)
            return -1;
        control = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
        if (control < 0)
            return -1;
    }
    unsigned char buffer[4096] __attribute__((aligned(8)));
    struct dm_ioctl *io = request(buffer, sizeof buffer);
    int rc = -1;
    if (!ioctl(control, DM_DEV_STATUS, io) && io->target_count == 1) {
        *mapped = (dev_t)io->dev;
        rc = 0;
        goto out;
    }
    io = request(buffer, sizeof buffer);
    if (ioctl(control, DM_DEV_CREATE, io) && errno != EBUSY)
        goto out;
    io = request(buffer, sizeof buffer);
    io->target_count = 1;
    struct dm_target_spec *target = (void *)(buffer + io->data_start);
    target->sector_start = 0;
    target->length = MP_SYSTEM_WINDOW_BYTES / 512;
    snprintf(target->target_type, sizeof target->target_type, "linear");
    char *params = (char *)(target + 1);
    int n = snprintf(params, sizeof buffer - (size_t)(params - (char *)buffer), "%u:%u %llu",
                     major(partition), minor(partition), (unsigned long long)start);
    if (n < 0) {
        errno = EINVAL;
        goto out;
    }
    target->next = (uint32_t)((sizeof *target + (size_t)n + 1 + 7) & ~(size_t)7);
    if (ioctl(control, DM_TABLE_LOAD, io))
        goto out;
    io = request(buffer, sizeof buffer);
    if (ioctl(control, DM_DEV_SUSPEND, io)) /* without DM_SUSPEND_FLAG: resume, activating the table */
        goto out;
    io = request(buffer, sizeof buffer);
    if (ioctl(control, DM_DEV_STATUS, io) || !(io->flags & DM_READONLY_FLAG)) {
        errno = errno ? errno : EPERM;
        goto out;
    }
    *mapped = (dev_t)io->dev;
    rc = 0;
out:;
    int error = errno;
    close(control);
    errno = error;
    return rc;
}

int mp_system_image_mount(void)
{
    if (!access(MP_SYSTEM_APPCTL, X_OK))
        return 0;
    mp_startup_trace("system_image_begin");
    /* The session mounts /usr right after the second refresh; a platform job may ask at the same time. */
    int lock = open("/run/minpocket-system-image.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX)) {
        if (lock >= 0)
            close(lock);
        return -1;
    }
    int rc = -1;
    if (!access(MP_SYSTEM_APPCTL, X_OK)) {
        rc = 0;
        goto out;
    }
    dev_t partition, mapped;
    uint64_t start;
    if (find_window(&partition, &start) || map_window(partition, start, &mapped))
        goto out;
    struct stat st;
    if (!stat(DM_NODE, &st) && (!S_ISBLK(st.st_mode) || st.st_rdev != mapped))
        unlink(DM_NODE);
    if (mknod(DM_NODE, S_IFBLK | 0400, mapped) && errno != EEXIST)
        goto out;
    int fd = open(DM_NODE, O_RDONLY | O_CLOEXEC);
    uint32_t magic = 0;
    int valid = fd >= 0 && pread(fd, &magic, sizeof magic, 1024) == (ssize_t)sizeof magic && magic == EROFS_MAGIC;
    if (fd >= 0)
        close(fd);
    if (!valid) {
        errno = ENOEXEC;
        goto out;
    }
    if (mount(DM_NODE, MP_SYSTEM_ROOT, "erofs", MS_RDONLY | MS_NODEV | MS_NOSUID, NULL) && errno != EBUSY)
        goto out;
    mp_startup_trace("system_image_mounted");
    rc = access(MP_SYSTEM_APPCTL, X_OK);
out:;
    int error = errno;
    close(lock);
    errno = error;
    return rc;
}
