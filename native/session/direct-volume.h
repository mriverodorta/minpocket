/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MP_DIRECT_VOLUME_H
#define MP_DIRECT_VOLUME_H

#include <stdint.h>

#define MP_DIRECT_VOLUME_FD 7
#define MP_VOLUME_PANEL_VERSION 1u
enum { MP1_VOLUME_X = 96, MP1_VOLUME_WIDTH = 380, MP1_VOLUME_HEIGHT = 54 };

/* Private direct-AV buffer. The launcher owns the pixels and position. The
 * emulator acknowledges support after it can composite the panel itself. */
struct mp_direct_volume {
    uint32_t consumer_version;
    uint32_t picture;
    int32_t y;
    uint32_t rgba[2][MP1_VOLUME_WIDTH * MP1_VOLUME_HEIGHT];
};

#endif
