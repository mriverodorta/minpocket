/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_INSTALL_FLOW_H
#define MP_SESSION_INSTALL_FLOW_H
/* T046 install flow state: pending-install cards, the OS-owned review dialog and app install requests. */
#include "../apps/install-review.h"
#include "../sdk/include/minpocket-components.h"
#include <stdint.h>
#include <sys/types.h>
struct mp_install_flow {
 int notify,watch,scan_wanted;uint64_t scan_at;
 pid_t pending_pid,review_pid,install_pid;
 struct mp_pending_list pending;
 struct mp_review review;char path[1024];int review_ready;
 mp_ui_dialog dialog;int confirm;
 /* An app's MP_SYSTEM_INSTALL_REQUEST waits for the decision and the installation. */
 int requested;unsigned request_slot;pid_t request_app;uint32_t request_id;
};
#endif
