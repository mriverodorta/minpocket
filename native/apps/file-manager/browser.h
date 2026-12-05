// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_FILE_BROWSER_H
#define MP_FILE_BROWSER_H
#include <stdbool.h>
#include <stdint.h>
#include "../../sdk/include/minpocket-keyboard.h"

enum { FM_WIDTH = 960, FM_HEIGHT = 720 };
enum fm_action { FM_UP, FM_DOWN, FM_PREVIOUS, FM_NEXT, FM_OPEN, FM_BACK,
                 FM_STORAGE, FM_ACTIONS, FM_LEFT_PANE, FM_RIGHT_PANE, FM_MARK, FM_EXIT,
                 FM_NAME_LEFT, FM_NAME_RIGHT };
enum { FM_COPY_LIMIT = 32 };
struct fm_copy_request { int source, target; unsigned count; char names[FM_COPY_LIMIT][256]; };
typedef int (*fm_copy_fn)(void *, const struct fm_copy_request *);
struct fm_browser;
/* Storage requests sent to the system (minpocket-library storage). Games is the exFAT games
 * partition; it is mounted read-only at boot and stays writable until File Manager exits. */
enum fm_storage_op { FM_SD2_MOUNT, FM_SD2_EJECT, FM_GAMES_WRITABLE, FM_GAMES_READONLY };
/* games may be NULL (desktop preview, layouts without a games partition). */
struct fm_browser *fm_open(const char *primary, const char *secondary, const char *games);
void fm_close(struct fm_browser *);
mp_keyboard *fm_keyboard(struct fm_browser *);
void fm_keyboard_notices(struct fm_browser *, mp_keyboard_notice_fn, void *);
void fm_storage_handler(struct fm_browser *,int (*request)(void *,enum fm_storage_op),void *);
void fm_storage_result(struct fm_browser *,enum fm_storage_op,int error);
void fm_copy_handler(struct fm_browser *, fm_copy_fn, void *);
bool fm_exit_dialog_open(const struct fm_browser *);
bool fm_set_copy_active(struct fm_browser *, bool active);
int fm_key(struct fm_browser *, enum fm_action);
int fm_render(struct fm_browser *, uint32_t *);
#endif
