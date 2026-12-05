/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_MODULE_JOB_H
#define MP_SESSION_MODULE_JOB_H
#include <stdint.h>
#define MP_MODULE_JOB_MAGIC 0x4d504d4au
#define MP_MODULE_JOB_TIMEOUT_MS 3000u
/* Private root-worker reply. One descriptor is mandatory only on error == 0. */
struct mp_module_job_reply {
    uint32_t magic, version;
    int32_t error;
    uint32_t reserved;
};
#endif
