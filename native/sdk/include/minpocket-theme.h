/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SDK_THEME_H
#define MINPOCKET_SDK_THEME_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MP_THEME_POLICY_PATH "/run/minpocket-theme"
#define MP_THEME_MAX 16u
enum mp_theme_role {
  MP_TC_BACKGROUND,
  MP_TC_PANEL,
  MP_TC_TEXT,
  MP_TC_MUTED,
  MP_TC_ACCENT,
  MP_TC_FOCUS_BG,
  MP_TC_FOCUS_TEXT,
  MP_TC_SELECTED,
  MP_TC_BORDER,
  MP_TC_TRACK,
  MP_TC_RECESS,
  MP_TC_DISABLED,
  MP_TC_SUCCESS,
  MP_TC_WARNING,
  MP_TC_DANGER,
  MP_TC_TITLE,
  MP_TC_SCRIM,
  MP_TC_STRIPE,
  MP_TC_SURFACE,
  MP_TC_LIGHT,
  MP_TC_SHADOW,
  MP_TC_GRAPH_LINE,
  MP_TC_GRAPH_TRACE,
  MP_TC_INPUT_BG,
  MP_TC_COUNT
};
enum mp_theme_metric {
  MP_TM_HOME_LAYOUT,
  MP_TM_WORKSPACE_RAIL,
  MP_TM_WORKSPACE_MENU,
  MP_TM_WORKSPACE_TOP,
  MP_TM_WORKSPACE_ROW,
  MP_TM_WORKSPACE_GAP,
  MP_TM_WORKSPACE_PAD,
  MP_TM_CORNER,
  MP_TM_APP_COLUMNS,
  MP_TM_APP_GAP,
  MP_TM_CONTENT_INSET,
  MP_TM_FORM_ROW,
  MP_TM_FORM_PAD,
  MP_TM_PANEL_PAD,
  MP_TM_CARD_GAP,
  MP_TM_HOME_COLUMNS,
  MP_TM_HOME_TEXT_WIDTH,
  MP_TM_HEADER_HEIGHT,
  MP_TM_COUNT
};
enum mp_theme_home_layout {
  MP_THEME_SHELVES,
  MP_THEME_COVERS,
  MP_THEME_LIST,
  MP_THEME_GRID
};
typedef struct {
  unsigned id;
  char name[40];
  uint32_t colors[MP_TC_COUNT], metrics[MP_TM_COUNT];
  unsigned recommended_font, recommended_icons;
} mp_theme_profile;
/* Immutable, process-lifetime profiles. Polls the root policy at most every
 * 250ms. A failed load retains the previous effective theme. */
const mp_theme_profile *mp_theme_get(void);
uint64_t mp_theme_generation(void);
uint32_t mp_theme_color(enum mp_theme_role);
unsigned mp_theme_metric(enum mp_theme_metric);
unsigned mp_theme_count(void);
unsigned mp_theme_at(unsigned index);
const char *mp_theme_name(unsigned id);
int mp_theme_refresh(void);
/* OS/test override. Default is allocation/I/O free. Call after the initial
 * display milestones before selecting an optional installed theme. */
int mp_theme_configure(unsigned id);
/* Decode and validate a data-only theme file, without activating it. */
int mp_theme_read_file(const char *path, mp_theme_profile *out);
#ifdef __cplusplus
}
#endif
#endif
