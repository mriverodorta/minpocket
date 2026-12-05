/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared renderer for built-in and host-compiled theme resources. */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef MP_STYLE_ASSET_ROOT
#define MP_STYLE_ASSET_ROOT "/usr/share/minpocket"
#endif
#ifndef MP_STYLE_POLICY_PATH
#define MP_STYLE_POLICY_PATH MP_STYLE_PATH
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "vendor/stb/stb_truetype.h"
#pragma GCC diagnostic pop
#include "button-prompts-extended.h"
#include "pixelarticons-font.generated.h"
#define mp_icon_font_folder mp_legacy_fm_folder
#define mp_icon_font_file mp_legacy_fm_file
#include "apps/file-manager/icons.h"
#undef mp_icon_font_folder
#undef mp_icon_font_file
#include "icons/identities.generated.h"
#if defined(__ELF__)
#define MP_RENDER_API __attribute__((visibility("protected")))
#else
#define MP_RENDER_API
#endif
enum { FONT_CACHE_ENTRIES = 512, FONT_CACHE_BYTES = 1024 * 1024 };
static pthread_mutex_t style_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned style_font, style_icons, style_explicit;
static _Atomic uint64_t style_generation = 1, style_next_read;
static const char *const font_names[] = {"Monogram",  "Inter",
                                         "Roboto",    "Source Sans 3",
                                         "Noto Sans", "Be Vietnam Pro"};
static const char *const icon_names[] = {"Pixelarticons", "Lucide",
                                         "Material Symbols Rounded", "Phosphor",
                                         "Tabler"};
static const char *const font_files[] = {
    "", "inter", "roboto", "source-sans-3", "noto-sans", "be-vietnam-pro"};
static const char *const icon_files[] = {"", "lucide", "material", "phosphor",
                                         "tabler"};
struct face {
  unsigned char *mapping;
  size_t length;
  stbtt_fontinfo info;
  int cap;
};
struct pack {
  unsigned char *mapping;
  size_t length;
};
static struct face faces[MP_STYLE_FONT_MAX];
static struct pack packs[MP_STYLE_ICON_MAX];
struct font_glyph {
  uint32_t cp;
  unsigned height;
  int glyph, w, h, x, y;
  float advance;
  unsigned char *alpha;
  uint64_t age;
};
static struct font_glyph font_cache[FONT_CACHE_ENTRIES];
static uint64_t font_age;
static size_t font_bytes;
static uint64_t style_now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t))
    return 0;
  return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static unsigned be16(const unsigned char *p) {
  return (unsigned)p[0] * 256 + p[1];
}
static uint32_t be32(const unsigned char *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}
static uint32_t le32(const unsigned char *p) {
  return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 |
         p[0];
}
static unsigned char *style_map(const char *path, size_t *length) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return NULL;
  struct stat st;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (st.st_mode & 0022) ||
      st.st_size < 16 || st.st_size > 4 * 1024 * 1024) {
    close(fd);
    errno = EINVAL;
    return NULL;
  }
  void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if (p == MAP_FAILED)
    return NULL;
  *length = (size_t)st.st_size;
  return p;
}
#include "style-resources.inc"
#include "font-resource-check.inc"
static int load_face(unsigned id) {
  if (!id || faces[id].mapping)
    return 0;
  char path[256];
  if(id<MP_STYLE_FONT_COUNT)snprintf(path, sizeof path, MP_STYLE_ASSET_ROOT "/fonts/%s.ttf",font_files[id]);
  size_t n;
  unsigned char *p = id>=MP_STYLE_FONT_COUNT?resource_map(id,0,&n):style_map(path, &n);
  if (!p)
    return -1;
  int ok = n >= 12 && (be32(p) == 0x00010000 || be32(p) == 0x4f54544f);
  unsigned tables = ok ? be16(p + 4) : 0;
  ok = ok && tables && tables <= 256 && 12 + 16 * tables <= n;
  uint32_t sum = 0;
  for (size_t i = 0; i < n; i += 4) {
    uint32_t word = 0;
    for (unsigned k = 0; k < 4; k++)
      word = (word << 8) | (i + k < n ? p[i + k] : 0);
    sum += word;
  }
  ok = ok && sum == UINT32_C(0xb1b0afba);
  for (unsigned i = 0; ok && i < tables; i++) {
    const unsigned char *t = p + 12 + i * 16;
    uint32_t off = be32(t + 8), len = be32(t + 12);
    if (off > n || len > n - off)
      ok = 0;
  }
  unsigned units=0;
  if(ok && id>=MP_STYLE_FONT_COUNT)ok=font_resource_safe(p,n,&units);
  struct face f = {.mapping = p, .length = n};
  if (ok)
    ok = stbtt_InitFont(&f.info, p, 0);
  if (ok) {
    int x0, y0, x1, y1;
    ok = stbtt_GetCodepointBox(&f.info, 'H', &x0, &y0, &x1, &y1);
    f.cap = y1 - y0;
    ok = ok && f.cap > 0;
    if(id>=MP_STYLE_FONT_COUNT)ok=ok&&(unsigned)f.cap*4>=units&&(unsigned)f.cap<=units*2;
  }
  if (!ok) {
    munmap(p, n);
    errno = EINVAL;
    return -1;
  }
  faces[id] = f;
  return 0;
}
static int load_pack(unsigned id) {
  if (!id || packs[id].mapping)
    return 0;
  char path[256];
  if(id<MP_STYLE_ICON_COUNT)snprintf(path, sizeof path, MP_STYLE_ASSET_ROOT "/icons/%s.mpi",icon_files[id]);
  size_t n;
  unsigned char *p = id>=MP_STYLE_ICON_COUNT?resource_map(id,1,&n):style_map(path, &n);
  if (!p)
    return -1;
  if (n != 16 + (size_t)MP_ICON_COUNT * (32 * 32 + 48 * 48) ||
      memcmp(p, "MPICON1\0", 8) || le32(p + 8) != MP_ICON_COUNT ||
      le32(p + 12) != 1) {
    munmap(p, n);
    errno = EINVAL;
    return -1;
  }
  packs[id] = (struct pack){p, n};
  return 0;
}
static void clear_font_cache(void) {
  for (unsigned i = 0; i < FONT_CACHE_ENTRIES; i++) {
    free(font_cache[i].alpha);
    font_cache[i] = (struct font_glyph){0};
  }
  font_bytes = 0;
}
static int select_style(unsigned font, unsigned icons) {
  if (font >= MP_STYLE_FONT_MAX || icons >= MP_STYLE_ICON_MAX) {
    errno = EINVAL;
    return -1;
  }
  pthread_mutex_lock(&style_lock);
  int new_custom=font>=MP_STYLE_FONT_COUNT&&!faces[font].mapping;
  if (load_face(font) || load_pack(icons)) {
    if(new_custom&&faces[font].mapping){munmap(faces[font].mapping,faces[font].length);faces[font]=(struct face){0};}
    pthread_mutex_unlock(&style_lock);
    return -1;
  }
  if (style_font != font || style_icons != icons) {
    if (style_font != font){
      clear_font_cache();
      if(style_font>=MP_STYLE_FONT_COUNT && faces[style_font].mapping){munmap(faces[style_font].mapping,faces[style_font].length);faces[style_font]=(struct face){0};}
    }
    style_font = font;
    style_icons = icons;
    style_generation++;
  }
  pthread_mutex_unlock(&style_lock);
  return 0;
}
MP_RENDER_API int mp_style_configure(unsigned font, unsigned icons) {
  int rc = select_style(font, icons);
  if (!rc)
    style_explicit = 1;
  return rc;
}
MP_RENDER_API int mp_style_refresh(void) {
  if (style_explicit)
    return 0;
  uint64_t now = style_now(), next = atomic_load(&style_next_read);
  if (now < next)
    return 0;
  atomic_store(&style_next_read, now + 250);
  int fd = open(MP_STYLE_POLICY_PATH, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return 0;
  struct stat st;
  char text[65] = {0};
  ssize_t n = -1;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 &&
      !(st.st_mode & 0022) && st.st_size > 0 && st.st_size < 65)
    n = read(fd, text, 64);
  close(fd);
  unsigned version, font, icons;
  char extra;
  if (n <= 0 ||
      sscanf(text, "%u %u %u %c", &version, &font, &icons, &extra) != 3 ||
      version != 1)
    return 0;
  uint64_t generation = style_generation;
  if (select_style(font, icons))
    return 0;
  return generation != style_generation;
}
MP_RENDER_API mp_style_selection mp_style_get(void) {
  (void)mp_style_refresh();
  pthread_mutex_lock(&style_lock);
  mp_style_selection s = {style_font, style_icons, style_generation};
  pthread_mutex_unlock(&style_lock);
  return s;
}
MP_RENDER_API const char *mp_style_font_name(unsigned id) {
  if(id<MP_STYLE_FONT_COUNT)return font_names[id];
  if(id>=MP_STYLE_FONT_MAX)return font_names[0];
  pthread_mutex_lock(&style_lock);resource_scan();const char *name=resource_fonts[id-MP_STYLE_FONT_COUNT].installed?resource_fonts[id-MP_STYLE_FONT_COUNT].name:font_names[0];pthread_mutex_unlock(&style_lock);return name;
}
MP_RENDER_API const char *mp_style_icon_name(unsigned id) {
  if(id<MP_STYLE_ICON_COUNT)return icon_names[id];
  if(id>=MP_STYLE_ICON_MAX)return icon_names[0];
  pthread_mutex_lock(&style_lock);resource_scan();const char *name=resource_icons[id-MP_STYLE_ICON_COUNT].installed?resource_icons[id-MP_STYLE_ICON_COUNT].name:icon_names[0];pthread_mutex_unlock(&style_lock);return name;
}
MP_RENDER_API mp_style_cache_info mp_style_cache(void) {
  pthread_mutex_lock(&style_lock);
  unsigned n = 0;
  for (unsigned i = 0; i < FONT_CACHE_ENTRIES; i++)
    n += font_cache[i].height != 0;
  mp_style_cache_info s = {font_bytes, FONT_CACHE_BYTES, n};
  pthread_mutex_unlock(&style_lock);
  return s;
}
static struct font_glyph *cache_slot(void) {
  struct font_glyph *slot = &font_cache[0];
  for (unsigned i = 1; i < FONT_CACHE_ENTRIES; i++)
    if (font_cache[i].age < slot->age)
      slot = &font_cache[i];
  return slot;
}
static void evict_glyph(struct font_glyph *g) {
  if (g->alpha) {
    font_bytes -= (size_t)g->w * g->h;
    free(g->alpha);
  }
  *g = (struct font_glyph){0};
}
static struct font_glyph *get_font_glyph(uint32_t cp, unsigned height) {
  for (unsigned i = 0; i < FONT_CACHE_ENTRIES; i++)
    if (font_cache[i].height == height && font_cache[i].cp == cp) {
      font_cache[i].age = ++font_age;
      return &font_cache[i];
    }
  struct face *face = &faces[style_font];
  int fallback = 0, glyph = stbtt_FindGlyphIndex(&face->info, (int)cp);
  if (!glyph && style_font != MP_STYLE_INTER && !load_face(MP_STYLE_INTER)) {
    face = &faces[MP_STYLE_INTER];
    glyph = stbtt_FindGlyphIndex(&face->info, (int)cp);
    fallback = 1;
  }
  struct font_glyph value = {
      .cp = cp, .height = height, .glyph = glyph, .age = ++font_age};
  if (glyph) {
    float scale = (float)height / face->cap;
    int advance, lsb;
    stbtt_GetGlyphHMetrics(&face->info, glyph, &advance, &lsb);
    value.advance = advance * scale;
    if (fallback)
      value.glyph = -1;
    value.alpha = stbtt_GetGlyphBitmap(&face->info, scale, scale, glyph,
                                       &value.w, &value.h, &value.x, &value.y);
  } else {
    /* Keep every existing Monogram character available in every text face. */
    int above = (MP_FONT_CAP_TOP * (int)height + 6) / 7,
        below = ((MP_FONT_ROWS - MP_FONT_CAP_TOP) * (int)height + 6) / 7;
    value.w = (int)height;
    value.h = above + below;
    value.y = -(int)height - above;
    value.glyph = -1;
    value.advance = (float)((6 * height + 3) / 7);
    value.alpha = calloc((size_t)value.w, value.h);
    if (value.alpha) {
      const uint8_t *rows = mp_font_glyph(cp);
      for (int dy = -above; dy < below; dy++) {
        int scaled = dy * 7,
            row = MP_FONT_CAP_TOP +
                  (scaled < 0 ? -((-scaled + (int)height - 1) / (int)height)
                              : scaled / (int)height);
        for (unsigned x = 0; x < height; x++)
          if (row >= 0 && row < 12 && (rows[row] & (1u << (x * 7 / height))))
            value.alpha[(dy + above) * height + x] = 255;
      }
    }
  }
  size_t bytes = (size_t)value.w * value.h;
  if (bytes > FONT_CACHE_BYTES || (!value.alpha && bytes)) {
    free(value.alpha);
    return NULL;
  }
  struct font_glyph *slot = cache_slot();
  evict_glyph(slot);
  while (font_bytes + bytes > FONT_CACHE_BYTES) {
    struct font_glyph *old = cache_slot();
    if (!old->height)
      break;
    evict_glyph(old);
  }
  /* Empty entries sort first, so select an occupied LRU for byte-budget
   * eviction. */
  while (font_bytes + bytes > FONT_CACHE_BYTES) {
    struct font_glyph *old = NULL;
    for (unsigned i = 0; i < FONT_CACHE_ENTRIES; i++)
      if (font_cache[i].height && (!old || font_cache[i].age < old->age))
        old = &font_cache[i];
    if (!old) {
      free(value.alpha);
      return NULL;
    }
    evict_glyph(old);
  }
  *slot = value;
  font_bytes += bytes;
  return slot;
}
static unsigned smooth_width(const char *text, unsigned height) {
  if (!text || !height || height > 112)
    return 0;
  pthread_mutex_lock(&style_lock);
  if (!style_font) {
    pthread_mutex_unlock(&style_lock);
    return pixel_mp_font_width_px(text, height);
  }
  struct face *face = &faces[style_font];
  float pen = 0;
  int right = 0, previous = 0;
  while (*text) {
    struct font_glyph *g = get_font_glyph(next_codepoint(&text), height);
    if (!g)
      break;
    if (previous > 0 && g->glyph > 0)
      pen += stbtt_GetGlyphKernAdvance(&face->info, previous, g->glyph) *
             (float)height / face->cap;
    if (pen > (float)(UINT_MAX - 4096)) {
      pthread_mutex_unlock(&style_lock);
      return UINT_MAX;
    }
    int64_t edge = (int64_t)lroundf(pen) + g->x + g->w;
    if (edge > right)
      right = edge > INT_MAX ? INT_MAX : (int)edge;
    pen += g->advance;
    previous = g->glyph;
  }
  unsigned width = pen >= UINT_MAX ? UINT_MAX : (unsigned)ceilf(pen);
  if (right > 0 && (unsigned)right > width)
    width = (unsigned)right;
  pthread_mutex_unlock(&style_lock);
  return width;
}
static void smooth_draw(const struct mp_font_surface *s, int x, int y,
                        unsigned height, const char *text, uint32_t color,
                        unsigned alpha) {
  if (!s || !s->pixels || !text || !height || height > 112 || !alpha)
    return;
  pthread_mutex_lock(&style_lock);
  if (!style_font) {
    pthread_mutex_unlock(&style_lock);
    pixel_mp_font_draw_px_alpha(s, x, y, height, text, color, alpha);
    return;
  }
  struct face *face = &faces[style_font];
  float pen = 0;
  int previous = 0;
  while (*text) {
    struct font_glyph *g = get_font_glyph(next_codepoint(&text), height);
    if (!g)
      break;
    if (previous > 0 && g->glyph > 0)
      pen += stbtt_GetGlyphKernAdvance(&face->info, previous, g->glyph) *
             (float)height / face->cap;
    if (pen > UINT_MAX - 4096)
      break;
    int64_t gx = (int64_t)x + lroundf(pen) + g->x,
            gy = (int64_t)y + height + g->y;
    for (int row = 0; row < g->h; row++) {
      int64_t py = gy + row;
      if (py < 0 || py >= s->height)
        continue;
      for (int col = 0; col < g->w; col++) {
        int64_t px = gx + col;
        if (px < 0 || px >= s->width)
          continue;
        unsigned a = (g->alpha[row * g->w + col] * alpha + 127) / 255;
        if (a) {
          uint32_t *p = s->pixels + (ptrdiff_t)px * s->x_stride +
                        (ptrdiff_t)py * s->y_stride;
          *p = a == 255 ? color : mp_pixel_blend(*p, color, a);
        }
      }
    }
    pen += g->advance;
    previous = g->glyph;
  }
  pthread_mutex_unlock(&style_lock);
}
static int smooth_active(void) {
  (void)mp_style_refresh();
  return atomic_load(&style_font) != 0;
}
MP_RENDER_API unsigned mp_font_width(const char *s, unsigned scale) {
  return smooth_active()
             ? (scale && scale <= 8 ? smooth_width(s, scale * 7) : 0)
             : pixel_mp_font_width(s, scale);
}
MP_RENDER_API unsigned mp_font_width_px(const char *s, unsigned height) {
  return smooth_active() ? smooth_width(s, height)
                         : pixel_mp_font_width_px(s, height);
}
MP_RENDER_API unsigned mp_font_line_height_px(unsigned height) {
  return pixel_mp_font_line_height_px(height);
}
MP_RENDER_API void mp_font_draw(const struct mp_font_surface *s, int x, int y,
                                unsigned scale, const char *text,
                                uint32_t color) {
  if (smooth_active()) {
    if (scale && scale <= 8)
      smooth_draw(s, x, y, scale * 7, text, color, 255);
  } else
    pixel_mp_font_draw(s, x, y, scale, text, color);
}
MP_RENDER_API void mp_font_draw_px(const struct mp_font_surface *s, int x,
                                   int y, unsigned height, const char *text,
                                   uint32_t color) {
  if (smooth_active())
    smooth_draw(s, x, y, height, text, color, 255);
  else
    pixel_mp_font_draw_px(s, x, y, height, text, color);
}
MP_RENDER_API void mp_font_draw_px_alpha(const struct mp_font_surface *s, int x,
                                         int y, unsigned height,
                                         const char *text, uint32_t color,
                                         unsigned alpha) {
  if (smooth_active())
    smooth_draw(s, x, y, height, text, color, alpha > 255 ? 255 : alpha);
  else
    pixel_mp_font_draw_px_alpha(s, x, y, height, text, color, alpha);
}
MP_RENDER_API void mp_font_ink_bounds_px(const char *s, unsigned height,
                                         int *top, int *bottom) {
  if (!smooth_active()) {
    pixel_mp_font_ink_bounds_px(s, height, top, bottom);
    return;
  }
  *top = *bottom = 0;
  if (!s || !height || height > 112)
    return;
  int found = 0;
  pthread_mutex_lock(&style_lock);
  if (!style_font) {
    pthread_mutex_unlock(&style_lock);
    pixel_mp_font_ink_bounds_px(s, height, top, bottom);
    return;
  }
  while (*s) {
    struct font_glyph *g = get_font_glyph(next_codepoint(&s), height);
    if (g && g->w && g->h) {
      int t = (int)height + g->y, b = t + g->h;
      if (!found || t < *top)
        *top = t;
      if (!found || b > *bottom)
        *bottom = b;
      found = 1;
    }
  }
  pthread_mutex_unlock(&style_lock);
}
static const uint8_t *const pixel_icons[] = {
    mp_icon_font_search,
    mp_icon_font_home,
    mp_icon_font_book_open,
    mp_icon_font_star,
    mp_icon_font_bookmark,
    mp_icon_font_compass,
    mp_icon_font_volume_2,
    mp_icon_font_wifi,
    mp_icon_font_gamepad,
    mp_icon_font_folder,
    mp_icon_font_globe,
    mp_icon_font_clock,
    mp_icon_font_grid_3x3,
    mp_icon_font_sliders,
    mp_icon_font_album,
    mp_icon_font_deno,
    mp_icon_font_tools,
    mp_icon_font_sliders_vertical,
    mp_icon_font_monitor,
    mp_icon_font_power,
    mp_legacy_fm_file,
    mp_icon_font_mp1_button_a_outline,
    mp_icon_font_mp1_button_b_outline,
    mp_icon_font_mp1_button_x_outline,
    mp_icon_font_mp1_button_y_outline,
    mp_icon_font_mp1_button_left_outline,
    mp_icon_font_mp1_button_right_outline,
    mp_icon_font_mp1_button_function_outline,
    mp_icon_font_mp1_button_l1_outline,
    mp_icon_font_mp1_button_r1_outline,
    mp_icon_font_mp1_button_l2_outline,
    mp_icon_font_mp1_button_r2_outline,
    mp_icon_font_mp1_button_select_outline,
    mp_icon_font_mp1_button_start_outline};
MP_RENDER_API const uint8_t *mp_style_icon(enum mp_style_glyph id,
                                           unsigned edge) {
  if ((unsigned)id >= MP_ICON_COUNT || (edge != 32 && edge != 48))
    return NULL;
  (void)mp_style_refresh();
  unsigned family = style_icons;
  if (!family)
    return edge == 32 && (unsigned)id < sizeof pixel_icons / sizeof *pixel_icons
               ? pixel_icons[id]
               : NULL;
  pthread_mutex_lock(&style_lock);
  const uint8_t *p = packs[family].mapping;
  const uint8_t *mask = p ? p + 16 +
                                (edge == 48 ? MP_ICON_COUNT * 32 * 32 : 0) +
                                (unsigned)id * edge * edge
                          : NULL;
  pthread_mutex_unlock(&style_lock);
  return mask;
}
MP_RENDER_API const uint8_t *mp_style_resolve_icon(const uint8_t *mask) {
  if (!mask)
    return NULL;
  (void)mp_style_refresh();
  if (!style_icons)
    return mask;
  /* Packs stay mapped; a returned mask remains safe across a style switch. */
  pthread_mutex_lock(&style_lock);
  for (unsigned f = 1; f < MP_STYLE_ICON_MAX; f++)
    if (packs[f].mapping && (uintptr_t)mask >= (uintptr_t)packs[f].mapping &&
        (uintptr_t)mask < (uintptr_t)packs[f].mapping + packs[f].length) {
      pthread_mutex_unlock(&style_lock);
      return mask;
    }
  pthread_mutex_unlock(&style_lock);
  uint64_t hash = UINT64_C(14695981039346656037);
  for (unsigned i = 0; i < 32 * 32; i++)
    hash = (hash ^ mask[i]) * UINT64_C(1099511628211);
  for (unsigned i = 0;
       i < sizeof mp_icon_identities / sizeof *mp_icon_identities; i++)
    if (mp_icon_identities[i].hash == hash) {
      const uint8_t *p =
          mp_style_icon((enum mp_style_glyph)mp_icon_identities[i].id, 32);
      return p ? p : mask;
    }
  return mask;
}
