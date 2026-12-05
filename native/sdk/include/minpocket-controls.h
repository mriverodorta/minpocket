/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_CONTROLS_H
#define MINPOCKET_CONTROLS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MP_UI_CONTROLS_PATH "/run/minpocket-controls"
typedef struct { int confirm_b;unsigned delay_ms,interval_ms; } mp_ui_control_policy;
static inline mp_ui_control_policy mp_ui_controls_normalize(mp_ui_control_policy p)
{
 if(p.confirm_b!=0&&p.confirm_b!=1)p.confirm_b=0;
 if(p.delay_ms<400||p.delay_ms>1000||p.delay_ms%100)p.delay_ms=400;
 if(p.interval_ms<50||p.interval_ms>150||p.interval_ms%10)p.interval_ms=80;
 return p;
}
/* Explicit configuration for the OS, examples and tests. Independent apps
 * automatically follow the published system policy, at most 250ms later. */
void mp_ui_controls_configure(mp_ui_control_policy);
mp_ui_control_policy mp_ui_controls_policy(void);
/* Physical A/B to logical A-confirm/B-back; all other codes pass through. */
unsigned mp_ui_controls_code(unsigned physical_code);
const uint8_t *mp_ui_controls_confirm_glyph(void);
const uint8_t *mp_ui_controls_back_glyph(void);
const char *mp_ui_controls_confirm_label(void);
const char *mp_ui_controls_back_label(void);
#ifdef __cplusplus
}
#endif
#endif
