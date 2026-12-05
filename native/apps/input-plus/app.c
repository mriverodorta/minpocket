// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "../../sdk/include/minpocket.h"
#include "view.h"
#include <stdlib.h>

int main(void)
{
    const char *path = getenv("XDG_CONFIG_HOME");
    int config = path ? open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW) : -1;
    mp_client *client = mp_client_open(0);
    struct input_view_context *view = input_view_open();
    struct input_state state;
    input_init(&state,config);
    int error = !client || !view;
    bool dirty = true;
    while (!error) {
        if (dirty && state.focus) {
            uint32_t *pixels = mp_client_begin_frame(client);
            if (pixels) {
                if (input_draw(view,&state,pixels) || mp_client_present(client)) {
                    error = 1;
                    break;
                }
                dirty = false;
            }
        }
        int ready = mp_client_wait(client,-1,state.step == CENTER ? 50 : 1000);
        if (ready < 0) {
            error = 1;
            break;
        }
        uint64_t now = mp_client_now_ms();
        mp_event event;
        while ((ready = mp_client_poll(client,&event,0)) > 0) {
            if (event.type == MP_EVENT_QUIT)
                goto done;
            if ((event.type == MP_EVENT_THEME || event.type == MP_EVENT_STYLE)) dirty = true;
            if (event.type == MP_EVENT_FOCUS) {
                input_focus(&state,event.a != 0);
                dirty = true;
            }
            if (event.type == MP_EVENT_INPUT && state.focus) {
                if (input_event(&state,event.a,event.b,event.c,now,config))
                    goto done;
                dirty = true;
            }
        }
        if (ready < 0)
            error = 1;
        enum input_step before = state.step;
        input_tick(&state,now);
        dirty |= before != state.step;
    }
done:
    input_view_close(view);
    if (client)
        mp_client_close(client);
    if (config >= 0)
        close(config);
    return error;
}
