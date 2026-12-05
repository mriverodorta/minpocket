/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_IMAGE_RECOVERY_JOB_H
#define MP_SESSION_IMAGE_RECOVERY_JOB_H
#include <stdint.h>
#include <sys/types.h>
struct mp_image_recovery_job {
 pid_t pid;
 uint64_t deadline;
 int again,waiting,timed_out;
};
#endif
