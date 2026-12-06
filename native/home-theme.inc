/* SPDX-License-Identifier: GPL-2.0-only */
/* Semantic Home adapter. Geometry, templates and focus edges belong to files.
 */
#if !defined(MP_LIBRARY_TOOL) || defined(MP_HOME_THEME_CACHE)
#include <stdio.h>
#include "pixelarticons-font.generated.h"
#include "sdk/include/minpocket-appearance.h"
#include "sdk/include/minpocket-scene.h"
static const char *home_nav_action[] = {
    "search.open",      "home.focus",     "library.open", "favorites.open",
    "collections.open", "discovery.open", "apps.open",    "settings.open"};
static const uint8_t *home_nav_icon[] = {
    mp_icon_font_search,   mp_icon_font_home,     mp_icon_font_book_open,
    mp_icon_font_star,     mp_icon_font_album, mp_icon_font_deno,
    mp_icon_font_tools, mp_icon_font_sliders_vertical};
static mp_ui_scene_image home_image(const struct mp_game_art *a) {
  return a ? (mp_ui_scene_image){a->pixels,
                                 a->palette,
                                 a->width,
                                 a->height,
                                 a->palette ? MP_UI_SCENE_INDEXED
                                            : MP_UI_SCENE_RGB,
                                 1,
                                 a->width}
           : (mp_ui_scene_image){0};
}
static void home_image_bind(struct mp_home_state *v,const struct mp_game_art *art,mp_ui_scene_value *value){
 value->image=home_image(art);value->detail=mp_game_art_identity(art);
 if(v->library.image_source&&v->library.image_source(v->library.context,art,&value->image_fd,&value->image_offset))value->flags|=MP_UI_SCENE_IMAGE_SOURCE;
}
static unsigned home_source_row(const struct mp_home_state *v,
                                const char *source) {
  if (!source)
    return v->row;
  if (!strcmp(source, "home.games"))
    return 0;
  if (!strcmp(source, "home.consoles"))
    return v->count > 1 ? 1 : 0;
  for (unsigned i = 0; i < v->count; i++)
    if (!strcmp(source, v->rows[i].id))
      return i;
  return v->row;
}
static unsigned home_library_count(struct mp_home_state *v) {
 unsigned n=v->library.count?v->library.count(v->library.context):0;
 if(v->library_system>=n)v->library_system=0;
 return n;
}
static int home_library_system(struct mp_home_state *v,unsigned index,struct mp_home_system *out){
 return v->library.system&&v->library.system(v->library.context,index,out);
}
static unsigned home_library_game(struct mp_home_state *v,unsigned index){
 return v->library.game_index?v->library.game_index(v->library.context,v->library_system,index):~0u;
}
static unsigned home_library_selection(struct mp_home_state *v){
 struct mp_home_system system;
 if(!home_library_count(v)||!home_library_system(v,v->library_system,&system))return 0;
 unsigned *selected=&v->library_game[v->library_system];
 if(*selected>=system.count)*selected=0;
 return *selected;
}
static unsigned home_theme_count(void *context, const char *source) {
  struct mp_home_state *v = context;
  if(!strcmp(source,"library.systems"))return home_library_count(v);
  if(!strcmp(source,"library.games")){
    struct mp_home_system system;
    return home_library_count(v)&&home_library_system(v,v->library_system,&system)?system.count:0;
  }
  return !strcmp(source, "shell.navigation")
             ? MP_NAV_COUNT
             : v->rows[home_source_row(v, source)].count;
}
static unsigned home_theme_selection(void *context, const char *source) {
  struct mp_home_state *v = context;
  if(!strcmp(source,"library.systems")){home_library_count(v);return v->library_system;}
  if(!strcmp(source,"library.games"))return home_library_selection(v);
  return !strcmp(source, "shell.navigation")
             ? v->menu
             : v->index[home_source_row(v, source)];
}
static int home_theme_resolve(void *context, const char *bind,
                              const char *source, unsigned index,
                              mp_ui_scene_value *value) {
  struct mp_home_state *v = context;
  if (!strcmp(bind, "shell.brand")) {
    value->image = (mp_ui_scene_image){
        mp_brand_rail,    NULL, MP_BRAND_RAIL_WIDTH, MP_BRAND_RAIL_HEIGHT,
        MP_UI_SCENE_RGBA, 1,    MP_BRAND_RAIL_WIDTH};
    value->detail="minpocket-brand-rail-v1";return 1;
  }
  if (!strcmp(bind,"shell.brandExpanded")) {value->image=(mp_ui_scene_image){mp_brand_sidebar,NULL,MP_BRAND_SIDEBAR_WIDTH,MP_BRAND_SIDEBAR_HEIGHT,MP_UI_SCENE_RGBA,1,MP_BRAND_SIDEBAR_WIDTH};value->detail="minpocket-brand-expanded-v1";return 1;}
  if (source && !strcmp(source, "shell.navigation")) {
    if (index >= MP_NAV_COUNT)
      return 0;
    value->text = mp_navigation[index].name;
    value->action = home_nav_action[index];
    value->icon = home_nav_icon[index];
    return 1;
  }
  if(!strcmp(bind,"home.secondary.title")){value->text=v->count>1?v->rows[1].title:"";return 1;}
  if (!strcmp(bind, "shell.hints")) {
    value->number = mp_ui_button_hints();
    return 1;
  }
  /* Home preview video: frames from shared memory (zero-copy GPU upload), opacity for the fade, and the R2 legend
   * (T127: fades in when a video is offered; play icon, stop icon while it plays). */
  if (!strcmp(bind, "home.selected.video")) {
    const struct mp_home_video *video = &v->video;
    if (!mp_home_video_present(video) || !video->opacity || !video->width || !video->height)
      return 0;
    value->image = (mp_ui_scene_image){video->pixels, NULL, video->width, video->height, MP_UI_SCENE_RGB, 1,
                                       video->width};
    snprintf(v->video.detail, sizeof v->video.detail, "home-video-%u", video->sequence);
    value->detail = v->video.detail;
    value->flags |= MP_UI_SCENE_IMAGE_LIVE;
    if (video->dmabuf.fd >= 0) { /* T113: sampled in place by the GPU; the CPU renderer converts it */
      value->flags |= MP_UI_SCENE_IMAGE_DMABUF;
      value->image_dmabuf = video->dmabuf;
    } else if (video->fd >= 0) {
      value->flags |= MP_UI_SCENE_IMAGE_SOURCE;
      value->image_fd = video->fd;
      value->image_offset = video->offset;
    }
    return 1;
  }
  if (!strcmp(bind, "home.selected.video.opacity")) {
    value->number = (int)v->video.opacity;
    return 1;
  }
  /* The fanart fades out while the video fades in, so the video alone fills the masked area (no fanart bleeding
   * through the half-faded band). */
  if (!strcmp(bind, "home.selected.background.opacity")) {
    value->number = mp_home_video_present(&v->video) ? 255 - (int)v->video.opacity : 255;
    return 1;
  }
  /* The games carousel fades to 35% while the video plays and is opaque again at once when the selection moves. */
  if (!strcmp(bind, "home.selected.video.carousel")) {
    value->number = mp_home_video_present(&v->video) ? (int)v->video.carousel : 255;
    return 1;
  }
  if (!strcmp(bind, "home.video.button")) {
    value->icon = mp_icon_font_mp1_button_r2_outline;
    return 1;
  }
  if (!strcmp(bind, "home.video.hint.opacity")) {
    value->number = (int)v->video.hint;
    return 1;
  }
  if (!strcmp(bind, "home.video.action")) {
    value->icon = v->video.playing ? mp_icon_font_stop : mp_icon_font_play;
    return 1;
  }
  /* Deprecated (T127, themes 1.3.4): preview sound is always on; kept for older themes. Use home.video.action. */
  if (!strcmp(bind, "home.video.audio")) {
    value->icon = mp_icon_font_volume_2;
    return 1;
  }
  if(!strncmp(bind,"library.system.",15)||(source&&!strcmp(source,"library.systems"))){
    unsigned count=home_library_count(v);if(!count)return 0;
    int offset=0;
    const char *suffix=strrchr(bind,'.');if(suffix)++suffix;
    if(suffix&&!strcmp(suffix,"previous2"))offset=-2;
    else if(suffix&&!strcmp(suffix,"previous"))offset=-1;
    else if(suffix&&!strcmp(suffix,"next"))offset=1;
    else if(suffix&&!strcmp(suffix,"next2"))offset=2;
    /* Avoid repeated strips for one/two-console libraries. */
    if(offset && (unsigned)(offset<0?-offset:offset)>count/2)return 0;
    unsigned selected=source&&!strcmp(source,"library.systems")?index:v->library_system;
    selected=(selected+count+(unsigned)(offset+(int)count))%count;
    struct mp_home_system system;if(!home_library_system(v,selected,&system))return 0;
    value->text=system.title;value->action="screen:games";
    if(!strcmp(bind,"library.system.fallback"))value->number=!strcmp(system.key,"default");
    if(!strncmp(bind,"library.system.art",18)||!strcmp(bind,"library.system.logo")){
      char *name=v->library_asset_names[v->library_asset_next++%8];
      snprintf(name,64,"system-%s-%s",system.key,strstr(bind,".logo")?"logo":"art");value->text=name;
    }else if(!strcmp(bind,"library.system.count")){
      snprintf(v->library_count_text,sizeof v->library_count_text,"%u games",system.count);value->text=v->library_count_text;
    }
    return 1;
  }
  int library_game=(source&&!strcmp(source,"library.games"))||!strncmp(bind,"library.game.",13);
  unsigned row = source ? home_source_row(v, source) : v->row;
  if (row >= v->count)
    return 0;
  unsigned selected = source ? index : v->index[row];
  if(library_game){row=0;selected=home_library_game(v,source?index:home_library_selection(v));}
  if (selected >= v->rows[row].count)
    return 0;
  const struct mp_home_card *c = &v->rows[row].cards[selected];
  if(!strcmp(bind,"home.selected.caption")||!strcmp(bind,"item.caption")){static char caption[256];mp_home_card_caption(c,caption,sizeof caption);value->text=caption;return 1;}
  value->text = c->title;
  value->action = c->action == MP_HOME_OPEN_GAME ? "game.open" : "library.open";
  if (!strcmp(bind, "home.selected.metadata") || !strcmp(bind, "item.metadata") || !strcmp(bind,"library.game.metadata"))
    value->text = c->metadata;
  else if (!strcmp(bind, "home.selected.description") ||
           !strcmp(bind, "item.description") || !strcmp(bind,"library.game.description"))
    value->text = c->description;
  else if (!strcmp(bind, "home.selected.background") || !strcmp(bind,"item.background") || !strcmp(bind,"library.game.background")){
    const struct mp_game_art *art=mp_game_background(c->art);home_image_bind(v,art,value);
  }else if (!strcmp(bind, "item.image") || !strcmp(bind, "home.selected.image") || !strcmp(bind,"library.game.image")){
    home_image_bind(v,c->art,value);
  }
  return 1;
}
static mp_ui_scene_model home_theme_model(struct mp_home_state *v) {
  return (mp_ui_scene_model){.context = v,
                             .resolve = home_theme_resolve,
                             .count = home_theme_count,
                             .selection = home_theme_selection};
}
static int home_theme_draw(struct mp_home_state *v,
                           const struct mp_font_surface *surface) {
  if (!v->theme_scene) {
    v->theme_scene = mp_ui_scene_create();
    if (v->theme_scene)
      mp_ui_scene_screen(v->theme_scene, "home");
  }
  if (!v->theme_scene)
    return 0;
  if(mp_ui_scene_sync(v->theme_scene, v->theme_now)<0)return 0;
  mp_ui_scene_tick(v->theme_scene, v->theme_now, 1);
  mp_ui_scene_model model = home_theme_model(v);
  mp_ui_canvas canvas = {surface->pixels, surface->width, surface->height,
                         surface->x_stride, surface->y_stride};
  return !mp_ui_scene_draw(v->theme_scene, &model, &canvas);
}
void mp_home_view_navigation_snapshot(struct mp_home_state *v,char *source,size_t source_bytes,char *screen,size_t screen_bytes,unsigned *selected,unsigned *count){
 if(source_bytes)source[0]=0;
 if(screen_bytes)screen[0]=0;
 *selected=*count=0;if(!v||!v->theme_scene)return;
 const char *name=mp_ui_scene_focused_source(v->theme_scene);snprintf(source,source_bytes,"%s",name?name:"");snprintf(screen,screen_bytes,"%s",mp_ui_scene_current_screen(v->theme_scene));
 if(name&&*name){*selected=home_theme_selection(v,name);*count=home_theme_count(v,name);}
}
void mp_home_view_prepare_scene(struct mp_home_state *v,unsigned ms){if(v&&v->theme_scene){mp_ui_scene_model model=home_theme_model(v);(void)mp_ui_scene_prepare(v->theme_scene,&model,ms);}}
static int home_theme_key(struct mp_home_state *v, enum mp_home_key key,
                          enum mp_home_action *out) {
  if (!v->theme_scene || !mp_ui_scene_revision(v->theme_scene))
    return 0;
  enum mp_ui_scene_key mapped = key == MP_HOME_SELECT ? MP_UI_SCENE_ACCEPT
                                : key == MP_HOME_BACK
                                    ? MP_UI_SCENE_BACK
                                    : (enum mp_ui_scene_key)key;
  mp_ui_scene_model model = home_theme_model(v);
  mp_ui_scene_event e = mp_ui_scene_input(v->theme_scene, &model, mapped);
  if (!e.handled)
    return 0;
  if (e.selection_changed) {
    if (!strcmp(e.source, "shell.navigation"))
      v->menu = e.index;
    else if(!strcmp(e.source,"library.systems"))v->library_system=e.index;
    else if(!strcmp(e.source,"library.games"))v->library_game[v->library_system]=e.index;
    else {
      v->row = home_source_row(v, e.source);
      v->index[v->row] = e.index;
    }
  }
  const char *focused = mp_ui_scene_focused_source(v->theme_scene);
  v->menu_open = !strcmp(focused, "shell.navigation");
  if (!v->menu_open && (e.focus_changed || e.selection_changed))
    v->row = home_source_row(v, focused);
  *out = MP_HOME_NONE;
  if(!strcmp(focused,"library.games")){
    unsigned global=home_library_game(v,home_library_selection(v));
    if(global<v->rows[0].count){v->row=0;v->index[0]=global;}
  }
  if (!strcmp(e.action, "game.open"))
    *out = v->rows[v->row].cards[v->index[v->row]].action;
  for (unsigned i = 0; i < MP_NAV_COUNT; i++)
    if (!strcmp(e.action, home_nav_action[i])) {
      if (i == MP_NAV_HOME)
        mp_ui_scene_focus_source(v->theme_scene, "home.games");
      else
        *out = mp_navigation[i].action;
    }
  ++v->generation;
  return 1;
}
#endif
