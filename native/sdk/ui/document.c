/* SPDX-License-Identifier: GPL-2.0-only */
#include "../../pixel.h"
#include "../../pixel-span.h"
#include "../include/minpocket-document.h"
#include "document-private.h"
#include <math.h>
#ifdef MP_UI_TRACE
#include <execinfo.h>
#endif
#include <stdlib.h>
#include <string.h>
void mp_ui_clay_lock(void);
void mp_ui_clay_unlock(void);
struct mp_ui_document {
  Clay_Context *clay, *previous;
  void *arena;
  unsigned error, active;char message[160];
  uint64_t style, theme;
  Clay_RenderCommandArray commands;int replayable; /* the last accelerated frame (ui_document_replay) */
};
static Clay_Dimensions measure(Clay_StringSlice text,
                               Clay_TextElementConfig *config, void *context) {
  (void)context;
  char buffer[2048];
  unsigned n = text.length > 0 ? (unsigned)text.length : 0;
  if (n >= sizeof buffer)
    n = sizeof buffer - 1;
  memcpy(buffer, text.chars, n);
  buffer[n] = 0;
  return (Clay_Dimensions){mp_font_width_px(buffer, config->fontSize),
                           config->fontSize + 6};
}
static void failure(Clay_ErrorData error) {
  mp_ui_document *d=error.userData;d->error=1;
#ifdef MP_UI_TRACE
 void *frames[24];int depth=backtrace(frames,24);backtrace_symbols_fd(frames,depth,2);
#endif
  unsigned n=error.errorText.length>0?(unsigned)error.errorText.length:0;if(n>=sizeof d->message)n=sizeof d->message-1;memcpy(d->message,error.errorText.chars,n);d->message[n]=0;
}
mp_ui_document *mp_ui_document_create(unsigned elements, unsigned words) {
  if (elements < 32 || elements > 2048 || words < 32 || words > 4096)
    return NULL;
  mp_ui_document *d = calloc(1, sizeof *d);
  if (!d)
    return NULL;
  mp_ui_clay_lock();
  Clay_Context *previous = Clay_GetCurrentContext();
  Clay_SetCurrentContext(NULL);
  Clay_SetMaxElementCount(elements);
  Clay_SetMaxMeasureTextCacheWordCount(words);
  unsigned bytes = Clay_MinMemorySize();
  d->arena = malloc(bytes);
  if (d->arena)
    d->clay = Clay_Initialize(
        Clay_CreateArenaWithCapacityAndMemory(bytes, d->arena),
        (Clay_Dimensions){960, 720}, (Clay_ErrorHandler){failure, d});
  if (d->clay)
    Clay_SetMeasureTextFunction(measure, d);
  Clay_SetCurrentContext(previous);
  mp_ui_clay_unlock();
  if (!d->clay || d->error) {
    mp_ui_document_destroy(d);
    return NULL;
  }
  return d;
}
void mp_ui_document_destroy(mp_ui_document *d) {
  if (!d)
    return;
  if(d->active){Clay_SetCurrentContext(d->clay);Clay_EndLayout();Clay_SetCurrentContext(d->previous);mp_ui_clay_unlock();}
  else if (Clay_GetCurrentContext() == d->clay) Clay_SetCurrentContext(NULL);
  free(d->arena);
  free(d);
}
int mp_ui_document_begin(mp_ui_document *d, unsigned width, unsigned height) {
  if (!d || d->active || !width || !height || width > 8192 || height > 8192)
    return -1;
  mp_ui_clay_lock();
  d->replayable = 0;
  d->previous = Clay_GetCurrentContext();
  Clay_SetCurrentContext(d->clay);
  uint64_t style = mp_style_get().generation, theme = mp_theme_generation();
  if (style != d->style || theme != d->theme) {
    d->style = style;
    d->theme = theme;
    Clay_ResetMeasureTextCache();
  }
  d->error = 0;
  d->active = 1;
  Clay_SetLayoutDimensions((Clay_Dimensions){width, height});
  Clay_UpdateScrollContainers(false,(Clay_Vector2){0},0);
  Clay_BeginLayout();
  return 0;
}
Clay_Color mp_ui_clay_color(enum mp_theme_role role) {
  uint32_t c = mp_theme_color(role);
  return (Clay_Color){(float)(c >> 16 & 255), (float)(c >> 8 & 255),
                      (float)(c & 255), 255};
}
static uint32_t rgb(Clay_Color c) {
  return (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | (uint32_t)c.b;
}
static mp_ui_bounds intersect(mp_ui_bounds a, mp_ui_bounds b) {
  int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y,
      r = a.x + a.width < b.x + b.width ? a.x + a.width : b.x + b.width,
      bt = a.y + a.height < b.y + b.height ? a.y + a.height : b.y + b.height;
  return (mp_ui_bounds){x, y, r > x ? r - x : 0, bt > y ? bt - y : 0};
}
void mp_ui_panel_paint(const mp_ui_canvas *c, mp_ui_bounds b, uint32_t color,
                       unsigned radius) {
  if (!c || !c->pixels || b.width <= 0 || b.height <= 0)
    return;
  unsigned limit = (unsigned)(b.width < b.height ? b.width : b.height) / 2;
  if (radius > limit)
    radius = limit;
  mp_ui_bounds clip =
      intersect(b, (mp_ui_bounds){0, 0, (int)c->width, (int)c->height});
  if(!radius&&c->y_stride==1){
    for(int x=clip.x;x<clip.x+clip.width;x++){
      uint32_t *out=c->pixels+(ptrdiff_t)x*c->x_stride+clip.y;
      for(int y=0;y<clip.height;y++)out[y]=color;
    }
    return;
  }
  for (int y = clip.y; y < clip.y + clip.height; y++)
    for (int x = clip.x; x < clip.x + clip.width; x++) {
      if (radius) {
        int dx = x - b.x, dy = y - b.y;
        dx = dx < (int)radius              ? (int)radius - 1 - dx
             : dx >= b.width - (int)radius ? dx - (b.width - (int)radius)
                                           : 0;
        dy = dy < (int)radius               ? (int)radius - 1 - dy
             : dy >= b.height - (int)radius ? dy - (b.height - (int)radius)
                                            : 0;
        if (dx * dx + dy * dy > (int)(radius * radius))
          continue;
      }
      c->pixels[(ptrdiff_t)x * c->x_stride + (ptrdiff_t)y * c->y_stride] =
          color;
    }
}
static void fill_clip(const mp_ui_canvas *c, mp_ui_bounds b, mp_ui_bounds clip,
                      Clay_Color color, unsigned radius) {
  if (color.a <= 0)
    return;
  mp_ui_bounds visible = intersect(b, clip);
  if (color.a >= 255 && !radius) {
    mp_ui_panel_paint(c, visible, rgb(color), 0);
    return;
  }
  if(!radius&&c->y_stride==1){
    for(int x=visible.x;x<visible.x+visible.width;x++)
      mp_pixel_blend_span(c->pixels+(ptrdiff_t)x*c->x_stride+visible.y,
                          (unsigned)visible.height,rgb(color),(unsigned)color.a);
    return;
  }
  int column=c->y_stride==1;
  int outer_count=column?visible.width:visible.height,inner_count=column?visible.height:visible.width;
  uint32_t ink=rgb(color);unsigned alpha=(unsigned)color.a;
  for(int outer=0;outer<outer_count;outer++){
    int x=visible.x+(column?outer:0),y=visible.y+(column?0:outer);
    for(int inner=0;inner<inner_count;inner++,x+=!column,y+=column){
      if (radius) {
        int dx = x - b.x, dy = y - b.y;
        dx = dx < (int)radius              ? (int)radius - 1 - dx
             : dx >= b.width - (int)radius ? dx - (b.width - (int)radius)
                                           : 0;
        dy = dy < (int)radius               ? (int)radius - 1 - dy
             : dy >= b.height - (int)radius ? dy - (b.height - (int)radius)
                                            : 0;
        if (dx * dx + dy * dy > (int)(radius * radius))
          continue;
      }
      uint32_t *p =
          c->pixels + (ptrdiff_t)x * c->x_stride + (ptrdiff_t)y * c->y_stride;
      *p = mp_pixel_blend(*p, ink, alpha);
    }
  }
}
void mp_ui_document_mask(const mp_ui_canvas *c, mp_ui_bounds b, void *data,
                         uint32_t color, void *context) {
  (void)context;
  const uint8_t *mask = mp_style_resolve_icon(data);
  if (!mask || b.width <= 0 || b.height <= 0)
    return;
  for (unsigned y = 0; y < 32; y++)
    for (unsigned x = 0; x < 32; x++) {
      int px = b.x + (int)x, py = b.y + (int)y;
      if (px >= 0 && py >= 0 && (unsigned)px < c->width &&
          (unsigned)py < c->height && mask[y * 32 + x]) {
        uint32_t *p = c->pixels + (ptrdiff_t)px * c->x_stride +
                      (ptrdiff_t)py * c->y_stride;
        *p = mp_pixel_blend(*p, color, mask[y * 32 + x]);
      }
    }
}
int ui_document_layout(mp_ui_document *d)
{
  if(!d||!d->active)return -1;
  (void)Clay_EndLayout();d->active=0;
  Clay_SetCurrentContext(d->previous);mp_ui_clay_unlock();
  return d->error?-1:0;
}
int mp_ui_document_end(mp_ui_document *d, const mp_ui_canvas *c,
                       mp_ui_custom_painter custom, void *context) {
  if (!d || !d->active) return -1;
  if(!c||!c->pixels||!c->width||!c->height){Clay_EndLayout();d->active=0;Clay_SetCurrentContext(d->previous);mp_ui_clay_unlock();return -1;}
  Clay_RenderCommandArray commands = Clay_EndLayout();
  extern int sc_gpu_commands(const Clay_RenderCommandArray *,const mp_ui_canvas *,mp_ui_custom_painter,void *);
  if(sc_gpu_commands(&commands,c,custom,context)){
    d->commands=commands;d->replayable=!d->error;
    d->active=0;Clay_SetCurrentContext(d->previous);mp_ui_clay_unlock();return 0;
  }
  d->active = 0;
  mp_ui_bounds clips[32] = {{0, 0, (int)c->width, (int)c->height}};
  unsigned depth = 0, skipped = 0;
  for (int n = 0; n < commands.length && !d->error; n++) {
    Clay_RenderCommand *cmd = &commands.internalArray[n];
    Clay_BoundingBox r = cmd->boundingBox;
    mp_ui_bounds b = {(int)lroundf(r.x), (int)lroundf(r.y),
                      (int)lroundf(r.width), (int)lroundf(r.height)},
                 clip = clips[depth];
    Clay_RenderData *v = &cmd->renderData;
    if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_RECTANGLE)
      fill_clip(c, b, clip, v->rectangle.backgroundColor,
                (unsigned)v->rectangle.cornerRadius.topLeft);
    else if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_BORDER) {
      Clay_BorderWidth w = v->border.width;
      if (w.left)
        fill_clip(c, (mp_ui_bounds){b.x, b.y, w.left, b.height}, clip,
                  v->border.color, 0);
      if (w.right)
        fill_clip(
            c, (mp_ui_bounds){b.x + b.width - w.right, b.y, w.right, b.height},
            clip, v->border.color, 0);
      if (w.top)
        fill_clip(c, (mp_ui_bounds){b.x, b.y, b.width, w.top}, clip,
                  v->border.color, 0);
      if (w.bottom)
        fill_clip(
            c,
            (mp_ui_bounds){b.x, b.y + b.height - w.bottom, b.width, w.bottom},
            clip, v->border.color, 0);
    } else if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT) {
      char text[2048];
      unsigned bytes = v->text.stringContents.length > 0
                           ? (unsigned)v->text.stringContents.length
                           : 0;
      if (bytes >= sizeof text)
        bytes = sizeof text - 1;
      memcpy(text, v->text.stringContents.chars, bytes);
      text[bytes] = 0;
      mp_ui_bounds visible =
          intersect((mp_ui_bounds){0, 0, (int)c->width, (int)c->height}, clip);
      if(visible.width<=0||visible.height<=0)continue;
      struct mp_font_surface s = {
          c->pixels + (ptrdiff_t)visible.x * c->x_stride +
              (ptrdiff_t)visible.y * c->y_stride,
          (unsigned)visible.width, (unsigned)visible.height, c->x_stride,
          c->y_stride};
      mp_font_draw_px(&s, b.x - visible.x, b.y - visible.y + 3,
                      v->text.fontSize, text, rgb(v->text.textColor));
    } else if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_CUSTOM && custom) {
      mp_ui_bounds visible =
          intersect(clip, (mp_ui_bounds){0, 0, (int)c->width, (int)c->height});
      if(visible.width<=0||visible.height<=0)continue;
      mp_ui_canvas local = {c->pixels + (ptrdiff_t)visible.x * c->x_stride +
                                (ptrdiff_t)visible.y * c->y_stride,
                            (unsigned)visible.width, (unsigned)visible.height,
                            c->x_stride, c->y_stride};
      b.x -= visible.x;
      b.y -= visible.y;
      custom(&local, b, v->custom.customData, rgb(v->custom.backgroundColor),
             context);
    } else if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_SCISSOR_START) {
      if (depth < 31)
        clips[++depth] = intersect(clip, b);
      else
        skipped++;
    } else if (cmd->commandType == CLAY_RENDER_COMMAND_TYPE_SCISSOR_END) {
      if (skipped)
        skipped--;
      else if (depth)
        depth--;
    }
  }
  Clay_SetCurrentContext(d->previous);
  mp_ui_clay_unlock();
  return d->error ? -1 : 0;
}
/* Completed document geometry remains owned by this document's Clay context. */
int mp_ui_document_bounds(mp_ui_document *d,uint32_t id,mp_ui_bounds *out){
 if(!d||!out||d->active)return -1;
 mp_ui_clay_lock();Clay_Context *previous=Clay_GetCurrentContext();Clay_SetCurrentContext(d->clay);
 Clay_ElementData data=Clay_GetElementData((Clay_ElementId){.id=id});Clay_SetCurrentContext(previous);mp_ui_clay_unlock();
 if(!data.found)return -1;
 Clay_BoundingBox b=data.boundingBox;*out=(mp_ui_bounds){(int)lroundf(b.x),(int)lroundf(b.y),(int)lroundf(b.width),(int)lroundf(b.height)};return 0;
}

const char *mp_ui_document_error(const mp_ui_document *d){return d?d->message:"No document";}

/* Sends the last accelerated frame's command list to the GPU compositor again. The commands stay in this document's
 * Clay arena until its next begin; the custom paint data they point to belongs to the caller. */
int ui_document_replay(mp_ui_document *d,const mp_ui_canvas *c,mp_ui_custom_painter custom,void *context)
{
  extern int sc_gpu_commands(const Clay_RenderCommandArray *,const mp_ui_canvas *,mp_ui_custom_painter,void *);
  if(!d||d->active||!d->replayable||!c||!c->pixels)return -1;
  if(mp_style_get().generation!=d->style||mp_theme_generation()!=d->theme){d->replayable=0;return -1;}
  mp_ui_clay_lock();
  Clay_Context *previous=Clay_GetCurrentContext();Clay_SetCurrentContext(d->clay);
  int drawn=sc_gpu_commands(&d->commands,c,custom,context);
  Clay_SetCurrentContext(previous);mp_ui_clay_unlock();
  if(!drawn)d->replayable=0;
  return drawn?0:-1;
}
