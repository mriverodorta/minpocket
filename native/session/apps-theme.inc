/* SPDX-License-Identifier: GPL-2.0-only */
#include "../sdk/include/minpocket-scene.h"
/* Installed apps first, then pending-install cards (T046): `apps.items` index
 * `installed + n` is pending archive n and carries the `app.install` action. */
struct apps_theme_model {
  struct mp_session *session;
  struct mp_package **items;
  unsigned count, *selected, installed;
  char labels[MP_PENDING_MAX][128];
};
static void apps_theme_pending(struct apps_theme_model *m) {
  const struct mp_pending_list *p = &m->session->install.pending;
  m->installed = m->count;
  for (unsigned i = 0; m->session->packages_ready && i < p->count; i++) {
    mp_review_card(&p->items[i], m->labels[i], sizeof m->labels[i]);
    m->count++;
  }
}
static unsigned apps_theme_count(void *context, const char *source) {
  struct apps_theme_model *m = context;
  return !strcmp(source, "apps.items") ? m->count : 0;
}
static unsigned apps_theme_selection(void *context, const char *source) {
  (void)source;
  return *((struct apps_theme_model *)context)->selected;
}
static int apps_theme_resolve(void *context, const char *bind,
                              const char *source, unsigned index,
                              mp_ui_scene_value *value) {
  struct apps_theme_model *m = context;
  if (!strcmp(bind, "shell.brand")) {
    value->image = (mp_ui_scene_image){
        mp_brand_rail,    NULL, MP_BRAND_RAIL_WIDTH, MP_BRAND_RAIL_HEIGHT,
        MP_UI_SCENE_RGBA, 1,    MP_BRAND_RAIL_WIDTH};
    return 1;
  }
  if (!strcmp(bind, "apps.empty")) {
    value->text =
        m->session->packages_ready ? "No apps installed" : "Waiting for apps";
    value->number = !m->count;
    return 1;
  }
  if (!strcmp(bind, "apps.confirm")) {
    value->icon = mp_ui_controls_confirm_glyph();
    return 1;
  }
  if (!strcmp(bind, "apps.back")) {
    value->icon = mp_ui_controls_back_glyph();
    return 1;
  }
  if (source && !strcmp(source, "apps.items") && index >= m->installed &&
      index < m->count) {
    value->text = m->labels[index - m->installed];
    value->action = "app.install";
    return 1;
  }
  if (source && !strcmp(source, "apps.items") && index < m->count) {
    struct mp_package *p = m->items[index];
    value->text = p->name;
    value->action = "app.open";
    if (!strcmp(bind, "item.image")) {
      const struct mp_app_art *a = mp_package_art(p, 1);
      if (!a)
        a = mp_package_art(p, 0);
      if (a && a->pixels)
        value->image = (mp_ui_scene_image){
            a->pixels, NULL, a->width, a->height, MP_UI_SCENE_RGB, 1, a->width};
    }
    return 1;
  }
  return 0;
}
static mp_ui_scene_model apps_theme_data(struct apps_theme_model *context) {
  return (mp_ui_scene_model){.context = context,
                             .resolve = apps_theme_resolve,
                             .count = apps_theme_count,
                             .selection = apps_theme_selection};
}
static int apps_theme_draw(struct mp_session *m,
                           const struct mp_font_surface *surface,
                           unsigned *selected) {
  if (!m->apps_scene) {
    m->apps_scene = mp_ui_scene_create();
    if (m->apps_scene)
      mp_ui_scene_screen(m->apps_scene, "apps");
  }
  if (!m->apps_scene)
    return 0;
  mp_ui_scene_sync(m->apps_scene, mp_session_now_ms());
  struct mp_package *items[MP_PACKAGE_MAX];
  unsigned count = m->packages_ready ? visible_apps(m, items) : 0;
  if (count && *selected >= count)
    *selected = count - 1;
  struct apps_theme_model context = {m, items, count, selected, 0, {{0}}};
  apps_theme_pending(&context);
  if (context.count && *selected >= context.count)
    *selected = context.count - 1;
  mp_ui_scene_model model = apps_theme_data(&context);
  mp_ui_canvas canvas = {surface->pixels, surface->width, surface->height,
                         surface->x_stride, surface->y_stride};
  return !mp_ui_scene_draw(m->apps_scene, &model, &canvas);
}
static int apps_theme_key(struct mp_session *m, unsigned *selected,
                          int horizontal, int vertical, int activate) {
  if (!m->apps_scene || !mp_ui_scene_revision(m->apps_scene))
    return 0;
  struct mp_package *items[MP_PACKAGE_MAX];
  unsigned count = visible_apps(m, items);
  struct apps_theme_model context = {m, items, count, selected, 0, {{0}}};
  apps_theme_pending(&context);
  mp_ui_scene_model model = apps_theme_data(&context);
  enum mp_ui_scene_key key = activate < 0     ? MP_UI_SCENE_BACK
                             : activate       ? MP_UI_SCENE_ACCEPT
                             : horizontal < 0 ? MP_UI_SCENE_LEFT
                             : horizontal > 0 ? MP_UI_SCENE_RIGHT
                             : vertical < 0   ? MP_UI_SCENE_UP
                                              : MP_UI_SCENE_DOWN;
  mp_ui_scene_event e = mp_ui_scene_input(m->apps_scene, &model, key);
  if (!e.handled)
    return 0;
  if (!strcmp(e.action, "apps.close"))
    return 2;
  if (e.selection_changed && e.index < context.count)
    *selected = e.index;
  if (!strcmp(e.action, "app.open") && *selected < count)
    automation_activate(m, items[*selected]);
  if (!strcmp(e.action, "app.install") && *selected >= count &&
      *selected < context.count)
    install_open_pending(m, *selected - count);
  return 1;
}
