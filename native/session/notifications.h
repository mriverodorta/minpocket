/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SESSION_NOTIFICATIONS_H
#define MP_SESSION_NOTIFICATIONS_H
#include "../sdk/include/minpocket.h"
#include "../ui.h"

enum { MP_NOTIFICATIONS_VISIBLE = 3, MP_NOTIFICATIONS_LIMIT = 8 };
struct mp_notification_entry {
    uint64_t expires;
    unsigned source;
    enum mp_notification_type type;
    int has_icon;
    char message[MP_NOTIFICATION_TEXT_MAX + 1];
    uint8_t icon[MP_NOTIFICATION_ICON_SIZE * MP_NOTIFICATION_ICON_SIZE];
};
struct mp_notifications {
    struct mp_notification_entry entries[MP_NOTIFICATIONS_LIMIT];
    unsigned count;
};

/* Post returns 1 when the visible stack changed. Excess and duplicate entries
 * are ignored. Queued entries get their full timeout when they become visible. */
int mp_notifications_post(struct mp_notifications *, unsigned source,
    enum mp_notification_type, const char *message, const uint8_t *icon, uint64_t now);
int mp_notifications_tick(struct mp_notifications *, uint64_t now);
unsigned mp_notifications_wait(const struct mp_notifications *, uint64_t now);
void mp_notifications_draw(const struct mp_notifications *, const struct mp_font_surface *,
    struct mp_ui_rect tray);

#endif
