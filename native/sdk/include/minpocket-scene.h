/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MINPOCKET_SDK_SCENE_H
#define MINPOCKET_SDK_SCENE_H
#include "minpocket-document.h"
#ifdef __cplusplus
extern "C" {
#endif
#define MP_UI_SCENE_MAX_NODES 256u
#define MP_UI_SCENE_MAX_SCREENS 32u
#define MP_UI_SCENE_MAX_FILE (128u * 1024u)
#define MP_UI_SCENE_MAX_DEPTH 24u
#define MP_UI_SCENE_MAX_ELEMENTS 2048u
#define MP_UI_SCENE_MAX_STRINGS 16384u
#define MP_UI_SCENE_ASSET_BYTES (8u * 1024u * 1024u)
/* Image bindings: asset:<name> loads a theme asset. asset-of:<binding>
 * resolves a model value whose text names that asset. Names cannot contain paths.
 * Cache: 32 entries / 8 MiB; current-frame image pointers remain valid. */
typedef struct mp_ui_scene mp_ui_scene;
enum mp_ui_scene_image_format {
  MP_UI_SCENE_RGB,
  MP_UI_SCENE_RGBA,
  MP_UI_SCENE_INDEXED,
  MP_UI_SCENE_MASK
};
typedef struct {
  const void *pixels;
  const uint32_t *palette;
  unsigned width, height, format;
  ptrdiff_t x_stride, y_stride;
} mp_ui_scene_image;
enum mp_ui_scene_value_flags {
  MP_UI_SCENE_DISABLED = 1,
  MP_UI_SCENE_CHECKED = 2,
  MP_UI_SCENE_IMAGE_SOURCE = 4,
  /* UI1.24+: the image changes every frame (video). Give each frame its own
   * detail; the GPU texture cache keeps only the newest frame of the node. */
  MP_UI_SCENE_IMAGE_LIVE = 8,
  /* UI1.27+: the image is a decoded video frame in a dmabuf (image_dmabuf). */
  MP_UI_SCENE_IMAGE_DMABUF = 16
};
/* UI1.27+: an NV12 frame in a dmabuf, as mp_media_video_latest_dmabuf() returns it (fourcc DRM_FORMAT_NV12,
 * Y plane then interleaved CbCr; matrix 0 = BT.601, 1 = BT.709; full_range 0 = 16-235). */
typedef struct {
  int fd;
  unsigned fourcc, width, height, offset[2], pitch[2], matrix, full_range;
} mp_ui_scene_dmabuf;
typedef struct {
  const char *text, *detail, *action;
  const uint8_t *icon;
  mp_ui_scene_image image;
  int number, minimum, maximum, step;
  unsigned flags, kind;
  const mp_ui_workspace_note *note;
  /* UI1.21+: optional immutable, contiguous source. Set IMAGE_SOURCE and
   * detail to a stable content identity. Borrowed fd/pixels outlive draw;
   * image_offset addresses pixel bytes. CPU fallback still uses pixels. */
  int image_fd;uint64_t image_offset;
  /* UI1.27+: with IMAGE_DMABUF the GPU compositor samples this frame in
   * place (no upload, no conversion); the CPU renderer converts it. Set
   * image.width/height to the frame size and a per-frame detail (as for
   * IMAGE_LIVE); image.pixels may be NULL. Borrowed through draw. */
  mp_ui_scene_dmabuf image_dmabuf;
} mp_ui_scene_value;
/* Borrowed values must remain valid through draw. source/index identify a
 * repeated item; source is NULL for screen-level bindings. Unknown bindings
 * return zero and produce empty content. Model functions never draw widgets. */
typedef struct {
  void *context;
  int (*resolve)(void *, const char *binding, const char *source,
                 unsigned index, mp_ui_scene_value *);
  unsigned (*count)(void *, const char *source);
  unsigned (*selection)(void *, const char *source);
  /* Domain content or an existing SDK component. Canvas is already clipped. */
  void (*component)(void *, const char *binding, const mp_ui_canvas *,
                    mp_ui_bounds);
} mp_ui_scene_model;
enum mp_ui_scene_key {
  MP_UI_SCENE_UP,
  MP_UI_SCENE_DOWN,
  MP_UI_SCENE_LEFT,
  MP_UI_SCENE_RIGHT,
  MP_UI_SCENE_ACCEPT,
  MP_UI_SCENE_BACK
};
typedef struct {
  int handled, selection_changed, focus_changed, value_changed;
  unsigned index;
  int value;
  char source[96], action[96];
} mp_ui_scene_event;
mp_ui_scene *mp_ui_scene_create(void);
void mp_ui_scene_destroy(mp_ui_scene *);
/* Transactional load: invalid replacements retain the complete previous tree.
 */
int mp_ui_scene_load(mp_ui_scene *, const char *path);
int mp_ui_scene_validate(const char *path);
/* Select installed current-theme screen data. All filesystem work is deferred
 * until the host calls this API, after its initial display milestones. Returns
 * 1 on changed data, 0 when unchanged, -1 for unavailable/invalid data. */
int mp_ui_scene_sync(mp_ui_scene *, uint64_t now_ms);
/* Advances shared size and carousel motion. Carousel templates use count and
 * selection callbacks; rapid input preserves current artwork positions.
 * Honor scene_wait() for intermediate frames, including model changes in draw. */
int mp_ui_scene_tick(mp_ui_scene *, uint64_t now_ms, int animate);
unsigned mp_ui_scene_wait(const mp_ui_scene *, uint64_t now_ms);
int mp_ui_scene_screen(mp_ui_scene *, const char *name);
const char *mp_ui_scene_current_screen(const mp_ui_scene *);
uint64_t mp_ui_scene_revision(const mp_ui_scene *);
const char *mp_ui_scene_error(const mp_ui_scene *);
/* UI1.22+: optional lookahead work after frame submission. Never call before
 * the host's display milestones. Work-start budget is capped to8ms; one driver upload can exceed it.
 * Model values live throughout the call. Does not draw, change selection or schedule redraws. */
unsigned mp_ui_scene_prepare(mp_ui_scene *,const mp_ui_scene_model *,unsigned budget_ms);
int mp_ui_scene_draw(mp_ui_scene *, const mp_ui_scene_model *,
                     const mp_ui_canvas *);
/* UI 1.26 (MINPOCKET_UI_1_18): redraws the previous frame when the only change in the model is a new frame in its
 * live images (MP_UI_SCENE_IMAGE_LIVE, for example a playing video). The layout and the GPU command list of the
 * last mp_ui_scene_draw() are reused and only the live images are resolved again, so no layout pass runs. The
 * caller guarantees that nothing else in the model changed since that draw (selection, text, opacity, image size).
 * Returns 0 when drawn, or -1 when a full mp_ui_scene_draw() is needed: no previous accelerated (GPU) frame, a
 * theme, style, screen or revision change, pending motion, or a live image that is gone. */
int mp_ui_scene_draw_live(mp_ui_scene *, const mp_ui_scene_model *,
                          const mp_ui_canvas *);
mp_ui_scene_event mp_ui_scene_input(mp_ui_scene *, const mp_ui_scene_model *,
                                    enum mp_ui_scene_key);
int mp_ui_scene_focus(mp_ui_scene *, const char *node_id);
int mp_ui_scene_focus_source(mp_ui_scene *, const char *source);
const char *mp_ui_scene_focused_source(const mp_ui_scene *);
int mp_ui_scene_bounds(const mp_ui_scene *, const char *node_id,
                       mp_ui_bounds *);
/* Opt-in shared Settings workspace adapter; existing workspace ABI is
 * unchanged. */
mp_ui_component_event mp_ui_workspace_scene_key(
    mp_ui_scene *, struct mp_ui_workspace *, const mp_ui_workspace_config *,
    enum mp_ui_workspace_key, uint64_t, const mp_ui_choice_action *);
int mp_ui_workspace_scene_draw(mp_ui_scene *, struct mp_ui_workspace *,
                               const mp_ui_workspace_config *,
                               const mp_ui_component_theme *,
                               const mp_ui_canvas *,
                               const mp_ui_workspace_notes *, const char *,
                               const mp_ui_workspace_glyphs *,
                               const mp_ui_choice_action *);
#ifdef __cplusplus
}
#endif
/* MP1 privileged DRM canvas providers: lend the next framebuffer target.
 * Call only after initial display milestones; fd is duplicated, never owned.
 * Unsupported hosts/surfaces and unavailable workers retain CPU rendering. */
void mp_ui_scene_dma_target(int fd, unsigned framebuffer, unsigned pitch);

#endif
