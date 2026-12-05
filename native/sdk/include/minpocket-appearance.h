/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_APPEARANCE_H
#define MINPOCKET_APPEARANCE_H
#ifdef __cplusplus
extern "C" {
#endif
#define MP_UI_APPEARANCE_PATH "/run/minpocket-appearance"
typedef struct { int animations,reduced_motion,button_hints; } mp_ui_appearance_policy;
/* OS hosts configure explicitly after the boot frames. SDK apps follow the
 * root-published policy automatically, with a bounded 250ms refresh. */
void mp_ui_appearance_configure(mp_ui_appearance_policy);
mp_ui_appearance_policy mp_ui_appearance(void);
/* Spatial transitions stop in Reduced mode. Non-spatial feedback remains. */
unsigned mp_ui_appearance_duration(unsigned milliseconds,int spatial);
int mp_ui_button_hints(void);
#ifdef __cplusplus
}
#endif
#endif
