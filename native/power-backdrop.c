/* SPDX-License-Identifier: GPL-2.0-only */
#include "power-backdrop.h"
#include "pixel.h"
#include "sdk/ui/action-dialog.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct mp_power_backdrop {
    atomic_uint references;
    atomic_bool ready;
    unsigned width, height;
    uint32_t pixels[];
};

void mp_power_backdrop_release(struct mp_power_backdrop *backdrop)
{
    if (backdrop && atomic_fetch_sub(&backdrop->references, 1) == 1)
        free(backdrop);
}

static void *filter(void *data)
{
    struct mp_power_backdrop *backdrop = data;
    size_t area = (size_t)backdrop->width * backdrop->height;
    uint32_t *blurred = backdrop->pixels + area;
    memcpy(blurred, backdrop->pixels, area * sizeof *blurred);
    struct mp_font_surface frame = {
        .pixels=blurred, .width=backdrop->width, .height=backdrop->height,
        .x_stride=backdrop->height, .y_stride=1,
    };
    mp_action_blur_backdrop(&frame, 6);
    atomic_store(&backdrop->ready, 1);
    mp_power_backdrop_release(backdrop);
    return NULL;
}

struct mp_power_backdrop *mp_power_backdrop_start(const struct mp_font_surface *surface)
{
    if (!surface->width || !surface->height || surface->y_stride != 1)
        return NULL;
    size_t area = (size_t)surface->width * surface->height;
    struct mp_power_backdrop *backdrop = malloc(sizeof *backdrop + 2 * area * sizeof(uint32_t));
    if (!backdrop)
        return NULL;
    atomic_init(&backdrop->references, 2);
    atomic_init(&backdrop->ready, 0);
    backdrop->width = surface->width;
    backdrop->height = surface->height;
    for (unsigned x = 0; x < surface->width; ++x)
        memcpy(backdrop->pixels + (size_t)x * surface->height,
               surface->pixels + (ptrdiff_t)x * surface->x_stride,
               surface->height * sizeof(uint32_t));
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes)) {
        free(backdrop);
        return NULL;
    }
    pthread_t worker;
    int error = pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    if (!error) error = pthread_create(&worker, &attributes, filter, backdrop);
    pthread_attr_destroy(&attributes);
    if (error) {
        free(backdrop);
        return NULL;
    }
    return backdrop;
}

int mp_power_backdrop_ready(const struct mp_power_backdrop *backdrop)
{
    return backdrop && atomic_load(&backdrop->ready);
}

void mp_power_backdrop_paint(const struct mp_power_backdrop *backdrop,
                             const struct mp_font_surface *surface, unsigned alpha)
{
    size_t area = (size_t)backdrop->width * backdrop->height;
    const uint32_t *original = backdrop->pixels;
    const uint32_t *blurred = original + area;
    for (unsigned x = 0; x < backdrop->width; ++x) {
        size_t offset = (size_t)x * backdrop->height;
        uint32_t *out = surface->pixels + (ptrdiff_t)x * surface->x_stride;
        if (alpha == 255) {
            memcpy(out, blurred + offset, backdrop->height * sizeof *out);
        } else {
            for (unsigned y = 0; y < backdrop->height; ++y)
                out[y] = mp_pixel_blend(original[offset+y], blurred[offset+y], alpha);
        }
    }
}
