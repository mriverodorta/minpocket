/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MP_DIRECT_PRESENT_H
#define MP_DIRECT_PRESENT_H

/* Present mailbox (T124, test of option 3, 2026-12-06): a direct-AV game hands each finished frame to the launcher,
 * which shows it on the screen together with the system surfaces (toasts, Hud) in one atomic commit. One commit per
 * refresh means a system surface never costs the game a frame.
 *
 * The mailbox lives in the direct-AV shared memory (MP_DIRECT_VOLUME_FD) right after struct mp_direct_volume, at
 * MP_DIRECT_PRESENT_OFFSET; the file is at least MP_DIRECT_AV_SIZE bytes when the launcher offers it. The game's
 * DRM file (MP_DIRECT_DRM_FD) is shared with the launcher, so its framebuffer ids are valid there and the flip
 * event arrives on the game's file as with drmModePageFlip.
 *
 * Game, per frame (one request at a time):
 *   if version != MP_DIRECT_PRESENT_VERSION: drmModePageFlip as before.
 *   fb = framebuffer id, user_data = the page-flip event's user data, request += 1 (release), futex-wake request.
 *   futex-wait until done == request (acquire); result = 0 (queued; the flip event follows) or -errno.
 *   No answer within ~50 ms: set consumer = 0 and use drmModePageFlip from then on.
 * consumer = 1 while the game presents through the mailbox. Futexes are shared (not FUTEX_PRIVATE). */
#include <stdint.h>
#include "direct-volume.h"

#define MP_DIRECT_PRESENT_VERSION 1u
#define MP_DIRECT_PRESENT_OFFSET ((sizeof(struct mp_direct_volume) + 63u) & ~(size_t)63u)

struct mp_direct_present {
    uint32_t version;  /* launcher: MP_DIRECT_PRESENT_VERSION while it serves requests, 0 otherwise */
    uint32_t consumer; /* game: 1 while it presents through the mailbox */
    uint32_t request;  /* game: request sequence (futex) */
    uint32_t done;     /* launcher: last answered request (futex) */
    uint32_t fb;
    int32_t result;
    uint64_t user_data;
};

#define MP_DIRECT_AV_SIZE (MP_DIRECT_PRESENT_OFFSET + sizeof(struct mp_direct_present))

#endif
