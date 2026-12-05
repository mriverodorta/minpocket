/* SPDX-License-Identifier: GPL-2.0-only */
/* An app worker (manifest "worker") that runs a counted background job (SDK 1.10). fd 3 is the app channel.
 * While the job runs the user may close the app; the system keeps fd 3 open and shows the job in the status bar.
 * Y in the task manager asks the job to stop. After the job the worker exits once fd 3 hangs up. */
#include "minpocket-worker.h"
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    const unsigned steps = 20;
    int running = 1, hung_up = 0;
    unsigned done = 0;
    (void)mp_worker_job_begin("Example job", 0, MP_WORKER_JOB_DOWNLOAD);
    while (running || !hung_up) {
        int job = mp_worker_job_fd();
        struct pollfd fds[2] = {{hung_up ? -1 : 3, POLLIN, 0}, {job, POLLIN, 0}};
        if (poll(fds, job >= 0 ? 2 : 1, running ? 250 : -1) < 0) break;
        if (job >= 0 && (fds[1].revents & POLLIN) && mp_worker_job_poll() == 1) running = 0; /* Y: stop */
        if (fds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) hung_up = 1;
        if (fds[0].revents & POLLIN) { char buffer[256]; if (read(3, buffer, sizeof buffer) <= 0) hung_up = 1; }
        if (running && ++done <= steps) {
            (void)mp_worker_job_progress("Example job", (int)(done * 100 / steps), MP_WORKER_JOB_DOWNLOAD);
            if (done == steps) running = 0;
        }
        if (!running && done) { (void)mp_worker_job_end(); done = 0; }
    }
    return 0;
}
