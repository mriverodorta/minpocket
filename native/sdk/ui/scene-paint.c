/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene-nv12.h"
#include <stdlib.h>
#include "../../pixel.h"
#include "../../text-wrap.h"
#include "scene-internal.h"
#include <stdio.h>
#include <string.h>
#include "scene-fade.h"
static uint32_t *pixel(const mp_ui_canvas *c, int x, int y) {
  return c->pixels + (ptrdiff_t)x * c->x_stride + (ptrdiff_t)y * c->y_stride;
}
static void rectangle(const mp_ui_canvas *c, mp_ui_bounds b, uint32_t ink,
                      unsigned radius, unsigned opacity) {
  if (opacity >= 255) {
    mp_ui_panel_paint(c, b, ink, radius);
    return;
  }
  int x0 = b.x > 0 ? b.x : 0, y0 = b.y > 0 ? b.y : 0,
      x1 = b.x + b.width < (int)c->width ? b.x + b.width : (int)c->width,
      y1 = b.y + b.height < (int)c->height ? b.y + b.height : (int)c->height;
  int column=c->y_stride==1;
  int outer_count=column?x1-x0:y1-y0,inner_count=column?y1-y0:x1-x0;
  ptrdiff_t stride=column?c->y_stride:c->x_stride;
  for(int outer=0;outer<outer_count;outer++){
    uint32_t *out=pixel(c,x0+(column?outer:0),y0+(column?0:outer));
    for(int inner=0;inner<inner_count;inner++,out+=stride)*out=mp_pixel_blend(*out,ink,opacity);
  }
}
static void text(const mp_ui_canvas *c, mp_ui_bounds b, const char *value,
                 unsigned size, unsigned lines, unsigned align_x,
                 unsigned align_y, uint32_t ink,unsigned opacity,unsigned flags) {
  if (b.width <= 0 || b.height <= 0 || !value || !*value)
    return;
  struct mp_text_layout layout;
  mp_text_wrap(value, (unsigned)b.width, size, lines, flags&SC_SENTENCE?MP_TEXT_SENTENCE_ELLIPSIS:flags&SC_TEXT_CLIP?MP_TEXT_CLIP:MP_TEXT_ELLIPSIS,
               &layout);
  int y=b.y;if(flags&SC_LAST_LINE)y-=(int)mp_text_last_line_offset(&layout,size);
  if(align_y==1)y+=(b.height-(int)layout.ink_height)/2-layout.ink_top;
  else if(align_y==2)y+=b.height-(int)layout.ink_height-layout.ink_top;
  struct mp_font_surface surface = {c->pixels, c->width, c->height, c->x_stride,
                                    c->y_stride};
  for (unsigned i = 0; i < layout.count; i++) {
    int width = (int)mp_font_width_px(layout.lines[i], size);
    int x = b.x + (align_x == 1   ? (b.width - width) / 2
                   : align_x == 2 ? b.width - width
                                  : 0);
    mp_font_draw_px_alpha(&surface, x, y + (int)i * layout.line_height, size,
                    layout.lines[i], ink,opacity);
  }
}
static void image(const mp_ui_canvas *c, mp_ui_bounds b,
                  const mp_ui_scene_image *im, const uint32_t *n,
                  uint32_t ink,mp_ui_scene *scene) {
  if (!im->pixels || !im->width || !im->height || im->width > 8192 ||
      im->height > 8192 || im->format > MP_UI_SCENE_MASK || b.width <= 0 ||
      b.height <= 0 || (im->format == MP_UI_SCENE_INDEXED && !im->palette))
    return;
  unsigned sw = im->width, sh = im->height, sx = 0, sy = 0;
  mp_ui_bounds target = b;
  if (n[SC_FIT] == 0) {
    if ((uint64_t)sw * b.height > (uint64_t)sh * b.width) {
      unsigned width = (unsigned)((uint64_t)sh * b.width / b.height);
      if (!width)
        width = 1;
      sx = (sw - width) / 2;
      sw = width;
    } else {
      unsigned height = (unsigned)((uint64_t)sw * b.height / b.width);
      if (!height)
        height = 1;
      sy = (sh - height) / 2;
      sh = height;
    }
  } else if (n[SC_FIT] == 1) {
    if ((uint64_t)sw * b.height > (uint64_t)sh * b.width)
      target.height = (int)((uint64_t)b.width * sh / sw);
    else
      target.width = (int)((uint64_t)b.height * sw / sh);
    target.x += (b.width - target.width) / 2;
    target.y += (b.height - target.height) / 2;
  }
  unsigned scale_w=(unsigned)b.width,scale_h=0,offset_x=0,offset_y=0;
  if(n[SC_FIT]==3){scale_h=(unsigned)(((uint64_t)scale_w*im->height+im->width-1)/im->width);if(scale_h<(unsigned)b.height){scale_h=(unsigned)b.height;scale_w=(unsigned)(((uint64_t)scale_h*im->width+im->height-1)/im->height);}offset_x=(scale_w-(unsigned)b.width)/2;offset_y=(scale_h-(unsigned)b.height)/2;}
  if (target.width <= 0 || target.height <= 0)
    return;
  int x0 = target.x > 0 ? target.x : 0, y0 = target.y > 0 ? target.y : 0,
      x1 = target.x + target.width < (int)c->width ? target.x + target.width
                                                   : (int)c->width,
      y1 = target.y + target.height < (int)c->height ? target.y + target.height
                                                     : (int)c->height;
  if(n[SC_FIT]!=3&&!(n[SC_FLAGS]&SC_CURVED)&&n[SC_OPACITY]==255&&!n[SC_FADE_L]&&!n[SC_FADE_R]&&!n[SC_FADE_T]&&!n[SC_FADE_B]&&
     sc_raster_image(scene,c,target,im,sx,sy,sw,sh))return;
  for(int x=x0;x<x1;x++)scene->sample_x[x-x0]=n[SC_FIT]==3?(unsigned)((uint64_t)(x-target.x+(int)offset_x)*im->width/scale_w):sx+(unsigned)((uint64_t)(x-target.x)*sw/(unsigned)target.width);
  for(int y=y0;y<y1;y++)scene->sample_y[y-y0]=n[SC_FIT]==3?(unsigned)((uint64_t)(y-target.y+(int)offset_y)*im->height/scale_h):sy+(unsigned)((uint64_t)(y-target.y)*sh/(unsigned)target.height);
  unsigned extents[4];int fades=0;
  for(unsigned d=0;d<4;d++){extents[d]=(unsigned)(d<2?target.width:target.height)*n[SC_FADE_L+d]/100;fades|=extents[d]!=0;}
  int column=c->y_stride==1;
  int outer_count=column?x1-x0:y1-y0,inner_count=column?y1-y0:x1-x0;
  ptrdiff_t stride=column?c->y_stride:c->x_stride;
  for(int outer=0;outer<outer_count;outer++){
    int x=x0+(column?outer:0),y=y0+(column?0:outer);
    uint32_t *out=pixel(c,x,y);
    for(int inner=0;inner<inner_count;inner++,x+=!column,y+=column,out+=stride){
      unsigned px=scene->sample_x[x-x0],py=scene->sample_y[y-y0];
      ptrdiff_t at =
          (ptrdiff_t)px * im->x_stride + (ptrdiff_t)py * im->y_stride;
      uint32_t rgb;
      unsigned alpha = n[SC_OPACITY];
      if (im->format == MP_UI_SCENE_INDEXED)
        rgb = im->palette[((const uint8_t *)im->pixels)[at]];
      else if (im->format == MP_UI_SCENE_MASK) {
        rgb = ink;
        alpha = (alpha * ((const uint8_t *)im->pixels)[at] + 127) / 255;
      } else {
        rgb = ((const uint32_t *)im->pixels)[at];
        if (im->format == MP_UI_SCENE_RGBA) {
          alpha = (alpha * (rgb & 255) + 127) / 255;
          rgb >>= 8;
        }
      }
      unsigned pos[] = {(unsigned)(x - target.x),
                        (unsigned)(target.width - 1 - (x - target.x)),
                        (unsigned)(y - target.y),
                        (unsigned)(target.height - 1 - (y - target.y))};
      if(n[SC_FLAGS]&SC_CURVED)alpha=(alpha*sc_curved_alpha((unsigned)target.width,(unsigned)target.height,n[SC_FADE_L],n[SC_FADE_B],n[SC_FADE_T],(unsigned)(x-target.x),(unsigned)(y-target.y))+127)/255;
      else if(fades)for (unsigned d = 0; d < 4; d++) {
        unsigned extent = extents[d];
        if (extent && pos[d] < extent)
          alpha = (unsigned)((uint64_t)alpha * pos[d] / extent);
      }
      if (alpha) {
        *out = alpha == 255 ? rgb : mp_pixel_blend(*out, rgb, alpha);
      }
    }
  }
}
void sc_paint(const mp_ui_canvas *c, mp_ui_bounds b, void *payload,
              uint32_t unused, void *context) {
  (void)unused;
  mp_ui_scene *s = context;
  mp_scene_paint *paint = payload;
  if (!paint || b.width <= 0 || b.height <= 0)
    return;
  uint32_t effective[MP_SCENE_NODE_WORDS];memcpy(effective,sc_node(s,paint->node),sizeof effective);effective[SC_OPACITY]=paint->opacity;const uint32_t *n=effective;
  unsigned kind = paint->kind ? paint->kind : n[SC_KIND];
  mp_ui_scene_value *v = &paint->value;
  unsigned fg = paint->active && n[SC_FOCUS_FG] != SC_TRANSPARENT
                    ? n[SC_FOCUS_FG]
                    : n[SC_FG],
           bg = paint->active && n[SC_FOCUS_BG] != SC_TRANSPARENT
                    ? n[SC_FOCUS_BG]
                    : n[SC_BG];
  uint32_t ink = sc_color(fg, mp_theme_color(MP_TC_TEXT));
  if (v->flags & MP_UI_SCENE_DISABLED)
    ink = mp_theme_color(MP_TC_DISABLED);
  if (bg != SC_TRANSPARENT)
    rectangle(c, b, sc_color(bg, 0), n[SC_RADIUS], (n[SC_FLAGS]&SC_BG_ALPHA)?(n[SC_OPACITY]*n[SC_FIT]+127)/255:n[SC_OPACITY]);
  if (kind == SC_COMPONENT) {
    if (s->model && s->model->component)
      s->model->component(s->model->context, sc_text(s->graph, n[SC_BIND]), c,
                          b);
    return;
  }
  if(kind==SC_OUTLINE){int z=(int)n[SC_BORDER_WIDTH];uint32_t color=sc_color(n[SC_BORDER],mp_theme_color(MP_TC_ACCENT));rectangle(c,(mp_ui_bounds){b.x-z,b.y-z,b.width+2*z,z},color,0,paint->opacity);rectangle(c,(mp_ui_bounds){b.x-z,b.y+b.height,b.width+2*z,z},color,0,paint->opacity);rectangle(c,(mp_ui_bounds){b.x-z,b.y,z,b.height},color,0,paint->opacity);rectangle(c,(mp_ui_bounds){b.x+b.width,b.y,z,b.height},color,0,paint->opacity);return;}
  if (kind == SC_IMAGE || kind == SC_ICON) {
    mp_ui_scene_image im = v->image;
    if (kind == SC_IMAGE && (v->flags & MP_UI_SCENE_IMAGE_DMABUF) && !im.pixels) {
      /* UI 1.27: a dmabuf video frame reaches the CPU renderer only without the GPU compositor: convert it. */
      static uint32_t *converted;
      static size_t converted_pixels;
      const mp_ui_scene_dmabuf *d = &v->image_dmabuf;
      size_t pixels = (size_t)d->width * d->height;
      if (pixels > converted_pixels) {
        uint32_t *grown = realloc(converted, pixels * 4);
        if (!grown)
          return;
        converted = grown;
        converted_pixels = pixels;
      }
      if (sc_nv12_to_xrgb(d, converted))
        return;
      im = (mp_ui_scene_image){converted, NULL, d->width, d->height, MP_UI_SCENE_RGB, 1, (ptrdiff_t)d->width};
    }
    if (kind == SC_ICON && v->icon)
      im = (mp_ui_scene_image){mp_style_resolve_icon(v->icon),
                               NULL,
                               32,
                               32,
                               MP_UI_SCENE_MASK,
                               1,
                               32};
    image(c, b, &im, n, ink,s);
    return;
  }
  if (kind == SC_SETTING) {
    struct mp_ui_setting_row row = {.label = v->text,
                                    .kind = (enum mp_ui_setting_kind)v->kind,
                                    .value = v->number,
                                    .minimum = v->minimum,
                                    .maximum = v->maximum,
                                    .step = v->step};
    snprintf(row.text, sizeof row.text, "%s", v->detail ? v->detail : "");
    mp_ui_setting_paint(c, b, &row, NULL, paint->active, v->note, v->icon);
    return;
  }
  if (kind == SC_SLIDER || kind == SC_SWITCH || kind == SC_FIELD ||
      kind == SC_PROGRESS) {
    mp_ui_form_item form = {.kind = kind == SC_SWITCH     ? MP_UI_FORM_SWITCH
                                    : kind == SC_FIELD    ? MP_UI_FORM_FIELD
                                    : kind == SC_PROGRESS ? MP_UI_FORM_PROGRESS
                                                          : MP_UI_FORM_ROW,
                            .text = v->text,
                            .value = v->detail,
                            .focused = paint->active,
                            .checked = !!(v->flags & MP_UI_SCENE_CHECKED),
                            .disabled = !!(v->flags & MP_UI_SCENE_DISABLED)};
    char value[32];
    if (kind == SC_PROGRESS) {
      snprintf(value, sizeof value, "%d", v->number);
      form.value = value;
    }
    mp_ui_form_paint(c, b, &form);
    if (kind == SC_SLIDER) {
      int range = v->maximum - v->minimum,
          amount = range > 0 ? (v->number - v->minimum) * 100 / range : 0;
      if (amount < 0)
        amount = 0;
      if (amount > 100)
        amount = 100;
      snprintf(value, sizeof value, "%d", amount);
      form = (mp_ui_form_item){.kind = MP_UI_FORM_PROGRESS, .value = value};
      mp_ui_form_paint(
          c,
          (mp_ui_bounds){b.x + b.width / 2, b.y + b.height - 8, b.width / 2, 6},
          &form);
    }
    return;
  }
  if (kind == SC_TEXT || kind == SC_BUTTON)
    text(c, b, v->text, n[SC_KIND]==SC_CAROUSEL?21:n[SC_FONT], n[SC_LINES], n[SC_TEXT_ALIGN],
         n[SC_ALIGN_Y], ink,paint->opacity,n[SC_FLAGS]);
}

/* Native glyph rasterization remains shared with CPU drawing. The GPU caches
 * this white coverage image and applies theme colors during composition. */
int sc_glyph_render(mp_ui_scene *s,const mp_scene_paint *p,const uint32_t *n,mp_ui_bounds *bounds,uint32_t *pixels){
 mp_ui_bounds b={0,0,bounds->width,bounds->height};mp_ui_canvas c={pixels,(unsigned)b.width,(unsigned)b.height,1,b.width};
 if(n[SC_KIND]==SC_TEXT||n[SC_KIND]==SC_BUTTON){text(&c,b,p->value.text,n[SC_FONT],n[SC_LINES],n[SC_TEXT_ALIGN],n[SC_ALIGN_Y],0xffffff,255,n[SC_FLAGS]&~SC_LAST_LINE);return 1;}
 if(n[SC_KIND]==SC_ICON){mp_ui_scene_image im=p->value.image;if(p->value.icon)im=(mp_ui_scene_image){mp_style_resolve_icon(p->value.icon),NULL,32,32,MP_UI_SCENE_MASK,1,32};uint32_t copy[MP_SCENE_NODE_WORDS];memcpy(copy,n,sizeof copy);copy[SC_OPACITY]=255;image(&c,b,&im,copy,0xffffff,s);return 1;}
 return 0;
}
