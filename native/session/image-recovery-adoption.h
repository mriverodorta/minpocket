/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_IMAGE_RECOVERY_ADOPTION_H
#define MP_SESSION_IMAGE_RECOVERY_ADOPTION_H
#include <sys/prctl.h>
/* The launcher is not PID1. Adopt orphan descendants so its existing
 * waitpid/child handler receives producer-worker death events. Call only
 * during deferred session setup, before starting managed children. */
static inline int mp_image_recovery_adoption(void)
{return prctl(PR_SET_CHILD_SUBREAPER,1,0,0,0);}
#endif
