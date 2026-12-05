// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "launcher-supervisor.h"
#include "session/protocol.h"
#include "status.h"

#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <signal.h>
#include <stdbool.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <time.h>

#define STATUS MP_LAUNCHER_UPDATE "/status"
#define PENDING MP_LAUNCHER_UPDATE "/pending"
#define TRIAL MP_LAUNCHER_UPDATE "/trial"
#define ACTIVE MP_LAUNCHER_UPDATE "/active"

static volatile sig_atomic_t reload;

static void receive_signal(int signal_number)
{
    if (signal_number == SIGHUP)
        reload = 1;
}

static long long now_ms(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (long long)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

/* The system services (native/services.c) start once per boot, after the first launcher reports ready (its two
 * protected refreshes are done). They live outside the launcher's process group, so a launcher restart keeps them. */
static void start_services(void)
{
    pid_t child = fork();
    if (child == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        sigprocmask(SIG_SETMASK, &empty, NULL);
        execl(MP_SERVICES, "minpocket-services", (char *)NULL);
        _exit(127);
    }
}

static long long boot_ms(void)
{
    struct timespec boot;
    clock_gettime(CLOCK_BOOTTIME, &boot);
    return (long long)boot.tv_sec * 1000 + boot.tv_nsec / 1000000;
}

/* One line per launcher exit, so an unexpected restart is visible after the fact. */
static void record_exit(pid_t child, int status, long long ran_ms, bool ready)
{
    int fd = open(MP_LAUNCHER_EXITS, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0)
        return;
    dprintf(fd, "boot_ms=%lld pid=%ld ran_ms=%lld ready=%d %s=%d\n", boot_ms(),
            (long)child, ran_ms, ready, WIFSIGNALED(status) ? "signal" : "exit",
            WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
    close(fd);
}

/* Storage, Data, Wi-Fi, SSH and adb must never depend on the launcher alone: without a ready report by then, start
 * the services anyway and record it (T095). */
#define SERVICES_FALLBACK_MS 20000
static void start_services_late(void)
{
    int fd = open(MP_LAUNCHER_EXITS, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd >= 0) {
        dprintf(fd, "boot_ms=%lld services started without a launcher ready report\n", boot_ms());
        close(fd);
    }
    start_services();
}

static pid_t start_launcher(const char *path, bool restart, int *reader)
{
    int channel[2];
    if (pipe2(channel, O_CLOEXEC | O_NONBLOCK))
        return -1;
    pid_t child = fork();
    if (!child) {
        sigset_t empty;
        sigemptyset(&empty);
        if (setpgid(0, 0) || sigprocmask(SIG_SETMASK, &empty, NULL) ||
            fcntl(channel[1], F_SETFD, 0))
            _exit(126);
        char fd[16];
        snprintf(fd, sizeof fd, "%d", channel[1]);
        execl(path, MP_LAUNCHER, restart ? "--restart" : "--boot", fd, (char *)NULL);
        _exit(127);
    }
    close(channel[1]);
    if (child < 0) {
        close(channel[0]);
        return -1;
    }
    *reader = channel[0];
    return child;
}

static void stop_orphaned_session(pid_t launcher)
{
    // The SSH runtime starts in its own session. App runners use cgroups.
    kill(-launcher, SIGKILL);
    for (unsigned slot = 1; slot < MP_SESSION_MAX; ++slot) {
        char path[96];
        snprintf(path, sizeof path, "/sys/fs/cgroup/minpocket/app%u/cgroup.kill", slot);
        int fd = open(path, O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            ssize_t ignored = write(fd, "1", 1);
            (void)ignored;
            close(fd);
        }
    }
}

enum launch_source { BUILTIN, TEST_UPDATE, LIVE_UPDATE };

int main(void)
{
    sigset_t events, waiting_mask;
    sigemptyset(&events);
    sigaddset(&events, SIGCHLD);
    sigaddset(&events, SIGHUP);
    // Linux only delivers externally sent signals to PID 1 with a handler.
    struct sigaction handler = {.sa_handler = receive_signal, .sa_flags = SA_NOCLDSTOP};
    if (sigaction(SIGHUP, &handler, NULL) || sigaction(SIGCHLD, &handler, NULL) ||
        sigprocmask(SIG_BLOCK, &events, &waiting_mask))
        return 1;
    sigdelset(&waiting_mask, SIGHUP);
    sigdelset(&waiting_mask, SIGCHLD);

    enum launch_source source = BUILTIN;
    bool booted = false, recovering = false, services = false;
    unsigned failures = 0;
    long long services_after = now_ms() + SERVICES_FALLBACK_MS;
    for (;;) {
        const char *path = source == TEST_UPDATE ? TRIAL : source == LIVE_UPDATE ? ACTIVE : MP_LAUNCHER;
        int channel;
        pid_t child = start_launcher(path, booted, &channel);
        long long started_ms = now_ms();
        if (child < 0) {
            sleep(1);
            continue;
        }
        bool ready = false, switching = false, exited = false;
        int status = 0;
        long long deadline = 0;
        while (!exited) {
            if (!ready && !deadline)
                deadline = now_ms() + (booted ? 5000 : 15000);
            long long wake = deadline;
            if (!services && (!wake || services_after < wake))
                wake = services_after;
            long long remaining = wake ? wake - now_ms() : 0;
            if (remaining < 0)
                remaining = 0;
            struct timespec timeout = {remaining / 1000, (remaining % 1000) * 1000000};
            struct pollfd fd = {channel, POLLIN, 0};
            int result = ppoll(&fd, 1, wake ? &timeout : NULL, &waiting_mask);
            if (!services && now_ms() >= services_after) {
                services = true;
                start_services_late();
            }
            if ((result == 0 && deadline && now_ms() >= deadline) || (result < 0 && errno != EINTR)) {
                if (switching && ready) {
                    unlink(TRIAL);
                    switching = false;
                    deadline = 0;
                    mp1_write_status(STATUS, "restart timed out");
                } else {
                    kill(child, SIGKILL);
                    deadline = 0;
                }
            }

            char reply;
            while (channel >= 0 && read(channel, &reply, 1) == 1) {
                if (reply == MP_LAUNCHER_READY && !ready) {
                    ready = booted = true;
                    deadline = 0;
                    if (!services) {
                        services = true;
                        start_services();
                    }
                    if (source == TEST_UPDATE) {
                        if (rename(TRIAL, ACTIVE)) {
                            kill(child, SIGKILL);
                        } else {
                            source = LIVE_UPDATE;
                            char message[48];
                            snprintf(message, sizeof message, "updated %ld", (long)child);
                            mp1_write_status(STATUS, message);
                        }
                    } else if (recovering) {
                        mp1_write_status(STATUS, "restored previous launcher");
                        recovering = false;
                    }
                } else if (reply == MP_LAUNCHER_BUSY && switching) {
                    unlink(TRIAL);
                    switching = false;
                    deadline = 0;
                    mp1_write_status(STATUS, "launcher busy");
                }
            }
            if (fd.revents & (POLLHUP | POLLERR)) {
                close(channel);
                channel = -1;
            }

            if (reload) {
                reload = 0;
                if (ready && !switching && !rename(PENDING, TRIAL)) {
                    switching = true;
                    deadline = now_ms() + 2000;
                    kill(child, SIGUSR1);
                }
            }
            pid_t reaped;
            int child_status;
            while ((reaped = waitpid(-1, &child_status, WNOHANG)) > 0)
                if (reaped == child) {
                    exited = true;
                    status = child_status;
                }
        }
        if (channel >= 0)
            close(channel);
        record_exit(child, status, now_ms() - started_ms, ready);
        stop_orphaned_session(child);
        if (switching && WIFEXITED(status) && WEXITSTATUS(status) == MP_LAUNCHER_RESTART) {
            source = TEST_UPDATE;
            continue;
        }
        if (switching || source == TEST_UPDATE) {
            unlink(TRIAL);
            source = access(ACTIVE, X_OK) ? BUILTIN : LIVE_UPDATE;
            recovering = true;
            continue;
        }
        if (source == LIVE_UPDATE) {
            unlink(ACTIVE);
            source = BUILTIN;
            recovering = true;
            continue;
        }
        /* Count consecutive crash loops only: a launcher that became ready and
         * then ran for at least a minute starts a new count. */
        if (ready && now_ms() - started_ms >= 60000)
            failures = 0;
        if (++failures >= 3) {
            sync();
            reboot(RB_AUTOBOOT);
        }
        sleep(1);
    }
}
