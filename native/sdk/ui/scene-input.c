/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-internal.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
int sc_focusable(const mp_ui_scene *s, unsigned n) {
  return s && s->graph && n < s->graph->nodes &&
         s->graph->owner[n] == s->screen &&
         (sc_node(s, n)[SC_FLAGS] & SC_FOCUSABLE) && s->visible[n] &&
         s->bounds[n].width > 0 && s->bounds[n].height > 0;
}
static int available(mp_ui_scene *s, const mp_ui_scene_model *m, unsigned n) {
  if (!sc_focusable(s, n))
    return 0;
  const uint32_t *p = sc_node(s, n);
  const char *source = sc_text(s->graph, p[SC_BIND]);
  if (sc_is_collection(p[SC_KIND]))
    return m && m->count && m->count(m->context, source) > 0;
  mp_ui_scene_value value;
  sc_resolve(s, m, source, NULL, 0, &value);
  return !(value.flags & MP_UI_SCENE_DISABLED);
}
void sc_repair_focus(mp_ui_scene *s) {
  if (available(s, s->model, s->focus))
    return;
  unsigned initial = s->graph->screen[s->screen].word[2];
  if (available(s, s->model, initial)) {
    s->focus = initial;
    return;
  }
  for (unsigned i = 0; i < s->graph->nodes; i++)
    if (available(s, s->model, i)) {
      s->focus = i;
      return;
    }
}
static unsigned spatial(mp_ui_scene *s, const mp_ui_scene_model *m,
                        unsigned direction) {
  mp_ui_bounds b = s->bounds[s->focus];
  int64_t cx = b.x * 2 + b.width, cy = b.y * 2 + b.height, best = INT64_MAX;
  unsigned target = s->focus;
  for (unsigned i = 0; i < s->graph->nodes; i++)
    if (i != s->focus && available(s, m, i)) {
      mp_ui_bounds a = s->bounds[i];
      int64_t dx = a.x * 2 + a.width - cx, dy = a.y * 2 + a.height - cy;
      if ((direction == 0 && dy >= 0) || (direction == 1 && dy <= 0) ||
          (direction == 2 && dx >= 0) || (direction == 3 && dx <= 0))
        continue;
      int64_t main = direction < 2 ? dy : dx, cross = direction < 2 ? dx : dy;
      if (main < 0)
        main = -main;
      if (cross < 0)
        cross = -cross;
      int64_t score = main * main + cross * cross * 4;
      if (score < best) {
        best = score;
        target = i;
      }
    }
  return target;
}
static void apply_action(mp_ui_scene *s, const char *action,
                         mp_ui_scene_event *event) {
  if (!action || !*action)
    return;
  if (!strncmp(action, "focus:", 6)) {
    if (!mp_ui_scene_focus(s, action + 6))
      event->focus_changed = 1;
    return;
  }
  if (!strncmp(action, "screen:", 7)) {
    int next = sc_find_screen(s->graph, action + 7);
    if (next >= 0 && s->history_count < 16) {
      s->history[s->history_count] = s->screen;
      s->history_focus[s->history_count++] = s->focus;
      s->screen = (unsigned)next;
      s->focus = s->graph->screen[next].word[2];
      memset(s->visible, 0, sizeof s->visible);
      event->focus_changed = 1;
    }
    return;
  }
  if (!strcmp(action, "back") && s->history_count) {
    unsigned n = --s->history_count;
    s->screen = s->history[n];
    s->focus = s->history_focus[n];
    memset(s->visible, 0, sizeof s->visible);
    event->focus_changed = 1;
    return;
  }
  snprintf(event->action, sizeof event->action, "%s", action);
}
static int item_available(mp_ui_scene *s, const mp_ui_scene_model *m,
                          const char *source, unsigned index) {
  mp_ui_scene_value value;
  sc_resolve(s, m, "item", source, index, &value);
  return !(value.flags & MP_UI_SCENE_DISABLED);
}
mp_ui_scene_event mp_ui_scene_input(mp_ui_scene *s, const mp_ui_scene_model *m,
                                    enum mp_ui_scene_key key) {
  mp_ui_scene_event event = {0};
  if (!s || !s->graph || (unsigned)key > MP_UI_SCENE_BACK)
    return event;
  s->model = m;
  sc_repair_focus(s);
  s->model = NULL;
  if (!available(s, m, s->focus))
    return event;
  const uint32_t *p = sc_node(s, s->focus);
  const char *source = sc_text(s->graph, p[SC_BIND]);
  snprintf(event.source, sizeof event.source, "%s", source);
  event.handled = 1;
  unsigned count = sc_is_collection(p[SC_KIND]) && m && m->count
                       ? m->count(m->context, source)
                       : 0,
           index = count && m->selection ? m->selection(m->context, source) : 0;
  if (count > 100000)
    count = 100000;
  if (index >= count)
    index = count ? count - 1 : 0;
  event.index = index;
  if (key <= MP_UI_SCENE_RIGHT) {
    unsigned direction = (unsigned)key, target = p[SC_UP + direction];
    int always = !!(p[SC_ALWAYS] & (1u << direction));
    if (!always && sc_is_collection(p[SC_KIND]) && count) {
      if ((p[SC_FLAGS] & SC_EDIT) &&
          (key == MP_UI_SCENE_LEFT || key == MP_UI_SCENE_RIGHT)) {
        snprintf(event.action, sizeof event.action, "%s",
                 key == MP_UI_SCENE_LEFT ? "$edit.left" : "$edit.right");
        return event;
      }
      int columns = p[SC_KIND]==SC_SHELF?1:(int)p[SC_COLUMNS], delta = key == MP_UI_SCENE_LEFT    ? -1
                                                : key == MP_UI_SCENE_RIGHT ? 1
                                                : key == MP_UI_SCENE_UP
                                                    ? -columns
                                                    : columns;
      int64_t next = (int64_t)index + delta;
      unsigned attempts = 0;
      while (attempts++ < count) {
        if (next < 0 || next >= (int64_t)count) {
          if (!(p[SC_FLAGS] & SC_WRAP))
            break;
          next = next < 0 ? (int64_t)count - 1 : 0;
        }
        if (p[SC_KIND]==SC_COLLECTION && p[SC_ROWS] > 1 && p[SC_COLUMNS] > 1 &&
            (key == MP_UI_SCENE_LEFT || key == MP_UI_SCENE_RIGHT) &&
            next >= 0 && next < (int64_t)count &&
            next / columns != (int64_t)index / columns)
          break;
        if (item_available(s, m, source, (unsigned)next)) {
          event.index = (unsigned)next;
          event.selection_changed = event.index != index;
          if(event.selection_changed&&p[SC_KIND]==SC_CAROUSEL)
            sc_carousel_select(s,s->focus,index,event.index,count,delta<0?-1:1);
          return event;
        }
        next += delta;
      }
    } else if (!always &&
               (p[SC_KIND] == SC_SLIDER || p[SC_KIND] == SC_SWITCH) &&
               (key == MP_UI_SCENE_LEFT || key == MP_UI_SCENE_RIGHT)) {
      mp_ui_scene_value value;
      sc_resolve(s, m, source, NULL, 0, &value);
      int64_t next =
          p[SC_KIND] == SC_SWITCH
              ? (key == MP_UI_SCENE_RIGHT)
              : (int64_t)value.number + (key == MP_UI_SCENE_RIGHT ? 1 : -1) *
                                            (value.step > 0 ? value.step : 1);
      if (next < value.minimum)
        next = value.minimum;
      if (next > value.maximum)
        next = value.maximum;
      event.value_changed = 1;
      event.value = (int)next;
      apply_action(s, sc_text(s->graph, p[SC_ACTION]), &event);
      return event;
    }
    if (target == MP_SCENE_NONE - 1)
      return event;
    if (target == MP_SCENE_NONE)
      target = spatial(s, m, direction);
    if (available(s, m, target)) {
      event.focus_changed = target != s->focus;
      s->focus = target;
    }
    return event;
  }
  if (key == MP_UI_SCENE_BACK) {
    const char *action = sc_text(s->graph, p[SC_BACK]);
    if (!*action && s->history_count)
      action = "back";
    apply_action(s, action, &event);
    return event;
  }
  const char *action = sc_text(s->graph, p[SC_ACTION]);
  mp_ui_scene_value value;
  if (!*action || !strcmp(action, "item.action")) {
    sc_resolve(s, m, count ? "item" : source, count ? source : NULL, index,
               &value);
    action = value.action ? value.action : "";
  }
  apply_action(s, action, &event);
  return event;
}
