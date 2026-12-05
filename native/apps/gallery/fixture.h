// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_GALLERY_FIXTURE_H
#define MP_GALLERY_FIXTURE_H
/* Synthetic fixtures for check.c and preview.c: JPEG headers without image data, and generated pictures (stripes,
 * a floor and blocks; no game or publisher artwork). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline int fixture_jpeg(const char *dir, const char *name, unsigned width, unsigned height)
{
    const unsigned char bytes[] = {0xFF, 0xD8, 0xFF, 0xC0, 0, 17, 8, (unsigned char)(height >> 8),
                                   (unsigned char)height, (unsigned char)(width >> 8), (unsigned char)width, 3, 1,
                                   0x22, 0, 2, 0x11, 1, 3, 0x11, 1, 0xFF, 0xD9};
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    size_t n = fwrite(bytes, 1, sizeof bytes, f);
    return fclose(f) || n != sizeof bytes ? -1 : 0;
}

/* A made-up game screen in one of a few palettes: sky bands, a horizon, a checkered floor and two blocks. */
static inline void fixture_picture(uint32_t *pixels, unsigned width, unsigned height, unsigned stride,
                                   unsigned variant)
{
    static const uint32_t skies[][3] = {{0x1a1b4b, 0x3d59a1, 0x7aa2f7}, {0x2b1236, 0x7a2f6b, 0xff9e64},
                                        {0x0d2b2b, 0x1f6f6a, 0x7dcfff}, {0x241a10, 0x6b4a1f, 0xe0af68}};
    static const uint32_t floors[][2] = {{0x2c3f78, 0x3d59a1}, {0x4a2050, 0x6a3070}, {0x1f4f2f, 0x2f6f3f},
                                         {0x4a3520, 0x5f4528}};
    const uint32_t *sky = skies[variant % 4], *floor = floors[variant % 4];
    unsigned horizon = height * 3 / 5;
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) {
            uint32_t c;
            if (y < horizon)
                c = sky[y * 3 / horizon];
            else
                c = floor[((x * 16 / width) + ((y - horizon) * 8 / (height - horizon))) % 2];
            unsigned bx = width / 4 + (variant * width / 7) % (width / 2), by = horizon - height / 6;
            if (x >= bx && x < bx + width / 10 && y >= by && y < horizon)
                c = 0xc0caf5;
            if (x >= width * 7 / 10 && x < width * 7 / 10 + width / 16 && y >= horizon - height / 10 && y < horizon)
                c = 0x9ece6a;
            pixels[(size_t)y * stride + x] = c;
        }
}
#endif
