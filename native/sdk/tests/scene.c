/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct model {
  unsigned selected;
  int disabled;
};
static unsigned count(void *p, const char *s) {
  (void)p;
  return !strcmp(s, "games") ? 7 : 0;
}
static unsigned selection(void *p, const char *s) {
  (void)s;
  return ((struct model *)p)->selected;
}
static int resolve(void *p, const char *b, const char *s, unsigned i,
                   mp_ui_scene_value *v) {
  (void)s;
  if (!strcmp(b,"badge.name")) {v->text="badge";return 1;}
  if (!strcmp(b, "disabled")) {
    if (((struct model *)p)->disabled)
      v->flags = MP_UI_SCENE_DISABLED;
    return 1;
  }
  if (!strcmp(b, "item.title") || !strcmp(b, "item")) {
    v->text = i == 0 ? "First game" : "Another game";
    v->action = "game.open";
    return 1;
  }
  return 0;
}
static void path(char *b, const char *root, const char *file) {
  snprintf(b, 1024, "%s/%s.mpl", root, file);
}
int main(int argc, char **argv) {
  assert(argc == 2);
  char file[1024];
  mp_ui_scene *s = mp_ui_scene_create();
  assert(s);
  struct model state = {0, 1};
  mp_ui_scene_model model = {.context = &state,
                             .resolve = resolve,
                             .count = count,
                             .selection = selection};
  path(file, argv[1], "valid");
  assert(!mp_ui_scene_validate(file));
  assert(!mp_ui_scene_load(s, file));
  assert(mp_ui_scene_revision(s) == 1);
  const char *invalid[] = {"badcrc",    "badparent", "badref",
                           "truncated", "writable",  "symlink"};
  for (unsigned i = 0; i < 6; i++) {
    path(file, argv[1], invalid[i]);
    assert(mp_ui_scene_validate(file));
    assert(mp_ui_scene_load(s, file));
    assert(mp_ui_scene_revision(s) == 1);
  }
  uint32_t *pixels = calloc(960 * 720 + 2, 4);
  assert(pixels);
  pixels[0] = 0xabcdef;
  pixels[960 * 720 + 1] = 0x123456;
  mp_ui_canvas canvas = {pixels + 1, 960, 720, 1, 960};
  if (mp_ui_scene_draw(s, &model, &canvas)) {
    fprintf(stderr, "Scene: %s\n", mp_ui_scene_error(s));
    abort();
  }
  mp_ui_bounds a, b;
  assert(!mp_ui_scene_bounds(s, "alpha", &a));
  assert(a.width == 140 && a.x == 10);
  mp_ui_bounds badge;assert(!mp_ui_scene_bounds(s,"badge",&badge));assert(pixels[1+badge.y*960+badge.x]==0x12ab34);
  mp_ui_scene_event e = mp_ui_scene_input(s, &model, MP_UI_SCENE_RIGHT);
  assert(e.focus_changed && !strcmp(mp_ui_scene_focused_source(s), "games"));
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_RIGHT);
  assert(e.selection_changed && e.index == 1);
  state.selected = e.index;
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_DOWN);
  assert(e.index == 3);
  state.selected = e.index;
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_ACCEPT);
  assert(!strcmp(e.action, "game.open"));
  assert(!mp_ui_scene_focus(s, "alpha"));
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_DOWN);
  assert(!e.focus_changed); /* disabled edge target */
  assert(!mp_ui_scene_focus(s, "details"));
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_ACCEPT);
  assert(e.focus_changed && !strcmp(mp_ui_scene_current_screen(s), "details"));
  assert(!mp_ui_scene_draw(s, &model, &canvas));
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_BACK);
  assert(e.focus_changed && !strcmp(mp_ui_scene_current_screen(s), "home"));
  path(file, argv[1], "different");
  assert(!mp_ui_scene_load(s, file));
  assert(mp_ui_scene_revision(s) == 2);
  assert(!mp_ui_scene_draw(s, &model, &canvas));
  assert(!mp_ui_scene_bounds(s, "alpha", &b));
  assert(!mp_ui_scene_bounds(s, "details", &b));
  assert(b.x > 500);
  assert(!mp_ui_scene_focus(s, "alpha"));
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_RIGHT);
  assert(e.focus_changed);
  e = mp_ui_scene_input(s, &model, MP_UI_SCENE_ACCEPT);
  assert(!strcmp(mp_ui_scene_current_screen(s), "details"));
  canvas = (mp_ui_canvas){pixels + 1, 720, 960, 960, -1};
  canvas.pixels = pixels + 960;
  assert(!mp_ui_scene_draw(s, &model, &canvas));
  assert(pixels[0] == 0xabcdef && pixels[960 * 720 + 1] == 0x123456);
  path(file,argv[1],"centered");mp_ui_scene *center=mp_ui_scene_create();assert(center&&!mp_ui_scene_load(center,file));canvas=(mp_ui_canvas){pixels+1,960,720,1,960};
  for(unsigned font=0;font<6;font++){assert(!mp_style_configure(font,0));assert(!mp_ui_scene_draw(center,NULL,&canvas));int top=60,bottom=-1;for(int y=0;y<60;y++)for(int x=0;x<200;x++)if((pixels[1+y*960+x]&255)>128){if(y<top)top=y;if(y>bottom)bottom=y;}assert(bottom>=top&&abs(top+bottom-59)<=2);}
  mp_ui_scene_destroy(center);
  free(pixels);
  mp_ui_scene_destroy(s);
  puts("Declarative scene validation, layout, navigation and replacement "
       "passed");
  return 0;
}
