// SPDX-License-Identifier: GPL-2.0-only
#include "screen/screen.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern const struct mp_screen_document fixture,example_fullscreen,example_sidebar,example_status_top;
static uint32_t tile[]={0xff0000,0x00ff00,0x0000ff,0xffffff};
struct bindings {const char *title;int enabled,percent,invalid;};
static int bind(void *ctx,const char *source,enum mp_screen_value_kind kind,struct mp_screen_value *value)
{
 struct bindings *b=ctx;value->kind=kind;
 if(!strcmp(source,"selection.title")){value->string=b->title;return 1;}
 if(!strcmp(source,"second.enabled")){value->integer=b->enabled;return 1;}
 if(!strcmp(source,"job.progress")){value->integer=b->percent;if(b->invalid)value->kind=MP_SCREEN_STRING;return 1;}
 return 0;
}
static int image(void *ctx,const struct mp_screen_asset *a,struct mp_screen_image *out)
{(void)ctx;assert(!strcmp(a->id,"tile"));*out=(struct mp_screen_image){tile,2,2,2};return 1;}
static void write_ppm(const char *path,uint32_t *pixels,unsigned width,unsigned height)
{
 FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n%u %u\n255\n",width,height);for(unsigned i=0;i<width*height;i++){unsigned char p[]={pixels[i]>>16,pixels[i]>>8,pixels[i]};assert(fwrite(p,1,3,f)==3);}assert(!fclose(f));
}
static int custom_measure(struct mp_screen *s,unsigned i,unsigned w,unsigned h,unsigned *ow,unsigned *oh,void *ctx)
{(void)s;(void)i;(void)w;(void)h;(void)ctx;*ow=12;*oh=12;return 0;}
static int custom_paint(struct mp_screen *s,unsigned i,const struct mp_paint *p,void *ctx)
{(void)s;(void)i;(void)ctx;mp_paint_fill(p,(struct mp_ui_rect){p->x,p->y,12,12},0xabcdef);return 0;}
static void check_scroll(const struct mp_screen_registry *registry)
{
 const struct mp_screen_component *scroll=mp_screen_component_find(registry,"scroll-container");
 assert(scroll&&scroll->children);
 struct mp_screen_node nodes[4]={0};
 nodes[0]=fixture.nodes[0];
 nodes[0].layout.flow=MP_SCREEN_OVERLAY;
 nodes[0].layout.box.padding=(struct mp_ui_edges){0};
 nodes[1]=nodes[0];
 nodes[1].id="viewport";nodes[1].parent=0;
 nodes[1].component=scroll->id;nodes[1].component_schema=scroll->schema_hash;
 struct mp_screen_property axis={"axis",{.kind=MP_SCREEN_STRING,.string="vertical"}};
 nodes[1].property_count=1;nodes[1].properties=&axis;
 nodes[1].layout.width=(struct mp_screen_length){MP_SCREEN_PIXELS,60};
 nodes[1].layout.height=(struct mp_screen_length){MP_SCREEN_PIXELS,60};
 nodes[1].style.background=0;
 for(unsigned i=2;i<4;i++){
  nodes[i]=nodes[0];nodes[i].parent=1;nodes[i].focusable=1;
  nodes[i].style.background=i==2?0x00ff00:0xff0000;
  nodes[i].layout.width=(struct mp_screen_length){MP_SCREEN_PIXELS,40};
  nodes[i].layout.height=(struct mp_screen_length){MP_SCREEN_PIXELS,40};
 }
 nodes[2].id="first";nodes[3].id="last";
 struct mp_screen_document doc=fixture;
 doc.nodes=nodes;doc.node_count=4;doc.initial_focus=2;doc.assets=NULL;doc.asset_count=0;
 const char *axes[]={"vertical","horizontal","both"};
 for(unsigned i=0;i<3;i++){
  axis.value.string=axes[i];
  nodes[1].layout.flow=i==0?MP_SCREEN_COLUMN:i==1?MP_SCREEN_ROW:MP_SCREEN_OVERLAY;
  nodes[3].layout.box.offset_x=i==2?40:0;
  nodes[3].layout.box.offset_y=i==2?40:0;
  int error;
  struct mp_screen *s=mp_screen_open(&doc,registry,(struct mp_screen_host){0},&error);
  assert(s&&!error&&!mp_screen_layout(s));
  uint32_t *pixels=calloc(doc.width*doc.height,sizeof *pixels);
  assert(pixels);
  struct mp_font_surface surface={pixels,doc.width,doc.height,1,doc.width};
  assert(!mp_screen_render(s,&surface));
  unsigned x=i==0?5:65,y=i==1?5:65;
  assert(pixels[y*doc.width+x]==nodes[0].style.background);
  assert(!mp_screen_navigate(s,i==1?MP_SCREEN_RIGHT:MP_SCREEN_DOWN));
  assert(!strcmp(mp_screen_focused(s),"last"));
  struct mp_screen_scroll_position offset;
  assert(!mp_screen_scroll_position(s,"viewport",&offset));
  assert(offset.x==(i==0?0:20)&&offset.y==(i==1?0:20));
  assert(!mp_screen_layout(s));
  struct mp_ui_rect last;
  assert(!mp_screen_bounds(s,"last",&last,NULL));
  assert(last.x==(i==0?0:20)&&last.y==(i==1?0:20));
  assert(!mp_screen_render(s,&surface));
  assert(pixels[last.y*doc.width+last.x]==0xff0000);
  assert(pixels[60*doc.width+60]==nodes[0].style.background);
  free(pixels);
  assert(!mp_screen_focus(s,"first"));
  assert(!mp_screen_scroll_position(s,"viewport",&offset)&&!offset.x&&!offset.y);
  assert(!mp_screen_scroll_to(s,"viewport",(struct mp_screen_scroll_position){1000,1000}));
  assert(!mp_screen_scroll_position(s,"viewport",&offset));
  assert(offset.x==(i==0?0:20)&&offset.y==(i==1?0:20));
  mp_screen_close(s);
 }
}
int main(int argc,char **argv)
{
 struct mp_screen_registry registry;mp_screen_registry_init(&registry);assert(registry.count==7);assert(mp_screen_component_find(&registry,"text"));
 check_scroll(&registry);
 struct mp_screen_document doc=fixture;struct mp_screen_node nodes[MP_SCREEN_NODES];memcpy(nodes,fixture.nodes,fixture.node_count*sizeof *nodes);doc.nodes=nodes;
 assert(!mp_screen_validate(&doc,&registry));doc.version=2;assert(mp_screen_validate(&doc,&registry)==MP_SCREEN_VERSION_ERROR);doc.version=1;const char *catalog_hash=doc.registry_hash;doc.registry_hash="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";assert(mp_screen_validate(&doc,&registry)==MP_SCREEN_COMPONENT_ERROR);doc.registry_hash=catalog_hash;
 unsigned parent=nodes[1].parent;nodes[1].parent=1;assert(mp_screen_validate(&doc,&registry));nodes[1].parent=parent;
 unsigned layer=nodes[1].layer;nodes[1].layer=11;assert(mp_screen_validate(&doc,&registry));nodes[1].layer=layer;
 const char *schema=nodes[1].component_schema;nodes[1].component_schema="outdated";assert(mp_screen_validate(&doc,&registry)==MP_SCREEN_COMPONENT_ERROR);nodes[1].component_schema=schema;
 nodes[1].id=nodes[0].id;assert(mp_screen_validate(&doc,&registry));nodes[1].id=fixture.nodes[1].id;
 struct bindings bindings={"Short title",1,42,0};int error=999;struct mp_screen *s=mp_screen_open(&fixture,&registry,(struct mp_screen_host){&bindings,bind,image},&error);assert(s&&!error);struct mp_screen_value premature;assert(mp_screen_property_get(s,4,"text",&premature)==MP_SCREEN_INVALID);assert(mp_screen_focused(s)==NULL);assert(!mp_screen_layout(s));
 struct mp_ui_rect rail,main,title,button,picture,progress;
 assert(!mp_screen_bounds(s,"rail",&rail,NULL)&&rail.width==60&&rail.height==240);
 assert(!mp_screen_bounds(s,"main",&main,NULL)&&main.x==60&&main.width==260);
 assert(!mp_screen_bounds(s,"title",&title,NULL)&&title.width==240&&title.x==70);
 assert(!mp_screen_bounds(s,"button-a",&button,NULL)&&button.y==title.y+(int)title.height+24);
 assert(mp_screen_bounds(s,"hidden",NULL,NULL));assert(!strcmp(mp_screen_focused(s),"button-a"));assert(!strcmp(mp_screen_action(s,0),"item.open"));assert(!strcmp(mp_screen_action(s,1),"navigation.back"));assert(!mp_screen_navigate(s,MP_SCREEN_DOWN));assert(!strcmp(mp_screen_focused(s),"button-b"));assert(!mp_screen_navigate(s,MP_SCREEN_UP));
 unsigned char *guarded=calloc((size_t)320*240*4+32,1);assert(guarded);memset(guarded,0xa5,16);memset(guarded+16+320*240*4,0xa5,16);uint32_t *pixels=(uint32_t *)(guarded+16),*reverse=calloc(320*240,4);assert(reverse);
 struct mp_font_surface surface={pixels,320,240,1,320},portrait={reverse+319*240,320,240,-240,1};assert(!mp_screen_render(s,&surface));assert(!mp_screen_render(s,&portrait));assert(pixels[319]==0xff0000&&pixels[0]==0x111111);
 assert(!mp_screen_bounds(s,"picture",&picture,NULL));assert(pixels[picture.y*320+picture.x]==0xff0000&&pixels[(picture.y+11)*320+picture.x+11]==0xffffff);
 assert(!mp_screen_bounds(s,"progress",&progress,NULL));assert(pixels[progress.y*320+progress.x+41]==0x7dcfff&&pixels[progress.y*320+progress.x+42]==0x414868);
 for(unsigned y=0;y<240;y++)for(unsigned x=0;x<320;x++)assert(pixels[y*320+x]==reverse[(319-x)*240+y]);
 for(unsigned i=0;i<16;i++)assert(guarded[i]==0xa5&&guarded[16+320*240*4+i]==0xa5);
 unsigned original=title.height;bindings.title="One considerably longer title that wraps onto a second line";assert(!mp_screen_layout(s));assert(!mp_screen_bounds(s,"title",&title,NULL)&&title.height==original*2);assert(!mp_screen_bounds(s,"button-a",&button,NULL)&&button.y==title.y+(int)title.height+24);
 bindings.enabled=0;assert(!mp_screen_layout(s));assert(mp_screen_navigate(s,MP_SCREEN_DOWN));assert(mp_screen_focus(s,"button-b"));
 bindings.invalid=1;assert(mp_screen_layout(s)==MP_SCREEN_BINDING_ERROR);assert(mp_screen_render(s,&surface)==MP_SCREEN_INVALID);bindings.invalid=0;assert(!mp_screen_layout(s));
 bindings.percent=101;assert(mp_screen_layout(s)==MP_SCREEN_BINDING_ERROR);bindings.percent=42;assert(!mp_screen_layout(s));
 if(argc>1){char path[1024];snprintf(path,sizeof path,"%s/fixture.ppm",argv[1]);write_ppm(path,pixels,320,240);}
 mp_screen_close(s);free(guarded);free(reverse);
 /* Metadata comes from the same catalog; native plugins supply implementations. */
 const struct mp_screen_component custom={1024,1,"custom","aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",0,0,0,NULL};assert(!mp_screen_registry_add(&registry,&custom,custom_measure,custom_paint,NULL));assert(mp_screen_registry_add(&registry,&custom,custom_measure,custom_paint,NULL));
 unsigned i=fixture.node_count-2;assert(!strcmp(nodes[i].id,"picture"));nodes[i].component=1024;nodes[i].component_schema=custom.schema_hash;nodes[i].property_count=0;nodes[i].properties=NULL;registry.entries[registry.count-1].measure=NULL;registry.entries[registry.count-1].paint=NULL;assert(mp_screen_validate(&doc,&registry)==MP_SCREEN_COMPONENT_ERROR);assert(!mp_screen_registry_implement(&registry,"custom",custom_measure,custom_paint,NULL));assert(mp_screen_registry_implement(&registry,"custom",custom_measure,custom_paint,NULL));
 s=mp_screen_open(&doc,&registry,(struct mp_screen_host){&bindings,bind,image},&error);assert(s&&!error);assert(!mp_screen_layout(s));mp_screen_close(s);
 /* An invisible-opacity subtree contributes no pixels, including primitive ink. */
 memcpy(nodes,fixture.nodes,fixture.node_count*sizeof *nodes);mp_screen_registry_init(&registry);nodes[3].style.opacity=0;
 s=mp_screen_open(&doc,&registry,(struct mp_screen_host){&bindings,bind,image},&error);assert(s&&!error);assert(!mp_screen_layout(s));uint32_t *alpha=calloc(320*240,4);assert(alpha);struct mp_font_surface alpha_surface={alpha,320,240,1,320};assert(!mp_screen_render(s,&alpha_surface));for(unsigned y=10;y<240;y++)for(unsigned x=60;x<320;x++)assert(alpha[y*320+x]==0x24283b);free(alpha);mp_screen_close(s);
 memcpy(nodes,fixture.nodes,fixture.node_count*sizeof *nodes);nodes[3].style.clip_children=1;nodes[fixture.node_count-2].layout.box.offset_x=235;
 s=mp_screen_open(&doc,&registry,(struct mp_screen_host){&bindings,bind,image},&error);assert(s&&!error);assert(!mp_screen_layout(s));uint32_t *clip=calloc(320*240,4);assert(clip);struct mp_font_surface clipped={clip,320,240,1,320};assert(!mp_screen_render(s,&clipped));assert(!mp_screen_bounds(s,"picture",&picture,NULL));assert(clip[picture.y*320+309]!=0x24283b&&clip[picture.y*320+310]==0x24283b);free(clip);mp_screen_close(s);
 const struct mp_screen_document *examples[]={&example_fullscreen,&example_sidebar,&example_status_top};const char *names[]={"fullscreen","sidebar","status-top"};
 for(unsigned k=0;k<3;k++){
  mp_screen_registry_init(&registry);s=mp_screen_open(examples[k],&registry,(struct mp_screen_host){0},&error);assert(s&&!error);assert(!mp_screen_layout(s));uint32_t *frame=calloc(960*720,4);assert(frame);struct mp_font_surface view={frame,960,720,1,960};assert(!mp_screen_render(s,&view));if(argc>1){char path[1024];snprintf(path,sizeof path,"%s/%s.ppm",argv[1],names[k]);write_ppm(path,frame,960,720);}free(frame);mp_screen_close(s);
 }
 puts("Screens: version/registry rejection, bounded trees, flex flow, margins, bindings, focus/actions, extension registration, clipping, layers and portrait pixels passed.");return 0;
}
