/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-keyboard.h"
#include "../include/minpocket-controls.h"
#include <linux/input.h>
static int key(int code)
{
 switch(mp_ui_controls_code((unsigned)code)){
 case KEY_LEFT:return MP_KB_LEFT;case KEY_RIGHT:return MP_KB_RIGHT;
 case KEY_UP:return MP_KB_UP;case KEY_DOWN:return MP_KB_DOWN;
 case BTN_EAST:return MP_KB_A;case BTN_SOUTH:return MP_KB_B;
 case BTN_NORTH:return MP_KB_X;case BTN_WEST:return MP_KB_Y;
 case BTN_TL:return MP_KB_L;case BTN_TR:return MP_KB_R;
 case BTN_TL2:return MP_KB_L2;case BTN_TR2:return MP_KB_R2;
 case BTN_SELECT:return MP_KB_SELECT;case BTN_START:return MP_KB_START;
 default:return -1;
 }
}
bool mp_keyboard_handle_event(mp_keyboard *keyboard,const mp_event *event,uint64_t now)
{
 if(!mp_keyboard_active(keyboard)||!event)return false;
 if(event->type==MP_EVENT_FOCUS&&!event->a){mp_keyboard_suspend(keyboard);return true;}
 if(event->type!=MP_EVENT_INPUT||event->a!=EV_KEY)return false;
 if(event->c==0||event->c==1){int mapped=key(event->b);if(mapped>=0)mp_keyboard_input(keyboard,mapped,event->c==1,now);}
 return true;
}
