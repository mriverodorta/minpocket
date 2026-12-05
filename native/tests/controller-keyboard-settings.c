/* SPDX-License-Identifier: GPL-2.0-only */
#include "controller-catalog.h"
#include "sdk/include/minpocket-keyboard-settings.h"
#include "keyboard-policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned permutations;
static void permutation(mp_keyboard_settings *p,unsigned at,unsigned used)
{
 if(at==MP_KS_COUNT){unsigned packed=mp_keyboard_settings_encode(p);mp_keyboard_settings q;assert(mp_keyboard_policy_valid((int)packed)&&!mp_keyboard_settings_decode(packed,&q)&&!memcmp(p,&q,sizeof q));int seen=0;for(unsigned i=0;i<MP_KS_COUNT;i++){int physical[]={MP_KB_X,MP_KB_Y,MP_KB_L,MP_KB_R,MP_KB_L2,MP_KB_R2,MP_KB_START};int logical=mp_keyboard_settings_key(&q,physical[i]);assert(logical>=0&&logical<MP_KB_KEY_COUNT&&!(seen&(1<<logical)));seen|=1<<logical;assert(mp_keyboard_shortcut_glyph(&q,i));assert(*mp_keyboard_shortcut_label(&q,i));}permutations++;return;}
 for(unsigned i=0;i<MP_KS_COUNT;i++)if(!(used&(1u<<i))){p->button[at]=i;permutation(p,at+1,used|(1u<<i));}
}
int main(void)
{
 mp_keyboard_settings p;permutation(&p,0,0);assert(permutations==5040);assert(!mp_keyboard_settings_decode(MP_KEYBOARD_BINDINGS_DEFAULT,&p));for(unsigned i=0;i<MP_KS_COUNT;i++)assert(p.button[i]==i);
 assert(mp_keyboard_settings_decode(0,&p)&&!mp_keyboard_policy_valid(0));assert(mp_keyboard_settings_decode(823543,&p));
 unsigned swapped=mp_keyboard_settings_swap(MP_KEYBOARD_BINDINGS_DEFAULT,MP_KS_DELETE,5);assert(!mp_keyboard_settings_decode(swapped,&p)&&p.button[MP_KS_DELETE]==5&&p.button[MP_KS_SPACE]==0);assert(!strcmp(mp_keyboard_shortcut_label(&p,MP_KS_DELETE),"R2"));assert(mp_keyboard_settings_key(&p,MP_KB_SELECT)==MP_KB_SELECT&&mp_keyboard_settings_key(&p,MP_KB_A)==MP_KB_A);
 struct mp_controller_order order={0};mp_controller_info devices[3]={{.id="builtin-mp1",.name="MP1 controls"},{.id="usb-test-1",.name="Synthetic USB",.transport=MP_CONTROLLER_USB},{.id="bt-test-1",.name="Synthetic Bluetooth",.transport=MP_CONTROLLER_BLUETOOTH}},rows[8];
 assert(mp_controller_ordered(&order,devices,3,rows)==3);assert(!mp_controller_move(&order,devices,3,"bt-test-1",1));assert(mp_controller_ordered(&order,devices,3,rows)==3&&!strcmp(rows[0].id,"bt-test-1")&&!strcmp(rows[2].id,"builtin-mp1"));
 assert(mp_controller_ordered(&order,devices,2,rows)==2&&!strcmp(rows[0].id,"usb-test-1")&&rows[1].player==2);
 assert(!mp_controller_move(&order,devices,2,"builtin-mp1",1));assert(mp_controller_ordered(&order,devices,3,rows)==3&&!strcmp(rows[0].id,"bt-test-1")&&!strcmp(rows[1].id,"builtin-mp1"));
 assert(mp_controller_move(&order,devices,2,"missing",1)&&mp_controller_move(&order,devices,2,"builtin-mp1",3));assert(!mp_controller_id_valid("../unsafe")&&!mp_controller_id_valid("line\nbreak"));
 puts("Keyboard settings: all 5040 binding permutations, swaps, defaults and reserved keys passed. Controller order: stable identities, swaps and reconnect passed.");return 0;
}
