/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_UI_PERFORMANCE_H
#define MP_UI_PERFORMANCE_H
/* Prepare the idle worker only after both confirmed boot refreshes. */
void mp_ui_performance_prepare(void);
void mp_ui_performance_hint(void);
/* A renewed350ms lease at the shared CPU policy maximum during application
 * startup. Thermal limits stay active. Release only after restored scanout,
 * fallback, timeout or supervisor loss. */
void mp_ui_performance_startup_hint(void);
void mp_ui_performance_idle(void);
int mp_ui_performance_worker(void);
#endif
