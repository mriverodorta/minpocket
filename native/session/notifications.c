/* SPDX-License-Identifier: GPL-2.0-only */
#include "notifications.h"
#include "../pixel.h"
#include "../text-wrap.h"
#include "../theme.h"
#include <ctype.h>
#include <limits.h>
#include <string.h>

static unsigned duration(const char *message)
{
    unsigned characters = 0;
    for (const unsigned char *ch = (const unsigned char *)message; *ch; ++ch)
        if ((*ch & 0xc0) != 0x80) ++characters;
    if (characters <= 16) return 2000;
    if (characters >= 136) return 5000;
    return 2000 + (characters - 16) * 25;
}

int mp_notifications_post(struct mp_notifications *queue, unsigned source,
    enum mp_notification_type type, const char *message, const uint8_t *icon, uint64_t now)
{
    if ((unsigned)type > MP_NOTIFICATION_ERROR || !message ||
        queue->count >= MP_NOTIFICATIONS_LIMIT) return 0;
    while (isspace((unsigned char)*message)) ++message;
    size_t length = strlen(message);
    if (!length || length > MP_NOTIFICATION_TEXT_MAX) return 0;
    for (unsigned i = 0; i < queue->count; ++i) {
        const struct mp_notification_entry *entry = &queue->entries[i];
        if (entry->source == source && entry->type == type && !strcmp(entry->message, message) &&
            entry->has_icon == (icon != NULL) &&
            (!icon || !memcmp(entry->icon, icon, sizeof entry->icon))) return 0;
    }
    unsigned slot = queue->count++;
    struct mp_notification_entry *entry = &queue->entries[slot];
    entry->source = source;
    entry->type = type;
    entry->has_icon = icon != NULL;
    memcpy(entry->message, message, length + 1);
    if (icon) memcpy(entry->icon, icon, sizeof entry->icon);
    entry->expires = slot < MP_NOTIFICATIONS_VISIBLE ? now + duration(message) : 0;
    return entry->expires != 0;
}

int mp_notifications_tick(struct mp_notifications *queue, uint64_t now)
{
    int changed = 0;
    unsigned write = 0;
    for (unsigned read = 0; read < queue->count; ++read) {
        struct mp_notification_entry *entry = &queue->entries[read];
        if (entry->expires && entry->expires <= now) {
            changed = 1;
            continue;
        }
        if (!entry->expires && write < MP_NOTIFICATIONS_VISIBLE) {
            entry->expires = now + duration(entry->message);
            changed = 1;
        }
        if (write != read) queue->entries[write] = *entry;
        ++write;
    }
    queue->count = write;
    return changed;
}

unsigned mp_notifications_wait(const struct mp_notifications *queue, uint64_t now)
{
    unsigned wait = UINT_MAX;
    for (unsigned i = 0; i < queue->count && i < MP_NOTIFICATIONS_VISIBLE; ++i) {
        uint64_t expires = queue->entries[i].expires;
        uint64_t remaining = expires > now ? expires - now : 0;
        if (remaining < wait) wait = (unsigned)remaining;
    }
    return wait;
}

static void paint_icon(const struct mp_font_surface *s, int x, int y,
    const uint8_t *icon, uint32_t color)
{
    for (int row = 0; row < MP_NOTIFICATION_ICON_SIZE; ++row) {
        if (y + row < 0 || (unsigned)(y + row) >= s->height) continue;
        for (int col = 0; col < MP_NOTIFICATION_ICON_SIZE; ++col) {
            if (x + col < 0 || (unsigned)(x + col) >= s->width) continue;
            unsigned alpha = icon[row * MP_NOTIFICATION_ICON_SIZE + col];
            if (!alpha) continue;
            uint32_t *pixel = s->pixels + (y + row) * s->y_stride + (x + col) * s->x_stride;
            *pixel = mp_pixel_blend(*pixel, color, alpha);
        }
    }
}

void mp_notifications_draw(const struct mp_notifications *queue,
    const struct mp_font_surface *s, struct mp_ui_rect tray)
{
    enum { margin = 16, padding = 12, icon_gap = 10, font_size = 17, gap = 8 };
    const struct mp_theme *theme = mp_theme_active();
    const uint32_t accents[] = {theme->colors.muted, theme->colors.accent, mp_theme_color(MP_TC_TITLE), mp_theme_color(MP_TC_WARNING), mp_theme_color(MP_TC_DANGER)};
    const char *default_icons[] = {NULL, "i", "!", "!", "X"};
    unsigned max_width = s->width * 3 / 5;
    if (s->width <= 2 * margin || max_width <= 2 * padding + MP_NOTIFICATION_ICON_SIZE + icon_gap)
        return;
    int top = margin;
    if (tray.width && tray.height && tray.y + (int)tray.height > 0)
        top = tray.y + (int)tray.height + gap;

    for (unsigned i = 0; i < queue->count && i < MP_NOTIFICATIONS_VISIBLE; ++i) {
        const struct mp_notification_entry *entry = &queue->entries[i];
        const char *fallback = default_icons[entry->type];
        const unsigned icon_space = entry->has_icon || fallback ? MP_NOTIFICATION_ICON_SIZE + icon_gap : 0;
        struct mp_text_layout lines;
        mp_text_wrap(entry->message, max_width - 2 * padding - icon_space,
                     font_size, 6, MP_TEXT_ELLIPSIS, &lines);
        if (!lines.count) continue;
        unsigned text_width = 0;
        for (unsigned line = 0; line < lines.count; ++line) {
            unsigned width = mp_font_width_px(lines.lines[line], font_size);
            if (width > text_width) text_width = width;
        }
        unsigned content_height = lines.ink_height;
        if (icon_space && content_height < MP_NOTIFICATION_ICON_SIZE)
            content_height = MP_NOTIFICATION_ICON_SIZE;
        unsigned width = 2 * padding + icon_space + text_width;
        unsigned height = 2 * padding + content_height;
        if (top + (int)height > (int)s->height - margin) break;
        int left = (int)(s->width - margin - width);
        uint32_t accent = accents[entry->type];
        mp_ui_fill(s, (struct mp_ui_rect){left, top, width, height}, theme->colors.boundary);
        mp_ui_fill(s, (struct mp_ui_rect){left + 1, top + 1, width - 2, height - 2}, theme->colors.panel);
        mp_ui_fill(s, (struct mp_ui_rect){left, top, 3, height}, accent);
        int glyph_y = top + padding + ((int)content_height - MP_NOTIFICATION_ICON_SIZE) / 2;
        if (entry->has_icon) {
            paint_icon(s, left + padding, glyph_y, entry->icon, accent);
        } else if (fallback) {
            int glyph_x = left + padding + (MP_NOTIFICATION_ICON_SIZE - (int)mp_font_width_px(fallback, 21)) / 2;
            mp_font_draw_px(s, glyph_x, glyph_y + 5, 21, fallback, accent);
        }
        int text_y = top + padding + (int)(content_height - lines.ink_height) / 2 - lines.ink_top;
        for (unsigned line = 0; line < lines.count; ++line)
            mp_font_draw_px(s, left + padding + (int)icon_space, text_y + (int)(line * lines.line_height),
                            font_size, lines.lines[line], theme->colors.text);
        top += (int)height + gap;
    }
}
