/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_WORKER_H
#define MINPOCKET_WORKER_H
/* Background jobs for app workers (libminpocket 1.8, T109).
 *
 * An app that declares "worker" in its manifest gets a worker process that talks to the app over fd 3 (the app
 * sees it as fd 5). While no job is active the worker belongs to the app: closing the app stops it. A worker that
 * calls mp_worker_job_begin() moves out of the app's process group into a job cgroup of its own, so the user can
 * close the app (X in the task switcher) while the job continues. The status bar shows the job's label and
 * progress until mp_worker_job_end(). The switcher keeps an entry for the app: A reopens it (the new app process
 * gets the same worker channel back on fd 5), Y asks the job to stop.
 *
 * Rules for workers:
 * - Do the job's work in threads of the worker process; child processes stay in the app cgroup and stop with it.
 * - Keep running while the job is active even if the app channel (fd 3) is quiet. The session holds the app's
 *   end of the channel while a job runs, and closes it after the job ends if the app is gone: exit on hang-up.
 * - Poll mp_worker_job_fd() and call mp_worker_job_poll() when it is readable. A return of 1 means the user
 *   asked to stop: cancel, then call mp_worker_job_end().
 * All functions return -1 when the worker was started without a job channel (older systems). */
#ifdef __cplusplus
extern "C" {
#endif
#ifndef MP_WORKER_JOB_FD
#define MP_WORKER_JOB_FD 4 /* the job channel in the worker process */
#endif
enum mp_worker_job_icon { MP_WORKER_JOB_TASK = 0, MP_WORKER_JOB_DOWNLOAD = 1, MP_WORKER_JOB_WARNING = 2 };
enum { MP_WORKER_JOB_BUSY = -2 }; /* percent for work of unknown length */
/* Starts (or updates) the job: label at most 63 bytes, percent 0..100 or MP_WORKER_JOB_BUSY. */
int mp_worker_job_begin(const char *label, int percent, int icon);
int mp_worker_job_progress(const char *label, int percent, int icon);
int mp_worker_job_end(void);
/* The job channel to poll for POLLIN, or -1. */
int mp_worker_job_fd(void);
/* Reads pending session messages without blocking: 1 = stop requested, 0 = nothing, -1 = no channel. */
int mp_worker_job_poll(void);
#ifdef __cplusplus
}
#endif
#endif
