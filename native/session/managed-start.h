/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_MANAGED_START_H
#define MP_MANAGED_START_H
#include <stdint.h>
struct mp_managed_pending {
 char id[64],rom[512];
 int active,has_rom;
 uint64_t deadline_ms;
};
#endif
