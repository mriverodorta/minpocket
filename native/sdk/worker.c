/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "include/minpocket-worker.h"
#include "../session/protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static int channel(void)
{
    int type = 0; socklen_t size = sizeof type;
    return fcntl(MP_WORKER_JOB_FD, F_GETFD) >= 0 &&
           !getsockopt(MP_WORKER_JOB_FD, SOL_SOCKET, SO_TYPE, &type, &size) && type == SOCK_SEQPACKET
               ? MP_WORKER_JOB_FD : -1;
}
static int job(int active, const char *label, int percent, int icon)
{
    int fd = channel();
    if (fd < 0) return -1;
    struct mp_packet p = {.magic = MP_SESSION_MAGIC, .version = MP_SESSION_VERSION, .type = MP_WORKER_JOB,
                          .a = percent == MP_WORKER_JOB_BUSY ? MP_TRAY_INDETERMINATE : percent < 0 ? 0 : percent > 100 ? 100 : percent,
                          .b = icon >= MP_WORKER_JOB_TASK && icon <= MP_WORKER_JOB_WARNING ? icon : MP_WORKER_JOB_TASK, .c = active};
    snprintf(p.text, sizeof p.text, "%s", label ? label : "");
    return send(fd, &p, MP_PACKET_HEADER, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)MP_PACKET_HEADER ? 0 : -1;
}
int mp_worker_job_begin(const char *label, int percent, int icon) { return job(1, label, percent, icon); }
int mp_worker_job_progress(const char *label, int percent, int icon) { return job(1, label, percent, icon); }
int mp_worker_job_end(void) { return job(0, NULL, 0, 0); }
int mp_worker_job_fd(void) { return channel(); }
int mp_worker_job_poll(void)
{
    int fd = channel(), stop = 0;
    if (fd < 0) return -1;
    for (unsigned i = 0; i < 16; ++i) {
        struct mp_packet p;
        ssize_t n = recv(fd, &p, MP_PACKET_HEADER, MSG_DONTWAIT | MSG_TRUNC);
        if (n <= 0) break;
        if (n == (ssize_t)MP_PACKET_HEADER && p.magic == MP_SESSION_MAGIC && p.type == MP_WORKER_STOP) stop = 1;
    }
    return stop;
}
