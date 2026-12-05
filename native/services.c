// SPDX-License-Identifier: GPL-2.0-only
/* minpocket-services: the system services that start after Home's second confirmed refresh.
 *
 * PID 1 (launcher-supervisor.c) starts this once per boot, when the launcher first reports ready. It is not part
 * of the launcher, so a launcher restart never skips the SD card, `apps`, Data, Wi-Fi, SSH or USB access
 * (T095, 2026-12-02: a restarted launcher left the device without storage or remote access).
 *
 * Every program comes from the boot archive or the /usr system image. There is one build for development and release:
 * no build carries a credential. Developer access (SSH, adb, the remote test hooks of native/developer.h) is enabled
 * only by root-owned keys the developer copies to /media/Data/.ssh (production/dev/install-keys.sh):
 *   authorized_keys  SSH public keys for root          adb_keys      adb public keys
 *   ssh-host-key     dropbear host key (created on first use when authorized_keys is valid)
 * Data belongs to the app account (uid 2000), so an app could create that folder. Every file is therefore opened
 * without following links, through a folder descriptor, and used only if the folder is a real directory owned by
 * root with no group/other access and each file is a regular, single-link, root-owned file with no group/other
 * access. Anything else leaves SSH and adb off. Release images ship without the folder (boot/compose-v3.py). */
#define _GNU_SOURCE
#include "status.h"
#include "boot-profile.h"
#include "storage-layout.h"
#include "developer.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define RUN MP_SYSTEM_RUN
#define APP_STORE "/var/lib/minpocket/applications"
#ifndef DATA
#define DATA "/media/Data"
#endif
#define KEYS DATA "/.ssh"
#define KEY_LIMIT 65536
#define NETWORK "/usr/libexec/minpocket-network/network-control"
#define USB "/usr/libexec/minpocket-usb/usb-debug"

static void set_status(const char *stage)
{
    mp1_write_status(RUN "/status", stage);
}

static __attribute__((noreturn)) void fail_status(const char *stage)
{
    int error = errno;
    char status[64];
    snprintf(status, sizeof status, "%s ERROR %d", stage, error);
    set_status(status);
    fprintf(stderr, "%s\n", status);
    _exit(1);
}

static int write_setting(const char *path, const char *value)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    size_t size = strlen(value);
    ssize_t written = write(fd, value, size);
    int error = written < 0 ? errno : EIO;
    close(fd);
    if (written == (ssize_t)size)
        return 0;
    errno = error;
    return -1;
}

static uint64_t boot_us(void)
{
    struct timespec value;
    clock_gettime(CLOCK_BOOTTIME, &value);
    return (uint64_t)value.tv_sec * 1000000 + (uint64_t)value.tv_nsec / 1000;
}

static int bind_platform_driver(const char *driver, const char *device)
{
    char bind[256], value[128], actual[256], expected[256];
    int count = snprintf(value, sizeof value, "%s\n", device);
    if (count < 0 || count >= (int)sizeof value) {
        errno = ENAMETOOLONG;
        return -1;
    }
    snprintf(bind, sizeof bind, "/sys/bus/platform/drivers/%s/bind", driver);
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (!write_setting(bind, value))
            return 0;
        int error = errno;
        if (error == EBUSY) {
            struct stat bound, wanted;
            snprintf(actual, sizeof actual, "/sys/bus/platform/devices/%s/driver", device);
            snprintf(expected, sizeof expected, "/sys/bus/platform/drivers/%s", driver);
            /* bind_store holds the device lock. EBUSY can mean automatic probing won the race after readiness. */
            if (!stat(actual, &bound) && !stat(expected, &wanted) &&
                bound.st_dev == wanted.st_dev && bound.st_ino == wanted.st_ino)
                return 0;
        }
        /* The driver core maps a temporary supplier deferral to EAGAIN. */
        if (error == EAGAIN && attempt + 1 < 100) {
            usleep(50000);
            continue;
        }
        errno = error;
        return -1;
    }
    errno = EAGAIN;
    return -1;
}

static int sd_start(void)
{
    uint64_t start = boot_us();
    if (write_setting("/sys/module/dw_mmc_rockchip/parameters/minpocket_sd_ready", "1\n") ||
        bind_platform_driver("dwmmc_rockchip", "fe2b0000.mmc"))
        return -1;
    char report[160];
    snprintf(report, sizeof report, "Linux SD bind start us=%llu end us=%llu duration us=%llu",
             (unsigned long long)start, (unsigned long long)boot_us(), (unsigned long long)(boot_us() - start));
    mp1_write_status("/run/minpocket-sd-profile", report);
    return 0;
}

/* Mount `apps` read-only at its final path once the card's partitions exist (appctl later finds it mounted).
 * The kernel registers the card's partitions one at a time, so p2 can be visible while `apps` (p11) and `data`
 * (p12) are not yet: keep polling until the v3 partitions are all there instead of judging the card early. */
static int mount_apps(void)
{
    for (unsigned i = 0; i < 100; ++i) {
        char device[80];
        if (mp_storage_sd_is_v3() &&
            !mp_storage_sd_partition("apps", mp_storage_v3_find("apps"), device, sizeof device)) {
            const char *dirs[] = {"/var/lib", "/var/lib/minpocket", APP_STORE};
            /* Apps (uid 2000) must traverse these to reach the store. */
            for (unsigned d = 0; d < 3; ++d)
                if ((mkdir(dirs[d], 0755) && errno != EEXIST) || chmod(dirs[d], 0755))
                    return -1;
            if (mount(device, APP_STORE, "ext4", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOATIME, "errors=remount-ro") &&
                errno != EBUSY)
                return -1;
            return 0;
        }
        usleep(100000);
    }
    errno = ETIMEDOUT;
    return -1;
}

static void start_child(const char *log, const char *path, char *const argv[])
{
    if (fork() != 0)
        return;
    if (log) {
        int fd = open(log, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd >= 0) {
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
    }
    execv(path, argv);
    perror(path);
    _exit(127);
}

/* /usr is the EROFS system image; appctl mounts it (idempotent, locked against the session's own mount). */
static int mount_system(void)
{
    for (unsigned attempt = 0; access(NETWORK, X_OK); attempt++) {
        if (attempt >= 3)
            return -1;
        pid_t pid = fork();
        if (pid == 0) {
            execl("/sbin/minpocket-appctl", "minpocket-appctl", "--mount-system", (char *)NULL);
            _exit(127);
        }
        int status = 0;
        if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status))
            fprintf(stderr, "system image mount attempt %u: status %d\n", attempt + 1, status);
    }
    return 0;
}

static int write_private(const char *target, const char *data, size_t size)
{
    char temporary[128];
    snprintf(temporary, sizeof temporary, "%s.new", target);
    int out = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (out < 0)
        return -1;
    int rc = write(out, data, size) == (ssize_t)size ? 0 : -1;
    if (close(out) || rc || rename(temporary, target)) {
        unlink(temporary);
        return -1;
    }
    return 0;
}

/* The developer key folder, if it is a root-only directory owned by root; -1 otherwise. */
static int open_keys(void)
{
    int dir = open(KEYS, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0)
        return -1;
    struct stat st;
    if (fstat(dir, &st) || !S_ISDIR(st.st_mode) || st.st_uid != 0 || st.st_gid != 0 || (st.st_mode & 077)) {
        fprintf(stderr, "%s ignored: must be a root:root directory with mode 0700\n", KEYS);
        close(dir);
        return -1;
    }
    return dir;
}

/* Read one key file into buffer (NUL-terminated); its size, or -1 if missing or not trusted. */
static ssize_t read_key(int dir, const char *name, char *buffer, size_t capacity)
{
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != 0 || st.st_gid != 0 || (st.st_mode & 077) ||
        st.st_nlink != 1 || st.st_size <= 0 || (size_t)st.st_size >= capacity) {
        fprintf(stderr, "%s/%s ignored: must be a root:root regular file with mode 0600\n", KEYS, name);
        close(fd);
        return -1;
    }
    size_t used = 0;
    while (used < (size_t)st.st_size) {
        ssize_t n = read(fd, buffer + used, (size_t)st.st_size - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    close(fd);
    if (used != (size_t)st.st_size)
        return -1;
    buffer[used] = 0;
    return (ssize_t)used;
}

/* Public key lists: at least one line, printable ASCII only. */
static int key_list_valid(const char *text)
{
    int lines = 0;
    for (const char *p = text; *p; ++p) {
        if (*p == '\n')
            continue;
        if ((unsigned char)*p < 0x20 && *p != '\t')
            return 0;
        if ((unsigned char)*p > 0x7e)
            return 0;
        if (p == text || p[-1] == '\n')
            ++lines;
    }
    return lines > 0;
}

static int run(const char *path, char *const argv[])
{
    pid_t pid = fork();
    if (pid == 0) {
        execv(path, argv);
        _exit(127);
    }
    int status = 0;
    return pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status) ? 0 : -1;
}

/* minpocket-data mounts Data in the background; wait for it (first boot can format it). */
static int wait_for_data(void)
{
    for (unsigned i = 0; i < 600; ++i) {
        FILE *mounts = fopen("/proc/self/mounts", "re");
        char line[512];
        int found = 0;
        while (mounts && fgets(line, sizeof line, mounts))
            if (strstr(line, " " DATA " ")) {
                found = 1;
                break;
            }
        if (mounts)
            fclose(mounts);
        if (found)
            return 0;
        usleep(100000);
    }
    return -1;
}

/* SSH: authorized_keys to /root/.ssh, host key to RAM. Returns 1 when SSH may start. */
static int install_ssh(int dir)
{
    static char buffer[KEY_LIMIT];
    ssize_t size = read_key(dir, "authorized_keys", buffer, sizeof buffer);
    if (size <= 0 || (size_t)size != strlen(buffer) || !key_list_valid(buffer))
        return 0;
    if ((mkdir("/root/.ssh", 0700) && errno != EEXIST) ||
        write_private("/root/.ssh/authorized_keys", buffer, (size_t)size)) {
        perror("install SSH authorized keys");
        return 0;
    }
    if (faccessat(dir, "ssh-host-key", F_OK, AT_SYMLINK_NOFOLLOW) && errno == ENOENT) {
        /* First use: a persistent host key, so the developer's known_hosts entry stays valid. umask 077. */
        char *generate[] = {"dropbearkey", "-t", "ed25519", "-f", KEYS "/ssh-host-key", NULL};
        if (run("/usr/bin/dropbearkey", generate))
            fprintf(stderr, "could not create %s/ssh-host-key\n", KEYS);
    }
    size = read_key(dir, "ssh-host-key", buffer, sizeof buffer);
    if (size <= 0 || write_private(RUN "/ssh-host-key", buffer, (size_t)size)) {
        fprintf(stderr, "SSH stays off: no usable %s/ssh-host-key\n", KEYS);
        return 0;
    }
    return 1;
}

/* adb: adb_keys to /etc/adb_keys (the daemon's path). Returns 1 when USB debugging may start. */
static int install_adb(int dir)
{
    static char buffer[KEY_LIMIT];
    ssize_t size = read_key(dir, "adb_keys", buffer, sizeof buffer);
    if (size <= 0 || (size_t)size != strlen(buffer) || !key_list_valid(buffer))
        return 0;
    if (write_private("/etc/adb_keys", buffer, (size_t)size)) {
        perror("install adb keys");
        return 0;
    }
    return 1;
}
int main(void)
{
    if (setsid() < 0)
        return 1;
    umask(077);
    if (mkdir(RUN, 0700) && errno != EEXIST)
        return 1;
    int log = open(RUN "/services.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (log >= 0) {
        dup2(log, STDOUT_FILENO);
        dup2(log, STDERR_FILENO);
        close(log);
    }
    int devnull = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        close(devnull);
    }
    if (write_setting("/proc/minpocket_second_refresh", "2"))
        perror("start deferred MP1 drivers");
    set_status("STARTING SD HOST");
    if (sd_start())
        fail_status("SD HOST");
    set_status("MOUNTING APPS");
    if (mount_apps())
        fail_status("APPS MOUNT");
    char *data[] = {"minpocket-data", NULL};
    start_child(NULL, "/sbin/minpocket-data", data);

    set_status("MOUNTING SYSTEM IMAGE");
    if (mount_system())
        fail_status("SYSTEM IMAGE");
    if ((mkdir("/dev/pts", 0755) && errno != EEXIST) ||
        (mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "mode=0620") && errno != EBUSY))
        perror("mount /dev/pts");

    set_status("STARTING WIFI HARDWARE");
    if (write_setting("/sys/module/firmware_class/parameters/path", "/usr/lib/firmware"))
        fail_status("WIFI FIRMWARE PATH");
    if (write_setting("/sys/module/pwrseq_simple/parameters/minpocket_wifi_ready", "1\n") ||
        bind_platform_driver("pwrseq_simple", "wifi-pwrseq"))
        fail_status("WIFI POWER SEQUENCE");
    if (write_setting("/sys/module/dw_mmc_rockchip/parameters/minpocket_wifi_ready", "1\n") ||
        bind_platform_driver("dwmmc_rockchip", "fe2c0000.mmc"))
        fail_status("WIFI SDIO HOST");

    /* Developer access: only root-owned keys in /media/Data/.ssh (see the top of this file). */
    set_status("WAITING FOR DATA");
    int ssh = 0, adb = 0;
    if (wait_for_data())
        fprintf(stderr, "Data is not mounted: developer access stays off\n");
    else {
        int keys = open_keys();
        if (keys >= 0) {
            ssh = install_ssh(keys);
            adb = install_adb(keys) && !access(USB, R_OK);
            close(keys);
        }
    }
    if (ssh || adb) {
        if (write_private(MP_DEVELOPER_FLAG, "1\n", 2))
            perror("developer flag");
        /* With pstore (production/recovery): a stalled development boot reboots itself with its log kept. */
        if (!access("/proc/sys/kernel/hung_task_panic", W_OK) &&
            (write_setting("/proc/sys/kernel/panic", "10") || write_setting("/proc/sys/kernel/hung_task_panic", "1")))
            perror("enable developer panic reboot");
    }
    fprintf(stderr, "developer access: ssh=%d adb=%d\n", ssh, adb);
    if (adb) {
        char *usb[] = {"sh", USB, NULL};
        start_child(RUN "/usb.log", "/usr/bin/busybox", usb);
    }

    set_status("STARTING NETWORK");
    if (ssh)
        setenv("MP_SSH_HOST_KEY", RUN "/ssh-host-key", 1);
    setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
    set_status("WAITING FOR WIFI ADDRESS");
    execl("/usr/bin/busybox", "sh", NETWORK, (char *)NULL);
    fail_status("NETWORK EXEC");
}
