// SPDX-License-Identifier: GPL-2.0-only
#include "browser.h"
#include "../../sdk/include/minpocket-controls.h"
#include "transfer.h"
#include "../../sdk/include/minpocket.h"
#include "../../library-paths.h"
#include <linux/input.h>
#include <stdio.h>
#include <string.h>

#pragma weak mp_client_notify

static int action(int code, enum fm_action *out)
{
    switch (mp_ui_controls_code((unsigned)code)) {
    case KEY_UP: *out = FM_UP; return 1;
    case KEY_DOWN: *out = FM_DOWN; return 1;
    case KEY_LEFT: *out = FM_NAME_LEFT; return 1;
    case KEY_RIGHT: *out = FM_NAME_RIGHT; return 1;
    case BTN_EAST: *out = FM_OPEN; return 1;
    case BTN_SOUTH: *out = FM_BACK; return 1;
    case BTN_NORTH: *out = FM_MARK; return 1;
    case BTN_SELECT: *out = FM_STORAGE; return 1;
    case BTN_START: *out = FM_EXIT; return 1;
    case BTN_TL: *out = FM_LEFT_PANE; return 1;
    case BTN_TR: *out = FM_RIGHT_PANE; return 1;
    case BTN_TL2: *out = FM_PREVIOUS; return 1;
    case BTN_TR2: *out = FM_NEXT; return 1;
    case BTN_WEST: *out = FM_ACTIONS; return 1;
    default: return 0;
    }
}

static void keyboard_notice(void *context, const char *message)
{
    /* The existing SDK ABI can predate notification support. */
    if (mp_client_notify)
        mp_client_notify(context, MP_NOTIFICATION_INFO, message, NULL);
}

struct platform {mp_client *client;unsigned serial;};

static enum mp_system_operation storage_operation(enum fm_storage_op op)
{
    return op==FM_SD2_EJECT?MP_SYSTEM_STORAGE_EJECT:op==FM_GAMES_WRITABLE?MP_SYSTEM_STORAGE_GAMES_WRITABLE:
           op==FM_GAMES_READONLY?MP_SYSTEM_STORAGE_GAMES_READONLY:MP_SYSTEM_STORAGE_MOUNT;
}

static int storage_io(void *context,enum fm_storage_op op)
{
    struct platform *platform=context;
    return mp_client_system_request(platform->client,++platform->serial,storage_operation(op),0,NULL,0);
}

int main(void)
{
    mp_client *client = mp_client_open(0);
    if (!client)
        return 1;
    struct fm_browser *browser = fm_open(MP_DATA_ROOT, MP_SD2_ROOT, MP_GAMES_ROOT);
    int failed = !browser, dirty = 1;
    if (browser) {
        fm_copy_handler(browser, fm_send_copy, client);
        fm_keyboard_notices(browser, keyboard_notice, client);
    }
    mp_keyboard *keyboard = browser ? fm_keyboard(browser) : NULL;
    struct platform platform={client,0};
    if(browser)fm_storage_handler(browser,storage_io,&platform);
    if (keyboard && mp_keyboard_attach(keyboard, client))
        failed = 1;
    enum fm_action repeated = FM_UP;
    int held = -1;
    uint64_t repeat_at = 0;
    while (!failed) {
        if (fm_exit_dialog_open(browser) && fm_set_copy_active(browser, fm_transfer_active()))
            dirty = 1;
        uint64_t now = mp_client_now_ms();
        uint32_t *pixels = dirty ? mp_client_begin_frame(client) : NULL;
        if (pixels) {
            if (fm_render(browser, pixels) || mp_client_present(client)) {
                fputs("File Manager could not present a frame.\n", stderr);
                failed = 1;
                break;
            }
            dirty = 0;
        }
        now = mp_client_now_ms();
        if (held >= 0 && now >= repeat_at) {
            fm_key(browser, repeated);
            dirty = 1;
            repeat_at = now + mp_ui_controls_policy().interval_ms;
            continue;
        }
        int wait = held < 0 ? 1000 : (int)(repeat_at - now);
        if (mp_client_wait(client, -1, wait) < 0)
            break;
        mp_event event;
        int ready = mp_client_poll(client, &event, 0);
        if (ready < 0 || (ready && event.type == MP_EVENT_QUIT))
            break;
        if (!ready)
            continue;
        if (event.type == MP_EVENT_SYSTEM_REPLY) {
            static const enum fm_storage_op ops[]={FM_SD2_MOUNT,FM_SD2_EJECT,FM_GAMES_WRITABLE,FM_GAMES_READONLY};
            for(unsigned i=0;i<sizeof ops/sizeof ops[0];i++)
                if(event.b==(int)storage_operation(ops[i])){fm_storage_result(browser,ops[i],event.a);dirty=1;break;}
        }
        if ((event.type == MP_EVENT_THEME || event.type == MP_EVENT_STYLE) || event.type == MP_EVENT_FOCUS || event.type == MP_EVENT_MODAL) {
            held = -1;
            dirty = 1;
        }
        if (event.type == MP_EVENT_INPUT && event.a == EV_KEY && !event.c && event.b == held)
            held = -1;
        enum fm_action key;
        if (event.type == MP_EVENT_INPUT && event.a == EV_KEY &&
            event.c == 1 && action(event.b, &key)) {
            if (fm_key(browser, key))
                break; /* Closing the client returns focus to Home without freezing this app. */
            held = -1;
            if (key == FM_UP || key == FM_DOWN || key == FM_NAME_LEFT || key == FM_NAME_RIGHT ||
                key == FM_PREVIOUS || key == FM_NEXT) {
                held = event.b;
                repeated = key;
                repeat_at = mp_client_now_ms() + mp_ui_controls_policy().delay_ms;
            }
            dirty = 1;
        }
    }
    fm_close(browser);
    mp_client_close(client);
    return failed;
}
