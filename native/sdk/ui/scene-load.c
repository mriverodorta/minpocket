/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "scene-internal.h"
#include "../theme-file.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef MP_SCENE_ASSET_ROOT
#define MP_SCENE_ASSET_ROOT "/usr/share/minpocket-themes"
#endif
#ifndef MP_SCENE_USER_ROOT
#define MP_SCENE_USER_ROOT "/media/Data/System/Themes"
#endif
static uint32_t word(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static uint32_t checksum(const unsigned char *p, size_t n) {
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (unsigned b = 0; b < 8; b++)
      c = (c >> 1) ^ ((0u - (c & 1)) & 0xedb88320u);
  }
  return ~c;
}
static int string_ok(const mp_scene_graph *g, unsigned at, unsigned max) {
  return at < g->strings && memchr(g->text + at, 0, g->strings - at) &&
         strlen(g->text + at) <= max;
}
static int identifier(const char *s) {
  if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')))
    return 0;
  for (; *s; s++)
    if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ||
          (*s >= '0' && *s <= '9') || *s == '_' || *s == '-' || *s == '.'))
      return 0;
  return 1;
}
static int color_ok(unsigned c) {
  return c == SC_TRANSPARENT || c < MP_TC_COUNT ||
         ((c & 0xff000000) == SC_LITERAL);
}
int sc_find_screen(const mp_scene_graph *g, const char *name) {
  for (unsigned i = 0; i < g->screens; i++)
    if (!strcmp(sc_text(g, g->screen[i].word[0]), name))
      return (int)i;
  return -1;
}
int sc_find_node(const mp_ui_scene *s, const char *name) {
  if (!s || !s->graph || !name)
    return -1;
  for (unsigned i = 0; i < s->graph->nodes; i++)
    if (s->graph->owner[i] == s->screen &&
        !strcmp(sc_text(s->graph, sc_node(s, i)[SC_ID]), name))
      return (int)i;
  return -1;
}
static int action_ok(const mp_scene_graph *g, unsigned owner, const char *a) {
  if (!strncmp(a, "screen:", 7))
    return sc_find_screen(g, a + 7) >= 0;
  if (!strncmp(a, "focus:", 6)) {
    for (unsigned i = 0; i < g->nodes; i++)
      if (g->owner[i] == owner &&
          !strcmp(sc_text(g, g->node[i].word[SC_ID]), a + 6))
        return !!(g->node[i].word[SC_FLAGS] & SC_FOCUSABLE);
    return 0;
  }
  if (!*a)
    return 1;
  for (; *a; a++)
    if (!((*a >= 'a' && *a <= 'z') || (*a >= 'A' && *a <= 'Z') ||
          (*a >= '0' && *a <= '9') || strchr("_$:.-", *a)))
      return 0;
  return 1;
}
static int graph_valid(mp_scene_graph *g) {
  if (!g->strings || g->text[0] || g->text[g->strings - 1])
    return 0;
  unsigned stack[MP_UI_SCENE_MAX_DEPTH], depth = 0, owner = 0, expanded = 0;
  uint64_t mult[MP_UI_SCENE_MAX_DEPTH];
  for (unsigned i = 0; i < g->nodes; i++) {
    uint32_t *p = g->node[i].word;
    unsigned parent = p[SC_PARENT];
    if (parent == MP_SCENE_NONE) {
      while (depth)
        g->end[stack[--depth]] = i;
      while (owner < g->screens && g->screen[owner].word[1] != i)
        owner++;
      if (owner >= g->screens)
        return 0;
    } else {
      while (depth && stack[depth - 1] != parent)
        g->end[stack[--depth]] = i;
      if (!depth || parent >= i)
        return 0;
    }
    if (depth >= MP_UI_SCENE_MAX_DEPTH)
      return 0;
    uint64_t factor = depth ? mult[depth - 1] : 1;
    if (factor > MP_UI_SCENE_MAX_ELEMENTS ||
        expanded > MP_UI_SCENE_MAX_ELEMENTS - factor)
      return 0;
    expanded += (unsigned)factor;
    uint64_t extra=factor*((p[SC_FLAGS]&SC_BORDER_OUTSIDE?1u:0u)+(p[SC_KIND]==SC_COLUMN&&(p[SC_FLAGS]&SC_FOLLOW)?1u:0u));
    if(extra>MP_UI_SCENE_MAX_ELEMENTS||expanded>MP_UI_SCENE_MAX_ELEMENTS-extra)return 0;
    expanded+=(unsigned)extra;
    if (!p[SC_KIND] || p[SC_KIND] > SC_PRELOAD)
      return 0;
    if (!string_ok(g, p[SC_ID], 63) || !identifier(sc_text(g, p[SC_ID])))
      return 0;
    const unsigned strings[] = {SC_BIND, SC_ACTION, SC_BACK, SC_VISIBLE};
    for (unsigned n = 0; n < sizeof strings / sizeof *strings; n++)
      if (!string_ok(g, p[strings[n]], 95))
        return 0;
    if (!string_ok(g, p[SC_TEXT_VALUE], 1023) ||
        !string_ok(g, p[SC_EMPTY], 1023))
      return 0;
    for (unsigned j = 0; j < i; j++)
      if (!strcmp(sc_text(g, p[SC_ID]), sc_text(g, g->node[j].word[SC_ID])))
        return 0;
    if (p[SC_W_MODE] > SC_PERCENT || p[SC_H_MODE] > SC_PERCENT ||
        p[SC_W] > (p[SC_W_MODE] == SC_PERCENT ? 10000u : 8192u) ||
        p[SC_H] > (p[SC_H_MODE] == SC_PERCENT ? 10000u : 8192u))
      return 0;
    if ((int32_t)p[SC_X] < -8192 || (int32_t)p[SC_X] > 8192 ||
        (int32_t)p[SC_Y] < -8192 || (int32_t)p[SC_Y] > 8192)
      return 0;
    for (unsigned k = SC_PAD_L; k <= SC_GAP; k++)
      if (p[k] > ((p[SC_KIND]==SC_CAROUSEL||p[SC_KIND]==SC_SHELF)&&k==SC_GAP?1920u:512u))
        return 0;
    if (p[SC_ALIGN_X] > 2 || p[SC_ALIGN_Y] > 2 || p[SC_TEXT_ALIGN] > 2 ||
        ((p[SC_KIND]==SC_CAROUSEL||p[SC_KIND]==SC_SHELF||(p[SC_KIND]==SC_COLUMN&&(p[SC_FLAGS]&SC_FOLLOW))) ? p[SC_FONT]>1000 : p[SC_FONT]<8||p[SC_FONT]>112) || p[SC_RADIUS] > 128 ||
        p[SC_BORDER_WIDTH] > 16 || (p[SC_KIND]==SC_SHELF ? (!p[SC_SHELF_WIDTH]||p[SC_SHELF_WIDTH]>1920||!p[SC_SHELF_HEIGHT]||p[SC_SHELF_HEIGHT]>1440||p[SC_SHELF_SCALE]<100||p[SC_SHELF_SCALE]>128||!p[SC_SHELF_SPACING]) : ((p[SC_FLAGS]&SC_LAYER) ? (sc_is_collection(p[SC_KIND])||p[SC_COLUMNS]>30000) : (p[SC_COLUMNS] < 1 || p[SC_COLUMNS] > 8 ||
        p[SC_ROWS] < 1 || p[SC_ROWS] > 12 || p[SC_COLUMNS] * p[SC_ROWS] > 64))) ||
        p[SC_FIT] > ((p[SC_FLAGS]&SC_BG_ALPHA)?255u:3u) || p[SC_FLAGS] > 1048575 || p[SC_ALWAYS] > 15 ||
        p[SC_LINES] < 1 || p[SC_LINES] > 12 || p[SC_FOCUS_W] > 8192 ||
        p[SC_FOCUS_H] > 8192 || p[SC_OPACITY] > 255)
      return 0;
    if(p[SC_KIND]==SC_PRELOAD&&(p[SC_COLUMNS]>8||!p[SC_BIND]))return 0;
    if((p[SC_FLAGS]&SC_LAYER)&&sc_is_collection(p[SC_KIND]))return 0;
    if((p[SC_FLAGS]&SC_LAST_LINE)&&p[SC_KIND]!=SC_TEXT)return 0;
    if((p[SC_FLAGS]&SC_RESERVE_LINES)&&(p[SC_KIND]!=SC_TEXT||p[SC_H_MODE]!=SC_FIT_CONTENT||(p[SC_FLAGS]&SC_LAST_LINE)))return 0;
    if((p[SC_FLAGS]&SC_FIT_ROWS)&&(p[SC_KIND]!=SC_COLLECTION||i+1>=g->nodes||g->node[i+1].word[SC_PARENT]!=i||g->node[i+1].word[SC_H_MODE]!=SC_FIXED||!g->node[i+1].word[SC_H]))return 0;
    if((p[SC_FLAGS]&SC_CURVED)&&(p[SC_KIND]!=SC_IMAGE||p[SC_FADE_L]>90||p[SC_FADE_B]>40))return 0;
    if((p[SC_FLAGS]&SC_OPACITY_BIND)&&!string_ok(g,p[SC_EMPTY],95))return 0;
    if(p[SC_KIND]==SC_CAROUSEL&&
       (p[SC_W_MODE]!=SC_FIXED||p[SC_H_MODE]!=SC_FIXED||!p[SC_W]||!p[SC_H]||
        !p[SC_CAROUSEL_WIDTH]||p[SC_CAROUSEL_WIDTH]>1920||!p[SC_CAROUSEL_HEIGHT]||p[SC_CAROUSEL_HEIGHT]>1440||
        !p[SC_CAROUSEL_SPACING]||
        (p[SC_W]+p[SC_CAROUSEL_WIDTH]+p[SC_CAROUSEL_SPACING]-1)/p[SC_CAROUSEL_SPACING]+1>SC_CAROUSEL_MAX_ITEMS))return 0;
    const unsigned colors[] = {SC_BG, SC_FG, SC_FOCUS_FG, SC_FOCUS_BG,
                               SC_BORDER};
    for (unsigned k = 0; k < 5; k++)
      if (!color_ok(p[colors[k]]))
        return 0;
    for (unsigned k = SC_FADE_L; k <= SC_FADE_B; k++)
      if (p[k] > 100)
        return 0;
    if ((p[SC_FLAGS] & SC_ITEM) && (p[SC_FLAGS] & SC_FOCUSABLE))
      return 0;
    if (depth) {
      const uint32_t *pp = g->node[parent].word;
      int item = !!(pp[SC_FLAGS] & SC_ITEM) || sc_is_collection(pp[SC_KIND]) || pp[SC_KIND]==SC_PRELOAD;
      if (item != !!(p[SC_FLAGS] & SC_ITEM))
        return 0;
      if(pp[SC_KIND]==SC_PRELOAD&&((p[SC_KIND]!=SC_TEXT&&p[SC_KIND]!=SC_IMAGE)||p[SC_W_MODE]!=SC_FIXED||(p[SC_H_MODE]!=SC_FIXED&&!(p[SC_KIND]==SC_TEXT&&p[SC_H_MODE]==SC_FIT_CONTENT))))return 0;
      if (sc_is_collection(p[SC_KIND]) && item)
        return 0;
    } else if (p[SC_FLAGS] & SC_ITEM)
      return 0;
    if (depth && g->node[parent].word[SC_KIND] != SC_COLUMN &&
        g->node[parent].word[SC_KIND] != SC_ROW &&
        g->node[parent].word[SC_KIND] != SC_OVERLAY &&
        g->node[parent].word[SC_KIND] != SC_PANEL &&
        g->node[parent].word[SC_KIND] != SC_BUTTON &&
        !sc_is_collection(g->node[parent].word[SC_KIND])&&g->node[parent].word[SC_KIND]!=SC_PRELOAD)
      return 0;
    g->owner[i] = owner;
    g->end[i] = g->nodes;
    stack[depth] = i;
    mult[depth] =
        factor * ((p[SC_KIND]==SC_CAROUSEL||p[SC_KIND]==SC_SHELF) ? SC_CAROUSEL_MAX_ITEMS : p[SC_KIND] == SC_COLLECTION ? p[SC_COLUMNS] * p[SC_ROWS] : 1);
    if (mult[depth] > MP_UI_SCENE_MAX_ELEMENTS)
      return 0;
    if (sc_is_collection(p[SC_KIND])) {
      uint64_t wrappers =
          factor * ((p[SC_KIND]==SC_CAROUSEL||p[SC_KIND]==SC_SHELF)?SC_CAROUSEL_MAX_ITEMS:2 + p[SC_ROWS] + p[SC_ROWS] * p[SC_COLUMNS]);
      if (wrappers > MP_UI_SCENE_MAX_ELEMENTS ||
          expanded > MP_UI_SCENE_MAX_ELEMENTS - wrappers)
        return 0;
      expanded += (unsigned)wrappers;
    }
    depth++;
  }
  while (depth)
    g->end[stack[--depth]] = g->nodes;
  for (unsigned i = 0; i < g->nodes; i++) {
    const uint32_t *p = g->node[i].word;
    if (!action_ok(g, g->owner[i], sc_text(g, p[SC_ACTION])) ||
        !action_ok(g, g->owner[i], sc_text(g, p[SC_BACK])))
      return 0;
    if ((sc_is_collection(p[SC_KIND])||p[SC_KIND]==SC_PRELOAD) && g->end[i] == i + 1)
      return 0;
    for (unsigned d = SC_UP; d <= SC_RIGHT; d++) {
      unsigned n = p[d];
      if (n < MP_SCENE_NONE - 1 &&
          (n >= g->nodes || g->owner[n] != g->owner[i] ||
           !(g->node[n].word[SC_FLAGS] & SC_FOCUSABLE)))
        return 0;
    }
  }
  for (unsigned i = 0; i < g->screens; i++) {
    const uint32_t *p = g->screen[i].word;
    if (!string_ok(g, p[0], 63) || !identifier(sc_text(g, p[0])) ||
        p[1] >= g->nodes || p[2] >= g->nodes || g->owner[p[1]] != i ||
        g->owner[p[2]] != i || g->node[p[1]].word[SC_PARENT] != MP_SCENE_NONE ||
        !(g->node[p[2]].word[SC_FLAGS] & SC_FOCUSABLE) || !color_ok(p[3]) ||
        p[4] || p[5])
      return 0;
    for (unsigned j = 0; j < i; j++)
      if (!strcmp(sc_text(g, p[0]), sc_text(g, g->screen[j].word[0])))
        return 0;
  }
  return 1;
}
static mp_scene_graph *read_graph(const char *path, struct stat *stamp) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return NULL;
  struct stat st;
  if (fstat(fd, &st) || !mp_theme_file_safe(fd,&st) || st.st_size < 32 ||
      st.st_size > MP_UI_SCENE_MAX_FILE) {
    close(fd);
    return NULL;
  }
  unsigned char *bytes = malloc((size_t)st.st_size);
  if (!bytes) {
    close(fd);
    return NULL;
  }
  size_t at = 0;
  while (at < (size_t)st.st_size) {
    ssize_t n = read(fd, bytes + at, (size_t)st.st_size - at);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      break;
    at += (size_t)n;
  }
  close(fd);
  mp_scene_graph *g = NULL;
  if (at != (size_t)st.st_size || memcmp(bytes, "MPSCENE1", 8) ||
      word(bytes + 8) != 1 || word(bytes + 12) >= MP_THEME_MAX)
    goto done;
  unsigned screens = word(bytes + 16), nodes = word(bytes + 20),
           strings = word(bytes + 24);
  if (!screens || screens > MP_UI_SCENE_MAX_SCREENS || !nodes ||
      nodes > MP_UI_SCENE_MAX_NODES || strings > MP_UI_SCENE_MAX_STRINGS ||
      at != 32 + screens * 24 + nodes * 192 + strings ||
      checksum(bytes + 32, at - 32) != word(bytes + 28))
    goto done;
  g = calloc(1, sizeof *g);
  if (!g)
    goto done;
  g->identity = word(bytes + 12);
  g->screens = screens;
  g->nodes = nodes;
  g->strings = strings;
  at = 32;
  for (unsigned i = 0; i < screens; i++)
    for (unsigned k = 0; k < 6; k++, at += 4)
      g->screen[i].word[k] = word(bytes + at);
  for (unsigned i = 0; i < nodes; i++)
    for (unsigned k = 0; k < 48; k++, at += 4)
      g->node[i].word[k] = word(bytes + at);
  memcpy(g->text, bytes + at, strings);
  if (!graph_valid(g)) {
    free(g);
    g = NULL;
  } else if (stamp)
    *stamp = st;
done:
  free(bytes);
  if (!g)
    errno = EINVAL;
  return g;
}
mp_ui_scene *mp_ui_scene_create(void) {
  mp_ui_scene *s = calloc(1, sizeof *s);
  if (s)
    s->theme = MP_SCENE_NONE;
  if(s)s->animate=1;
  return s;
}
void mp_ui_scene_destroy(mp_ui_scene *s) {
  if (!s)
    return;
  sc_preparation_destroy(s);
  mp_ui_document_destroy(s->document);
  sc_assets_clear(s);
  free(s->frame);
  free(s->graph);
  free(s);
}
int mp_ui_scene_validate(const char *path) {
  mp_scene_graph *g = read_graph(path, NULL);
  if (!g)
    return -1;
  free(g);
  return 0;
}
static int replace(mp_ui_scene *s, const char *path, unsigned identity) {
  struct stat st;
  mp_scene_graph *g = read_graph(path, &st);
  if (!g || (identity < MP_THEME_MAX && g->identity != identity)) {
    free(g);
    snprintf(s->error, sizeof s->error,
             "Theme layout failed validation. Keeping the last valid layout.");
    return -1;
  }
  int view = sc_find_screen(
      g, s->requested[0] ? s->requested : sc_text(g, g->screen[0].word[0]));
  if (view < 0) {
    free(g);
    snprintf(s->error, sizeof s->error,
             "Theme layout does not provide this screen.");
    return -1;
  }
  char focus[64] = "";
  if (s->graph && s->focus < s->graph->nodes)
    snprintf(focus, sizeof focus, "%s",
             sc_text(s->graph, sc_node(s, s->focus)[SC_ID]));
  sc_assets_clear(s);
  free(s->graph);
  s->graph = g;
  s->screen = (unsigned)view;
  s->focus = g->screen[view].word[2];
  int keep = sc_find_node(s, focus);
  if (keep >= 0)
    s->focus = (unsigned)keep;
  s->motion_ready = 0;memset(s->carousel,0,sizeof s->carousel);memset(s->shelf,0,sizeof s->shelf);
  s->history_count = 0;
  s->revision++;
  s->stamp = st;
  snprintf(s->path, sizeof s->path, "%s", path);
  s->error[0] = 0;
  memset(s->visible, 0, sizeof s->visible);
  memset(s->bounds, 0, sizeof s->bounds);
  return 0;
}
int mp_ui_scene_load(mp_ui_scene *s, const char *path) {
  if (!s || !path || strlen(path) >= sizeof s->path)
    return -1;
  return replace(s, path, MP_SCENE_NONE);
}
int mp_ui_scene_screen(mp_ui_scene *s, const char *name) {
  if (!s || !name || strlen(name) > 63)
    return -1;
  snprintf(s->requested, sizeof s->requested, "%s", name);
  if (!s->graph)
    return -1;
  int n = sc_find_screen(s->graph, name);
  if (n < 0)
    return -1;
  if (s->screen != (unsigned)n) {
    s->screen = (unsigned)n;
    s->focus = s->graph->screen[n].word[2];
    s->history_count = 0;
    memset(s->visible, 0, sizeof s->visible);
  }
  return 0;
}
int mp_ui_scene_sync(mp_ui_scene *s, uint64_t now) {
  if (!s)
    return -1;
  unsigned id = mp_theme_get()->id;
  if (s->graph && s->theme == id && now < s->next_sync)
    return 0;
  s->next_sync = now + 250;
  char path[512];
  struct stat st;
  snprintf(path, sizeof path, MP_SCENE_USER_ROOT "/%u/layout.mpl", id);
  if (lstat(path, &st)) {
    snprintf(path, sizeof path, MP_SCENE_ASSET_ROOT "/%u.mpl", id);
    if (lstat(path, &st)) {
      if (!s->graph)
        snprintf(s->error, sizeof s->error,
                 "No declarative layout is installed for this screen.");
      return -1;
    }
  }
  if (s->graph && s->theme == id && !strcmp(s->path, path) &&
      s->stamp.st_ino == st.st_ino &&
      s->stamp.st_mtim.tv_sec == st.st_mtim.tv_sec &&
      s->stamp.st_mtim.tv_nsec == st.st_mtim.tv_nsec &&
      s->stamp.st_size == st.st_size)
    return 0;
  if (replace(s, path, id))
    return -1;
  s->theme = id;
  return 1;
}
const char *mp_ui_scene_current_screen(const mp_ui_scene *s) {
  return s && s->graph ? sc_text(s->graph, s->graph->screen[s->screen].word[0])
                       : "";
}
uint64_t mp_ui_scene_revision(const mp_ui_scene *s) {
  return s ? s->revision : 0;
}
const char *mp_ui_scene_error(const mp_ui_scene *s) {
  return s ? s->error : "No scene";
}
int mp_ui_scene_focus(mp_ui_scene *s, const char *id) {
  int n = sc_find_node(s, id);
  if (n < 0 || !(sc_node(s, (unsigned)n)[SC_FLAGS] & SC_FOCUSABLE))
    return -1;
  s->focus = (unsigned)n;
  return 0;
}
int mp_ui_scene_focus_source(mp_ui_scene *s, const char *source) {
  if (!s || !s->graph || !source)
    return -1;
  for (unsigned i = 0; i < s->graph->nodes; i++)
    if (s->graph->owner[i] == s->screen &&
        (sc_node(s, i)[SC_FLAGS] & SC_FOCUSABLE) &&
        !strcmp(sc_text(s->graph, sc_node(s, i)[SC_BIND]), source)) {
      s->focus = i;
      return 0;
    }
  return -1;
}
const char *mp_ui_scene_focused_source(const mp_ui_scene *s) {
  return s && s->graph && s->focus < s->graph->nodes
             ? sc_text(s->graph, sc_node(s, s->focus)[SC_BIND])
             : "";
}
int mp_ui_scene_bounds(const mp_ui_scene *s, const char *id, mp_ui_bounds *b) {
  int n = sc_find_node(s, id);
  if (n < 0 || !b || !s->visible[n])
    return -1;
  *b = s->bounds[n];
  return 0;
}
