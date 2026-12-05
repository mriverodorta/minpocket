/* SPDX-License-Identifier: GPL-2.0-only */
/* Worker job channel (SDK 1.10): packets on fd MP_WORKER_JOB_FD and stop requests, with a synthetic session end. */
#include "minpocket-worker.h"
#include "session/protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static struct mp_packet next(int session)
{
    struct mp_packet p;
    memset(&p, 0, sizeof p);
    assert(recv(session, &p, sizeof p, MSG_DONTWAIT) == (ssize_t)MP_PACKET_HEADER);
    assert(p.magic == MP_SESSION_MAGIC && p.version == MP_SESSION_VERSION && p.type == MP_WORKER_JOB);
    return p;
}

int main(void)
{
    close(MP_WORKER_JOB_FD);
    assert(mp_worker_job_fd() < 0 && mp_worker_job_begin("x", 1, 0) < 0 && mp_worker_job_poll() < 0);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, pair));
    if (pair[1] != MP_WORKER_JOB_FD) { assert(dup2(pair[1], MP_WORKER_JOB_FD) == MP_WORKER_JOB_FD); close(pair[1]); }
    int session = pair[0];
    assert(mp_worker_job_fd() == MP_WORKER_JOB_FD);
    assert(!mp_worker_job_begin("Scraping a very long label that the protocol must cut at sixty-three bytes!!", 150,
                                MP_WORKER_JOB_DOWNLOAD));
    struct mp_packet p = next(session);
    assert(p.c == 1 && p.a == 100 && p.b == MP_WORKER_JOB_DOWNLOAD && strlen(p.text) == 63);
    assert(!mp_worker_job_progress("Busy", MP_WORKER_JOB_BUSY, 9));
    p = next(session);
    assert(p.c == 1 && p.a == MP_TRAY_INDETERMINATE && p.b == MP_WORKER_JOB_TASK && !strcmp(p.text, "Busy"));
    assert(mp_worker_job_poll() == 0);
    struct mp_packet other = {.magic = MP_SESSION_MAGIC, .version = MP_SESSION_VERSION, .type = MP_APP_FOCUS};
    assert(send(session, &other, MP_PACKET_HEADER, 0) == (ssize_t)MP_PACKET_HEADER);
    assert(mp_worker_job_poll() == 0);
    struct mp_packet stop = {.magic = MP_SESSION_MAGIC, .version = MP_SESSION_VERSION, .type = MP_WORKER_STOP};
    assert(send(session, &stop, MP_PACKET_HEADER, 0) == (ssize_t)MP_PACKET_HEADER);
    assert(mp_worker_job_poll() == 1 && mp_worker_job_poll() == 0);
    assert(!mp_worker_job_end());
    p = next(session);
    assert(p.c == 0 && !p.text[0]);
    close(session);
    assert(mp_worker_job_progress("gone", 1, 0) < 0);
    puts("Worker jobs: missing channel, begin/progress/end packets, percent and icon bounds, label limit and stop requests passed.");
    return 0;
}
