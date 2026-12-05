/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_KEYBOARD_POLICY_H
#define MP_KEYBOARD_POLICY_H
/* Kept header-only so the small settings helper does not link UI rendering. */
#define MP_KEYBOARD_POLICY_DEFAULT 800667
static inline int mp_keyboard_policy_valid(int packed)
{
 if(packed<0)return 0;
 unsigned value=(unsigned)packed,seen=0;
 for(unsigned i=0;i<7;i++){unsigned n=value%7;value/=7;if(seen&(1u<<n))return 0;seen|=1u<<n;}
 return value==0;
}
#endif
