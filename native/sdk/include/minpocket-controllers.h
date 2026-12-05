/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_CONTROLLERS_H
#define MINPOCKET_CONTROLLERS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MP_CONTROLLERS_PATH "/run/minpocket-controllers"
enum {MP_CONTROLLERS_MAX=8};
enum mp_controller_transport { MP_CONTROLLER_BUILTIN,MP_CONTROLLER_USB,MP_CONTROLLER_BLUETOOTH };
typedef struct { char id[64],name[64];unsigned player,transport; } mp_controller_info;
/* Only input providers supported by the OS appear here. Player numbers start at 1. */
int mp_ui_controllers_read(mp_controller_info *out,size_t capacity);
const char *mp_ui_controller_transport(unsigned transport);
#ifdef __cplusplus
}
#endif
#endif
