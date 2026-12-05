/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCENE_INTERNAL_H
#define MP_SCENE_INTERNAL_H
#include "scene-format.h"
#include <sys/stat.h>
typedef struct {
  unsigned identity, screens, nodes, strings;
  mp_scene_screen screen[MP_UI_SCENE_MAX_SCREENS];
  mp_scene_node node[MP_UI_SCENE_MAX_NODES];
  unsigned end[MP_UI_SCENE_MAX_NODES], owner[MP_UI_SCENE_MAX_NODES];
  char text[MP_UI_SCENE_MAX_STRINGS];
} mp_scene_graph;
typedef struct {
  unsigned node, kind;
  mp_ui_scene_value value;
  int active;unsigned opacity;
  const char *source;unsigned index; /* model lookup used for value (live redraws resolve it again) */
  char text[1024];
} mp_scene_paint;
struct mp_ui_scene {
  struct mp_scene_preparation *preparation;
  struct mp_scene_asset {
    char name[64];
    uint32_t *pixels;
    unsigned width, height, format, bytes, pinned;
    uint64_t age,raster_age,generation,content_id;
    uint32_t *raster_rgb;unsigned char *raster_alpha;
    struct mp_scene_raster_run {uint16_t end,alpha;} *raster_runs;
    unsigned *raster_columns,raster_bytes;
    unsigned raster_w,raster_h,raster_sx,raster_sy,raster_sw,raster_sh;
  } asset[32];
  struct mp_scene_carousel {
    struct mp_ui_motion motion;
    unsigned ready, selected, count;
    int offset;
  } carousel[MP_UI_SCENE_MAX_NODES];
  struct mp_scene_shelf {
    struct mp_ui_motion scroll;
    struct {unsigned index;int used,value;struct mp_ui_motion motion;} focus[16];
    unsigned ready,selected,count,focused;int offset;
  } shelf[MP_UI_SCENE_MAX_NODES];
  struct {unsigned selected,ready;int direction;} preload[MP_UI_SCENE_MAX_NODES];
  unsigned inherited_layer;unsigned inherited_opacity;int item_growth;unsigned item_index;
  uint64_t motion_now;int animate;
  uint32_t *frame;size_t frame_pixels;
  unsigned sample_x[8192],sample_y[8192];
  unsigned raster_bytes;uint64_t raster_clock;
  unsigned asset_bytes;uint64_t asset_clock;
  mp_scene_graph *graph;
  mp_ui_document *document;
  unsigned screen, focus, history[16], history_focus[16], history_count;
  mp_ui_bounds bounds[MP_UI_SCENE_MAX_NODES];
  unsigned visible[MP_UI_SCENE_MAX_NODES], render_id[MP_UI_SCENE_MAX_NODES];
  mp_scene_paint paint[MP_UI_SCENE_MAX_ELEMENTS];
  unsigned paint_count, emitted;
  uint64_t revision, next_sync;
  unsigned theme;
  struct mp_ui_motion size_motion[MP_UI_SCENE_MAX_NODES][2];
  int size_value[MP_UI_SCENE_MAX_NODES][2], motion_ready;
  uint64_t motion_next;
  /* The last accelerated draw can be replayed with new live images (mp_ui_scene_draw_live). */
  int live_ready;uint64_t live_revision;unsigned live_screen;
  unsigned width, height;
  const mp_ui_scene_model *model;
  char requested[64], path[512], error[160];
  struct stat stamp;
};
static inline const char *sc_text(const mp_scene_graph *g, unsigned off) {
  return g->text + off;
}
static inline const uint32_t *sc_node(const mp_ui_scene *s, unsigned n) {
  return s->graph->node[n].word;
}
void sc_carousel_observe(mp_ui_scene *,unsigned,unsigned,unsigned);
void sc_carousel_select(mp_ui_scene *,unsigned,unsigned,unsigned,unsigned,int);
int sc_carousel_tick(mp_ui_scene *,unsigned,struct mp_ui_clock *);
int sc_descendant(const mp_ui_scene *, unsigned);
void sc_raster_clear(mp_ui_scene *,unsigned);
int sc_raster_image(mp_ui_scene *,const mp_ui_canvas *,mp_ui_bounds,const mp_ui_scene_image *,unsigned,unsigned,unsigned,unsigned);
int sc_asset(mp_ui_scene *, const char *, mp_ui_scene_value *);
void sc_assets_clear(mp_ui_scene *);
int sc_resolve(mp_ui_scene *, const mp_ui_scene_model *, const char *,
               const char *, unsigned, mp_ui_scene_value *);
int sc_node_visible(mp_ui_scene *, const mp_ui_scene_model *, unsigned,
                    const char *, unsigned);
void sc_paint(const mp_ui_canvas *, mp_ui_bounds, void *, uint32_t, void *);
int sc_find_node(const mp_ui_scene *, const char *);
int sc_find_screen(const mp_scene_graph *, const char *);
int sc_focusable(const mp_ui_scene *, unsigned);
void sc_repair_focus(mp_ui_scene *);
uint32_t sc_color(unsigned, unsigned fallback);
int sc_glyph_render(mp_ui_scene *,const mp_scene_paint *,const uint32_t *,mp_ui_bounds *,uint32_t *);
void sc_stack_observe(mp_ui_scene *,unsigned);
void sc_shelf_observe(mp_ui_scene *,unsigned,unsigned,unsigned,int,int);
int sc_shelf_tick(mp_ui_scene *,unsigned,struct mp_ui_clock *);
void sc_preparation_request(mp_ui_scene *,uint64_t,uint64_t,const uint32_t *,const char *,mp_ui_bounds);
unsigned char *sc_preparation_take(mp_ui_scene *,uint64_t,uint64_t,unsigned *,unsigned *);
void sc_preparation_destroy(mp_ui_scene *);
int sc_shelf_growth(mp_ui_scene *,unsigned,unsigned);
#endif
