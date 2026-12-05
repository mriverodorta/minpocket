/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_BOX_BLUR_H
#define MP_BOX_BLUR_H
#include <stddef.h>
#include <stdint.h>

/* Source and output must be separate. Replicate the end pixels. */
static inline void mp_box_blur_line(const uint32_t *source, ptrdiff_t source_step,
                                    uint32_t *output, ptrdiff_t output_step,
                                    unsigned length, unsigned radius)
{
    unsigned diameter = radius * 2 + 1, last = length - 1;
    unsigned sum[4] = {0};
    for (int d = -(int)radius; d <= (int)radius; ++d) {
        unsigned at = d < 0 ? 0 : (unsigned)d > last ? last : (unsigned)d;
        uint32_t pixel = source[(ptrdiff_t)at * source_step];
        for (unsigned c = 0; c < 4; ++c) sum[c] += pixel >> (8 * c) & 255;
    }
    for (unsigned at = 0; at < length; ++at) {
        uint32_t pixel = 0;
        for (unsigned c = 0; c < 4; ++c)
            pixel |= ((sum[c] + diameter / 2) / diameter) << (8 * c);
        output[(ptrdiff_t)at * output_step] = pixel;
        unsigned remove = at < radius ? 0 : at - radius;
        unsigned add = at + radius + 1 > last ? last : at + radius + 1;
        uint32_t old = source[(ptrdiff_t)remove * source_step];
        uint32_t next = source[(ptrdiff_t)add * source_step];
        for (unsigned c = 0; c < 4; ++c)
            sum[c] = sum[c] - (old >> (8 * c) & 255) + (next >> (8 * c) & 255);
    }
}
#endif
