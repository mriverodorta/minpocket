#include "../include/minpocket-controls.h"
/* SPDX-License-Identifier: GPL-2.0-only */
#include "action-dialog.h"
#include "../include/minpocket-layout.h"
#include "../../button-prompts.h"
#include "../../box-blur.h"
#include <stdlib.h>
#include "../../text-wrap.h"

enum mp_ui_dialog_action mp_ui_action_dialog_key(const mp_ui_action_dialog *dialog,
                                                 enum mp_ui_input_key key)
{
    if (dialog) {
        if (key == MP_UI_KEY_ACCEPT && dialog->accept) return MP_UI_DIALOG_ACCEPT;
        if (key == MP_UI_KEY_TOGGLE && dialog->alternate) return MP_UI_DIALOG_ALTERNATE;
        if (key == MP_UI_KEY_BACK && dialog->back) return MP_UI_DIALOG_BACK;
    }
    return MP_UI_DIALOG_NONE;
}

void mp_action_blur_backdrop(const struct mp_font_surface *surface, unsigned radius)
{
    if (!radius) return;
    if (radius > 16) radius = 16;
    unsigned width = surface->width, height = surface->height;
    /* The MP1 scanout is rotated. Copy along its contiguous lines, then keep
     * the filter's repeated reads and writes in cached memory. */
    int columns = surface->x_stride != 1 && surface->y_stride == 1;
    unsigned lines = columns ? width : height;
    unsigned length = columns ? height : width;
    ptrdiff_t source_line_step = columns ? surface->x_stride : surface->y_stride;
    ptrdiff_t source_step = columns ? surface->y_stride : surface->x_stride;
    unsigned longest = width > height ? width : height;
    size_t area = (size_t)width * height;
    uint32_t *pixels = malloc((area + longest) * sizeof *pixels);
    if (!pixels) return;
    uint32_t *scratch = pixels + area;
    for (unsigned line = 0; line < lines; ++line) {
        const uint32_t *source = surface->pixels + (ptrdiff_t)line * source_line_step;
        uint32_t *target = pixels + (size_t)line * length;
        if (source_step == 1) memcpy(target, source, (size_t)length * sizeof *target);
        else for (unsigned i = 0; i < length; ++i) target[i] = source[(ptrdiff_t)i * source_step];
    }
    unsigned x_stride = columns ? height : 1, y_stride = columns ? 1 : width;
    for (unsigned axis = 0; axis < 2; ++axis) {
        unsigned count = axis ? width : height;
        unsigned span = axis ? height : width;
        unsigned step = axis ? y_stride : x_stride;
        unsigned line_step = axis ? x_stride : y_stride;
        for (unsigned line = 0; line < count; ++line) {
            uint32_t *start = pixels + (size_t)line * line_step;
            mp_box_blur_line(start, step, scratch, 1, span, radius);
            if (step == 1) memcpy(start, scratch, (size_t)span * sizeof *start);
            else for (unsigned i = 0; i < span; ++i) start[(size_t)i * step] = scratch[i];
        }
    }
    for (unsigned line = 0; line < lines; ++line) {
        const uint32_t *source = pixels + (size_t)line * length;
        uint32_t *target = surface->pixels + (ptrdiff_t)line * source_line_step;
        if (source_step == 1) memcpy(target, source, (size_t)length * sizeof *target);
        else for (unsigned i = 0; i < length; ++i) target[(ptrdiff_t)i * source_step] = source[i];
    }
    free(pixels);
}

void mp_action_dialog_draw(const mp_ui_action_dialog *dialog,
                           const struct mp_font_surface *surface, const mp_ui_theme *theme,
                           unsigned blur_radius)
{
    enum { PADDING = 24, BODY = 20 };
    mp_ui_theme defaults;
    if (!theme) {
        defaults = mp_ui_default_theme();
        theme = &defaults;
    }
    int width = (int)surface->width - 2 * PADDING;
    if (width > 600) width = 600;
    unsigned line = mp_font_line_height_px(BODY);
    if (width <= 2 * PADDING || surface->height < 128 + line)
        return;
    struct mp_text_layout message;
    mp_text_wrap(dialog->message, (unsigned)(width - 2 * PADDING), BODY,
                 (surface->height - 128) / line, MP_TEXT_ELLIPSIS, &message);
    struct mp_button_legend legends[3];
    unsigned count = 0;
    if (dialog->accept)
        legends[count++] = (struct mp_button_legend){mp_ui_controls_confirm_glyph(),dialog->accept,NULL};
    if (dialog->alternate)
        legends[count++] = (struct mp_button_legend){mp_icon_font_mp1_button_x_outline,dialog->alternate,NULL};
    if (dialog->back)
        legends[count++] = (struct mp_button_legend){mp_ui_controls_back_glyph(),dialog->back,NULL};
    int height = (count ? 123 : 88) + (int)message.box_height;
    mp_ui_layout_item item={(unsigned)height,0,(unsigned)width};mp_ui_bounds box;
    if(mp_ui_layout_arrange((mp_ui_bounds){0,0,(int)surface->width,(int)surface->height},MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_FLOOR,&item,1,&box))return;
    int left=box.x,top=box.y;
    mp_action_blur_backdrop(surface, blur_radius);
    struct mp_font_surface panel = {
        .pixels = surface->pixels + left * surface->x_stride + top * surface->y_stride,
        .width = (unsigned)width, .height = (unsigned)height,
        .x_stride = surface->x_stride, .y_stride = surface->y_stride,
    };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            panel.pixels[x * panel.x_stride + y * panel.y_stride] =
                x == 0 || x == width - 1 || y == 0 || y == height - 1 ? theme->divider : theme->panel;
    mp_font_draw_px(&panel, PADDING, PADDING, 28, dialog->title, theme->text);
    for (unsigned i = 0; i < message.count; ++i)
        mp_font_draw_px(&panel, PADDING, 66 + (int)(i * line), BODY, message.lines[i], theme->muted);
    mp_button_footer(&panel, legends, count, theme->text);
}

void mp_ui_action_dialog_draw(const mp_ui_action_dialog *dialog, const mp_ui_surface *surface,
                              const mp_ui_theme *theme)
{
    mp_ui_action_dialog_draw_backdrop(dialog, surface, theme, 0);
}

void mp_ui_action_dialog_draw_backdrop(const mp_ui_action_dialog *dialog,
                                       const mp_ui_surface *surface, const mp_ui_theme *theme,
                                       unsigned blur_radius)
{
    if (!dialog || !dialog->title || !surface || !surface->pixels || surface->stride < surface->width ||
        surface->width > 8192 || surface->height > 8192)
        return;
    const struct mp_font_surface target = {
        .pixels = surface->pixels, .width = surface->width, .height = surface->height,
        .x_stride = 1, .y_stride = surface->stride,
    };
    mp_action_dialog_draw(dialog, &target, theme, blur_radius);
}
