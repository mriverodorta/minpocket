/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PACKAGE_H
#define MP_PACKAGE_H
#include <stddef.h>
#include <stdint.h>
#define MP_PACKAGE_MAX 64
#define MP_NATIVE_CATALOG "/var/lib/minpocket/applications/catalog"
enum {MP_PERMISSION_EVENTS=1,MP_PERMISSION_WATCH=2,MP_PERMISSION_SCHEDULE=4,MP_PERMISSION_LIBRARY=8,MP_PERMISSION_TRAY=16,MP_PERMISSION_AUDIO=32};
/* pixels: XRGB for every format. argb: the same pixels with alpha in the high byte, only for MPART3 artwork
 * (consumers without alpha keep using pixels, which hold the artwork's own color under transparent areas). */
struct mp_app_art {uint32_t *pixels,*argb;unsigned width,height,attempted;};
struct mp_package {
 char id[64],name[80],version[32],directory[512],entry[128],icon[128],banner[128],on_event[64];
 unsigned color,permissions,interval,daily,service,service_display,emulator,background,restart,active,background_audio,direct_av,resident,command; /* command: kind cli (service is also set) */
 struct mp_app_art icon_art,banner_art;
};
struct mp_packages {struct mp_package items[MP_PACKAGE_MAX];unsigned count,generation;int notify;};
int mp_package_manifest(const char *,struct mp_package *);
int mp_package_relative(const char *);
void mp_packages_init(struct mp_packages *);
int mp_packages_scan(struct mp_packages *,const char *);
int mp_packages_changed(struct mp_packages *);
const struct mp_package *mp_packages_find(const struct mp_packages *,const char *);
const struct mp_app_art *mp_package_art(struct mp_package *,int banner);
void mp_package_clear_art(struct mp_package *);
#endif
