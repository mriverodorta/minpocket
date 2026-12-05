// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_DEVELOPER_H
#define MINPOCKET_DEVELOPER_H
/* Developer access is a run-time state of one device, not a kind of build. minpocket-services (native/services.c)
 * creates this root-only flag only when /media/Data/.ssh holds valid root-owned developer keys. It enables the remote
 * test hooks (input FIFO, session inject/checkpoint/game commands, launcher restart, profiling switches). */
#include <unistd.h>
#define MP_DEVELOPER_FLAG "/run/minpocket-system/developer"
static inline int mp_developer_access(void) { return !access(MP_DEVELOPER_FLAG, F_OK); }
#endif
