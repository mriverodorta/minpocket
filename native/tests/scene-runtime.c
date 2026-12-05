/* SPDX-License-Identifier: GPL-2.0-only */
/* Missing late dependencies must not cause early SDK loading or enable layouts. */
#include "scene-runtime.h"
#include "sdk/include/minpocket-scene.h"
#include "sdk/include/minpocket-appearance.h"
#include "sdk/include/minpocket-controls.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
const mp_theme_profile *mp_theme_get(void){static mp_theme_profile p;return &p;}
mp_style_selection mp_style_get(void){return (mp_style_selection){0};}
mp_ui_appearance_policy mp_ui_appearance(void){return (mp_ui_appearance_policy){1,0,1};}
mp_ui_control_policy mp_ui_controls_policy(void){return (mp_ui_control_policy){0,400,80};}
mp_ui_component_event mp_ui_workspace_key_choice_action(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,enum mp_ui_workspace_key k,uint64_t n,const mp_ui_choice_action *a){(void)v;(void)c;(void)k;(void)n;(void)a;return (mp_ui_component_event){0};}
int mp_ui_workspace_draw_choice_action(struct mp_ui_workspace *v,const mp_ui_workspace_config *c,const mp_ui_component_theme *t,const mp_ui_canvas *p,const mp_ui_workspace_notes *n,const char *title,const mp_ui_workspace_glyphs *g,const mp_ui_choice_action *a){(void)v;(void)c;(void)t;(void)p;(void)n;(void)title;(void)g;(void)a;return -1;}
int main(void){assert(access("/run/minpocket-scene-runtime",F_OK));mp_ui_layout_metrics m=mp_ui_layout_get_metrics();assert(!m.arena_bytes&&!m.layouts);assert(access("/run/minpocket-scene-runtime",F_OK));assert(!mp_scene_runtime_ready());assert(!access("/run/minpocket-scene-runtime",F_OK));assert(!mp_ui_scene_create());assert(!mp_ui_layout_get_metrics().arena_bytes);puts("Deferred SDK: milestone queries perform no loading; missing runtime retains native bootstrap");return 0;}
