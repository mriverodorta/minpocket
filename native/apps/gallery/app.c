// SPDX-License-Identifier: GPL-2.0-only
/* Screenshots (T107): browses MP_DATA_ROOT/Screenshots, the JPEG files written by M + R1. */
#define _POSIX_C_SOURCE 200809L
#include "../../library-paths.h"
#include "../../sdk/include/minpocket.h"
#include "view.h"
#include <linux/input.h>

enum { RESCAN_MS = 1000, JOB_POLL_MS = 20 };

static int directional(enum mp_ui_input_key key)
{
    return key == MP_UI_KEY_UP || key == MP_UI_KEY_DOWN || key == MP_UI_KEY_LEFT || key == MP_UI_KEY_RIGHT;
}

int main(void)
{
    mp_client *client = mp_client_open(0);
    if (!client)
        return 1;
    static struct gallery_view view;
    gv_open(&view, MP_DATA_ROOT "/Screenshots");
    int failed = 0, dirty = 1, focused = 1, held = -1;
    enum mp_ui_input_key repeated = MP_UI_KEY_NONE;
    uint64_t repeat_at = 0, rescan_at = mp_client_now_ms() + RESCAN_MS;
    while (!failed) {
        /* Decode only while in front: thumbnails and the viewer image are visible work. */
        if (focused && gv_work(&view) == GV_REDRAW)
            dirty = 1;
        if (view.failure[0]) {
            mp_client_notify(client, MP_NOTIFICATION_WARNING, view.failure, NULL);
            view.failure[0] = 0;
        }
        uint64_t now = mp_client_now_ms();
        if (focused && now >= rescan_at) {
            rescan_at = now + RESCAN_MS;
            if (gm_changed(&view.model)) { /* a new screenshot (M + R1) or a file changed elsewhere */
                gv_refresh(&view);
                dirty = 1;
            }
        }
        if (dirty && focused) {
            uint32_t *pixels = mp_client_begin_frame(client);
            if (pixels) {
                if (gv_draw(&view, pixels, GV_WIDTH) || mp_client_present(client)) {
                    failed = 1;
                    break;
                }
                dirty = 0;
            }
        }
        now = mp_client_now_ms();
        if (held >= 0 && now >= repeat_at) {
            enum gv_result result = gv_key(&view, repeated);
            dirty |= result == GV_REDRAW;
            repeat_at = now + mp_ui_controls_policy().interval_ms;
            continue;
        }
        int wait = 1000;
        if (focused && gm_busy(&view.model))
            wait = JOB_POLL_MS;
        if (held >= 0 && (int)(repeat_at - now) < wait)
            wait = (int)(repeat_at - now);
        if (mp_client_wait(client, -1, wait) < 0)
            break;
        mp_event event;
        int ready;
        while ((ready = mp_client_poll(client, &event, 0)) > 0) {
            if (event.type == MP_EVENT_QUIT)
                goto done;
            if (event.type == MP_EVENT_FOCUS) {
                focused = event.a != 0;
                held = -1;
                if (focused && gm_changed(&view.model))
                    gv_refresh(&view);
                dirty = 1;
            }
            if (event.type == MP_EVENT_THEME || event.type == MP_EVENT_STYLE || event.type == MP_EVENT_MODAL) {
                held = -1;
                dirty = 1;
            }
            if (event.type != MP_EVENT_INPUT || event.a != EV_KEY || !focused)
                continue;
            if (!event.c && event.b == held)
                held = -1;
            if (event.c != 1)
                continue; /* the app times its own repeats with the system policy */
            enum mp_ui_input_key key = mp_ui_input(&event);
            enum gv_result result = gv_key(&view, key);
            if (result == GV_EXIT)
                goto done; /* closing the client returns to Home */
            dirty |= result == GV_REDRAW;
            held = -1;
            if (directional(key) && !view.asking) {
                held = event.b;
                repeated = key;
                repeat_at = mp_client_now_ms() + mp_ui_controls_policy().delay_ms;
            }
        }
        if (ready < 0)
            failed = 1;
    }
done:
    gv_close(&view);
    mp_client_close(client);
    return failed;
}
