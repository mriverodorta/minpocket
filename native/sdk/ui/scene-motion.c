/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-appearance.h"
#include "scene-internal.h"
#include <limits.h>
int sc_descendant(const mp_ui_scene *s, unsigned ancestor) {
  unsigned n = s->focus;
  for (unsigned d = 0; d < MP_UI_SCENE_MAX_DEPTH && n < s->graph->nodes; d++) {
    if (n == ancestor)
      return 1;
    n = sc_node(s, n)[SC_PARENT];
  }
  return 0;
}
int mp_ui_scene_tick(mp_ui_scene *s, uint64_t now, int animate) {
  if (!s || !s->graph)
    return 0;
  struct mp_ui_clock clock;
  mp_ui_clock_begin(&clock, now, animate && mp_ui_appearance_duration(1, 1));
  int changed = 0;s->motion_now=now;s->animate=clock.animate;
  for (unsigned n = 0; n < s->graph->nodes; n++) {
    const uint32_t *p = sc_node(s, n);
    if(p[SC_KIND]==SC_SHELF||(p[SC_KIND]==SC_COLUMN&&(p[SC_FLAGS]&SC_FOLLOW))){changed|=sc_shelf_tick(s,n,&clock);continue;}
    if(p[SC_KIND]==SC_CAROUSEL){changed|=sc_carousel_tick(s,n,&clock);continue;}
    for (unsigned axis = 0; axis < 2; axis++) {
      if (!p[SC_FOCUS_W + axis] || p[axis ? SC_H_MODE : SC_W_MODE] != SC_FIXED)
        continue;
      int target = (int)(sc_descendant(s, n) ? p[SC_FOCUS_W + axis]
                                             : p[axis ? SC_H : SC_W]);
      struct mp_ui_motion *motion = &s->size_motion[n][axis];
      if (!s->motion_ready) {
        motion->from = motion->target = target;
        motion->easing = MP_EASE_OUT_CUBIC;
        s->size_value[n][axis] = target;
      }
      if (target != motion->target)
        mp_ui_motion_to(motion, target, mp_ui_appearance_duration(200, 1),
                        &clock);
      if (!clock.animate) {
        motion->from = motion->target;
        motion->duration_ms = 0;
      }
      int value = mp_ui_motion_value(motion, &clock);
      if (value != s->size_value[n][axis]) {
        s->size_value[n][axis] = value;
        changed = 1;
      }
      mp_ui_motion_schedule(motion, &clock);
    }
  }
  s->motion_ready = 1;
  s->motion_next = clock.next_ms;
  return changed;
}
unsigned mp_ui_scene_wait(const mp_ui_scene *s, uint64_t now) {
  if (!s || !s->motion_ready || s->motion_next == UINT64_MAX)
    return UINT_MAX;
  uint64_t wait = s->motion_next > now ? s->motion_next - now : 0;
  return wait > UINT_MAX ? UINT_MAX : (unsigned)wait;
}
