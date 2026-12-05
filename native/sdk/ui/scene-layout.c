/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-internal.h"
#include "document-private.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include "../../text-wrap.h"
int sc_resolve(mp_ui_scene *s, const mp_ui_scene_model *m, const char *binding,
               const char *source, unsigned index, mp_ui_scene_value *v) {
  memset(v, 0, sizeof *v);
  if(binding&&source&&!strcmp(binding,"item.unselected")){v->number=(1000-s->item_growth)*255/1000;return 1;}
  if(binding&&source&&!strcmp(binding,"item.has_image")){mp_ui_scene_value im={0};if(m&&m->resolve)m->resolve(m->context,"item.image",source,index,&im);v->number=im.image.pixels!=NULL||(im.flags&MP_UI_SCENE_IMAGE_DMABUF);return 1;}
  if(binding&&source&&!strcmp(binding,"item.focused")){const uint32_t *focused=sc_node(s,s->focus);v->number=!strcmp(sc_text(s->graph,focused[SC_BIND]),source)&&m&&m->selection&&index==m->selection(m->context,source);return 1;}
  if(binding&&source&&!strcmp(binding,"item.selected")){v->number=m&&m->selection&&index==m->selection(m->context,source);return 1;}
  if (!binding || !*binding)
    return 0;
  if (!strncmp(binding,"asset-of:",9)) {
    mp_ui_scene_value name={0};
    if(!m||!m->resolve||!m->resolve(m->context,binding+9,source,index,&name))return 0;
    return sc_asset(s,name.text,v);
  }
  if (!strncmp(binding, "asset:", 6))
    return sc_asset(s, binding + 6, v);
  if (!strncmp(binding, "focus:", 6)) {
    int n = sc_find_node(s, binding + 6);
    v->number = n >= 0 && sc_descendant(s, (unsigned)n);
    return 1;
  }
  return m && m->resolve ? m->resolve(m->context, binding, source, index, v)
                         : 0;
}
int sc_node_visible(mp_ui_scene *s, const mp_ui_scene_model *m, unsigned n,
                    const char *source, unsigned index) {
  const uint32_t *p = sc_node(s, n);
  if (!p[SC_VISIBLE])
    return 1;
  mp_ui_scene_value value;
  sc_resolve(s, m, sc_text(s->graph, p[SC_VISIBLE]), source, index, &value);
  int visible = !!value.number;
  return p[SC_FLAGS] & SC_UNLESS ? !visible : visible;
}
uint32_t sc_color(unsigned c, unsigned fallback) {
  if (c == SC_TRANSPARENT)
    return fallback;
  return c & SC_LITERAL ? c & 0xffffff : mp_theme_color((enum mp_theme_role)c);
}
static Clay_Color clay_color(unsigned c, unsigned opacity) {
  if (c == SC_TRANSPARENT)
    return (Clay_Color){0};
  uint32_t rgb = sc_color(c, 0);
  return (Clay_Color){rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, opacity};
}
static Clay_SizingAxis dimension(unsigned mode, unsigned value) {
  if (mode == SC_GROW)
    return CLAY_SIZING_GROW(0);
  if (mode == SC_FIT_CONTENT)
    return CLAY_SIZING_FIT(0);
  if (mode == SC_PERCENT)
    return CLAY_SIZING_PERCENT((float)value / 10000);
  return CLAY_SIZING_FIXED(value);
}
static mp_scene_paint *paint_item(mp_ui_scene *s, unsigned n,
                                  const char *source, unsigned index,
                                  int active) {
  if (s->paint_count >= MP_UI_SCENE_MAX_ELEMENTS)
    return NULL;
  mp_scene_paint *p = &s->paint[s->paint_count++];
  memset(p, 0, sizeof *p);
  p->node = n;
  p->active = active;p->opacity=s->inherited_opacity;p->source=source;p->index=index;
  const uint32_t *node = sc_node(s, n);
  sc_resolve(s, s->model, sc_text(s->graph, node[SC_BIND]), source, index,
             &p->value);
  const char *text =
      p->value.text ? p->value.text : sc_text(s->graph, node[SC_TEXT_VALUE]);
  snprintf(p->text, sizeof p->text, "%s", text);
  p->value.text = p->text;
  return p;
}
static void emit(mp_ui_scene *, unsigned, const char *, unsigned, int, unsigned,
                 int);
static void children(mp_ui_scene *s, unsigned n, const char *source,
                     unsigned index, int active, unsigned depth) {
  for (unsigned child = n + 1; child < s->graph->end[n];
       child = s->graph->end[child])
    emit(s, child, source, index, active, depth + 1,
         sc_node(s, n)[SC_KIND] == SC_OVERLAY);
}
static void collection_rows(mp_ui_scene *s, unsigned n, unsigned depth, const Clay_ElementDeclaration *list,
                            const char *source, unsigned count, unsigned selected, unsigned first,
                            unsigned columns, unsigned rows, unsigned row_height) {
  const uint32_t *p = sc_node(s, n);
  CLAY(*list) {
    for (unsigned row = 0; row < rows; row++) {
      CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), row_height ? CLAY_SIZING_FIXED((float)row_height) : CLAY_SIZING_GROW(0)},
                       .childGap = (uint16_t)p[SC_GAP]}}) {
        for (unsigned col = 0; col < columns; col++) {
          CLAY(
              {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
               .clip = {.horizontal = !!(p[SC_FLAGS]&SC_CLIP), .vertical = !!(p[SC_FLAGS]&SC_CLIP)}}) {
            unsigned item = first + row * columns + col;
            if (item < count)
              children(s, n, source, item, s->focus == n && item == selected,
                       depth);
          }
        }
      }
    }
  }
}
static void collection(mp_ui_scene *s, unsigned n, unsigned depth, Clay_ElementId id) {
  const uint32_t *p = sc_node(s, n);
  const char *source = sc_text(s->graph, p[SC_BIND]);
  unsigned count = s->model && s->model->count
                       ? s->model->count(s->model->context, source)
                       : 0;
  if (count > 100000)
    count = 100000;
  unsigned selected = s->model && s->model->selection
                          ? s->model->selection(s->model->context, source)
                          : 0;
  if (selected >= count)
    selected = count ? count - 1 : 0;
  /* T097: a fit_rows collection is a scrolling list of fixed-height rows. It shows as many rows as fit in the height
   * the settled layout pass gave it (at most SC_ROWS), so siblings that take space remove rows instead of shrinking
   * them. The first pass of a frame uses the previous layout; the collection's own height does not depend on it. */
  unsigned columns = p[SC_COLUMNS], rows = p[SC_ROWS], row_height = 0;
  if (p[SC_FLAGS] & SC_FIT_ROWS) {
    row_height = sc_node(s, n + 1)[SC_H];
    Clay_ElementData data = Clay_GetElementData(id);
    if (data.found && data.boundingBox.height >= 0) {
      unsigned fit = ((unsigned)data.boundingBox.height + p[SC_GAP]) / (row_height + p[SC_GAP]);
      rows = fit < 1 ? 1 : fit < rows ? fit : rows;
    }
  }
  unsigned slots = columns * rows, first = (selected / slots) * slots;
  if (p[SC_FLAGS] & SC_FOLLOW)
    first = selected >= slots ? (selected / columns - rows + 1) * columns : 0;
  if (!count && p[SC_EMPTY]) {
    mp_scene_paint *paint = paint_item(s, n, NULL, 0, 0);
    if (!paint)
      return;
    paint->kind = SC_TEXT;
    snprintf(paint->text, sizeof paint->text, "%s",
             sc_text(s->graph, p[SC_EMPTY]));
    CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
          .custom = {.customData = paint}}) {}
    return;
  }
  /* A fit_rows list lays its rows out in a floating layer over an empty GROW area. The rows never add to the
   * list's own size (the screen viewport clips, so Clay would grow the whole screen to them instead of compressing
   * the list): the list takes the height its siblings leave, and the row count follows that height. */
  Clay_ElementDeclaration list = {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                                             .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                             .childGap = (uint16_t)p[SC_GAP]}};
  if (row_height) {
    CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
      list.floating = (Clay_FloatingElementConfig){.attachTo = CLAY_ATTACH_TO_PARENT,
                                                   .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT,
                                                   .zIndex = (int16_t)(s->inherited_layer + n)};
      list.clip = (Clay_ClipElementConfig){.vertical = true};
      collection_rows(s, n, depth, &list, source, count, selected, first, columns, rows, row_height);
    }
  } else
    collection_rows(s, n, depth, &list, source, count, selected, first, columns, rows, row_height);
}
static void shelf(mp_ui_scene *s,unsigned n,unsigned depth){
 const uint32_t *p=sc_node(s,n);const char *source=sc_text(s->graph,p[SC_BIND]);
 unsigned count=s->model&&s->model->count?s->model->count(s->model->context,source):0;
 unsigned selected=count&&s->model&&s->model->selection?s->model->selection(s->model->context,source):0;if(count>100000)count=100000;if(selected>=count)selected=0;
 int width=p[SC_W_MODE]==SC_FIXED?(int)p[SC_W]:(int)s->width;
 sc_shelf_observe(s,n,selected,count,s->focus==n,width);
 struct mp_scene_shelf *v=&s->shelf[n];int spacing=(int)p[SC_SHELF_SPACING];
 int first=v->offset/spacing-1;if(first<0)first=0;int last=(v->offset+width)/spacing+1;if(last>=(int)count)last=(int)count-1;
 CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)}}}){
  unsigned limit=0;for(int k=first;k<=last&&limit++<16;k++){
   int growth=sc_shelf_growth(s,n,(unsigned)k);int ew=(int)(p[SC_SHELF_WIDTH]*(p[SC_SHELF_SCALE]-100)*(unsigned)growth/100000),eh=(int)(p[SC_SHELF_HEIGHT]*(p[SC_SHELF_SCALE]-100)*(unsigned)growth/100000);
   int old_growth=s->item_growth;s->item_growth=growth;
   CLAY({.layout={.sizing={CLAY_SIZING_FIXED(p[SC_SHELF_WIDTH]+ew),CLAY_SIZING_FIXED(p[SC_SHELF_HEIGHT]+eh)}},
    .floating={.offset={(float)(k*spacing-v->offset-ew/2),(float)(-eh/2)},.attachTo=CLAY_ATTACH_TO_PARENT,.clipTo=CLAY_CLIP_TO_ATTACHED_PARENT}}){children(s,n,source,(unsigned)k,s->focus==n&&(unsigned)k==selected,depth);}
   s->item_growth=old_growth;
  }
 }
}
static int floor_div(int value,int divisor){
 int q=value/divisor;return q-(value%divisor<0);
}
static void carousel(mp_ui_scene *s,unsigned n,unsigned depth){
 const uint32_t *p=sc_node(s,n);const char *source=sc_text(s->graph,p[SC_BIND]);
 unsigned count=s->model&&s->model->count?s->model->count(s->model->context,source):0;
 if(count>100000)count=100000;
 unsigned selected=count&&s->model->selection?s->model->selection(s->model->context,source):0;
 if(selected>=count)selected=0;
 sc_carousel_observe(s,n,selected,count);
 if(!count){collection(s,n,depth,(Clay_ElementId){0});return;}
 int width=(int)p[SC_W],iw=(int)p[SC_CAROUSEL_WIDTH],ih=(int)p[SC_CAROUSEL_HEIGHT];
 int spacing=(int)p[SC_CAROUSEL_SPACING],offset=s->carousel[n].offset;
 int base=(width-iw)/2,first=floor_div(-base-offset-iw,spacing)+1;
 int last=floor_div(width-1-base-offset,spacing);
 if(count==1)first=last=0;
 unsigned drawn=0;
 for(int k=first;k<=last&&drawn<SC_CAROUSEL_MAX_ITEMS;k++){
  int64_t item=(int64_t)selected+k;
  if(!(p[SC_FLAGS]&SC_WRAP)&&(item<0||item>=count))continue;
  unsigned index=(unsigned)((item%(int64_t)count+count)%count);++drawn;
  CLAY({.layout={.sizing={CLAY_SIZING_FIXED(iw),CLAY_SIZING_FIXED(ih)}},
        .floating={.offset={(float)(base+k*spacing+offset),(float)((int)p[SC_H]-ih)/2},
                   .attachTo=CLAY_ATTACH_TO_PARENT,.clipTo=CLAY_CLIP_TO_ATTACHED_PARENT,
                   .zIndex=(int16_t)n},
        .clip={.horizontal=true,.vertical=true}}){
   children(s,n,source,index,s->focus==n&&index==selected,depth);
  }
 }
}
static void emit(mp_ui_scene *s, unsigned n, const char *source, unsigned index,
                 int item_active, unsigned depth, int overlay_child) {
  if (depth >= MP_UI_SCENE_MAX_DEPTH ||
      s->emitted >= MP_UI_SCENE_MAX_ELEMENTS ||
      !sc_node_visible(s, s->model, n, source, index))
    return;
  const uint32_t *p = sc_node(s, n);
  if(p[SC_KIND]==SC_PRELOAD)return;
  int active = source ? item_active : sc_descendant(s, n);
  unsigned serial = ++s->emitted;
  Clay_ElementId id =
      Clay_GetElementIdWithIndex(CLAY_STRING("sdk-theme-element"), serial);
  if (!source) {
    s->visible[n] = 1;
    s->render_id[n] = id.id;
  }
  unsigned previous_layer=s->inherited_layer;if(p[SC_FLAGS]&SC_LAYER)s->inherited_layer=p[SC_COLUMNS];
  unsigned previous_opacity=s->inherited_opacity;
  unsigned opacity=p[SC_OPACITY];
  if(p[SC_FLAGS]&SC_OPACITY_BIND){mp_ui_scene_value v;sc_resolve(s,s->model,sc_text(s->graph,p[SC_EMPTY]),source,index,&v);unsigned value=v.number<0?0:v.number>255?255:(unsigned)v.number;opacity=(opacity*value+127)/255;}
  s->inherited_opacity=(previous_opacity*opacity+127)/255;
  unsigned width = p[SC_W], height = p[SC_H], wm = p[SC_W_MODE],
           hm = p[SC_H_MODE];
  if (p[SC_KIND]!=SC_CAROUSEL && p[SC_KIND]!=SC_SHELF && active && p[SC_FOCUS_W]) {
    wm = SC_FIXED;
    width = p[SC_FOCUS_W];
  }
  if (p[SC_KIND]!=SC_CAROUSEL && p[SC_KIND]!=SC_SHELF && active && p[SC_FOCUS_H]) {
    hm = SC_FIXED;
    height = p[SC_FOCUS_H];
  }
  if (p[SC_KIND]!=SC_CAROUSEL && p[SC_KIND]!=SC_SHELF && s->motion_ready && p[SC_W_MODE] == SC_FIXED && p[SC_FOCUS_W]) {
    wm = SC_FIXED;
    width = (unsigned)s->size_value[n][0];
  }
  if (p[SC_KIND]!=SC_CAROUSEL && p[SC_KIND]!=SC_SHELF && s->motion_ready && p[SC_H_MODE] == SC_FIXED && p[SC_FOCUS_H]) {
    hm = SC_FIXED;
    height = (unsigned)s->size_value[n][1];
  }
  mp_scene_paint *paint = NULL;
  int leaf = p[SC_KIND] >= SC_TEXT && !sc_is_collection(p[SC_KIND]) &&
             p[SC_KIND] != SC_SPACER;
  if (leaf) {
    paint = paint_item(s, n, source, index, active);
    if (!paint)
      return;
    if (p[SC_KIND] == SC_TEXT || p[SC_KIND] == SC_BUTTON) {
      if (wm == SC_FIT_CONTENT) {
        wm = SC_FIXED;
        width = mp_font_width_px(paint->value.text, p[SC_FONT]);
        if (width > 8192)
          width = 8192;
      }
      if (hm == SC_FIT_CONTENT) {
        hm = SC_FIXED;
        struct mp_text_layout layout;unsigned wrap=width;
        if(wm!=SC_FIXED){Clay_ElementData data=Clay_GetElementData(id);wrap=data.found?(unsigned)data.boundingBox.width:s->width;}
        if(!wrap)wrap=s->width;
        mp_text_wrap(paint->value.text,wrap,p[SC_FONT],p[SC_LINES],p[SC_FLAGS]&SC_SENTENCE?MP_TEXT_SENTENCE_ELLIPSIS:p[SC_FLAGS]&SC_TEXT_CLIP?MP_TEXT_CLIP:MP_TEXT_ELLIPSIS,&layout);
        height=layout.box_height;
        if(p[SC_FLAGS]&SC_LAST_LINE)height-=mp_text_last_line_offset(&layout,p[SC_FONT]);
        if(p[SC_FLAGS]&SC_RESERVE_LINES){unsigned reserved=p[SC_LINES]*mp_font_line_height_px(p[SC_FONT]);if(height<reserved)height=reserved;}
      }
    }
    if (p[SC_KIND] == SC_ICON) {
      if (wm == SC_FIT_CONTENT) {
        wm = SC_FIXED;
        width = 32;
      }
      if (hm == SC_FIT_CONTENT) {
        hm = SC_FIXED;
        height = 32;
      }
    }
  }
  unsigned bg =
      active && p[SC_FOCUS_BG] != SC_TRANSPARENT ? p[SC_FOCUS_BG] : p[SC_BG];
  Clay_ElementDeclaration decl = {
      .id = id,
      .layout = {.sizing = {dimension(wm, width), dimension(hm, height)},
                 .padding = {(uint16_t)p[SC_PAD_L], (uint16_t)p[SC_PAD_R],
                             (uint16_t)p[SC_PAD_T], (uint16_t)p[SC_PAD_B]},
                 .childGap = (uint16_t)p[SC_GAP],
                 .childAlignment = {p[SC_ALIGN_X] == 1   ? CLAY_ALIGN_X_CENTER
                                    : p[SC_ALIGN_X] == 2 ? CLAY_ALIGN_X_RIGHT
                                                         : CLAY_ALIGN_X_LEFT,
                                    p[SC_ALIGN_Y] == 1   ? CLAY_ALIGN_Y_CENTER
                                    : p[SC_ALIGN_Y] == 2 ? CLAY_ALIGN_Y_BOTTOM
                                                         : CLAY_ALIGN_Y_TOP},
                 .layoutDirection = p[SC_KIND] == SC_ROW ? CLAY_LEFT_TO_RIGHT
                                                         : CLAY_TOP_TO_BOTTOM},
      .backgroundColor = clay_color(bg, (p[SC_FLAGS]&SC_BG_ALPHA)?(s->inherited_opacity*p[SC_FIT]+127)/255:s->inherited_opacity),
      .cornerRadius = CLAY_CORNER_RADIUS(p[SC_KIND]==SC_SHELF?0:p[SC_RADIUS]),
      .clip = {.horizontal = !!(p[SC_FLAGS] & SC_CLIP),
               .vertical = !!(p[SC_FLAGS] & SC_CLIP)}};
  if (p[SC_BORDER] != SC_TRANSPARENT && p[SC_BORDER_WIDTH] && !(p[SC_FLAGS]&SC_BORDER_OUTSIDE) && (!(p[SC_FLAGS]&SC_FOCUS_BORDER)||active))
    decl.border = (Clay_BorderElementConfig){
        .color = clay_color(p[SC_BORDER], 255),
        .width = CLAY_BORDER_OUTSIDE(p[SC_BORDER_WIDTH])};
  if (paint)
    decl.custom.customData = paint;
  if (overlay_child || (p[SC_FLAGS] & SC_ABSOLUTE))
    decl.floating = (Clay_FloatingElementConfig){
        .offset = {(float)(int32_t)p[SC_X], (float)(int32_t)p[SC_Y]},
        .attachTo = overlay_child ? CLAY_ATTACH_TO_PARENT : CLAY_ATTACH_TO_ROOT,
        .zIndex = (int16_t)(s->inherited_layer+n),
        .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT};
  if((overlay_child||(p[SC_FLAGS]&SC_ABSOLUTE))&&(p[SC_FLAGS]&SC_BOTTOM))decl.floating.attachPoints=(Clay_FloatingAttachPoints){.element=CLAY_ATTACH_POINT_LEFT_BOTTOM,.parent=CLAY_ATTACH_POINT_LEFT_BOTTOM};
  CLAY(decl) {
    if(p[SC_KIND]==SC_COLUMN&&(p[SC_FLAGS]&SC_FOLLOW)){
      sc_stack_observe(s,n);struct mp_scene_shelf *v=&s->shelf[n];
      Clay_ElementData data=Clay_GetElementData(id);int wrap=data.found?(int)data.boundingBox.width:(int)s->width;wrap-=(int)(p[SC_PAD_L]+p[SC_PAD_R]);if(wrap<1)wrap=1;
      CLAY({.layout={.sizing={CLAY_SIZING_FIXED(wrap),CLAY_SIZING_FIT(0)},.layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=(uint16_t)p[SC_GAP]},.floating={.offset={(float)p[SC_PAD_L],(float)((int)p[SC_PAD_T]-v->offset)},.attachTo=CLAY_ATTACH_TO_PARENT,.clipTo=CLAY_CLIP_TO_ATTACHED_PARENT,.zIndex=(int16_t)(s->inherited_layer+n)}}){children(s,n,source,index,active,depth);}
    }else if(p[SC_KIND]==SC_SHELF)shelf(s,n,depth);
    else if(p[SC_KIND]==SC_CAROUSEL)carousel(s,n,depth);
    else if (p[SC_KIND] == SC_COLLECTION)
      collection(s, n, depth, id);
    else
      children(s, n, source, index, active, depth);
    if((p[SC_FLAGS]&SC_BORDER_OUTSIDE)&&p[SC_BORDER]!=SC_TRANSPARENT&&p[SC_BORDER_WIDTH]&&(!(p[SC_FLAGS]&SC_FOCUS_BORDER)||active)){
      mp_scene_paint *outline=paint_item(s,n,source,index,active);
      if(outline){outline->kind=SC_OUTLINE;CLAY({.layout={.sizing={CLAY_SIZING_GROW(0),CLAY_SIZING_GROW(0)}},.custom={.customData=outline},.floating={.attachTo=CLAY_ATTACH_TO_PARENT,.clipTo=CLAY_CLIP_TO_NONE,.zIndex=(int16_t)(s->inherited_layer+n+MP_UI_SCENE_MAX_NODES)}}){}}

    }
  }
  s->inherited_opacity=previous_opacity;s->inherited_layer=previous_layer;
}
static int build_document(mp_ui_scene *s,const mp_ui_canvas *canvas)
{
  s->paint_count=s->emitted=0;s->inherited_opacity=255;s->item_growth=0;s->inherited_layer=0;
  memset(s->visible,0,sizeof s->visible);memset(s->render_id,0,sizeof s->render_id);
  if(mp_ui_document_begin(s->document,canvas->width,canvas->height))return -1;
  CLAY({.id=CLAY_ID("sdk-theme-viewport"),
        .layout={.sizing={CLAY_SIZING_FIXED(canvas->width),CLAY_SIZING_FIXED(canvas->height)}},
        .backgroundColor=clay_color(s->graph->screen[s->screen].word[3],255),
        .clip={.horizontal=true,.vertical=true}}){
    emit(s,s->graph->screen[s->screen].word[1],NULL,0,0,0,0);
  }
  return 0;
}
int mp_ui_scene_draw(mp_ui_scene *s, const mp_ui_scene_model *m,
                     const mp_ui_canvas *canvas) {
  if (!s || !s->graph || !canvas || !canvas->pixels || !canvas->width ||
      !canvas->height || canvas->width > 8192 || canvas->height > 8192)
    return -1;
  if (!s->document)
    s->document = mp_ui_document_create(MP_UI_SCENE_MAX_ELEMENTS, 4096);
  if (!s->document)
    return -1;
  /* Opaque scenes can render in cached RAM before a contiguous framebuffer
   * copy. Alpha blends against uncached DRM memory otherwise dominate frames. */
  const mp_ui_canvas *destination=canvas;mp_ui_canvas cached;
  size_t pixels=(size_t)canvas->width*canvas->height;
  int buffered=s->graph->screen[s->screen].word[3]!=SC_TRANSPARENT&&
    canvas->y_stride==1&&canvas->x_stride<0&&-canvas->x_stride>=(ptrdiff_t)canvas->height&&pixels<=4*1024*1024;
  if(buffered&&s->frame_pixels<pixels){
    uint32_t *next=realloc(s->frame,pixels*4);
    if(next){s->frame=next;s->frame_pixels=pixels;}else buffered=0;
  }
  if(buffered){cached=(mp_ui_canvas){s->frame+(canvas->width-1)*canvas->height,canvas->width,canvas->height,-(ptrdiff_t)canvas->height,1};canvas=&cached;}
  s->width = canvas->width;
  s->height = canvas->height;
  s->model = m;s->live_ready=0;
  for(unsigned i=0;i<32;i++)s->asset[i].pinned=0;
  /* Keep the settling pass for variable workspace geometry. Carousel items
   * also inherit their parent's layer to preserve dependency order. */
  if(build_document(s,canvas)||ui_document_layout(s->document)||build_document(s,canvas)||ui_document_layout(s->document)||build_document(s,canvas)){
    s->model=NULL;return -1;
  }
  int result = mp_ui_document_end(s->document, canvas, sc_paint, s);
  if (result)
    snprintf(s->error, sizeof s->error, "%s",
             mp_ui_document_error(s->document));
  for (unsigned i = 0; i < s->graph->nodes; i++)
    if (s->visible[i] &&
        mp_ui_document_bounds(s->document, s->render_id[i], &s->bounds[i]))
      s->visible[i] = 0;
  sc_repair_focus(s);
  s->model = NULL;
  int accelerated=0;
  extern int sc_gpu_frame_done(void);accelerated=sc_gpu_frame_done();
  if(!result&&accelerated){s->live_ready=1;s->live_revision=s->revision;s->live_screen=s->screen;}
  if(buffered&&!result&&!accelerated)for(unsigned x=0;x<canvas->width;x++)
    memcpy(destination->pixels+(ptrdiff_t)x*destination->x_stride,
           canvas->pixels+(ptrdiff_t)x*canvas->x_stride,(size_t)canvas->height*4);
  return result;
}

/* UI 1.26: a new video frame without any other change. The previous accelerated draw's layout and GPU command list
 * are kept; only the live image paint items are resolved again, so no Clay layout pass runs. */
int mp_ui_scene_draw_live(mp_ui_scene *s,const mp_ui_scene_model *m,const mp_ui_canvas *canvas)
{
  if(!s||!m||!canvas||!canvas->pixels||!s->live_ready||!s->graph||!s->document||s->live_revision!=s->revision||
     s->live_screen!=s->screen||canvas->width!=s->width||canvas->height!=s->height||
     mp_ui_scene_wait(s,s->motion_now)!=UINT_MAX)
    return -1;
  unsigned live=0;
  for(unsigned i=0;i<s->paint_count;i++){
    mp_scene_paint *p=&s->paint[i];
    if(!(p->value.flags&MP_UI_SCENE_IMAGE_LIVE))continue;
    mp_ui_scene_value value={0};
    sc_resolve(s,m,sc_text(s->graph,sc_node(s,p->node)[SC_BIND]),p->source,p->index,&value);
    if(!(value.flags&MP_UI_SCENE_IMAGE_LIVE)||(!value.image.pixels&&!(value.flags&MP_UI_SCENE_IMAGE_DMABUF))){s->live_ready=0;return -1;}
    value.text=p->text;p->value=value;live++;
  }
  if(!live)return -1;
  s->model=m;
  int result=ui_document_replay(s->document,canvas,sc_paint,s);
  s->model=NULL;
  extern int sc_gpu_frame_done(void);
  if(result||!sc_gpu_frame_done()){s->live_ready=0;return -1;}
  return 0;
}
