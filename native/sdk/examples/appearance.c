/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-appearance.h"
/* Ordinary applications let the SDK read system preferences. OS hosts may
 * configure an explicit policy after their initial display milestones. */
unsigned example_drawer_duration(void)
{return mp_ui_appearance_duration(220,1);}
unsigned example_fade_duration(void)
{return mp_ui_appearance_duration(160,0);}
int example_show_footer(void)
{return mp_ui_button_hints();}
