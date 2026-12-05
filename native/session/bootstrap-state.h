/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_BOOTSTRAP_STATE_H
#define MP_BOOTSTRAP_STATE_H
#include "checkpoint-store.h"
#include <stdint.h>
#include <sys/types.h>
/* Internal session state. This is neither a public packet nor another owner. */
struct mp_bootstrap_state {
 int initialized,channel,selected_ready,need_scan,selected_scanned;
 int general_ok,release_pending,retry_pending,retry_count;
 pid_t child;
 struct mp_boot_checkpoint selection;
 uint64_t selected_ready_ns,release_ns,general_exit_ns;
};
#endif
