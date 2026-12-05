/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct state {
  unsigned game, menu, app;
  int empty;
};
static unsigned count(void *p, const char *source) {
  struct state *s = p;
  return !strcmp(source, "home.games")         ? 30
         : !strcmp(source, "home.consoles")    ? 2
         : !strcmp(source, "shell.navigation") ? 8
         : !strcmp(source, "apps.items")       ? (s->empty ? 0 : 5)
                                               : 0;
}
static unsigned selection(void *p, const char *source) {
  struct state *s = p;
  return !strcmp(source, "shell.navigation") ? s->menu
         : !strcmp(source, "apps.items")     ? s->app
                                             : s->game;
}
static int resolve(void *p, const char *bind, const char *source,
                   unsigned index, mp_ui_scene_value *value) {
  struct state *s = p;
  static const char *actions[] = {
      "search.open",      "home.focus",     "library.open", "favorites.open",
      "collections.open", "discovery.open", "apps.open",    "settings.open"};
  if (!strcmp(bind, "apps.empty")) {
    value->number = s->empty;
    value->text = s->empty ? "No apps installed" : "";
    return 1;
  }
  value->text = "A long title without artwork must remain readable";
  value->action = source && !strcmp(source, "shell.navigation")
                      ? actions[index % 8]
                  : source && !strcmp(source, "apps.items") ? "app.open"
                                                            : "game.open";
  return 1;
}
static void input(mp_ui_scene *scene, mp_ui_scene_model *model, struct state *s,
                  enum mp_ui_scene_key key, mp_ui_scene_event *result) {
  *result = mp_ui_scene_input(scene, model, key);
  if (!result->selection_changed)
    return;
  if (!strcmp(result->source, "home.games"))
    s->game = result->index;
  else if (!strcmp(result->source, "shell.navigation"))
    s->menu = result->index;
  else if (!strcmp(result->source, "apps.items"))
    s->app = result->index;
}
int main(int argc, char **argv) {
  assert(argc == 2);
  uint32_t *pixels = calloc(960 * 720 + 2, 4);
  assert(pixels);
  pixels[0] = pixels[960 * 720 + 1] = 0xcafeba;
  mp_ui_canvas canvas = {pixels + 1, 960, 720, 1, 960};
  for (unsigned theme = 1; theme < 4; theme++) {
    assert(!mp_theme_configure(theme));
    char path[1024];
    snprintf(path, sizeof path, "%s/%u.mpl", argv[1], theme);
    mp_ui_scene *scene = mp_ui_scene_create();
    assert(scene);
    assert(!mp_ui_scene_load(scene, path));
    struct state state = {0};
    mp_ui_scene_model model = {.context = &state,
                               .resolve = resolve,
                               .count = count,
                               .selection = selection};
    assert(!mp_ui_scene_draw(scene, &model, &canvas));
    mp_ui_scene_event e;
    if (theme == 1) {
      input(scene, &model, &state, MP_UI_SCENE_RIGHT, &e);
      assert(state.game == 1);
      input(scene, &model, &state, MP_UI_SCENE_DOWN, &e);
      assert(!strcmp(mp_ui_scene_focused_source(scene), "shell.navigation"));
      input(scene, &model, &state, MP_UI_SCENE_UP, &e);
      assert(!strcmp(mp_ui_scene_focused_source(scene), "home.games"));
    } else if (theme == 2) {
      input(scene, &model, &state, MP_UI_SCENE_DOWN, &e);
      assert(state.game == 1);
      input(scene, &model, &state, MP_UI_SCENE_LEFT, &e);
      assert(!strcmp(mp_ui_scene_focused_source(scene), "shell.navigation"));
      input(scene, &model, &state, MP_UI_SCENE_RIGHT, &e);
      assert(!strcmp(mp_ui_scene_focused_source(scene), "home.games"));
      input(scene, &model, &state, MP_UI_SCENE_RIGHT, &e);
      assert(state.game == 1);
    } else {
      input(scene, &model, &state, MP_UI_SCENE_BACK, &e);
      assert(!strcmp(mp_ui_scene_current_screen(scene), "amber-menu"));
      assert(!mp_ui_scene_draw(scene, &model, &canvas));
      input(scene, &model, &state, MP_UI_SCENE_ACCEPT, &e);
      assert(!strcmp(mp_ui_scene_current_screen(scene), "home"));
      assert(!mp_ui_scene_draw(scene, &model, &canvas));
      input(scene, &model, &state, MP_UI_SCENE_BACK, &e);
      assert(!mp_ui_scene_draw(scene, &model, &canvas));
      for (unsigned j = 0; j < 3; j++)
        input(scene, &model, &state, MP_UI_SCENE_DOWN, &e);
      input(scene, &model, &state, MP_UI_SCENE_ACCEPT, &e);
      assert(!strcmp(e.action, "settings.open"));
    }
    assert(!mp_ui_scene_screen(scene, "apps"));
    assert(!mp_ui_scene_draw(scene, &model, &canvas));
    input(scene, &model, &state, MP_UI_SCENE_ACCEPT, &e);
    assert(!strcmp(e.action, "app.open"));
    state.empty = 1;
    assert(!mp_ui_scene_draw(scene, &model, &canvas));
    input(scene, &model, &state, MP_UI_SCENE_BACK, &e);
    assert(!strcmp(e.action, "apps.close"));
    assert(pixels[0] == 0xcafeba && pixels[960 * 720 + 1] == 0xcafeba);
    mp_ui_scene_destroy(scene);
  }
  free(pixels);
  puts("Alternative themes: showcase/directory/grid navigation, local menu "
       "history, missing art and empty Apps passed");
  return 0;
}
