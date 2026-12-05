// SPDX-License-Identifier: GPL-2.0-only
#include "../include/minpocket-keyboard.h"
#include "../include/minpocket-keyboard-settings.h"
#include "../include/minpocket-controls.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fixture {
    uint64_t now;
    bool reject;
    char accepted[MP_KEYBOARD_FIELDS][MP_KEYBOARD_MAX + 1], notice[10];
    uint32_t frame[960 * 720];
};
static struct fixture test;

static const char *accept(void *context, const char *const *values, unsigned count)
{
    struct fixture *f = context;
    for (unsigned i = 0; i < count; i++)
        snprintf(f->accepted[i], sizeof f->accepted[i], "%s", values[i]);
    return f->reject ? "Use a different name." : NULL;
}

static void notice(void *context, const char *text)
{
    struct fixture *f = context;
    snprintf(f->notice, sizeof f->notice, "%s", text);
}

static void tap(mp_keyboard *kb, enum mp_keyboard_key key)
{
    mp_keyboard_input(kb, key, true, ++test.now);
    mp_keyboard_input(kb, key, false, ++test.now);
}

static void hold(mp_keyboard *kb, enum mp_keyboard_key key, unsigned ms)
{
    mp_keyboard_input(kb, key, true, ++test.now);
    test.now += ms;
    assert(mp_keyboard_tick(kb, test.now));
}

static unsigned render(mp_keyboard *kb)
{
    memset(test.frame, 0, sizeof test.frame);
    mp_keyboard_draw(kb, test.frame);
    unsigned hash = 2166136261u;
    for (unsigned i = 0; i < 960 * 720; i++)
        hash = (hash ^ test.frame[i]) * 16777619u;
    return hash;
}

static int clipboard_read(void *context,const char *text)
{
    assert(!text);
    (*(unsigned *)context)++;
    return 0;
}

int main(void)
{
 mp_keyboard_settings_configure(MP_KEYBOARD_BINDINGS_DEFAULT);
    mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
    mp_keyboard *kb = mp_keyboard_create();
    assert(kb);
    struct mp_keyboard_field file = {"Name", "BIOS", MP_KEYBOARD_FILENAME, true};
    assert(mp_keyboard_open(kb, &file, 1, "Rename folder", "Save", accept, notice, &test));
    unsigned original = render(kb);
    tap(kb, MP_KB_L2);
    assert(render(kb) != original);
    tap(kb, MP_KB_R2);
    hold(kb, MP_KB_RIGHT, 400);
    mp_keyboard_input(kb, MP_KB_RIGHT, false, ++test.now);
    tap(kb, MP_KB_A);
    hold(kb, MP_KB_L2, 300);
    tap(kb, MP_KB_LEFT);
    tap(kb, MP_KB_A);
    assert(!strcmp(test.notice, "Copied"));
    mp_keyboard_input(kb, MP_KB_L2, false, ++test.now);
    tap(kb, MP_KB_R2);
    hold(kb, MP_KB_L2, 300);
    tap(kb, MP_KB_B);
    assert(!strcmp(test.notice, "Pasted"));
    mp_keyboard_input(kb, MP_KB_L2, false, ++test.now);

    /* App switching releases held input without resetting the draft. */
    mp_keyboard_suspend(kb);
    assert(mp_keyboard_active(kb) && mp_keyboard_wait(kb, test.now) == -1);
    test.reject = true;
    tap(kb, MP_KB_START);
    assert(mp_keyboard_active(kb) && !strcmp(test.accepted[0], "BIOS e e"));
    test.reject = false;
    tap(kb, MP_KB_START);
    assert(!mp_keyboard_active(kb));

    const struct mp_keyboard_field fields[] = {
        {"Password", "sëcret", MP_KEYBOARD_PASSWORD, false},
        {"PIN", "", MP_KEYBOARD_PIN, false}
    };
    assert(mp_keyboard_open(kb, fields, 2, "Connect", "Connect", accept, notice, &test));
    /* Standalone rotated painting matches the ordinary shared keyboard exactly. */
    static uint32_t rotation[960*720],plain[960*720];
    for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++){plain[y*960+x]=0x223344;rotation[(959-x)*720+y]=0x223344;}
    mp_keyboard_draw(kb,plain);assert(!mp_keyboard_draw_strided(kb,rotation+959*720,-720,1));
    for(unsigned y=0;y<720;y++)for(unsigned x=0;x<960;x++)assert(plain[y*960+x]==rotation[(959-x)*720+y]);
    unsigned masked = render(kb);
    hold(kb, MP_KB_SELECT, 300);
    assert(render(kb) != masked);
    mp_keyboard_suspend(kb);
    assert(render(kb) == masked);
    test.notice[0] = 0;
    hold(kb, MP_KB_L2, 300);
    tap(kb, MP_KB_LEFT);
    tap(kb, MP_KB_A);
    tap(kb, MP_KB_Y);
    assert(!test.notice[0]);
    tap(kb, MP_KB_SELECT);
    assert(render(kb) != masked);
    tap(kb, MP_KB_B); /* Close contextual help. */
    mp_keyboard_input(kb, MP_KB_L2, false, ++test.now);
    tap(kb, MP_KB_START);
    tap(kb, MP_KB_R);
    tap(kb, MP_KB_R2);
    tap(kb, MP_KB_A);
    tap(kb, MP_KB_START);
    assert(!mp_keyboard_active(kb));
    assert(!strcmp(test.accepted[0], "sëcret") && !strcmp(test.accepted[1], "7"));

    file.value = "a";
    file.select_all = false;
    assert(mp_keyboard_open(kb, &file, 1, NULL, NULL, accept, notice, &test));
    tap(kb, MP_KB_DOWN); /* A */
    hold(kb, MP_KB_A, 400);
    mp_keyboard_input(kb, MP_KB_A, false, ++test.now);
    tap(kb, MP_KB_A); /* á */
    tap(kb, MP_KB_X); /* Delete a whole UTF-8 character. */
    tap(kb, MP_KB_A);
    tap(kb, MP_KB_A); /* The original character can repeat. */
    tap(kb, MP_KB_START);
    assert(!strcmp(test.accepted[0], "aaa"));
    unsigned reads=0;
    mp_keyboard_clipboard(kb,clipboard_read,&reads);
    file.value="Start";
    assert(mp_keyboard_open(kb,&file,1,NULL,NULL,accept,notice,&test));
    hold(kb,MP_KB_L2,300);
    tap(kb,MP_KB_B);
    mp_keyboard_input(kb,MP_KB_L2,false,++test.now);
    assert(reads==1);
    mp_keyboard_paste(kb," here");
    tap(kb,MP_KB_START);
    assert(!strcmp(test.accepted[0],"Start here"));
    mp_keyboard_destroy(kb);
}
