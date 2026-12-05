/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_AUTOMATION_H
#define MP_SESSION_AUTOMATION_H
/* T046 service controls and command schedules (session state). See automation.inc. */
#include "../apps/automation.h"
struct mp_automation_state {
 struct mp_automation config;int loaded;unsigned started_generation;
 char dialog_id[64];int dialog_enabled; /* the service shown in the OS dialog */
 unsigned runs,skipped;                 /* schedule runs started / skipped because the previous run was active */
};
#endif
