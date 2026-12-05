/* SPDX-License-Identifier: GPL-2.0-only */
/* OS/session host example. Ordinary apps should use mp_keyboard_attach instead. */
#include "minpocket-keyboard.h"
static const char *accepted(void *context,const char *const *values,unsigned count)
{(void)context;return count==1&&values[0][0]?NULL:"Enter a network name.";}
mp_keyboard *example_os_keyboard(void)
{
 mp_keyboard *keyboard=mp_keyboard_create();if(!keyboard)return NULL;
 const struct mp_keyboard_field field={"Network name","",MP_KEYBOARD_TEXT,false};
 if(!mp_keyboard_open(keyboard,&field,1,"Network","Use",accepted,NULL,NULL)){mp_keyboard_destroy(keyboard);return NULL;}
 return keyboard;
}
/* The session must consume captured events instead of forwarding them to the UI. */
bool example_os_keyboard_event(mp_keyboard *keyboard,const mp_event *event,uint64_t now)
{return mp_keyboard_handle_event(keyboard,event,now);}
int example_os_keyboard_paint(mp_keyboard *keyboard,uint32_t *pixels,ptrdiff_t xs,ptrdiff_t ys,uint64_t now)
{(void)mp_keyboard_tick(keyboard,now);return mp_keyboard_draw_strided(keyboard,pixels,xs,ys);}
