/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_COMPONENTS_H
#define MINPOCKET_COMPONENTS_H
#include "minpocket-layout.h"
#include "minpocket-motion.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Shared native component state. No file, device, session or application logic. */
enum { MP_UI_WORKSPACE_CATEGORIES=16,MP_UI_WORKSPACE_ROWS=16,MP_UI_WORKSPACE_VISIBLE=9 };
enum mp_ui_setting_kind { MP_UI_SETTING_READ,MP_UI_SETTING_SLIDER,MP_UI_SETTING_SWITCH,MP_UI_SETTING_CHOICE,MP_UI_SETTING_OPEN,MP_UI_SETTING_ADVANCED,MP_UI_SETTING_CONFIRM,MP_UI_SETTING_DISABLED_SWITCH,MP_UI_SETTING_DISABLED_SLIDER };
static inline int mp_ui_setting_disabled(enum mp_ui_setting_kind kind){return kind==MP_UI_SETTING_DISABLED_SWITCH||kind==MP_UI_SETTING_DISABLED_SLIDER;}
enum mp_ui_workspace_key { MP_UI_WORKSPACE_UP,MP_UI_WORKSPACE_DOWN,MP_UI_WORKSPACE_LEFT,MP_UI_WORKSPACE_RIGHT,MP_UI_WORKSPACE_ACCEPT,MP_UI_WORKSPACE_BACK,MP_UI_WORKSPACE_INFO };
enum mp_ui_workspace_modal { MP_UI_WORKSPACE_NO_MODAL,MP_UI_WORKSPACE_INFO_MODAL,MP_UI_WORKSPACE_CHOICE_MODAL,MP_UI_WORKSPACE_PREVIEW_MODAL,MP_UI_WORKSPACE_SLIDER_MODAL,MP_UI_WORKSPACE_CONFIRM_MODAL };
typedef struct { const char *label;int value; } mp_ui_choice;
typedef struct { const char *label,*info;const uint8_t *icon; } mp_ui_category;
struct mp_ui_setting_row {
 const char *label,*info;enum mp_ui_setting_kind kind;uint32_t action;
 int value,minimum,maximum,step;char text[128];
 const mp_ui_choice *choices;unsigned choice_count;
 const char *confirm_title,*confirm_message,*confirm_accept;
};
typedef unsigned (*mp_ui_settings_source)(void *data,unsigned category,int advanced,struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS]);
typedef struct {
 const char *title;const uint32_t *brand_rgba;unsigned brand_width,brand_height;
 const mp_ui_category *categories;unsigned category_count;
 mp_ui_settings_source rows;void *data;uint32_t exit_action;
} mp_ui_workspace_config;
typedef struct { uint32_t background,panel,text,muted,accent,divider,track,recess; } mp_ui_component_theme;
typedef struct { uint32_t *pixels;unsigned width,height;ptrdiff_t x_stride,y_stride; } mp_ui_canvas;
/* Public motion value. All times are monotonic milliseconds. */
typedef struct mp_ui_motion mp_ui_component_motion;
struct mp_ui_workspace {
 unsigned category,selected[MP_UI_WORKSPACE_CATEGORIES][2],scroll[MP_UI_WORKSPACE_CATEGORIES][2];
 int categories,advanced,rail_px;mp_ui_component_motion rail;
 enum mp_ui_workspace_modal modal;unsigned choice;uint32_t choice_action;
 uint64_t preview_until,now_ms;int previous_value,pending_value,edit_value,edit_min,edit_max,edit_step;
 char info_title[96],info_body[160],preview_title[96],accept_label[32];
 uint32_t dialog_cancel_action;
 int repeat_active,repeat_key;uint64_t repeat_due;
 mp_ui_bounds info_box;unsigned info_lines;
 uint32_t preview_cancel_action,preview_keep_action;
 mp_ui_choice modal_choices[MP_UI_WORKSPACE_ROWS];unsigned modal_choice_count;
};
typedef struct { uint32_t action;int value; } mp_ui_component_event;
void mp_ui_workspace_init(struct mp_ui_workspace *);
int mp_ui_workspace_tick(struct mp_ui_workspace *,uint64_t now,int animate);
unsigned mp_ui_workspace_wait(const struct mp_ui_workspace *,uint64_t now);
const char *mp_ui_workspace_info(const struct mp_ui_workspace *,const mp_ui_workspace_config *);
mp_ui_component_event mp_ui_workspace_key(struct mp_ui_workspace *,const mp_ui_workspace_config *,enum mp_ui_workspace_key,uint64_t now);
void mp_ui_workspace_preview(struct mp_ui_workspace *,const char *title,int previous,int next,uint32_t cancel_action,uint32_t keep_action,uint64_t now);
/* Theme defaults match the approved MinPocket workspace. Canvas supports normal
 * app surfaces and rotated scanout without an intermediate framebuffer. */
mp_ui_component_theme mp_ui_component_default_theme(void);
int mp_ui_workspace_draw(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_ui_component_theme *,const mp_ui_canvas *);
/* Optional borrowed annotations. RGB colors use 0xRRGGBB; zero uses muted text.
 * Row annotations sit before switch inputs. The footer never receives focus.
 * Existing workspace structures and the original draw API retain their ABI. */
typedef struct { const char *text;uint32_t color,selected_color; } mp_ui_workspace_note;
typedef struct { mp_ui_workspace_note rows[MP_UI_WORKSPACE_ROWS],footer; } mp_ui_workspace_notes;
int mp_ui_workspace_draw_noted(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_workspace_notes *);
/* Optional page title for a named subpage; existing workspace ABI is unchanged. */
int mp_ui_workspace_draw_page(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_workspace_notes *,const char *page_title);
/* Optional borrowed value/choice glyphs. A non-NULL mask replaces that text
 * value. Masks use the same 32x32 coverage format as controller legends. */
typedef struct { const uint8_t *rows[MP_UI_WORKSPACE_ROWS],*choices[MP_UI_WORKSPACE_ROWS]; } mp_ui_workspace_glyphs;
int mp_ui_workspace_draw_glyphs(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_workspace_notes *,const char *page_title,const mp_ui_workspace_glyphs *);
/* Optional Y action for an open choice. Returns the highlighted choice value
 * without committing or closing. Pass the same borrowed action to key/input
 * and draw. NULL/zero/empty label disables it; existing structures keep ABI. */
typedef struct {uint32_t action;const char *label;} mp_ui_choice_action;
mp_ui_component_event mp_ui_workspace_key_choice_action(struct mp_ui_workspace *,const mp_ui_workspace_config *,enum mp_ui_workspace_key,uint64_t now,const mp_ui_choice_action *);
mp_ui_component_event mp_ui_workspace_input_choice_action(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_event *,uint64_t now,const mp_ui_choice_action *);
int mp_ui_workspace_draw_choice_action(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_workspace_notes *,const char *page_title,const mp_ui_workspace_glyphs *,const mp_ui_choice_action *);
int mp_ui_workspace_row_top(unsigned visible_index);
int mp_ui_workspace_category_top(unsigned category,unsigned count);
/* Standalone dialog uses the identical modal engine used by the workspace.
 * Labels in choices remain borrowed until close; other strings are copied. */
typedef struct { struct mp_ui_workspace state; } mp_ui_dialog;
typedef struct {
 enum mp_ui_workspace_modal kind;
 const char *title,*message,*accept;
 const mp_ui_choice *choices;unsigned choice_count;
 int value,minimum,maximum,step;
 uint32_t accept_action,cancel_action;
} mp_ui_dialog_config;
int mp_ui_dialog_open(mp_ui_dialog *,const mp_ui_dialog_config *);
mp_ui_component_event mp_ui_dialog_key(mp_ui_dialog *,enum mp_ui_workspace_key,uint64_t now);
int mp_ui_dialog_draw(mp_ui_dialog *,const mp_ui_component_theme *,const mp_ui_canvas *);
int mp_ui_dialog_active(const mp_ui_dialog *);
mp_ui_component_event mp_ui_dialog_key_choice_action(mp_ui_dialog *,enum mp_ui_workspace_key,uint64_t now,const mp_ui_choice_action *);
mp_ui_component_event mp_ui_dialog_input_choice_action(mp_ui_dialog *,const mp_event *,uint64_t now,const mp_ui_choice_action *);
int mp_ui_dialog_draw_choice_action(mp_ui_dialog *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_choice_action *);
/* Apps can pass SDK events directly. The SDK owns direction hold/release
 * timing (400/80ms), ignores duplicate repeats, and cancels on focus/modal loss.
 * OS consumers with managed input may use workspace_key instead. */
mp_ui_component_event mp_ui_workspace_input(struct mp_ui_workspace *,const mp_ui_workspace_config *,const mp_event *,uint64_t now);
int mp_ui_workspace_update(struct mp_ui_workspace *,const mp_ui_workspace_config *,uint64_t now,mp_ui_component_event *);
mp_ui_component_event mp_ui_dialog_input(mp_ui_dialog *,const mp_event *,uint64_t now);
int mp_ui_dialog_update(mp_ui_dialog *,uint64_t now,mp_ui_component_event *);
unsigned mp_ui_dialog_wait(const mp_ui_dialog *,uint64_t now);
int mp_ui_workspace_draw_overlays(struct mp_ui_workspace *,const mp_ui_component_theme *,const mp_ui_canvas *,const mp_ui_workspace_glyphs *,const mp_ui_choice_action *);
int mp_ui_setting_paint(const mp_ui_canvas *,mp_ui_bounds,const struct mp_ui_setting_row *,const mp_ui_component_theme *,int active,const mp_ui_workspace_note *,const uint8_t *value_glyph);
#ifdef __cplusplus
}
#endif
#endif
