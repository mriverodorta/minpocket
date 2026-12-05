// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_SCREEN_H
#define MINPOCKET_SCREEN_H
#include "../scene.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Source-level format 1 contract. Generated tables and this header compile
 * together. This is not a serialized native-pointer or public binary ABI. */
enum { MP_SCREEN_VERSION=1, MP_SCREEN_NODES=128, MP_SCREEN_DEPTH=16,
 MP_SCREEN_CHILDREN=32, MP_SCREEN_PROPERTIES=16, MP_SCREEN_COMPONENTS=32,
 MP_SCREEN_ASSETS=64, MP_SCREEN_TEXT_BYTES=4095, MP_SCREEN_NONE=65535 };
enum mp_screen_error { MP_SCREEN_OK=0, MP_SCREEN_INVALID=-1,
 MP_SCREEN_VERSION_ERROR=-2, MP_SCREEN_COMPONENT_ERROR=-3,
 MP_SCREEN_BINDING_ERROR=-4, MP_SCREEN_LAYOUT_ERROR=-5, MP_SCREEN_PAINT_ERROR=-6 };
enum mp_screen_value_kind { MP_SCREEN_INTEGER=1, MP_SCREEN_BOOLEAN,
 MP_SCREEN_STRING, MP_SCREEN_COLOR };
struct mp_screen_value { enum mp_screen_value_kind kind; int integer; const char *string; };
struct mp_screen_property { const char *name; struct mp_screen_value value; };
struct mp_screen_property_spec { const char *name; enum mp_screen_value_kind kind;
 int minimum,maximum; unsigned max_bytes,bindable; const char *choices; };
struct mp_screen_component { unsigned id,version; const char *name,*schema_hash;
 unsigned children,focusable,property_count; const struct mp_screen_property_spec *properties; };
extern const struct mp_screen_component mp_screen_core_components[];
extern const unsigned mp_screen_core_component_count;
extern const char mp_screen_core_catalog_hash[],mp_screen_core_registry_name[];
extern const unsigned mp_screen_core_registry_version;
enum mp_screen_length_kind { MP_SCREEN_AUTO,MP_SCREEN_PIXELS,MP_SCREEN_PERCENT };
struct mp_screen_length { enum mp_screen_length_kind kind; unsigned value; };
enum mp_screen_flow { MP_SCREEN_ROW,MP_SCREEN_COLUMN,MP_SCREEN_OVERLAY };
struct mp_screen_layout { struct mp_layout_style box; struct mp_screen_length width,height;
 enum mp_screen_flow flow; unsigned grow,shrink; };
struct mp_screen_binding { const char *property,*source; };
/* Only semantic activate/back actions are theme-defined. Hardware A/B and the
 * global switcher stay under the OS. Direction targets use stable node indices. */
enum mp_screen_navigation { MP_SCREEN_UP,MP_SCREEN_DOWN,MP_SCREEN_LEFT,
 MP_SCREEN_RIGHT,MP_SCREEN_NEXT,MP_SCREEN_PREVIOUS,MP_SCREEN_NAV_COUNT };
struct mp_screen_node {
 const char *id; unsigned component,component_version; const char *component_schema;
 unsigned parent,layer,visible,enabled,focusable; struct mp_screen_layout layout;
 struct mp_box_style style; unsigned property_count; const struct mp_screen_property *properties;
 unsigned binding_count; const struct mp_screen_binding *bindings;
 unsigned navigation[MP_SCREEN_NAV_COUNT]; const char *activate,*back;
};
struct mp_screen_asset { const char *id,*path; unsigned width,height; };
struct mp_screen_document {
 unsigned version,registry_version; const char *id,*registry,*registry_hash;
 unsigned width,height,node_count,asset_count; const struct mp_screen_node *nodes;
 const struct mp_screen_asset *assets; unsigned initial_focus;
};
struct mp_screen;
struct mp_screen_image { const uint32_t *pixels; unsigned width,height,stride; };
struct mp_screen_host {
 void *context;
 /* 1 supplies a value, 0 uses the authored fallback, negative fails layout.
  * Borrowed strings/images stay valid until the next layout or scene close.
  * No callback may execute commands or change the component tree. */
 int (*binding)(void *,const char *,enum mp_screen_value_kind,struct mp_screen_value *);
 int (*image)(void *,const struct mp_screen_asset *,struct mp_screen_image *);
};
typedef int (*mp_screen_measure_fn)(struct mp_screen *,unsigned,unsigned,unsigned,unsigned *,unsigned *,void *);
typedef int (*mp_screen_paint_fn)(struct mp_screen *,unsigned,const struct mp_paint *,void *);
struct mp_screen_registration { const struct mp_screen_component *component;
 mp_screen_measure_fn measure; mp_screen_paint_fn paint; void *context; };
struct mp_screen_registry { const char *name,*catalog_hash; unsigned version,count;
 struct mp_screen_registration entries[MP_SCREEN_COMPONENTS]; };
void mp_screen_registry_init(struct mp_screen_registry *);
/* Extension IDs start at 1024. Duplicate IDs/names fail; core entries cannot
 * be replaced. Projects generate extension metadata from their own catalog. */
int mp_screen_registry_add(struct mp_screen_registry *,const struct mp_screen_component *,
 mp_screen_measure_fn,mp_screen_paint_fn,void *);
/* Attach implementations to generated extension definitions, once per registry. */
int mp_screen_registry_implement(struct mp_screen_registry *,const char *,
 mp_screen_measure_fn,mp_screen_paint_fn,void *);
const struct mp_screen_component *mp_screen_component_find(const struct mp_screen_registry *,const char *);
int mp_screen_validate(const struct mp_screen_document *,const struct mp_screen_registry *);
struct mp_screen *mp_screen_open(const struct mp_screen_document *,const struct mp_screen_registry *,
 struct mp_screen_host,int *error);
void mp_screen_close(struct mp_screen *);
int mp_screen_layout(struct mp_screen *);
int mp_screen_render(struct mp_screen *,const struct mp_font_surface *);
int mp_screen_property_get(const struct mp_screen *,unsigned,const char *,struct mp_screen_value *);
int mp_screen_bounds(const struct mp_screen *,const char *,struct mp_ui_rect *outer,struct mp_ui_rect *content);
/* Offsets are signed pixels relative to the authored position. Setting a
 * position clamps it to content bounds and leaves focus unchanged. */
struct mp_screen_scroll_position { int x,y; };
int mp_screen_scroll_position(const struct mp_screen *,const char *,struct mp_screen_scroll_position *);
int mp_screen_scroll_to(struct mp_screen *,const char *,struct mp_screen_scroll_position);
int mp_screen_focus(struct mp_screen *,const char *);
const char *mp_screen_focused(const struct mp_screen *);
int mp_screen_navigate(struct mp_screen *,enum mp_screen_navigation);
/* Returns a borrowed named action, or NULL. The application decides behavior. */
const char *mp_screen_action(const struct mp_screen *,int back);
#ifdef __cplusplus
}
#endif
#endif
