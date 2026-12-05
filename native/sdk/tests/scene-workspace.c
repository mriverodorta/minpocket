/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-scene.h"
#include "minpocket-style.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned rows(void *context, unsigned category, int advanced,
                     struct mp_ui_setting_row *out) {
  (void)context;
  (void)category;
  (void)advanced;
  static mp_ui_choice choices[] = {{"One", 0}, {"Two", 1}};
  for (unsigned i = 0; i < 16; i++) {
    out[i] =
        (struct mp_ui_setting_row){.label = "Synthetic setting",
                                   .info = "A shared SDK setting.",
                                   .kind = (enum mp_ui_setting_kind)(i % 9),
                                   .value = 1,
                                   .minimum = 0,
                                   .maximum = 10,
                                   .step = 1,
                                   .action = 50 + i,
                                   .choices = choices,
                                   .choice_count = 2};
    snprintf(out[i].text, sizeof out[i].text, "Value %u", i);
  }
  return 16;
}
int main(int argc, char **argv) {
  assert(argc == 2);
  mp_ui_category categories[12];
  for (unsigned i = 0; i < 12; i++)
    categories[i] = (mp_ui_category){"Category", "Category information.", NULL};
  mp_ui_workspace_config config = {.title = "Settings",
                                   .categories = categories,
                                   .category_count = 12,
                                   .rows = rows,
                                   .exit_action = 100};
  uint32_t *pixels = calloc(960 * 720 + 2, 4);
  assert(pixels);
  pixels[0] = pixels[960 * 720 + 1] = 0xcafeba;
  mp_ui_canvas canvas = {pixels + 1, 960, 720, 1, 960};
  mp_ui_workspace_notes notes = {
      .footer = {.text = "Synthetic diagnostics message."}};
  for (unsigned theme = 0; theme < 4; theme++) {
    assert(!mp_theme_configure(theme));
    char path[1024];
    snprintf(path, sizeof path, "%s/%u.mpl", argv[1], theme);
    mp_ui_scene *scene = mp_ui_scene_create();
    assert(scene);
    mp_ui_scene_screen(scene, "settings");
    assert(!mp_ui_scene_load(scene, path));
    struct mp_ui_workspace state;
    mp_ui_workspace_init(&state);
    assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL, &canvas,
                                       &notes, NULL, NULL, NULL));
    if (theme == 1 || theme == 3) {
      unsigned columns = theme == 1 ? 2 : 3;
      for (unsigned j = 0; j < 12 / columns - 1; j++)
        mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_DOWN,
                                  100 + j, NULL);
      for (unsigned j = 0; j < columns - 1; j++)
        mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_RIGHT,
                                  110 + j, NULL);
    } else
      for (unsigned j = 0; j < 11; j++)
        mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_DOWN,
                                  100 + j, NULL);
    assert(state.category == 11 && state.categories);
    mp_ui_workspace_init(&state);
    mp_ui_scene_focus_source(scene, "settings.categories");

    mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_ACCEPT,
                              200, NULL);
    assert(!state.categories);
    assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL, &canvas,
                                       &notes, NULL, NULL, NULL));
    assert(!strcmp(mp_ui_scene_focused_source(scene), "settings.rows"));
    mp_ui_bounds category_bounds;
    if (theme == 1 || theme == 3)
      assert(mp_ui_scene_bounds(scene, "settingsNav", &category_bounds));
    else
      assert(!mp_ui_scene_bounds(scene, "settingsNav", &category_bounds));
    mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_BACK, 250,
                              NULL);
    assert(state.categories);
    assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL, &canvas,
                                       &notes, NULL, NULL, NULL));
    assert(!strcmp(mp_ui_scene_focused_source(scene), "settings.categories"));

    for (unsigned n = 0; n < 40; n++) {
      state.now_ms = 1000 + n * 100;
      assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL, &canvas,
                                         &notes, NULL, NULL, NULL));
      enum mp_ui_workspace_key key = n == 0    ? MP_UI_WORKSPACE_ACCEPT
                                     : n == 20 ? MP_UI_WORKSPACE_INFO
                                     : n == 21 ? MP_UI_WORKSPACE_BACK
                                     : n == 30 ? MP_UI_WORKSPACE_BACK
                                               : MP_UI_WORKSPACE_DOWN;
      mp_ui_workspace_scene_key(scene, &state, &config, key, state.now_ms,
                                NULL);
      assert(state.category < 12 &&
             state.selected[state.category][state.advanced] < 16);
      if (n == 20)
        assert(state.modal == MP_UI_WORKSPACE_INFO_MODAL);
      if (n == 21)
        assert(!state.modal);
    }
    for (unsigned font = 0; font < 6; font++) {
      for (unsigned icons = 0; icons < 5; icons++) {
        assert(!mp_style_configure(font, icons));
        mp_ui_workspace_init(&state);
        mp_ui_scene_focus_source(scene, "settings.categories");
        assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL,
                                           &canvas, &notes, NULL, NULL, NULL));
        mp_ui_bounds nav, hints, controls;
        assert(!mp_ui_scene_bounds(scene, "settingsNav", &nav));
        assert(nav.y >= 48 && nav.height > 0 && nav.y + nav.height <= 672);
        assert(!mp_ui_scene_bounds(scene, "settingsHints", &hints));
        assert(hints.y >= 672 && hints.y + hints.height <= 720);
        mp_ui_workspace_scene_key(scene, &state, &config,
                                  MP_UI_WORKSPACE_ACCEPT, 6000, NULL);
        assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL,
                                           &canvas, &notes, NULL, NULL, NULL));
        assert(!mp_ui_scene_bounds(scene, "settingsRows", &controls));
        assert(controls.y >= 48 && controls.height > 0 &&
               controls.y + controls.height <= 672);
      }
    }
    /* T097: Settings is section + scrolling list (fit_rows) + footer. A footer note (for example Network's
     * "Working...") removes whole rows from the bottom of the list; the rows that stay keep their size and pixels. */
    {
      assert(!mp_style_configure(0, 0));
      mp_ui_workspace_notes none = {0};
      mp_ui_workspace_init(&state);
      mp_ui_scene_focus_source(scene, "settings.categories");
      state.now_ms = 20000;
      mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_ACCEPT,
                                state.now_ms, NULL);
      mp_ui_bounds plain, noted, footer;
      for (unsigned settle = 0; settle < 40; settle++) {
        state.now_ms += 100;
        assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL,
                                           &canvas, &none, NULL, NULL, NULL));
      }
      assert(!mp_ui_scene_bounds(scene, "settingsRows", &plain));
      assert(mp_ui_scene_bounds(scene, "settingsFooter", &footer));
      uint32_t *before = malloc((size_t)960 * 720 * 4);
      assert(before);
      memcpy(before, pixels + 1, (size_t)960 * 720 * 4);
      state.now_ms += 100;
      assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL,
                                         &canvas, &notes, NULL, NULL, NULL));
      assert(!mp_ui_scene_bounds(scene, "settingsRows", &noted));
      assert(!mp_ui_scene_bounds(scene, "settingsFooter", &footer));
      assert(noted.y == plain.y && noted.height < plain.height &&
             footer.y >= noted.y + noted.height);
      int row = theme == 0 ? 54 : theme == 3 ? 62 : 55, kept = theme == 3 ? 6 : 7;
      int kept_bottom = plain.y + kept * (row + 6) - 6;
      assert(kept_bottom <= noted.y + noted.height);
      for (int y = plain.y; y < kept_bottom; y++)
        assert(!memcmp(before + (size_t)y * 960 + plain.x,
                       pixels + 1 + (size_t)y * 960 + plain.x,
                       (size_t)plain.width * 4));
      /* The list scrolls: the last row is reachable and the focused row stays inside the shortened list. */
      for (unsigned j = 0; j < 15; j++) {
        state.now_ms += 100;
        mp_ui_workspace_scene_key(scene, &state, &config, MP_UI_WORKSPACE_DOWN,
                                  state.now_ms, NULL);
        assert(!mp_ui_workspace_scene_draw(scene, &state, &config, NULL,
                                           &canvas, &notes, NULL, NULL, NULL));
      }
      assert(state.selected[state.category][state.advanced] == 15);
      free(before);
    }
    assert(pixels[0] == 0xcafeba && pixels[960 * 720 + 1] == 0xcafeba);
    mp_ui_scene_destroy(scene);
  }
  free(pixels);
  puts("Four authored Settings workspaces: shared rows, scrolling, modal "
       "ownership, guards, 120 style combinations within viewport and "
       "footer notes that keep the rows' layout passed");
  return 0;
}
