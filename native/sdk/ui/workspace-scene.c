/* SPDX-License-Identifier: GPL-2.0-only */
#include "../../button-prompts-extended.h"
#include "../../pixelarticons-font.generated.h"
#include "../include/minpocket-appearance.h"
#include "../include/minpocket-controls.h"
#include "../include/minpocket-scene.h"
#include <stdio.h>
#include <string.h>
struct workspace_model {
  struct mp_ui_workspace *v;
  const mp_ui_workspace_config *config;
  struct mp_ui_setting_row rows[MP_UI_WORKSPACE_ROWS];
  unsigned count;
  const mp_ui_workspace_notes *notes;
  const mp_ui_workspace_glyphs *glyphs;
  const char *page;
  const uint8_t *hint_icon[3];
  const char *hint_text[3];
  unsigned hints;
};
static unsigned count(void *context, const char *source) {
  struct workspace_model *m = context;
  return !strcmp(source, "settings.categories") ? m->config->category_count
         : !strcmp(source, "settings.rows")     ? m->count
         : !strcmp(source, "settings.hints")    ? m->hints
                                                : 0;
}
static unsigned selection(void *context, const char *source) {
  struct workspace_model *m = context;
  if(!strcmp(source,"settings.hints"))return 0;
  return !strcmp(source, "settings.categories")
             ? m->v->category
             : m->v->selected[m->v->category][m->v->advanced];
}
static int resolve(void *context, const char *bind, const char *source,
                   unsigned index, mp_ui_scene_value *out) {
  struct workspace_model *m = context;
  struct mp_ui_workspace *v = m->v;
  const mp_ui_workspace_config *c = m->config;
  if (!strcmp(bind, "settings.brand")) {
    out->image = (mp_ui_scene_image){
        c->brand_rgba,    NULL, c->brand_width, c->brand_height,
        MP_UI_SCENE_RGBA, 1,    c->brand_width};
    return 1;
  }
  if (!strcmp(bind, "settings.title")) {
    out->text = c->title;
    return 1;
  }
  if (!strcmp(bind, "settings.section") ||
      !strcmp(bind, "settings.section.icon")) {
    out->text = m->page       ? m->page
                : v->advanced ? "Advanced"
                              : c->categories[v->category].label;
    out->icon = c->categories[v->category].icon;
    return 1;
  }
  if (!strcmp(bind, "settings.expanded")) {
    out->number = v->categories;
    return 1;
  }
  if (!strcmp(bind, "settings.footer")) {
    out->text = m->notes ? m->notes->footer.text : "";
    out->number = out->text && *out->text;
    return 1;
  }
  if (!strcmp(bind, "settings.hints.enabled")) {
    out->number = mp_ui_button_hints();
    return 1;
  }
  if (source && !strcmp(source, "settings.categories") &&
      index < c->category_count) {
    out->text = c->categories[index].label;
    out->icon = c->categories[index].icon;
    out->action = "$workspace.enter";
    return 1;
  }
  if (source && !strcmp(source, "settings.hints") && index < m->hints) {
    out->text = m->hint_text[index];
    out->icon = m->hint_icon[index];
    return 1;
  }
  if (source && !strcmp(source, "settings.rows") && index < m->count) {
    struct mp_ui_setting_row *r = &m->rows[index];
    out->text = r->label;
    out->detail = r->text;
    out->action = "$workspace.accept";
    out->kind = r->kind;
    out->number = r->value;
    out->minimum = r->minimum;
    out->maximum = r->maximum;
    out->step = r->step;
    if (m->glyphs)
      out->icon = m->glyphs->rows[index];
    if (m->notes)
      out->note = &m->notes->rows[index];
    return 1;
  }
  return 0;
}
static mp_ui_scene_model model(struct workspace_model *m,
                               struct mp_ui_workspace *v,
                               const mp_ui_workspace_config *c) {
  m->v = v;
  m->config = c;
  m->count = c->rows(c->data, v->category, v->advanced, m->rows);
  if (m->count > MP_UI_WORKSPACE_ROWS)
    m->count = MP_UI_WORKSPACE_ROWS;
  if (v->selected[v->category][v->advanced] >= m->count)
    v->selected[v->category][v->advanced] = m->count ? m->count - 1 : 0;
  const char *info = mp_ui_workspace_info(v, c);
  if (info && *info) {
    m->hint_icon[m->hints] = mp_icon_font_mp1_button_y_outline;
    m->hint_text[m->hints++] = "Info";
  }
  unsigned selected = v->selected[v->category][v->advanced];
  if (v->categories ||
      (m->count && m->rows[selected].kind != MP_UI_SETTING_READ &&
       !mp_ui_setting_disabled(m->rows[selected].kind))) {
    m->hint_icon[m->hints] = mp_ui_controls_confirm_glyph();
    m->hint_text[m->hints++] = v->categories ? "Open"
                               : m->rows[selected].kind == MP_UI_SETTING_SWITCH
                                   ? "Toggle"
                                   : "Change";
  }
  m->hint_icon[m->hints] = mp_ui_controls_back_glyph();
  m->hint_text[m->hints++] = "Back";
  return (mp_ui_scene_model){
      .context = m, .resolve = resolve, .count = count, .selection = selection};
}
mp_ui_component_event
mp_ui_workspace_scene_key(mp_ui_scene *scene, struct mp_ui_workspace *v,
                          const mp_ui_workspace_config *c,
                          enum mp_ui_workspace_key key, uint64_t now,
                          const mp_ui_choice_action *choice) {
  if (!scene || !v || !c || v->modal || key == MP_UI_WORKSPACE_INFO ||
      !mp_ui_scene_revision(scene))
    return mp_ui_workspace_key_choice_action(v, c, key, now, choice);
  struct workspace_model context = {0};
  mp_ui_scene_model data = model(&context, v, c);
  mp_ui_scene_event event =
      mp_ui_scene_input(scene, &data, (enum mp_ui_scene_key)key);
  if (!event.handled)
    return mp_ui_workspace_key_choice_action(v, c, key, now, choice);
  if (event.selection_changed) {
    if (!strcmp(event.source, "settings.categories")) {
      if (event.index < c->category_count)
        v->category = event.index;
      v->advanced = 0;
    } else if (!strcmp(event.source, "settings.rows"))
      v->selected[v->category][v->advanced] = event.index;
  }
  const char *focus = mp_ui_scene_focused_source(scene);
  if (!strcmp(focus, "settings.categories"))
    v->categories = 1;
  else if (!strcmp(focus, "settings.rows"))
    v->categories = 0;
  enum mp_ui_workspace_key native = key;
  int forward = 0;
  if (!strcmp(event.action, "$edit.left")) {
    native = MP_UI_WORKSPACE_LEFT;
    forward = 1;
  } else if (!strcmp(event.action, "$edit.right")) {
    native = MP_UI_WORKSPACE_RIGHT;
    forward = 1;
  } else if (!strcmp(event.action, "$workspace.accept")) {
    native = MP_UI_WORKSPACE_ACCEPT;
    forward = 1;
  } else if (!strcmp(event.action, "$workspace.back")) {
    native = MP_UI_WORKSPACE_BACK;
    forward = 1;
  } else if (!strcmp(event.action, "$workspace.enter")) {
    v->categories = 0;
    mp_ui_scene_focus_source(scene, "settings.rows");
  } else if (!strcmp(event.action, "settings.close"))
    return (mp_ui_component_event){c->exit_action, 0};
  mp_ui_component_event result = {0};
  if (forward)
    result = mp_ui_workspace_key_choice_action(v, c, native, now, choice);
  if (v->categories)
    mp_ui_scene_focus_source(scene, "settings.categories");
  (void)mp_ui_workspace_tick(v, now, 1);
  return result;
}
int mp_ui_workspace_scene_draw(mp_ui_scene *scene, struct mp_ui_workspace *v,
                               const mp_ui_workspace_config *c,
                               const mp_ui_component_theme *theme,
                               const mp_ui_canvas *canvas,
                               const mp_ui_workspace_notes *notes,
                               const char *page,
                               const mp_ui_workspace_glyphs *glyphs,
                               const mp_ui_choice_action *choice) {
  if (!scene || !v || !c)
    return -1;
  struct workspace_model context = {
      .notes = notes, .glyphs = glyphs, .page = page};
  mp_ui_scene_model data = model(&context, v, c);
  if (mp_ui_scene_draw(scene, &data, canvas))
    return mp_ui_workspace_draw_choice_action(v, c, theme, canvas, notes, page,
                                              glyphs, choice);
  return mp_ui_workspace_draw_overlays(v, theme, canvas, glyphs, choice);
}
