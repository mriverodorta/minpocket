/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SDK_UI_H
#define MINPOCKET_SDK_UI_H
#include "minpocket-controls.h"
#include "minpocket.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MP_UI_ABI 1u
#define MP_UI_MAX_COLUMNS 16u

typedef struct mp_ui_list mp_ui_list;
typedef struct mp_ui_overlays mp_ui_overlays;
typedef struct { int x, y, width, height; } mp_ui_bounds;
/* Row-major opaque 0x00RRGGBB. Stride counts pixels. */
typedef struct {
    uint32_t *pixels;
    unsigned width, height, stride;
} mp_ui_surface;
typedef struct {
    uint32_t background, panel, text, muted, disabled, focus, focused_row, divider, danger;
} mp_ui_theme;

enum mp_ui_alignment { MP_UI_LEFT, MP_UI_CENTER, MP_UI_RIGHT };
enum mp_ui_cell_kind { MP_UI_TEXT, MP_UI_ICON };
enum mp_ui_input_key {
    MP_UI_KEY_NONE, MP_UI_KEY_UP, MP_UI_KEY_DOWN, MP_UI_KEY_LEFT, MP_UI_KEY_RIGHT,
    MP_UI_KEY_ACCEPT, MP_UI_KEY_BACK, MP_UI_KEY_TOGGLE, MP_UI_KEY_MENU
};
enum mp_ui_result_kind {
    MP_UI_IGNORED, MP_UI_HANDLED, MP_UI_ACTIVATE, MP_UI_CANCEL, MP_UI_TOGGLED, MP_UI_MENU
};
enum mp_ui_row_flag { MP_UI_ROW_DISABLED = 1, MP_UI_ROW_MARKED = 2 };

typedef struct {
    enum mp_ui_result_kind kind;
    size_t row; /* SIZE_MAX for a result without a row. */
    uint32_t action; /* App-defined ID for menu and confirmation actions. */
} mp_ui_result;
typedef struct {
    const char *title; /* Optional. Omit all titles to hide the header. */
    unsigned width; /* Fixed pixels if nonzero. Otherwise use weight. */
    unsigned weight;
    enum mp_ui_alignment align;
} mp_ui_column;
typedef struct {
    enum mp_ui_cell_kind kind;
    const char *text;
    /* Row-major, one alpha byte per pixel. The runtime tints it to match text. */
    const uint8_t *mask;
    unsigned width, height, stride;
} mp_ui_cell;
typedef struct {
    unsigned flags;
    mp_ui_cell cells[MP_UI_MAX_COLUMNS];
} mp_ui_row;
typedef int (*mp_ui_row_source)(void *data, size_t index, mp_ui_row *row);

typedef struct {
    const mp_ui_column *columns;
    unsigned column_count, row_height;
    mp_ui_row_source row;
    void *data;
    const char *empty_text;
} mp_ui_list_config;

typedef struct {
    uint32_t id;
    const char *label;
    unsigned disabled;
} mp_ui_menu_item;
typedef struct {
    const char *title, *message, *accept, *cancel;
    uint32_t action;
    unsigned destructive;
} mp_ui_confirmation;

/* Draw a centered dialog over the current frame. Route modal input here first.
 * A, X and B map to accept, alternate and back. A NULL label disables its key. */
typedef struct {
    const char *title, *message, *accept, *alternate, *back;
} mp_ui_action_dialog;
enum mp_ui_dialog_action {
    MP_UI_DIALOG_NONE, MP_UI_DIALOG_ACCEPT, MP_UI_DIALOG_ALTERNATE, MP_UI_DIALOG_BACK
};
enum mp_ui_dialog_action mp_ui_action_dialog_key(const mp_ui_action_dialog *dialog,
                                                 enum mp_ui_input_key key);
void mp_ui_action_dialog_draw(const mp_ui_action_dialog *dialog, const mp_ui_surface *surface,
                              const mp_ui_theme *theme);
/* Blur the current frame before drawing the panel. Use 0 to disable blur.
 * Radius is in pixels, capped at 16. Redraw the backdrop before each call. */
void mp_ui_action_dialog_draw_backdrop(const mp_ui_action_dialog *dialog,
                                       const mp_ui_surface *surface, const mp_ui_theme *theme,
                                       unsigned blur_radius);

/* Task switcher modal (UI 1.22.0-r1): a centered panel like the action dialog with one small icon per open
 * application in a row, the selected one framed and its title below. Draw it over the current frame (blur the
 * backdrop first if wanted). Left/Up and Right/Down move with wraparound, A switches, B goes back, X closes the
 * selected task when it is closable. A NULL label hides that legend and disables its key. Icons are borrowed. */
/* XRGB: 0x00RRGGBB. RGBA: 0xRRGGBBAA. ARGB: 0xAARRGGBB (MPART3 app artwork, UI 1.23). */
enum mp_ui_icon_format { MP_UI_ICON_XRGB, MP_UI_ICON_RGBA, MP_UI_ICON_ARGB }; /* 0x00RRGGBB opaque; 0xRRGGBBAA */
typedef struct {
    const char *title;
    const uint32_t *icon; /* NULL draws the title's initial. At most 1024x1024; fitted into 56x56. */
    unsigned icon_width, icon_height;
    enum mp_ui_icon_format icon_format;
    unsigned closable;
} mp_ui_task;
typedef struct {
    const char *title; /* Panel title, or NULL. */
    const mp_ui_task *tasks;
    unsigned count, selected;
    const char *accept, *back, *close;
} mp_ui_task_switcher;
enum mp_ui_task_action {
    MP_UI_TASK_NONE, MP_UI_TASK_MOVED, MP_UI_TASK_SWITCH, MP_UI_TASK_BACK, MP_UI_TASK_CLOSE,
    MP_UI_TASK_STOP, MP_UI_TASK_FORCE /* task manager only (UI 1.24) */
};
/* Updates selected on MOVED. SWITCH and CLOSE refer to the selected task. */
enum mp_ui_task_action mp_ui_task_switcher_key(mp_ui_task_switcher *switcher, enum mp_ui_input_key key);
void mp_ui_task_switcher_draw(const mp_ui_task_switcher *switcher, const mp_ui_surface *surface,
                              const mp_ui_theme *theme);

/* Task manager (UI 1.24, T109): the task switcher with per-task state for closing apps and background jobs.
 * Under the icon row it shows the selected task's status line. X asks the selected task to close, Y stops its
 * background job (MP_UI_KEY_MENU) and SELECT+X force-closes it once the system allows that (for example after a
 * close request went unanswered for 30 seconds). Each legend appears only when the selected task allows it. */
typedef struct {
    const char *status;  /* Short state of the selected task, shown after its name: "Scraper (45%)". NULL: none. */
    const char *accept;  /* Replaces the switcher's accept label for this task ("Open"); "" hides A. NULL keeps it. */
    unsigned can_stop;   /* Y stops this task's background job. */
    unsigned can_force;  /* SELECT+X force-closes this task. */
} mp_ui_task_detail;
typedef struct {
    mp_ui_task_switcher switcher;
    const mp_ui_task_detail *details; /* switcher.count entries, or NULL (then it behaves like the switcher). */
    const char *stop, *force;          /* Y and SELECT+X labels; NULL hides them and disables those keys. */
} mp_ui_task_manager;
/* select_held: SELECT is down, which turns X into force close (and only that). */
enum mp_ui_task_action mp_ui_task_manager_key(mp_ui_task_manager *manager, enum mp_ui_input_key key, int select_held);
void mp_ui_task_manager_draw(const mp_ui_task_manager *manager, const mp_ui_surface *surface,
                             const mp_ui_theme *theme);

/* Charging screen (UI 1.29, T131): a full-screen, input-free status screen for when the device cannot start yet,
 * such as a battery too low to boot or a power chip that does not answer. An animated pixel battery over a title,
 * a status line and a small diagnostics line, centred. The caller owns the text and decides when to leave.
 * It draws everything from code (built-in font and theme), so it also works before any storage is mounted. */
typedef struct {
    const char *title;  /* "Charging", "Battery too low to start". Required. */
    const char *status; /* The caller's line, e.g. "3.45 V · charging · next check in 23 s". NULL: none. */
    const char *detail; /* Small diagnostics line, e.g. "Power chip: not responding". NULL: none. */
    int level;          /* Known charge 0-100 (fills that many of the five segments); < 0 unknown (empty). */
    int charging;       /* Non-zero: the segments above the level fill in turn. Zero: the battery blinks in danger. */
} mp_ui_charging_screen;
/* Draws the whole surface for time now_ms (any monotonic milliseconds). Returns the milliseconds until the picture
 * changes (draw again then, or earlier when the text changes); 0 when nothing was drawn (invalid arguments). */
unsigned mp_ui_charging_screen_draw(const mp_ui_charging_screen *screen, const mp_ui_surface *surface,
                                    const mp_ui_theme *theme, uint64_t now_ms);

uint32_t mp_ui_abi(void);
mp_ui_theme mp_ui_default_theme(void);
enum mp_ui_input_key mp_ui_input(const mp_event *event);

/* Copy configuration and column descriptors. Borrow their strings and provider.
 * Row contents must stay valid until the next provider call. A nonzero provider
 * result skips that row. All calls belong to the app's UI thread. */
mp_ui_list *mp_ui_list_open(const mp_ui_list_config *config);
void mp_ui_list_close(mp_ui_list *list);
void mp_ui_list_count(mp_ui_list *list, size_t count);
size_t mp_ui_list_focused(const mp_ui_list *list);
int mp_ui_list_focus(mp_ui_list *list, size_t row);
mp_ui_result mp_ui_list_key(mp_ui_list *list, enum mp_ui_input_key key);
void mp_ui_list_draw(mp_ui_list *list, const mp_ui_surface *surface, mp_ui_bounds bounds,
                     const mp_ui_theme *theme, int focused);
/* Returns 0 if the requested row is outside the last drawn viewport. */
int mp_ui_list_row_bounds(const mp_ui_list *list, size_t row, mp_ui_bounds *bounds);

/* One stack per app screen. Draw after the app's content and route input here first.
 * A drawer borrows its list. Menus copy item descriptors. Dialogs copy their
 * configuration. Labels remain borrowed until their overlay closes. */
mp_ui_overlays *mp_ui_overlays_open(void);
void mp_ui_overlays_close(mp_ui_overlays *overlays);
int mp_ui_overlays_active(const mp_ui_overlays *overlays);
int mp_ui_drawer_open(mp_ui_overlays *overlays, const char *title, unsigned width,
                      enum mp_ui_alignment edge, mp_ui_list *list);
int mp_ui_menu_open(mp_ui_overlays *overlays, mp_ui_bounds anchor,
                    const mp_ui_menu_item *items, size_t count);
int mp_ui_confirmation_open(mp_ui_overlays *overlays, const mp_ui_confirmation *config);
void mp_ui_overlay_dismiss(mp_ui_overlays *overlays);
mp_ui_result mp_ui_overlay_key(mp_ui_overlays *overlays, enum mp_ui_input_key key);
void mp_ui_overlay_draw(mp_ui_overlays *overlays, const mp_ui_surface *surface,
                        const mp_ui_theme *theme);

#ifdef __cplusplus
}
#endif
#endif
