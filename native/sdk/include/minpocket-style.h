/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SDK_STYLE_H
#define MINPOCKET_SDK_STYLE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MP_STYLE_PATH "/run/minpocket-style"
enum mp_style_font {
  MP_STYLE_MONOGRAM,
  MP_STYLE_INTER,
  MP_STYLE_ROBOTO,
  MP_STYLE_SOURCE_SANS,
  MP_STYLE_NOTO_SANS,
  MP_STYLE_BE_VIETNAM,
  MP_STYLE_FONT_COUNT
};
enum mp_style_icons {
  MP_STYLE_PIXELARTICONS,
  MP_STYLE_LUCIDE,
  MP_STYLE_MATERIAL,
  MP_STYLE_PHOSPHOR,
  MP_STYLE_TABLER,
  MP_STYLE_ICON_COUNT
};
/* Built-in IDs above never change. Each theme reserves two resource slots.
 * Stable IDs survive catalog ordering and allow fonts/icons from other packs. */
enum { MP_STYLE_RESOURCE_SLOTS=2, MP_STYLE_FONT_MAX=38, MP_STYLE_ICON_MAX=37 };
unsigned mp_style_font_count(void);
unsigned mp_style_icon_count(void);
/* Return an installed stable ID, or UINT32_MAX for an invalid catalog index.
 * Catalog discovery is lazy. Hosts must call these after boot milestones. */
unsigned mp_style_font_at(unsigned index);
unsigned mp_style_icon_at(unsigned index);
typedef struct {
  unsigned font, icons;
  uint64_t generation;
} mp_style_selection;
enum mp_style_glyph {
  MP_ICON_SEARCH,
  MP_ICON_HOME,
  MP_ICON_BOOK_OPEN,
  MP_ICON_STAR,
  MP_ICON_BOOKMARK,
  MP_ICON_COMPASS,
  MP_ICON_VOLUME,
  MP_ICON_WIFI,
  MP_ICON_GAMEPAD,
  MP_ICON_FOLDER,
  MP_ICON_GLOBE,
  MP_ICON_CLOCK,
  MP_ICON_GRID,
  MP_ICON_SLIDERS,
  MP_ICON_ALBUM,
  MP_ICON_DISCOVERY,
  MP_ICON_TOOLS,
  MP_ICON_SLIDERS_VERTICAL,
  MP_ICON_MONITOR,
  MP_ICON_POWER,
  MP_ICON_FILE,
  MP_ICON_BUTTON_A,
  MP_ICON_BUTTON_B,
  MP_ICON_BUTTON_X,
  MP_ICON_BUTTON_Y,
  MP_ICON_BUTTON_LEFT,
  MP_ICON_BUTTON_RIGHT,
  MP_ICON_BUTTON_FUNCTION,
  MP_ICON_BUTTON_L1,
  MP_ICON_BUTTON_R1,
  MP_ICON_BUTTON_L2,
  MP_ICON_BUTTON_R2,
  MP_ICON_BUTTON_SELECT,
  MP_ICON_BUTTON_START,
  MP_ICON_BATTERY_EMPTY,
  MP_ICON_BATTERY_1,
  MP_ICON_BATTERY_2,
  MP_ICON_BATTERY_3,
  MP_ICON_WIFI_OFFLINE,
  MP_ICON_WIFI_0,
  MP_ICON_WIFI_1,
  MP_ICON_WIFI_2,
  MP_ICON_WIFI_3,
  MP_ICON_TASK,
  MP_ICON_DOWNLOAD,
  MP_ICON_ALERT,
  MP_ICON_COUNT
};
/* SDK consumers follow the root-published style. Refresh is bounded to 250ms.
 * Generation changes require repainting the screen and cached text layouts. */
mp_style_selection mp_style_get(void);
int mp_style_refresh(void);
const char *mp_style_font_name(unsigned);
const char *mp_style_icon_name(unsigned);
/* OS/test hosts configure after the initial boot frames. A failed asset load
 * leaves the previous style intact. Configure(0,0) is allocation/I/O free. */
int mp_style_configure(unsigned font, unsigned icons);
/* Coverage is 32x32 or 48x48. Returned immutable masks remain valid for the
 * process lifetime. State glyphs can return NULL in pixel mode; colored pixel
 * tray hosts retain their existing renderer. */
const uint8_t *mp_style_icon(enum mp_style_glyph, unsigned edge);
/* Compatibility bridge for existing immutable 32x32 SDK glyph arrays. */
const uint8_t *mp_style_resolve_icon(const uint8_t *pixel_mask);
typedef struct {
  size_t bytes, limit;
  unsigned entries;
} mp_style_cache_info;
mp_style_cache_info mp_style_cache(void);
#ifdef __cplusplus
}
#endif
#endif
