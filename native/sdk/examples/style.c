/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket.h"
#include "minpocket-font.h"
#include "minpocket-style.h"
/* Custom clients discard cached measurements on MP_EVENT_STYLE. Shared
 * workspaces and keyboards already use this same renderer and icon resolver. */
int example_style_event(const mp_event *event)
{return event && event->type==MP_EVENT_STYLE;}
unsigned example_label_width(const char *label)
{return mp_font_width_px(label,24);}
const uint8_t *example_folder_icon(void)
{return mp_style_icon(MP_ICON_FOLDER,32);}
