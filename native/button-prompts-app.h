// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_BUTTON_PROMPTS_APP_H
#define MP_BUTTON_PROMPTS_APP_H

#include "button-prompts.h"
#include "sdk/include/minpocket.h"

static inline void mp_button_app_label(const void *client, int x, int y,
                                       unsigned size, const char *label, uint32_t color)
{
    mp_client_text((mp_client *)client, x, y, size, label, color);
}

static inline void mp_app_button_footer(mp_client *client, uint32_t *pixels,
                                        const struct mp_button_legend *items, unsigned count,
                                        uint32_t color)
{
    const struct mp_font_surface surface = {pixels, MP_WIDTH, MP_HEIGHT, 1, MP_WIDTH};
    mp_button_footer_paint(&surface, items, count, color, mp_client_text_width,
                           mp_button_app_label, client);
}

#endif
