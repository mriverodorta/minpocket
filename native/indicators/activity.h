/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_ACTIVITY_INDICATOR_H
#define MP_ACTIVITY_INDICATOR_H
#include "../status-indicator.h"
struct mp_activity_indicator {char label[32];int visible,icon;uint64_t stamp,visibility_ms;};
void mp_activity_update(struct mp_activity_indicator *,const char *,int visible,uint64_t now);
extern const struct mp_status_indicator_ops mp_activity_indicator_ops;
#endif
