/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SDK_MODAL_H
#define MP_SDK_MODAL_H
#include "include/minpocket.h"
/* Shared-runtime bridge. Applications use mp_keyboard_attach(), not these hooks. */
struct mp_modal_ops {
 int (*active)(void *);
 int (*event)(void *,const mp_event *,uint64_t);
 int (*wait)(void *,uint64_t);
 int (*tick)(void *,uint64_t);
 void (*draw)(void *,uint32_t *);
 void (*suspend)(void *);
 void (*detach)(void *);
};
int mp_client_modal_set(mp_client *,const struct mp_modal_ops *,void *);
#endif
