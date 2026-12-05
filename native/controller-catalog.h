/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_CONTROLLER_CATALOG_H
#define MP_CONTROLLER_CATALOG_H
#include "sdk/include/minpocket-controllers.h"
struct mp_controller_order {char ids[MP_CONTROLLERS_MAX][64];unsigned count;};
int mp_controller_id_valid(const char *);
unsigned mp_controller_ordered(const struct mp_controller_order *,const mp_controller_info *,unsigned,mp_controller_info *);
int mp_controller_move(struct mp_controller_order *,const mp_controller_info *,unsigned,const char *id,unsigned player);
/* The initial provider exposes the built-in MP1 controls. New transports must
 * supply a qualified input provider before registering devices in the catalog. */
struct mp_controller_service;
struct mp_controller_service *mp_controller_service_open(const char *directory,const char *ready_path);
void mp_controller_service_snapshot(struct mp_controller_service *,mp_controller_info *,unsigned *count,char error[128]);
void mp_controller_service_move(struct mp_controller_service *,const char *id,unsigned player);
void mp_controller_service_close(struct mp_controller_service *);
#endif
