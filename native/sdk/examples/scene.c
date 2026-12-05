/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-controls.h"
#include "minpocket-scene.h"
#include <stdio.h>
#include <string.h>
static unsigned selected;
static const uint32_t carousel_colors[]={0x8c3340,0x397668,0x405f91,0x9a783e,0x77568f};
static unsigned count(void *context, const char *source) {
  (void)context;
  return !strcmp(source, "games") ? 7 : !strcmp(source,"systems") ? 5 : 0;
}
static unsigned selection(void *context, const char *source) {
  (void)context;
  (void)source;
  return selected;
}
static int resolve(void *context, const char *binding, const char *source,
                   unsigned index, mp_ui_scene_value *out) {
  (void)context;
  (void)source;
  (void)index;
  if(!strcmp(binding,"item.image")&&source&&!strcmp(source,"systems")){
    out->image=(mp_ui_scene_image){&carousel_colors[index%5],NULL,1,1,MP_UI_SCENE_RGB,1,1};return 1;
  }
  /* An image bind="asset-of:example.image" uses this checked asset name. */
  if (!strcmp(binding,"example.image")) {out->text="example-cover";return 1;}
  if (!strcmp(binding, "item") || !strcmp(binding, "item.title")) {
    out->text = "Example item";
    out->action = "example.choose";
    return 1;
  }
  return 0;
}
int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: scene-example layout.mpl\n");
    return 2;
  }
  mp_ui_scene *scene = mp_ui_scene_create();
  if (!scene || mp_ui_scene_load(scene, argv[1])) {
    mp_ui_scene_destroy(scene);
    return 1;
  }
  mp_client *client = mp_client_open(0);
  if (!client) {
    mp_ui_scene_destroy(scene);
    return 1;
  }
  mp_ui_scene_model model = {
      .resolve = resolve, .count = count, .selection = selection};
  int dirty = 1, status = 0;
  /* Set live_only when the only model change is a new frame in an MP_UI_SCENE_IMAGE_LIVE image (a video from
   * mp_media_video_latest()); mp_ui_scene_draw_live() then skips the layout pass where the frame was GPU-composed
   * (UI 1.26) and returns -1 everywhere else, so the full draw below always remains the fallback. */
  int live_only = 0;
  for (;;) {
    uint64_t now = mp_client_now_ms();
    dirty |= mp_ui_scene_tick(scene, now, 1);
    if (dirty) {
      uint32_t *pixels = mp_client_begin_frame(client);
      if (pixels) {
        mp_ui_canvas canvas = {pixels, MP_WIDTH, MP_HEIGHT, 1, MP_WIDTH};
        int drawn = live_only && !mp_ui_scene_draw_live(scene, &model, &canvas);
        if ((!drawn && mp_ui_scene_draw(scene, &model, &canvas)) ||
            mp_client_present(client)) {
          status = 1;
          break;
        }
        dirty = live_only = 0;
      }
    }
    unsigned wait = mp_ui_scene_wait(scene, now);
    if (wait > 250)
      wait = 250;
    mp_event event;
    int ready = mp_client_poll(client, &event, wait);
    if (ready < 0) {
      status = 1;
      break;
    }
    if (!ready)
      continue;
    if (event.type == MP_EVENT_QUIT)
      break;
    if (event.type == MP_EVENT_STYLE || event.type == MP_EVENT_THEME ||
        event.type == MP_EVENT_FOCUS)
      dirty = 1;
    if (event.type == MP_EVENT_INPUT && event.a == 1 && event.c == 1) {
      unsigned code = mp_ui_controls_code((unsigned)event.b);
      int key = code == 103   ? MP_UI_SCENE_UP
                : code == 108 ? MP_UI_SCENE_DOWN
                : code == 105 ? MP_UI_SCENE_LEFT
                : code == 106 ? MP_UI_SCENE_RIGHT
                : code == 305 ? MP_UI_SCENE_ACCEPT
                : code == 304 ? MP_UI_SCENE_BACK
                              : -1;
      if (key >= 0) {
        mp_ui_scene_tick(scene,mp_client_now_ms(),1);
        mp_ui_scene_event action =
            mp_ui_scene_input(scene, &model, (enum mp_ui_scene_key)key);
        if (action.selection_changed)
          selected = action.index;
        if (!strcmp(action.action, "example.close")) {
          mp_client_home(client);
          break;
        }
        dirty = 1;
      }
    }
  }
  mp_client_close(client);
  mp_ui_scene_destroy(scene);
  return status;
}
