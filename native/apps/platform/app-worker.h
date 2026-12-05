/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_APP_WORKER_H
#define MP_APP_WORKER_H
#include <sys/types.h>
/* A worker declared by an app manifest ("worker": "<package-relative path>"), started by minpocket-app-exec
 * with a SEQPACKET channel: fd 3 in the worker, fd 5 in the app. It runs as the app user (owner decision
 * 2026-12-01: no root workers). It is not a child of the app (double fork) and leads its own session, so a
 * close signal to the app's process group does not reach it. It starts in the app's cgroup, so the session
 * stops it with the app, unless a background job is active (T109, sdk/include/minpocket-worker.h): the worker's
 * fd MP_WORKER_JOB_FD (4) is the job channel to the session, which moves the worker to a job cgroup while the job
 * runs. *pid receives the worker's pid and *job the session's end of the job channel. DNS comes from
 * /etc/resolv.conf -> /run/resolv.conf. */
int mp_app_worker_start(const char *app_root,const char *relative,pid_t *pid,int *job);
/* Hands the worker to the session over the session channel (fd 3): MP_APP_WORKER with the app's channel end
 * (fd 5) and the job end. Closes job. */
int mp_app_worker_handoff(pid_t pid,int job);
#endif
