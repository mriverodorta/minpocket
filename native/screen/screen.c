// SPDX-License-Identifier: GPL-2.0-only
#include "screen.h"
#include "../pixel.h"
#include "../text-wrap.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
enum { SCROLL_CONTAINER = 7, SCROLL_X = 1, SCROLL_Y = 2 };
struct node_state {
 struct mp_ui_rect box,content,clip;
 struct mp_ui_rect layout_box;
 struct mp_screen_scroll_position scroll_min,scroll_max;
 unsigned visible,enabled,opacity,width,height;
 struct mp_text_layout text;
 struct mp_screen_value properties[MP_SCREEN_PROPERTIES];
 struct mp_screen_image image;
};
struct mp_screen {
 const struct mp_screen_document *document;
 struct mp_screen_registry registry;struct mp_screen_host host;
 struct node_state nodes[MP_SCREEN_NODES];
 struct mp_screen_scroll_position scroll[MP_SCREEN_NODES];
 unsigned focus,laid_out,resolved,has_scroll;struct mp_box_workspace workspace;
};
static unsigned max_u(unsigned a,unsigned b){return a>b?a:b;}
static unsigned bound(unsigned value,unsigned low,unsigned high){return value<low?low:value>high?high:value;}
static struct mp_ui_rect intersect(struct mp_ui_rect a,struct mp_ui_rect b)
{
 int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y;
 int64_t right=(int64_t)a.x+a.width,bottom=(int64_t)a.y+a.height;
 if(right>(int64_t)b.x+b.width)right=(int64_t)b.x+b.width;
 if(bottom>(int64_t)b.y+b.height)bottom=(int64_t)b.y+b.height;
 return (struct mp_ui_rect){x,y,right>x?(unsigned)(right-x):0,bottom>y?(unsigned)(bottom-y):0};
}
static int identifier(const char *s)
{
 if(!s||!isalpha((unsigned char)*s)||strlen(s)>63)return 0;
 for(;*s;s++)if(!isalnum((unsigned char)*s)&&!strchr("_.-",*s))return 0;
 return 1;
}
static int hash_valid(const char *s)
{if(!s||strlen(s)!=64)return 0;for(;*s;s++)if(!strchr("0123456789abcdef",*s))return 0;return 1;}
static const struct mp_screen_registration *registration(const struct mp_screen_registry *r,unsigned id)
{for(unsigned i=0;i<r->count;i++)if(r->entries[i].component->id==id)return &r->entries[i];return NULL;}
static int component_valid(const struct mp_screen_component *c)
{
 if(!c||!identifier(c->name)||!hash_valid(c->schema_hash)||!c->version||c->version>65535||!c->id||c->id>=MP_SCREEN_NONE||c->children>1||c->focusable>1||c->property_count>MP_SCREEN_PROPERTIES||(c->property_count&&!c->properties))return 0;
 for(unsigned i=0;i<c->property_count;i++){
  const struct mp_screen_property_spec *p=&c->properties[i];
  if(!identifier(p->name)||p->kind<MP_SCREEN_INTEGER||p->kind>MP_SCREEN_COLOR||p->minimum>p->maximum||p->max_bytes>MP_SCREEN_TEXT_BYTES||p->bindable>1||!p->choices||strlen(p->choices)>255)return 0;
  for(unsigned j=0;j<i;j++)if(!strcmp(c->properties[j].name,p->name))return 0;
 }
 return 1;
}
void mp_screen_registry_init(struct mp_screen_registry *r)
{
 if(!r)return;
 memset(r,0,sizeof *r);r->name=mp_screen_core_registry_name;r->catalog_hash=mp_screen_core_catalog_hash;r->version=mp_screen_core_registry_version;
 for(unsigned i=0;i<mp_screen_core_component_count;i++)r->entries[r->count++]=(struct mp_screen_registration){.component=&mp_screen_core_components[i]};
}
int mp_screen_registry_add(struct mp_screen_registry *r,const struct mp_screen_component *c,
 mp_screen_measure_fn measure,mp_screen_paint_fn paint,void *context)
{
 if(!r||r->count>=MP_SCREEN_COMPONENTS||!component_valid(c)||c->id<1024||!measure||!paint)return MP_SCREEN_COMPONENT_ERROR;
 for(unsigned i=0;i<r->count;i++)if(r->entries[i].component->id==c->id||!strcmp(r->entries[i].component->name,c->name))return MP_SCREEN_COMPONENT_ERROR;
 r->entries[r->count++]=(struct mp_screen_registration){c,measure,paint,context};return 0;
}
int mp_screen_registry_implement(struct mp_screen_registry *r,const char *name,
 mp_screen_measure_fn measure,mp_screen_paint_fn paint,void *context)
{
 if(!r||!name||!measure||!paint||r->count>MP_SCREEN_COMPONENTS)return MP_SCREEN_COMPONENT_ERROR;
 for(unsigned i=0;i<r->count;i++){struct mp_screen_registration *entry=&r->entries[i];if(!strcmp(entry->component->name,name)){
  if(entry->component->id<1024||entry->measure||entry->paint)return MP_SCREEN_COMPONENT_ERROR;
  entry->measure=measure;entry->paint=paint;entry->context=context;return 0;
 }}return MP_SCREEN_COMPONENT_ERROR;
}
const struct mp_screen_component *mp_screen_component_find(const struct mp_screen_registry *r,const char *name)
{
 if(!r||!name||r->count>MP_SCREEN_COMPONENTS)return NULL;
 for(unsigned i=0;i<r->count;i++)if(!strcmp(r->entries[i].component->name,name))return r->entries[i].component;
 return NULL;
}
static int property_valid(struct mp_screen_value v,const struct mp_screen_property_spec *p)
{
 if(v.kind!=p->kind)return 0;
 if(v.kind==MP_SCREEN_STRING){
  if(!v.string||strlen(v.string)>p->max_bytes)return 0;
  if(p->choices[0]){char choice[MP_SCREEN_TEXT_BYTES+3];size_t n=strlen(v.string);choice[0]='|';memcpy(choice+1,v.string,n);choice[n+1]='|';choice[n+2]=0;if(!strstr(p->choices,choice))return 0;}
  return 1;
 }
 return v.integer>=p->minimum&&v.integer<=p->maximum;
}
static int length_valid(struct mp_screen_length l)
{return l.kind<=MP_SCREEN_PERCENT&&l.kind>=MP_SCREEN_AUTO&&l.value<=(l.kind==MP_SCREEN_PERCENT?100:4096)&&!(l.kind==MP_SCREEN_AUTO&&l.value);}
static int asset_index(const struct mp_screen_document *d,const char *id)
{for(unsigned i=0;i<d->asset_count;i++)if(!strcmp(d->assets[i].id,id))return (int)i;return -1;}
int mp_screen_validate(const struct mp_screen_document *d,const struct mp_screen_registry *r)
{
 if(!d||!r)return MP_SCREEN_INVALID;
 if(d->version!=MP_SCREEN_VERSION)return MP_SCREEN_VERSION_ERROR;
 if(!d->nodes||!d->node_count||d->node_count>MP_SCREEN_NODES||!d->width||!d->height||d->width>4096||d->height>4096||(uint64_t)d->width*d->height>1024*1024||d->asset_count>MP_SCREEN_ASSETS||(d->asset_count&&!d->assets)||r->count>MP_SCREEN_COMPONENTS||!identifier(d->id)||!identifier(d->registry)||!hash_valid(d->registry_hash))return MP_SCREEN_INVALID;
 if(d->version!=MP_SCREEN_VERSION||r->version!=d->registry_version||!r->name||strcmp(r->name,d->registry))return MP_SCREEN_VERSION_ERROR;
 if(!hash_valid(r->catalog_hash)||strcmp(d->registry_hash,r->catalog_hash))return MP_SCREEN_COMPONENT_ERROR;
 /* Both common layout/style metadata and per-component definitions are pinned. */
 for(unsigned i=0;i<r->count;i++){
  if(!component_valid(r->entries[i].component))return MP_SCREEN_COMPONENT_ERROR;
  for(unsigned j=0;j<i;j++)if(r->entries[i].component->id==r->entries[j].component->id||!strcmp(r->entries[i].component->name,r->entries[j].component->name))return MP_SCREEN_COMPONENT_ERROR;
 }
 for(unsigned i=0;i<d->node_count;i++){
  const struct mp_screen_node *n=&d->nodes[i];const struct mp_screen_registration *reg=registration(r,n->component);
  if(!reg||(n->component<1024&&(n->component>SCROLL_CONTAINER||n->component_version!=1))||(n->component>=1024&&(!reg->measure||!reg->paint))||reg->component->version!=n->component_version||!n->component_schema||strcmp(reg->component->schema_hash,n->component_schema))return MP_SCREEN_COMPONENT_ERROR;
  if(!identifier(n->id)||n->layer<1||n->layer>10||n->visible>1||n->enabled>1||n->focusable>1||n->binding_count>MP_SCREEN_PROPERTIES+2||(n->binding_count&&!n->bindings)||!n->activate||!n->back)return MP_SCREEN_INVALID;
  if((n->activate[0]&&!identifier(n->activate))||(n->back[0]&&!identifier(n->back))||((n->activate[0]||n->back[0])&&!n->focusable))return MP_SCREEN_INVALID;
  for(unsigned j=0;j<i;j++)if(!strcmp(d->nodes[j].id,n->id))return MP_SCREEN_INVALID;
  if(!i){if(n->parent!=MP_SCREEN_NONE||n->component!=1)return MP_SCREEN_INVALID;}
  else if(n->parent>=i||!registration(r,d->nodes[n->parent].component)->component->children)return MP_SCREEN_INVALID;
  unsigned depth=1,children=0,parent=n->parent;
  while(parent!=MP_SCREEN_NONE){if(++depth>MP_SCREEN_DEPTH)return MP_SCREEN_INVALID;parent=d->nodes[parent].parent;}
  for(unsigned j=i+1;j<d->node_count;j++)if(d->nodes[j].parent==i)children++;
  if(children>MP_SCREEN_CHILDREN)return MP_SCREEN_INVALID;
  const struct mp_screen_layout *l=&n->layout;struct mp_layout_style inner;
  if(!length_valid(l->width)||!length_valid(l->height)||l->flow>MP_SCREEN_OVERLAY||l->flow<MP_SCREEN_ROW||l->grow>1000||l->shrink>1000||mp_box_layout(&n->style,&l->box,&inner))return MP_SCREEN_LAYOUT_ERROR;
  if(!i){const struct mp_screen_layout *root=&n->layout;struct mp_ui_edges m=root->box.margin;
   if(root->width.kind==MP_SCREEN_PIXELS||root->height.kind==MP_SCREEN_PIXELS||(root->width.kind==MP_SCREEN_PERCENT&&root->width.value!=100)||(root->height.kind==MP_SCREEN_PERCENT&&root->height.value!=100)||m.top||m.right||m.bottom||m.left||root->box.offset_x||root->box.offset_y||root->box.anchor_x!=MP_ALIGN_START||root->box.anchor_y!=MP_ALIGN_START||d->width<root->box.min_width||d->width>root->box.max_width||d->height<root->box.min_height||d->height>root->box.max_height)return MP_SCREEN_LAYOUT_ERROR;
  }
  if(n->property_count!=reg->component->property_count||(n->property_count&&!n->properties))return MP_SCREEN_INVALID;
  for(unsigned j=0;j<n->property_count;j++){
   if(!n->properties[j].name)return MP_SCREEN_INVALID;
   const struct mp_screen_property_spec *p=NULL;for(unsigned k=0;k<reg->component->property_count;k++)if(!strcmp(reg->component->properties[k].name,n->properties[j].name)){p=&reg->component->properties[k];break;}
   if(!p||!property_valid(n->properties[j].value,p))return MP_SCREEN_INVALID;
   for(unsigned k=0;k<j;k++)if(!strcmp(n->properties[k].name,n->properties[j].name))return MP_SCREEN_INVALID;
  }
  for(unsigned j=0;j<n->binding_count;j++){
   const struct mp_screen_binding *b=&n->bindings[j];int valid=0;
   if(!b->property||!identifier(b->source))return MP_SCREEN_INVALID;
   if(!strcmp(b->property,"visible")||!strcmp(b->property,"enabled"))valid=1;
   else for(unsigned k=0;k<reg->component->property_count;k++)if(reg->component->properties[k].bindable&&!strcmp(reg->component->properties[k].name,b->property))valid=1;
   if(!valid)return MP_SCREEN_BINDING_ERROR;
   for(unsigned k=0;k<j;k++)if(!strcmp(b->property,n->bindings[k].property))return MP_SCREEN_BINDING_ERROR;
  }
  for(unsigned j=0;j<MP_SCREEN_NAV_COUNT;j++)if(n->navigation[j]!=MP_SCREEN_NONE&&(n->navigation[j]>=d->node_count||!d->nodes[n->navigation[j]].focusable))return MP_SCREEN_INVALID;
 }
 if(d->initial_focus!=MP_SCREEN_NONE&&(d->initial_focus>=d->node_count||!d->nodes[d->initial_focus].focusable))return MP_SCREEN_INVALID;
 for(unsigned i=0;i<d->asset_count;i++){
  const struct mp_screen_asset *a=&d->assets[i];
  if(!identifier(a->id)||!a->path||!a->path[0]||strlen(a->path)>255||a->path[0]=='/'||strchr(a->path,'\\')||!a->width||!a->height||a->width>4096||a->height>4096)return MP_SCREEN_INVALID;
  const char *part=a->path;for(const char *at=part;;at++)if(*at=='/'||!*at){size_t len=(size_t)(at-part);if(!len||(len==1&&*part=='.')||(len==2&&!memcmp(part,"..",2)))return MP_SCREEN_INVALID;if(!*at)break;part=at+1;}
  for(const unsigned char *at=(const unsigned char *)a->path;*at;at++)if(*at<32)return MP_SCREEN_INVALID;
  for(unsigned j=0;j<i;j++)if(!strcmp(d->assets[j].id,a->id))return MP_SCREEN_INVALID;
 }
 return 0;
}
struct mp_screen *mp_screen_open(const struct mp_screen_document *d,const struct mp_screen_registry *r,struct mp_screen_host host,int *error)
{
 int rc=mp_screen_validate(d,r);struct mp_screen *s=NULL;
 if(!rc){s=calloc(1,sizeof *s);if(!s)rc=MP_SCREEN_INVALID;else{s->document=d;s->registry=*r;s->host=host;s->focus=d->initial_focus;}}
 if(s)for(unsigned i=0;i<d->node_count;i++)
  if(d->nodes[i].component==SCROLL_CONTAINER){s->has_scroll=1;break;}
 if(error)*error=rc;return s;
}
void mp_screen_close(struct mp_screen *s)
{if(s){mp_box_workspace_dispose(&s->workspace);free(s);}}
static int property_get(const struct mp_screen *s,unsigned i,const char *name,struct mp_screen_value *out)
{
 if(!s||i>=s->document->node_count||!name||!out)return MP_SCREEN_INVALID;
 const struct mp_screen_node *n=&s->document->nodes[i];for(unsigned j=0;j<n->property_count;j++)if(!strcmp(name,n->properties[j].name)){*out=s->nodes[i].properties[j];return 0;}return MP_SCREEN_INVALID;
}
int mp_screen_property_get(const struct mp_screen *s,unsigned i,const char *name,struct mp_screen_value *out)
{return s&&s->resolved?property_get(s,i,name,out):MP_SCREEN_INVALID;}
static int integer(struct mp_screen *s,unsigned i,const char *name)
{struct mp_screen_value v={0};property_get(s,i,name,&v);return v.integer;}
static const char *string(struct mp_screen *s,unsigned i,const char *name)
{struct mp_screen_value v={0};property_get(s,i,name,&v);return v.string?v.string:"";}
static int resolve(struct mp_screen *s)
{
 s->resolved=0;
 for(unsigned i=0;i<s->document->node_count;i++){
  const struct mp_screen_node *n=&s->document->nodes[i];struct node_state *v=&s->nodes[i];memset(v,0,sizeof *v);v->visible=n->visible;v->enabled=n->enabled;v->opacity=n->style.opacity;
  for(unsigned j=0;j<n->property_count;j++)v->properties[j]=n->properties[j].value;
  for(unsigned j=0;j<n->binding_count;j++){
   const struct mp_screen_binding *b=&n->bindings[j];int field=-1;enum mp_screen_value_kind kind=MP_SCREEN_BOOLEAN;
   for(unsigned k=0;k<n->property_count;k++)if(!strcmp(n->properties[k].name,b->property)){field=(int)k;kind=v->properties[k].kind;break;}
   if(s->host.binding){struct mp_screen_value value={0};int rc=s->host.binding(s->host.context,b->source,kind,&value);if(rc<0)return MP_SCREEN_BINDING_ERROR;
    if(rc){if(field<0){if(value.kind!=MP_SCREEN_BOOLEAN||(value.integer!=0&&value.integer!=1))return MP_SCREEN_BINDING_ERROR;if(!strcmp(b->property,"visible"))v->visible=(unsigned)value.integer;else v->enabled=(unsigned)value.integer;}
     else{const struct mp_screen_component *c=registration(&s->registry,n->component)->component;const struct mp_screen_property_spec *spec=NULL;for(unsigned k=0;k<c->property_count;k++)if(!strcmp(c->properties[k].name,b->property))spec=&c->properties[k];if(!spec||!property_valid(value,spec))return MP_SCREEN_BINDING_ERROR;v->properties[field]=value;}}
   }
  }
  if(i){v->visible&=s->nodes[n->parent].visible;v->enabled&=s->nodes[n->parent].enabled;v->opacity=(v->opacity*s->nodes[n->parent].opacity+127)/255;}
  if(n->component==3&&v->visible){const char *id=string(s,i,"asset");int a=asset_index(s->document,id);if(*id&&a<0)return MP_SCREEN_BINDING_ERROR;
   if(a>=0&&s->host.image){int rc=s->host.image(s->host.context,&s->document->assets[a],&v->image);if(rc<0)return MP_SCREEN_BINDING_ERROR;if(rc&&(!v->image.pixels||!v->image.width||!v->image.height||v->image.width>4096||v->image.height>4096||v->image.stride<v->image.width||v->image.stride>16384))return MP_SCREEN_BINDING_ERROR;if(!rc)memset(&v->image,0,sizeof v->image);}
  }
 }
 s->resolved=1;return 0;
}
static void text_measure(struct mp_screen *s,unsigned i,unsigned available,unsigned *width,unsigned *height)
{
 struct node_state *v=&s->nodes[i];unsigned size=(unsigned)integer(s,i,"font_size");
 int overflow=integer(s,i,"ellipsis")?(integer(s,i,"sentence_ellipsis")?MP_TEXT_SENTENCE_ELLIPSIS:MP_TEXT_ELLIPSIS):MP_TEXT_CLIP;
 mp_text_wrap(string(s,i,"text"),available,size,(unsigned)integer(s,i,"max_lines"),overflow,&v->text);
 *width=0;for(unsigned line=0;line<v->text.count;line++)*width=max_u(*width,mp_font_width_px(v->text.lines[line],size));
 *height=v->text.height;
 if(!v->text.count&&s->document->nodes[i].component==4)*height=mp_font_line_height_px(size);
}
static unsigned anchor_offset(struct mp_screen *s,unsigned i)
{
 const struct mp_screen_node *n=&s->document->nodes[i];
 return (n->component==2||n->component==4)&&integer(s,i,"last_line_anchor")?mp_text_last_line_offset(&s->nodes[i].text,(unsigned)integer(s,i,"font_size")):0;
}
static unsigned dimension(struct mp_screen_length l,unsigned available,unsigned natural)
{return l.kind==MP_SCREEN_PIXELS?l.value:l.kind==MP_SCREEN_PERCENT?(unsigned)((uint64_t)available*l.value/100):natural;}
static unsigned inset_x(const struct mp_screen_node *n)
{return n->layout.box.padding.left+n->layout.box.padding.right+n->style.border.left+n->style.border.right;}
static unsigned inset_y(const struct mp_screen_node *n)
{return n->layout.box.padding.top+n->layout.box.padding.bottom+n->style.border.top+n->style.border.bottom;}
static unsigned scroll_axes(struct mp_screen *s,unsigned i)
{
 if(s->document->nodes[i].component!=SCROLL_CONTAINER)return 0;
 const char *axis=string(s,i,"axis");
 if(!strcmp(axis,"both"))return SCROLL_X|SCROLL_Y;
 return !strcmp(axis,"horizontal")?SCROLL_X:SCROLL_Y;
}
static int measure_at(struct mp_screen *,unsigned,unsigned,unsigned,unsigned *,unsigned *,unsigned);
static int measure(struct mp_screen *s,unsigned i,unsigned aw,unsigned ah,unsigned *width,unsigned *height)
{return measure_at(s,i,aw,ah,width,height,UINT_MAX);}
static int measure_at(struct mp_screen *s,unsigned i,unsigned aw,unsigned ah,unsigned *width,unsigned *height,unsigned forced_width)
{
 const struct mp_screen_node *n=&s->document->nodes[i];struct node_state *v=&s->nodes[i];const struct mp_screen_layout *l=&n->layout;
 if(!v->visible){*width=*height=0;return 0;}
 unsigned ix=inset_x(n),iy=inset_y(n);unsigned maxw=bound(forced_width==UINT_MAX?dimension(l->width,aw,aw):forced_width,l->box.min_width,l->box.max_width),maxh=bound(dimension(l->height,ah,ah),l->box.min_height,l->box.max_height);
 unsigned cw=maxw>ix?maxw-ix:0,ch=maxh>iy?maxh-iy:0,nw=0,nh=0,children=0;
 unsigned ids[MP_SCREEN_CHILDREN];struct mp_flex_item row_items[MP_SCREEN_CHILDREN];struct mp_ui_rect row_boxes[MP_SCREEN_CHILDREN];
 const struct mp_screen_registration *reg=registration(&s->registry,n->component);
 if(reg->measure){if(reg->measure(s,i,cw,ch,&nw,&nh,reg->context))return MP_SCREEN_LAYOUT_ERROR;if(nw>4096||nh>4096)return MP_SCREEN_LAYOUT_ERROR;}
 else if(n->component==2||n->component==4)text_measure(s,i,cw,&nw,&nh);
 else if(n->component==3){int a=asset_index(s->document,string(s,i,"asset"));if(a>=0){nw=s->document->assets[a].width;nh=s->document->assets[a].height;}}
 else if(n->component==6){nw=100;nh=12;}
 for(unsigned j=i+1;j<s->document->node_count;j++)if(s->document->nodes[j].parent==i&&s->nodes[j].visible){
  const struct mp_screen_node *child=&s->document->nodes[j];unsigned w,h;struct mp_ui_edges m=child->layout.box.margin;
  if(measure(s,j,cw>m.left+m.right?cw-m.left-m.right:0,ch>m.top+m.bottom?ch-m.top-m.bottom:0,&w,&h))return MP_SCREEN_LAYOUT_ERROR;
  if(l->flow==MP_SCREEN_COLUMN){unsigned anchor=anchor_offset(s,j);h=h>anchor?h-anchor:0;}
  if(l->flow==MP_SCREEN_ROW){ids[children]=j;row_items[children]=(struct mp_flex_item){.basis=w+m.left+m.right,.grow=child->layout.grow,.shrink=(scroll_axes(s,i)&SCROLL_X)?0:child->layout.shrink,.min=child->layout.box.min_width+m.left+m.right,.max=child->layout.box.max_width+m.left+m.right};}
  w+=m.left+m.right;h+=m.top+m.bottom;
  if(l->flow==MP_SCREEN_ROW){nw+=w;nh=max_u(nh,h);}else if(l->flow==MP_SCREEN_COLUMN){nw=max_u(nw,w);nh+=h;}else{nw=max_u(nw,w);nh=max_u(nh,h);}children++;
 }
 if(children>1){if(l->flow==MP_SCREEN_ROW)nw+=l->box.gap*(children-1);else if(l->flow==MP_SCREEN_COLUMN)nh+=l->box.gap*(children-1);}
 if(nw>65535||nh>65535)return MP_SCREEN_LAYOUT_ERROR;
 *width=bound(forced_width==UINT_MAX?dimension(l->width,aw,nw+ix):forced_width,l->box.min_width,l->box.max_width);
 if(l->flow==MP_SCREEN_ROW&&children){
  unsigned allocated=*width>ix?*width-ix:0;
  if(mp_flex_arrange((struct mp_ui_rect){0,0,allocated,ch},MP_HORIZONTAL,l->box.gap,row_items,children,row_boxes))return MP_SCREEN_LAYOUT_ERROR;
  nh=0;
  for(unsigned k=0;k<children;k++){unsigned j=ids[k],w,h;const struct mp_screen_node *child=&s->document->nodes[j];struct mp_ui_edges m=child->layout.box.margin;
   unsigned child_width=row_boxes[k].width>m.left+m.right?row_boxes[k].width-m.left-m.right:0;
   if(measure_at(s,j,child_width,ch>m.top+m.bottom?ch-m.top-m.bottom:0,&w,&h,child_width))return MP_SCREEN_LAYOUT_ERROR;
   nh=max_u(nh,h+m.top+m.bottom);
  }
 }
 *height=bound(dimension(l->height,ah,nh+iy),l->box.min_height,l->box.max_height);
 if(*width<ix||*height<iy)return MP_SCREEN_LAYOUT_ERROR;
 v->width=*width;v->height=*height;return 0;
}
static int align_offset(enum mp_alignment a,unsigned available,unsigned size)
{return a==MP_ALIGN_CENTER?((int)available-(int)size)/2:a==MP_ALIGN_END?(int)available-(int)size:0;}
static int place(struct mp_screen *s,unsigned i,struct mp_ui_rect box,struct mp_ui_rect clip)
{
 const struct mp_screen_node *n=&s->document->nodes[i];struct node_state *v=&s->nodes[i];const struct mp_layout_style *l=&n->layout.box;
 v->layout_box=v->box=box;v->clip=clip;
 unsigned ix=inset_x(n),iy=inset_y(n);if(box.width<ix||box.height<iy)return MP_SCREEN_LAYOUT_ERROR;
 v->content=(struct mp_ui_rect){box.x+(int)(l->padding.left+n->style.border.left),box.y+(int)(l->padding.top+n->style.border.top),box.width-ix,box.height-iy};
 if(n->component==2||n->component==4){unsigned w,h;text_measure(s,i,v->content.width,&w,&h);}
 unsigned axes=scroll_axes(s,i);
 if(axes||n->style.clip_children)clip=intersect(clip,v->content);
 unsigned children[MP_SCREEN_CHILDREN],count=0;struct mp_flex_item items[MP_SCREEN_CHILDREN];struct mp_ui_rect boxes[MP_SCREEN_CHILDREN];
 for(unsigned j=i+1;j<s->document->node_count;j++)if(s->document->nodes[j].parent==i&&s->nodes[j].visible){
  const struct mp_screen_node *child=&s->document->nodes[j];struct mp_ui_edges m=child->layout.box.margin;unsigned w,h;
  if(measure(s,j,v->content.width>m.left+m.right?v->content.width-m.left-m.right:0,v->content.height>m.top+m.bottom?v->content.height-m.top-m.bottom:0,&w,&h))return MP_SCREEN_LAYOUT_ERROR;
  unsigned advance=anchor_offset(s,j);if(n->layout.flow==MP_SCREEN_COLUMN)h=h>advance?h-advance:0;
  unsigned main=n->layout.flow==MP_SCREEN_ROW?w:h,margin=n->layout.flow==MP_SCREEN_ROW?m.left+m.right:m.top+m.bottom;
  children[count]=j;items[count]=(struct mp_flex_item){.basis=main+margin,.grow=child->layout.grow,.shrink=(axes&(n->layout.flow==MP_SCREEN_ROW?SCROLL_X:SCROLL_Y))?0:child->layout.shrink,.min=(n->layout.flow==MP_SCREEN_ROW?child->layout.box.min_width:child->layout.box.min_height)+margin,.max=(n->layout.flow==MP_SCREEN_ROW?child->layout.box.max_width:child->layout.box.max_height)+margin};count++;
 }
 if(n->layout.flow!=MP_SCREEN_OVERLAY&&count){
  if(mp_flex_arrange(v->content,n->layout.flow==MP_SCREEN_ROW?MP_HORIZONTAL:MP_VERTICAL,l->gap,items,count,boxes))return MP_SCREEN_LAYOUT_ERROR;
  unsigned used=l->gap*(count-1),total=n->layout.flow==MP_SCREEN_ROW?v->content.width:v->content.height;
  for(unsigned k=0;k<count;k++)used+=n->layout.flow==MP_SCREEN_ROW?boxes[k].width:boxes[k].height;
  int extra=total>used?(int)(total-used):0;int base=l->justify==MP_JUSTIFY_END?(int)total-(int)used:l->justify==MP_JUSTIFY_CENTER?((int)total-(int)used)/2:0;
  for(unsigned k=0;k<count;k++){
   int shift=base;if(l->justify==MP_SPACE_BETWEEN&&count>1)shift+=extra*(int)k/(int)(count-1);if(l->justify==MP_SPACE_AROUND)shift+=extra*(int)(2*k+1)/(int)(2*count);if(l->justify==MP_SPACE_EVENLY)shift+=extra*(int)(k+1)/(int)(count+1);
   if(n->layout.flow==MP_SCREEN_ROW)boxes[k].x+=shift;else boxes[k].y+=shift;
  }
 }
 for(unsigned k=0;k<count;k++){
  unsigned j=children[k];const struct mp_screen_node *child=&s->document->nodes[j];struct node_state *c=&s->nodes[j];struct mp_ui_edges m=child->layout.box.margin;struct mp_ui_rect r;
  if(n->layout.flow==MP_SCREEN_OVERLAY){
   r=(struct mp_ui_rect){v->content.x+(int)m.left,v->content.y+(int)m.top,c->width,c->height};
   r.x+=align_offset(child->layout.box.anchor_x,v->content.width>m.left+m.right?v->content.width-m.left-m.right:0,r.width);r.y+=align_offset(child->layout.box.anchor_y,v->content.height>m.top+m.bottom?v->content.height-m.top-m.bottom:0,r.height);
  }else if(n->layout.flow==MP_SCREEN_ROW){
   unsigned forced=boxes[k].width>m.left+m.right?boxes[k].width-m.left-m.right:0,w,h;
   if(measure_at(s,j,forced,v->content.height>m.top+m.bottom?v->content.height-m.top-m.bottom:0,&w,&h,forced))return MP_SCREEN_LAYOUT_ERROR;
   r=(struct mp_ui_rect){boxes[k].x+(int)m.left,v->content.y+(int)m.top,boxes[k].width>m.left+m.right?boxes[k].width-m.left-m.right:0,c->height};
   unsigned available=v->content.height>m.top+m.bottom?v->content.height-m.top-m.bottom:0;if(l->align==MP_ALIGN_STRETCH&&child->layout.height.kind==MP_SCREEN_AUTO)r.height=bound(available,child->layout.box.min_height,child->layout.box.max_height);r.y+=align_offset(l->align,available,r.height);
  }else{
   r=(struct mp_ui_rect){v->content.x+(int)m.left,boxes[k].y+(int)m.top,c->width,boxes[k].height>m.top+m.bottom?boxes[k].height-m.top-m.bottom:0};
   unsigned available=v->content.width>m.left+m.right?v->content.width-m.left-m.right:0;if(l->align==MP_ALIGN_STRETCH&&child->layout.width.kind==MP_SCREEN_AUTO)r.width=bound(available,child->layout.box.min_width,child->layout.box.max_width);r.x+=align_offset(l->align,available,r.width);
  }
  if(n->layout.flow==MP_SCREEN_COLUMN){unsigned anchor=anchor_offset(s,j);r.y-=(int)anchor;r.height+=anchor;}
  r.x+=child->layout.box.offset_x;r.y+=child->layout.box.offset_y;if(place(s,j,r,clip))return MP_SCREEN_LAYOUT_ERROR;
 }
 return 0;
}
static int eligible(const struct mp_screen *s,unsigned i)
{return i<s->document->node_count&&s->document->nodes[i].focusable&&s->nodes[i].visible&&s->nodes[i].enabled;}

static struct mp_ui_rect layout_content(const struct mp_screen *s,unsigned i)
{
 const struct mp_screen_node *node=&s->document->nodes[i];
 struct mp_ui_rect content=s->nodes[i].layout_box;
 content.x+=(int)(node->layout.box.padding.left+node->style.border.left);
 content.y+=(int)(node->layout.box.padding.top+node->style.border.top);
 content.width-=inset_x(node);
 content.height-=inset_y(node);
 return content;
}

static int clamp_offset(int value,int minimum,int maximum)
{
 return value<minimum?minimum:value>maximum?maximum:value;
}

static void clamp_scroll(struct mp_screen *s,unsigned i)
{
 const struct node_state *node=&s->nodes[i];
 struct mp_screen_scroll_position *offset=&s->scroll[i];
 offset->x=clamp_offset(offset->x,node->scroll_min.x,node->scroll_max.x);
 offset->y=clamp_offset(offset->y,node->scroll_min.y,node->scroll_max.y);
}

static void measure_scroll_limits(struct mp_screen *s)
{
 struct { int left,top,right,bottom; int present; } extent[MP_SCREEN_NODES]={0};
 for(unsigned i=s->document->node_count;i-->0;){
  if(!s->nodes[i].visible)continue;
  const struct mp_screen_node *node=&s->document->nodes[i];
  struct node_state *state=&s->nodes[i];
  struct mp_ui_rect box=state->layout_box;
  unsigned axes=scroll_axes(s,i);
  if(axes){
   struct mp_ui_rect viewport=layout_content(s,i);
   int right=viewport.x+(int)viewport.width,bottom=viewport.y+(int)viewport.height;
   if(extent[i].present&&(axes&SCROLL_X)&&extent[i].left<viewport.x)state->scroll_min.x=extent[i].left-viewport.x;
   if(extent[i].present&&(axes&SCROLL_X)&&extent[i].right>right)state->scroll_max.x=extent[i].right-right;
   if(extent[i].present&&(axes&SCROLL_Y)&&extent[i].top<viewport.y)state->scroll_min.y=extent[i].top-viewport.y;
   if(extent[i].present&&(axes&SCROLL_Y)&&extent[i].bottom>bottom)state->scroll_max.y=extent[i].bottom-bottom;
   clamp_scroll(s,i);
  }
  if(node->parent==MP_SCREEN_NONE)continue;
  unsigned parent=node->parent;
  int left=box.x-(int)node->layout.box.margin.left;
  int top=box.y-(int)node->layout.box.margin.top;
  int right=box.x+(int)(box.width+node->layout.box.margin.right);
  int bottom=box.y+(int)(box.height+node->layout.box.margin.bottom);
  if(extent[i].present&&!axes&&!node->style.clip_children){
   if(extent[i].left<left)left=extent[i].left;
   if(extent[i].top<top)top=extent[i].top;
   if(extent[i].right>right)right=extent[i].right;
   if(extent[i].bottom>bottom)bottom=extent[i].bottom;
  }
  if(!extent[parent].present||left<extent[parent].left)extent[parent].left=left;
  if(!extent[parent].present||top<extent[parent].top)extent[parent].top=top;
  if(!extent[parent].present||right>extent[parent].right)extent[parent].right=right;
  if(!extent[parent].present||bottom>extent[parent].bottom)extent[parent].bottom=bottom;
  extent[parent].present=1;
 }
}

static void position_scrolled_nodes(struct mp_screen *s)
{
 for(unsigned i=0;i<s->document->node_count;i++){
  struct node_state *node=&s->nodes[i];
  if(!node->visible)continue;
  unsigned parent=s->document->nodes[i].parent;
  node->box=node->layout_box;
  node->content=layout_content(s,i);
  if(parent==MP_SCREEN_NONE)continue;
  const struct node_state *outer=&s->nodes[parent];
  int dx=outer->box.x-outer->layout_box.x-s->scroll[parent].x;
  int dy=outer->box.y-outer->layout_box.y-s->scroll[parent].y;
  node->box.x+=dx;node->box.y+=dy;
  node->content.x+=dx;node->content.y+=dy;
  node->clip=outer->clip;
  if(scroll_axes(s,parent)||s->document->nodes[parent].style.clip_children)
   node->clip=intersect(node->clip,outer->content);
 }
}

static int reveal_offset(int current,int start,unsigned size,unsigned viewport)
{
 unsigned extent=size<viewport?size:viewport;
 return clamp_offset(current,start+(int)extent-(int)viewport,start);
}

static void reveal_focus(struct mp_screen *s)
{
 if(!s->has_scroll||s->focus==MP_SCREEN_NONE)return;
 struct mp_ui_rect item=s->nodes[s->focus].layout_box;
 for(unsigned i=s->document->nodes[s->focus].parent;i!=MP_SCREEN_NONE;i=s->document->nodes[i].parent){
  unsigned axes=scroll_axes(s,i);
  if(!axes)continue;
  struct mp_ui_rect viewport=layout_content(s,i);
  struct mp_screen_scroll_position *offset=&s->scroll[i];
  if(axes&SCROLL_X)offset->x=reveal_offset(offset->x,item.x-viewport.x,item.width,viewport.width);
  if(axes&SCROLL_Y)offset->y=reveal_offset(offset->y,item.y-viewport.y,item.height,viewport.height);
  clamp_scroll(s,i);
  item.x-=offset->x;item.y-=offset->y;
  struct mp_ui_rect visible=intersect(item,viewport);
  item=visible.width&&visible.height?visible:viewport;
 }
}

static int set_focus(struct mp_screen *s,unsigned target)
{
 s->focus=target;
 if(s->has_scroll){
  reveal_focus(s);
  position_scrolled_nodes(s);
 }
 return 0;
}

static unsigned scroll_direction_target(struct mp_screen *s,enum mp_screen_navigation direction)
{
 int horizontal=direction==MP_SCREEN_LEFT||direction==MP_SCREEN_RIGHT;
 int sign=direction==MP_SCREEN_LEFT||direction==MP_SCREEN_UP?-1:1;
 struct mp_ui_rect from=s->nodes[s->focus].box;
 for(unsigned viewport=s->document->nodes[s->focus].parent;viewport!=MP_SCREEN_NONE;
     viewport=s->document->nodes[viewport].parent){
  if(!(scroll_axes(s,viewport)&(horizontal?SCROLL_X:SCROLL_Y)))continue;
  unsigned best=MP_SCREEN_NONE;
  int64_t best_score=INT64_MAX;
  for(unsigned i=viewport+1;i<s->document->node_count;i++){
   unsigned parent=s->document->nodes[i].parent;
   while(parent!=MP_SCREEN_NONE&&parent>viewport)parent=s->document->nodes[parent].parent;
   if(parent!=viewport||i==s->focus||!eligible(s,i))continue;
   struct mp_ui_rect to=s->nodes[i].box;
   int dx=2*(to.x-from.x)+(int)to.width-(int)from.width;
   int dy=2*(to.y-from.y)+(int)to.height-(int)from.height;
   int main=horizontal?dx:dy,cross=horizontal?dy:dx;
   if(sign*main<=0)continue;
   int64_t score=(int64_t)main*main+(int64_t)cross*cross;
   if(score<best_score){best=i;best_score=score;}
  }
  if(best!=MP_SCREEN_NONE)return best;
 }
 return MP_SCREEN_NONE;
}
int mp_screen_layout(struct mp_screen *s)
{
 if(!s)return MP_SCREEN_INVALID;s->laid_out=0;int rc=resolve(s);if(rc)return rc;
 struct mp_ui_rect root={0,0,s->document->width,s->document->height};
 if(s->nodes[0].visible){unsigned w,h;rc=measure(s,0,root.width,root.height,&w,&h);if(!rc)rc=place(s,0,root,root);if(rc)return rc;}
 if(!eligible(s,s->focus)){s->focus=MP_SCREEN_NONE;for(unsigned i=0;i<s->document->node_count;i++)if(eligible(s,i)){s->focus=i;break;}}
 if(s->has_scroll){
  measure_scroll_limits(s);
  reveal_focus(s);
  position_scrolled_nodes(s);
 }
 s->laid_out=1;return 0;
}
int mp_screen_bounds(const struct mp_screen *s,const char *id,struct mp_ui_rect *outer,struct mp_ui_rect *content)
{
 if(!s||!s->laid_out||!id)return MP_SCREEN_INVALID;
 for(unsigned i=0;i<s->document->node_count;i++)if(!strcmp(s->document->nodes[i].id,id)){if(outer)*outer=s->nodes[i].box;if(content)*content=s->nodes[i].content;return s->nodes[i].visible?0:MP_SCREEN_INVALID;}return MP_SCREEN_INVALID;
}

static unsigned scroll_container_index(const struct mp_screen *s,const char *id)
{
 if(!s||!s->laid_out||!id)return MP_SCREEN_NONE;
 for(unsigned i=0;i<s->document->node_count;i++)
  if(s->document->nodes[i].component==SCROLL_CONTAINER&&s->nodes[i].visible&&
     !strcmp(s->document->nodes[i].id,id))return i;
 return MP_SCREEN_NONE;
}
int mp_screen_scroll_position(const struct mp_screen *s,const char *id,struct mp_screen_scroll_position *position)
{
 unsigned i=scroll_container_index(s,id);
 if(i==MP_SCREEN_NONE||!position)return MP_SCREEN_INVALID;
 *position=s->scroll[i];
 return 0;
}
int mp_screen_scroll_to(struct mp_screen *s,const char *id,struct mp_screen_scroll_position position)
{
 unsigned i=scroll_container_index(s,id);
 if(i==MP_SCREEN_NONE)return MP_SCREEN_INVALID;
 s->scroll[i]=position;
 clamp_scroll(s,i);
 position_scrolled_nodes(s);
 return 0;
}
int mp_screen_focus(struct mp_screen *s,const char *id)
{if(!s||!s->laid_out||!id)return MP_SCREEN_INVALID;for(unsigned i=0;i<s->document->node_count;i++)if(!strcmp(s->document->nodes[i].id,id)&&eligible(s,i))return set_focus(s,i);return MP_SCREEN_INVALID;}
const char *mp_screen_focused(const struct mp_screen *s)
{return s&&s->laid_out&&eligible(s,s->focus)?s->document->nodes[s->focus].id:NULL;}
int mp_screen_navigate(struct mp_screen *s,enum mp_screen_navigation direction)
{
 if(!s||!s->laid_out||(unsigned)direction>=MP_SCREEN_NAV_COUNT||!eligible(s,s->focus))return MP_SCREEN_INVALID;
 unsigned target=s->document->nodes[s->focus].navigation[direction];if(target!=MP_SCREEN_NONE){if(!eligible(s,target))return MP_SCREEN_INVALID;return set_focus(s,target);}
 if(direction!=MP_SCREEN_NEXT&&direction!=MP_SCREEN_PREVIOUS){
  if(!s->has_scroll)return MP_SCREEN_INVALID;
  target=scroll_direction_target(s,direction);
  return target==MP_SCREEN_NONE?MP_SCREEN_INVALID:set_focus(s,target);
 }
 unsigned count=s->document->node_count;
 for(unsigned k=1;k<=count;k++){unsigned at=direction==MP_SCREEN_NEXT?(s->focus+k)%count:(s->focus+count-k)%count;if(eligible(s,at))return set_focus(s,at);}return MP_SCREEN_INVALID;
}
const char *mp_screen_action(const struct mp_screen *s,int back)
{
 if(!s||!s->laid_out||!eligible(s,s->focus))return NULL;const struct mp_screen_node *n=&s->document->nodes[s->focus];const char *action=back?n->back:n->activate;return *action?action:NULL;
}
static int draw_box(struct mp_screen *s,unsigned i,const struct mp_paint *p)
{
 struct mp_box_style effective=s->document->nodes[i].style;effective.opacity=s->nodes[i].opacity;const struct mp_box_style *style=&effective;struct mp_ui_rect r=s->nodes[i].box;r.x-=p->x;r.y-=p->y;
 if(mp_box_is_opaque_plain(style)){mp_ui_fill(&p->surface,r,style->background);return 0;}
 /* A plain translucent fill uses the same single-rounding source-over
  * operation as scene painters. Effect layers still use premultiplied ARGB. */
 struct mp_box_style plain=*style;plain.background_alpha=255;plain.opacity=255;
 if(mp_box_is_opaque_plain(&plain)){
  unsigned alpha=(style->background_alpha*style->opacity+127)/255;
  mp_paint_fill_alpha(p,s->nodes[i].box,style->background,alpha);return 0;
 }
 if(!style->background_alpha&&!style->border.top&&!style->border.right&&!style->border.bottom&&!style->border.left&&!style->shadow.alpha&&!style->blur&&!style->backdrop_blur&&style->frame.art==MP_FRAME_NONE)return 0;
 struct mp_box_cache cache={0};const struct mp_ui_index_surface empty={0};int result=mp_box_paint(style,&p->surface,r,&empty,NULL,0,&cache,&s->workspace,0);mp_box_cache_dispose(&cache);return result;
}
static void draw_text(struct mp_screen *s,unsigned i,const struct mp_paint *p)
{
 struct node_state *v=&s->nodes[i];const char *alignment=string(s,i,"text_align");unsigned height=(unsigned)integer(s,i,"font_size");
 for(unsigned line=0;line<v->text.count;line++){
  const char *buffer=v->text.lines[line];unsigned width=mp_font_width_px(buffer,height);int x=v->content.x;
  if(!strcmp(alignment,"center"))x+=((int)v->content.width-(int)width)/2;else if(!strcmp(alignment,"end"))x+=(int)v->content.width-(int)width;
  mp_font_draw_px_alpha(&p->surface,x-p->x,v->content.y-p->y+(int)(line*v->text.line_height),height,buffer,(uint32_t)integer(s,i,"color"),v->opacity);
 }
}
static void draw_image(struct mp_screen *s,unsigned i,const struct mp_paint *p)
{
 struct node_state *v=&s->nodes[i];struct mp_screen_image a=v->image;struct mp_ui_rect dest=v->content;if(!a.pixels||!dest.width||!dest.height)return;
 const char *fit=string(s,i,"fit");unsigned sw=a.width,sh=a.height,sx=0,sy=0;
 if(!strcmp(fit,"contain")){unsigned w=dest.width,h=max_u(1,(unsigned)((uint64_t)w*sh/sw));if(h>dest.height){h=dest.height;w=max_u(1,(unsigned)((uint64_t)h*sw/sh));}dest.x+=((int)dest.width-(int)w)/2;dest.y+=((int)dest.height-(int)h)/2;dest.width=w;dest.height=h;}
 else if(!strcmp(fit,"cover")){if((uint64_t)sw*dest.height>(uint64_t)sh*dest.width){unsigned nw=max_u(1,(unsigned)((uint64_t)sh*dest.width/dest.height));sx=(sw-nw)/2;sw=nw;}else{unsigned nh=max_u(1,(unsigned)((uint64_t)sw*dest.height/dest.width));sy=(sh-nh)/2;sh=nh;}}
 if(!dest.width||!dest.height||!sw||!sh)return;
 struct mp_ui_rect clip=intersect(dest,(struct mp_ui_rect){p->x,p->y,p->surface.width,p->surface.height});
 for(unsigned y=0;y<clip.height;y++)for(unsigned x=0;x<clip.width;x++){
  unsigned ax=sx+(unsigned)((uint64_t)(clip.x+(int)x-dest.x)*sw/dest.width),ay=sy+(unsigned)((uint64_t)(clip.y+(int)y-dest.y)*sh/dest.height);
  uint32_t *pixel=&p->surface.pixels[(ptrdiff_t)(clip.x+(int)x-p->x)*p->surface.x_stride+(ptrdiff_t)(clip.y+(int)y-p->y)*p->surface.y_stride];*pixel=mp_pixel_blend(*pixel,a.pixels[(size_t)ay*a.stride+ax]&0xffffffu,v->opacity);
 }
}
int mp_screen_render(struct mp_screen *s,const struct mp_font_surface *dst)
{
 if(!s||!s->laid_out||!dst||!dst->pixels||dst->width!=s->document->width||dst->height!=s->document->height)return MP_SCREEN_INVALID;
 struct mp_paint root={*dst,0,0};
 for(unsigned layer=1;layer<=10;layer++)for(unsigned i=0;i<s->document->node_count;i++){
  const struct mp_screen_node *n=&s->document->nodes[i];struct node_state *v=&s->nodes[i];if(!v->visible||!v->opacity||n->layer!=layer)continue;
  struct mp_paint p;if(!mp_paint_clip(&root,v->clip,&p))continue;
  if(draw_box(s,i,&p))return MP_SCREEN_PAINT_ERROR;
  /* Own primitive ink never escapes its content box. Parent clipping is separate. */
  struct mp_ui_rect ink=v->content;
  if(n->component==2||n->component==4){unsigned extra=((unsigned)integer(s,i,"font_size")*MP_FONT_CAP_TOP+MP_FONT_CAP_HEIGHT-1)/MP_FONT_CAP_HEIGHT;ink.y-=(int)extra;ink.height+=extra;}
  struct mp_paint content;if(!mp_paint_clip(&p,ink,&content))continue;
  const struct mp_screen_registration *reg=registration(&s->registry,n->component);
  if(reg->paint){if(reg->paint(s,i,&content,reg->context))return MP_SCREEN_PAINT_ERROR;}
  else if(n->component==2||n->component==4)draw_text(s,i,&content);
  else if(n->component==3)draw_image(s,i,&content);
  else if(n->component==6){mp_paint_fill_alpha(&content,v->content,(uint32_t)integer(s,i,"track_color"),v->opacity);struct mp_ui_rect fill=v->content;unsigned value=(unsigned)integer(s,i,"value");if(integer(s,i,"vertical")){fill.height=fill.height*value/100;fill.y+=(int)(v->content.height-fill.height);}else fill.width=fill.width*value/100;mp_paint_fill_alpha(&content,fill,(uint32_t)integer(s,i,"fill_color"),v->opacity);}
 }
 return 0;
}
