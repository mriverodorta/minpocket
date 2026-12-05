/* SPDX-License-Identifier: GPL-2.0-only */
#ifdef __linux__
#define _GNU_SOURCE
#include "scene-internal.h"
#include "scene-fade.h"
#include "../../graphics/protocol.h"
#include "../../graphics/upload-stage.h"
#include "../../text-wrap.h"
#include "scene-nv12.h"
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <poll.h>
#include <sys/syscall.h>
#include <signal.h>
#include <errno.h>
#include <time.h>
static struct gp_upload_stage staging;
static int connection=-1,target=-1,gpu_frame,peer_fd=-1;static uint64_t retry_after;
static unsigned framebuffer,pitch,sequence=1,frame,age;
static uint64_t upload_rpc_us,upload_worker_us,drop_rpc_us,drop_worker_us;static unsigned uploaded_bytes,uploaded_count,evicted_count;
struct sent_asset {uint64_t signature;uint32_t key,bytes,age,pinned,width,height,retained,live,external;};static struct sent_asset sent[GP_CACHE_ENTRIES];static unsigned cache_bytes;
static uint64_t milliseconds(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void report(const char *message){static char previous[128];if(!strcmp(message,previous))return;snprintf(previous,sizeof previous,"%s",message);FILE *f=fopen("/run/minpocket-gpu-state","w");if(f){fprintf(f,"%s\n",message);fclose(f);}}
int sc_gpu_frame_done(void){int result=gpu_frame;gpu_frame=0;return result;}
static void disconnect(int uncertain){
 if(uncertain&&peer_fd>=0){(void)syscall(SYS_pidfd_send_signal,peer_fd,SIGKILL,NULL,0);struct pollfd p={peer_fd,POLLIN,0};int rc;do{rc=poll(&p,1,500);}while(rc<0&&errno==EINTR);if(rc<=0)_exit(74);}
 gp_upload_stage_clear(&staging);if(connection>=0)close(connection);if(peer_fd>=0)close(peer_fd);connection=peer_fd=-1;retry_after=milliseconds()+500;memset(sent,0,sizeof sent);cache_bytes=0;
}
void mp_ui_scene_dma_target(int fd,unsigned fb,unsigned stride){if(target>=0)close(target);target=fd>=0?fcntl(fd,F_DUPFD_CLOEXEC,3):-1;framebuffer=fb;pitch=stride;}
static int exchange(struct gp_packet *p,int fd,struct gp_reply *reply){
 if(connection<0){if(milliseconds()<retry_after)return -1;connection=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(connection<0)return -1;struct sockaddr_un a={.sun_family=AF_UNIX};snprintf(a.sun_path,sizeof a.sun_path,"%s",GP_SOCKET);if(connect(connection,(void*)&a,sizeof a)){disconnect(0);return -1;}struct ucred cred;socklen_t length=sizeof cred;if(getsockopt(connection,SOL_SOCKET,SO_PEERCRED,&cred,&length)||cred.uid!=getuid()||(peer_fd=(int)syscall(SYS_pidfd_open,cred.pid,0))<0){disconnect(0);return -1;}struct timeval timeout={0,250000};setsockopt(connection,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);setsockopt(connection,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);memset(sent,0,sizeof sent);cache_bytes=0;}
 char control[CMSG_SPACE(sizeof(int))]={0};struct iovec iov={p,sizeof *p};struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));memcpy(CMSG_DATA(c),&fd,sizeof fd);
 if(sendmsg(connection,&msg,MSG_NOSIGNAL)!=sizeof *p||recv(connection,reply,sizeof *reply,0)!=sizeof *reply){disconnect(1);return -1;}return reply->status;
}
static uint64_t hash(uint64_t h,const void *data,size_t bytes){const unsigned char *p=data;while(bytes--)h=(h^*p++)*UINT64_C(1099511628211);return h;}
static uint64_t identity(const char *name,unsigned w,unsigned h,unsigned format){uint64_t key=hash(UINT64_C(1469598103934665603),name,strlen(name));unsigned dimensions[]={w,h,format};return hash(key,dimensions,sizeof dimensions);}
static unsigned find(uint64_t signature){for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(sent[i].key&&sent[i].signature==signature){sent[i].age=++age;sent[i].pinned=frame;return sent[i].key;}return 0;}
static int upload_status; /* the worker's answer to the last upload (-1: none was sent) */
static unsigned upload_any(uint64_t signature,unsigned w,unsigned h,unsigned alpha,const void *data,int source_fd,uint64_t source_offset,const mp_ui_scene_dmabuf *dmabuf){
 upload_status=-1;
 unsigned bytes=w*h*(alpha?1:4);if(!w||!h||w>1920||h>1440||bytes>8*1024*1024)return 0;if(dmabuf)bytes=0; /* the decoder owns a dmabuf frame's memory */
 unsigned slot=GP_CACHE_ENTRIES;for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(!sent[i].key){slot=i;break;}
 while(slot==GP_CACHE_ENTRIES||cache_bytes+bytes>GP_CACHE_BYTES){unsigned old=GP_CACHE_ENTRIES;for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(sent[i].key&&!sent[i].retained&&sent[i].pinned!=frame&&(old==GP_CACHE_ENTRIES||sent[i].age<sent[old].age))old=i;if(old==GP_CACHE_ENTRIES)return 0;struct gp_packet drop={.magic=GP_MAGIC,.type=3,.key=sent[old].key};struct gp_reply reply={0};uint64_t drop_at=milliseconds();if(exchange(&drop,target,&reply))return 0;drop_rpc_us+=(milliseconds()-drop_at)*1000;drop_worker_us+=reply.usec;evicted_count++;cache_bytes-=sent[old].bytes;memset(&sent[old],0,sizeof sent[old]);if(slot==GP_CACHE_ENTRIES)slot=old;}
 if(source_offset>1048576)return 0;int staged=!dmabuf&&source_fd<0,source=dmabuf?dmabuf->fd:staged?gp_upload_stage_write(&staging,data,bytes):source_fd;if(source<0)return 0;int fd=fcntl(source,F_DUPFD_CLOEXEC,3);if(fd<0)return 0;

 struct gp_packet p={.magic=GP_MAGIC,.type=dmabuf?GP_TYPE_DMABUF:1,.key=++sequence,.width=w,.height=h,.pitch=dmabuf?0:alpha|(staged?GP_UPLOAD_STAGED:0),.count=dmabuf||staged?0:(unsigned)source_offset};if(dmabuf){struct gp_dmabuf d={dmabuf->fourcc,{dmabuf->offset[0],dmabuf->offset[1]},{dmabuf->pitch[0],dmabuf->pitch[1]},dmabuf->matrix,dmabuf->full_range};memcpy(&p.commands[0],&d,sizeof d);}struct gp_reply reply={0};uint64_t began=milliseconds();int rc=exchange(&p,fd,&reply);upload_status=rc;upload_rpc_us+=(milliseconds()-began)*1000;upload_worker_us+=reply.usec;uploaded_bytes+=bytes;uploaded_count++;close(fd);if(rc)return 0;sent[slot]=(struct sent_asset){signature,p.key,bytes,++age,frame,w,h,0,0,!!dmabuf};cache_bytes+=bytes;return p.key;
}
static unsigned upload(uint64_t signature,unsigned w,unsigned h,unsigned alpha,const void *data,int source_fd,uint64_t source_offset){return upload_any(signature,w,h,alpha,data,source_fd,source_offset,NULL);}
/* UI 1.27 (T113): a dmabuf video frame. The worker imports it as an external texture (no copy); a worker without
 * the import (graphics before 1.3.0-r3) or a frame it rejects gets the frame converted to XRGB8888 and uploaded. */
static int dmabuf_import_failed;static unsigned mark_live(unsigned key,unsigned live);
static uint64_t dmabuf_signature(const mp_ui_scene_value *v){const mp_ui_scene_dmabuf *d=&v->image_dmabuf;return v->detail&&*v->detail?identity(v->detail,d->width,d->height,dmabuf_import_failed?101:100):0;}
static unsigned dmabuf_asset(const mp_ui_scene_value *v,unsigned live,unsigned *external){
 const mp_ui_scene_dmabuf *d=&v->image_dmabuf;uint64_t size;if(!sc_nv12_valid(d,&size))return 0;uint64_t signature=dmabuf_signature(v);if(!signature)return 0;
 unsigned key=find(signature);if(key){for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(sent[i].key==key){*external=sent[i].external;break;}return mark_live(key,live);}
 if(!dmabuf_import_failed){key=upload_any(signature,d->width,d->height,0,NULL,-1,0,d);if(key){*external=1;return mark_live(key,live);}
  /* 31: no type 4 in this worker; 40-49: it could not import the frame. Anything else is not about dmabufs. */
  if(upload_status!=31&&(upload_status<40||upload_status>49))return 0;dmabuf_import_failed=1;report("GPU dmabuf import unavailable; video frames converted");signature=dmabuf_signature(v);}
 uint32_t *pixels=malloc((size_t)d->width*d->height*4);if(!pixels)return 0;if(sc_nv12_to_xrgb(d,pixels)){free(pixels);return 0;}
 key=upload(signature,d->width,d->height,0,pixels,-1,0);free(pixels);*external=0;return mark_live(key,live);
}
static uint64_t image_signature(mp_ui_scene *s,const mp_ui_scene_image *im,const char *name){
 char generated[48];if(!name||!*name){for(unsigned i=0;i<32;i++)if(s->asset[i].pixels==im->pixels&&s->asset[i].content_id){snprintf(generated,sizeof generated,"asset:%llx",(unsigned long long)s->asset[i].content_id);name=generated;break;}}
 return name&&*name?identity(name,im->width,im->height,im->format):0;
}
/* A live image (video) keeps only its newest frame: once a new frame is resident, the previous frames of the same
 * node are dropped instead of aging through the shared cache. */
static void drop_live(unsigned live,unsigned keep){
 for(unsigned i=0;i<GP_CACHE_ENTRIES;i++){
  if(!sent[i].key||sent[i].live!=live||sent[i].key==keep)continue;
  struct gp_packet drop={.magic=GP_MAGIC,.type=3,.key=sent[i].key};struct gp_reply reply={0};if(exchange(&drop,target,&reply))return;
  evicted_count++;cache_bytes-=sent[i].bytes;memset(&sent[i],0,sizeof sent[i]);
 }
}
static unsigned mark_live(unsigned key,unsigned live){
 if(!key||!live)return key;
 for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(sent[i].key==key){sent[i].live=live;break;}
 drop_live(live,key);return key;
}
static unsigned image_asset_any(mp_ui_scene *s,const mp_ui_scene_image *im,const char *name,int source_fd,uint64_t source_offset);
static unsigned image_asset(mp_ui_scene *s,const mp_ui_scene_image *im,const char *name,int source_fd,uint64_t source_offset,unsigned live){
 return mark_live(image_asset_any(s,im,name,source_fd,source_offset),live);
}
static unsigned image_asset_any(mp_ui_scene *s,const mp_ui_scene_image *im,const char *name,int source_fd,uint64_t source_offset){
 if(!im->pixels||!im->width||!im->height||im->width>1920||im->height>1440||im->format>MP_UI_SCENE_MASK)return 0;
 unsigned alpha=im->format==MP_UI_SCENE_MASK;uint64_t signature=image_signature(s,im,name);if(!signature)return 0;unsigned key=find(signature);if(key)return key;
 if(im->x_stride==1&&im->y_stride==(ptrdiff_t)im->width){
  if(im->format==MP_UI_SCENE_RGB||im->format==MP_UI_SCENE_RGBA)return upload(signature,im->width,im->height,0,im->pixels,source_fd,source_offset);
  if(im->format==MP_UI_SCENE_INDEXED&&im->palette)return upload(signature,im->width,im->height,1,im->pixels,source_fd,source_offset);
 }
 size_t pixels=(size_t)im->width*im->height,bytes=pixels*(alpha?1:4);if(bytes>8*1024*1024||(!im->palette&&im->format==MP_UI_SCENE_INDEXED))return 0;unsigned char *rgba=malloc(bytes);if(!rgba)return 0;
 for(unsigned y=0;y<im->height;y++)for(unsigned x=0;x<im->width;x++){ptrdiff_t at=(ptrdiff_t)x*im->x_stride+(ptrdiff_t)y*im->y_stride;size_t out=(size_t)y*im->width+x;if(alpha)rgba[out]=((const unsigned char*)im->pixels)[at];else{unsigned value=im->format==MP_UI_SCENE_INDEXED?im->palette[((const unsigned char*)im->pixels)[at]]:((const uint32_t*)im->pixels)[at];if(im->format!=MP_UI_SCENE_RGBA)value=(value<<8)|255;rgba[4*out]=value>>24;rgba[4*out+1]=value>>16;rgba[4*out+2]=value>>8;rgba[4*out+3]=value;}}
 key=upload(signature,im->width,im->height,alpha,rgba,-1,0);free(rgba);return key;
}
static unsigned palette_asset(const mp_ui_scene_image *im,const char *name){
 if(!im->palette)return 0;
 uint64_t signature=name&&*name?identity(name,256,1,MP_UI_SCENE_INDEXED):hash(UINT64_C(1469598103934665603),im->palette,1024);signature=hash(signature,"palette",7);unsigned key=find(signature);
 return key?key:upload(signature,256,1,0,im->palette,-1,0);
}
static uint64_t glyph_signature(const mp_scene_paint *paint,const uint32_t *n,mp_ui_bounds b,uint64_t generation){
 uint64_t signature=identity("native-glyph",(unsigned)b.width,n[SC_H_MODE]==SC_FIT_CONTENT?0:(unsigned)b.height,n[SC_KIND]);unsigned style[]={n[SC_FONT],n[SC_LINES],n[SC_TEXT_ALIGN],n[SC_ALIGN_Y],n[SC_FLAGS]&(SC_LAST_LINE|SC_SENTENCE|SC_TEXT_CLIP)};signature=hash(signature,style,sizeof style);signature=hash(signature,paint->text,strlen(paint->text));signature=hash(signature,&generation,sizeof generation);if(paint->value.icon){uintptr_t icon=(uintptr_t)paint->value.icon;signature=hash(signature,&icon,sizeof icon);}return signature;
}
static void glyph_bounds(unsigned key,mp_ui_bounds *b){for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(sent[i].key==key){b->y-=(int)sent[i].height-b->height;b->width=(int)sent[i].width;b->height=(int)sent[i].height;return;}}
static unsigned glyph_asset(mp_ui_scene *s,const mp_scene_paint *paint,const uint32_t *n,mp_ui_bounds *b){
 if(b->width<=0||b->height<=0||(size_t)b->width*b->height>1024*1024)return 0;
 uint64_t generation=mp_style_get().generation,signature=glyph_signature(paint,n,*b,generation);unsigned key=find(signature);if(key){glyph_bounds(key,b);return key;}
 unsigned width=0,height=0;unsigned char *prepared=sc_preparation_take(s,signature,generation,&width,&height);
 if(prepared){key=upload(signature,width,height,1,prepared,-1,0);free(prepared);if(key)glyph_bounds(key,b);return key;}
 if(n[SC_FLAGS]&SC_LAST_LINE){struct mp_text_layout layout;mp_text_wrap(paint->value.text,(unsigned)b->width,n[SC_FONT],n[SC_LINES],n[SC_FLAGS]&SC_SENTENCE?MP_TEXT_SENTENCE_ELLIPSIS:n[SC_FLAGS]&SC_TEXT_CLIP?MP_TEXT_CLIP:MP_TEXT_ELLIPSIS,&layout);unsigned extra=mp_text_last_line_offset(&layout,n[SC_FONT]);b->y-=(int)extra;b->height+=(int)extra;}
 if((size_t)b->width*b->height>1024*1024)return 0;
 size_t count=(size_t)b->width*b->height;uint32_t *pixels=calloc(count,4);unsigned char *alpha=malloc(count);if(!pixels||!alpha){free(pixels);free(alpha);return 0;}if(!sc_glyph_render(s,paint,n,b,pixels)){free(pixels);free(alpha);return 0;}for(size_t i=0;i<count;i++)alpha[i]=(unsigned char)pixels[i];key=upload(signature,(unsigned)b->width,(unsigned)b->height,1,alpha,-1,0);free(pixels);free(alpha);return key;
}
/* Best-effort bounded lookahead shares the visible glyph cache. It never
 * changes model selection, emits pixels, or schedules idle animation frames. */
static void preload(mp_ui_scene *s){
 for(unsigned n=0;n<s->graph->nodes;n++){
  const uint32_t *p=sc_node(s,n);if(p[SC_KIND]!=SC_PRELOAD||s->graph->owner[n]!=s->screen||!sc_node_visible(s,s->model,n,NULL,0))continue;
  const char *source=sc_text(s->graph,p[SC_BIND]);unsigned count=s->model&&s->model->count?s->model->count(s->model->context,source):0;
  if(count>100000)count=100000;unsigned selected=count&&s->model->selection?s->model->selection(s->model->context,source):0;if(!count||selected>=count)continue;
  if(s->preload[n].ready&&selected!=s->preload[n].selected)s->preload[n].direction=selected>s->preload[n].selected?1:-1;
  if(!s->preload[n].direction)s->preload[n].direction=1;s->preload[n].selected=selected;s->preload[n].ready=1;
  for(unsigned distance=1;distance<=p[SC_COLUMNS];distance++){
   int64_t index=(int64_t)selected+(int64_t)distance*s->preload[n].direction;if(p[SC_FLAGS]&SC_WRAP){index=(index%(int64_t)count+count)%count;if(index==selected)continue;}else if(index<0||index>=count)continue;
   for(unsigned child=n+1;child<s->graph->end[n];child=s->graph->end[child]){
    const uint32_t *v=sc_node(s,child);if(v[SC_KIND]!=SC_TEXT||v[SC_W_MODE]!=SC_FIXED||(v[SC_H_MODE]!=SC_FIXED&&v[SC_H_MODE]!=SC_FIT_CONTENT))continue;
    mp_scene_paint paint={.node=child,.opacity=255};sc_resolve(s,s->model,sc_text(s->graph,v[SC_BIND]),source,(unsigned)index,&paint.value);
    snprintf(paint.text,sizeof paint.text,"%s",paint.value.text?paint.value.text:sc_text(s->graph,v[SC_TEXT_VALUE]));paint.value.text=paint.text;
    mp_ui_bounds b={0,0,(int)v[SC_W],(int)v[SC_H]};uint64_t generation=mp_style_get().generation,signature=glyph_signature(&paint,v,b,generation);if(!find(signature))sc_preparation_request(s,signature,generation,v,paint.text,b);
   }
  }
 }
}
unsigned mp_ui_scene_prepare(mp_ui_scene *s,const mp_ui_scene_model *model,unsigned budget_ms){
 if(!s||!s->graph||!model||target<0||connection<0||!budget_ms)return 0;if(budget_ms>8)budget_ms=8;
 uint64_t deadline=milliseconds()+budget_ms;unsigned prepared=0;s->model=model;
 for(unsigned n=0;n<s->graph->nodes&&milliseconds()<deadline;n++){
  const uint32_t *p=sc_node(s,n);if(p[SC_KIND]!=SC_PRELOAD||s->graph->owner[n]!=s->screen||!sc_node_visible(s,model,n,NULL,0))continue;
  const char *source=sc_text(s->graph,p[SC_BIND]);unsigned count=model->count?model->count(model->context,source):0;if(count>100000)count=100000;unsigned selected=count&&model->selection?model->selection(model->context,source):0;if(selected>=count)continue;
  int direction=s->preload[n].direction?s->preload[n].direction:1;
  for(unsigned distance=1;distance<=p[SC_COLUMNS]&&milliseconds()<deadline;distance++){
   int64_t index=(int64_t)selected+(int64_t)direction*distance;if(p[SC_FLAGS]&SC_WRAP){index=(index%(int64_t)count+count)%count;if(index==selected)continue;}else if(index<0||index>=count)continue;
   for(unsigned child=n+1;child<s->graph->end[n]&&milliseconds()<deadline;child=s->graph->end[child]){
    const uint32_t *v=sc_node(s,child);
    if(v[SC_KIND]==SC_TEXT&&v[SC_W_MODE]==SC_FIXED&&(v[SC_H_MODE]==SC_FIXED||v[SC_H_MODE]==SC_FIT_CONTENT)){
     mp_scene_paint paint={.node=child,.opacity=255};sc_resolve(s,model,sc_text(s->graph,v[SC_BIND]),source,(unsigned)index,&paint.value);snprintf(paint.text,sizeof paint.text,"%s",paint.value.text?paint.value.text:sc_text(s->graph,v[SC_TEXT_VALUE]));paint.value.text=paint.text;
     mp_ui_bounds b={0,0,(int)v[SC_W],(int)v[SC_H]};uint64_t generation=mp_style_get().generation,signature=glyph_signature(&paint,v,b,generation);if(find(signature))continue;unsigned width=0,height=0;unsigned char *alpha=sc_preparation_take(s,signature,generation,&width,&height);if(!alpha)continue;unsigned key=upload(signature,width,height,1,alpha,-1,0);free(alpha);if(key)prepared++;continue;
    }
    if(v[SC_KIND]!=SC_IMAGE)continue;mp_ui_scene_value value={0};sc_resolve(s,model,sc_text(s->graph,v[SC_BIND]),source,(unsigned)index,&value);mp_ui_scene_image *im=&value.image;
    if(!im->pixels||!im->width||!im->height)continue;
    uint64_t signature=image_signature(s,im,value.detail);if(!signature)continue;if(find(signature))continue;
    if(value.flags&MP_UI_SCENE_IMAGE_LIVE)continue;unsigned key=image_asset(s,im,value.detail,value.flags&MP_UI_SCENE_IMAGE_SOURCE?value.image_fd:-1,value.image_offset,0);if(!key)continue;if(im->format==MP_UI_SCENE_INDEXED&&im->x_stride==1&&im->y_stride==(ptrdiff_t)im->width)(void)palette_asset(im,value.detail);prepared++;
   }
  }
 }
 s->model=NULL;return prepared;
}
/* Procedural coverage is independent of artwork and expensive to rebuild.
 * Keep at most two recently used masks inside the existing cache limits. */
static void retain_mask(unsigned key){
 unsigned slot=GP_CACHE_ENTRIES,count=0,old=GP_CACHE_ENTRIES;
 for(unsigned i=0;i<GP_CACHE_ENTRIES;i++){if(sent[i].key==key)slot=i;if(sent[i].retained){count++;if(old==GP_CACHE_ENTRIES||sent[i].age<sent[old].age)old=i;}}
 if(slot==GP_CACHE_ENTRIES||sent[slot].retained)return;
 if(count>=2&&old<GP_CACHE_ENTRIES)sent[old].retained=0;sent[slot].retained=1;
}
static unsigned curved_mask(const uint32_t *n,unsigned w,unsigned h){unsigned values[]={w,h,n[SC_FADE_L],n[SC_FADE_B],n[SC_FADE_T]};uint64_t signature=hash(UINT64_C(1469598103934665603),"curved",6);signature=hash(signature,values,sizeof values);unsigned key=find(signature);if(key){retain_mask(key);return key;}if((size_t)w*h>4*1024*1024)return 0;unsigned char *p=malloc((size_t)w*h);if(!p)return 0;for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++)p[(size_t)y*w+x]=(unsigned char)sc_curved_alpha(w,h,n[SC_FADE_L],n[SC_FADE_B],n[SC_FADE_T],x,y);key=upload(signature,w,h,1,p,-1,0);free(p);
 if(key)retain_mask(key);
 return key;}
#include "scene-gpu-shape.inc"
static mp_ui_bounds intersect(mp_ui_bounds a,mp_ui_bounds b){int x=a.x>b.x?a.x:b.x,y=a.y>b.y?a.y:b.y,r=a.x+a.width<b.x+b.width?a.x+a.width:b.x+b.width,d=a.y+a.height<b.y+b.height?a.y+a.height:b.y+b.height;return (mp_ui_bounds){x,y,r>x?r-x:0,d>y?d-y:0};}
static uint32_t color(Clay_Color c){return (uint32_t)lroundf(c.r)<<16|(uint32_t)lroundf(c.g)<<8|(uint32_t)lroundf(c.b);}
static struct gp_command *command(struct gp_packet *p,mp_ui_bounds b,mp_ui_bounds clip){if(p->count==GP_LIMIT||b.width<=0||b.height<=0)return NULL;struct gp_command *q=&p->commands[p->count++];*q=(struct gp_command){.x=b.x,.y=b.y,.w=b.width,.h=b.height,.cx=clip.x,.cy=clip.y,.cw=clip.width,.ch=clip.height,.alpha=255};return q;}
/* Pin the complete visible working set before the first upload can evict
 * anything. A new background must not discard a prepared glyph used later
 * in the same command array. This pass performs cache lookups only. */
static void pin_commands(mp_ui_scene *s,const Clay_RenderCommandArray *array){
 uint64_t generation=mp_style_get().generation;mp_ui_bounds clips[32]={{0,0,960,720}};unsigned depth=0;
 for(int i=0;i<array->length;i++){
  const Clay_RenderCommand *cmd=&array->internalArray[i];Clay_BoundingBox bounds=cmd->boundingBox;mp_ui_bounds box={(int)lroundf(bounds.x),(int)lroundf(bounds.y),(int)lroundf(bounds.width),(int)lroundf(bounds.height)};if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_SCISSOR_START){if(depth==31)return;clips[depth+1]=intersect(clips[depth],box);depth++;continue;}if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_SCISSOR_END){if(depth)depth--;continue;}if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_RECTANGLE&&cmd->renderData.rectangle.cornerRadius.topLeft){(void)find(rounded_signature((unsigned)box.width,(unsigned)box.height,(unsigned)cmd->renderData.rectangle.cornerRadius.topLeft));continue;}if(cmd->commandType!=CLAY_RENDER_COMMAND_TYPE_CUSTOM||clips[depth].width<=0||clips[depth].height<=0)continue;
  mp_scene_paint *p=cmd->renderData.custom.customData;if(!p||!p->opacity)continue;const uint32_t *n=sc_node(s,p->node);unsigned kind=p->kind?p->kind:n[SC_KIND];Clay_BoundingBox cb=cmd->boundingBox;mp_ui_bounds b={(int)lroundf(cb.x),(int)lroundf(cb.y),(int)lroundf(cb.width),(int)lroundf(cb.height)};if(b.width<=0||b.height<=0)continue;
  unsigned bg=p->active&&n[SC_FOCUS_BG]!=SC_TRANSPARENT?n[SC_FOCUS_BG]:n[SC_BG];unsigned bg_alpha=n[SC_FLAGS]&SC_BG_ALPHA?(p->opacity*n[SC_FIT]+127)/255:p->opacity;
  if(bg!=SC_TRANSPARENT&&bg_alpha==255&&n[SC_RADIUS]){unsigned radius=n[SC_RADIUS],limit=(unsigned)(b.width<b.height?b.width:b.height)/2;if(radius>limit)radius=limit;if(radius)(void)find(rounded_signature((unsigned)b.width,(unsigned)b.height,radius));}
  if(kind==SC_TEXT||kind==SC_BUTTON||kind==SC_ICON){(void)find(glyph_signature(p,n,b,generation));continue;}
  if(kind==SC_IMAGE&&(p->value.flags&MP_UI_SCENE_IMAGE_DMABUF)){(void)find(dmabuf_signature(&p->value));continue;}
  if(kind!=SC_IMAGE||!p->value.image.pixels)continue;const mp_ui_scene_image *im=&p->value.image;(void)find(image_signature(s,im,p->value.detail));
  if(im->palette){uint64_t key=p->value.detail&&*p->value.detail?identity(p->value.detail,256,1,MP_UI_SCENE_INDEXED):hash(UINT64_C(1469598103934665603),im->palette,1024);(void)find(hash(key,"palette",7));}
 }
}
static int compose(const Clay_RenderCommandArray *array,const mp_ui_canvas *canvas,mp_ui_custom_painter painter,void *context){
 gpu_frame=0;if(target<0||painter!=sc_paint||!context||canvas->width!=960||canvas->height!=720||canvas->y_stride!=1||canvas->x_stride!=-720)return 0;
 /* Establish peer/cache ownership before preparing any command keys. */
 if(connection<0){struct gp_packet hello={.magic=GP_MAGIC,.type=3};struct gp_reply reply={0};if(exchange(&hello,target,&reply))return 0;}
 frame++;upload_rpc_us=upload_worker_us=drop_rpc_us=drop_worker_us=0;uploaded_bytes=uploaded_count=evicted_count=0;uint64_t composed_at=milliseconds();mp_ui_scene *scene=context;struct gp_packet p={.magic=GP_MAGIC,.type=2,.key=framebuffer,.width=720,.height=960,.pitch=pitch};mp_ui_bounds clips[32]={{0,0,960,720}};unsigned depth=0;pin_commands(scene,array);
 for(int i=0;i<array->length;i++){const Clay_RenderCommand *cmd=&array->internalArray[i];Clay_BoundingBox cb=cmd->boundingBox;mp_ui_bounds b={(int)lroundf(cb.x),(int)lroundf(cb.y),(int)lroundf(cb.width),(int)lroundf(cb.height)};
  if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_SCISSOR_START){if(depth==31)return 0;clips[depth+1]=intersect(clips[depth],b);depth++;continue;}if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_SCISSOR_END){if(depth)depth--;continue;}mp_ui_bounds clip=intersect(clips[depth],(mp_ui_bounds){0,0,960,720});if(clip.width<=0||clip.height<=0||b.width<=0||b.height<=0)continue;
  if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_RECTANGLE){unsigned radius=(unsigned)cmd->renderData.rectangle.cornerRadius.topLeft;struct gp_command *q=command(&p,b,clip);if(!q)return 0;q->color=color(cmd->renderData.rectangle.backgroundColor);q->alpha=(unsigned)lroundf(cmd->renderData.rectangle.backgroundColor.a);if(radius&&q->alpha){q->kind=2;q->key=rounded_mask((unsigned)b.width,(unsigned)b.height,radius);if(!q->key)return 0;q->iw=q->sw=(unsigned)b.width;q->ih=q->sh=(unsigned)b.height;}continue;}
  if(cmd->commandType==CLAY_RENDER_COMMAND_TYPE_BORDER){Clay_BorderRenderData r=cmd->renderData.border;if(r.cornerRadius.topLeft)return 0;unsigned widths[]={r.width.left,r.width.right,r.width.top,r.width.bottom};for(unsigned edge=0;edge<4;edge++)if(widths[edge]){mp_ui_bounds box=b;if(edge<2){box.width=(int)widths[edge];if(edge)box.x+=b.width-box.width;}else{box.height=(int)widths[edge];if(edge==3)box.y+=b.height-box.height;}struct gp_command *q=command(&p,box,clip);if(!q)return 0;q->color=color(r.color);q->alpha=(unsigned)lroundf(r.color.a);}continue;}
  if(cmd->commandType!=CLAY_RENDER_COMMAND_TYPE_CUSTOM)return 0;mp_scene_paint *paint=cmd->renderData.custom.customData;if(!paint)return 0;const uint32_t *n=sc_node(scene,paint->node);unsigned kind=paint->kind?paint->kind:n[SC_KIND];unsigned fg=paint->active&&n[SC_FOCUS_FG]!=SC_TRANSPARENT?n[SC_FOCUS_FG]:n[SC_FG];uint32_t ink=sc_color(fg,mp_theme_color(MP_TC_TEXT));if(paint->value.flags&MP_UI_SCENE_DISABLED)ink=mp_theme_color(MP_TC_DISABLED);
  unsigned bg=paint->active&&n[SC_FOCUS_BG]!=SC_TRANSPARENT?n[SC_FOCUS_BG]:n[SC_BG];
  if(bg!=SC_TRANSPARENT){struct gp_command *q=command(&p,b,clip);if(!q)return 0;q->color=sc_color(bg,0);q->alpha=n[SC_FLAGS]&SC_BG_ALPHA?(paint->opacity*n[SC_FIT]+127)/255:paint->opacity;unsigned radius=q->alpha==255?n[SC_RADIUS]:0,limit=(unsigned)(b.width<b.height?b.width:b.height)/2;if(radius>limit)radius=limit;if(radius){q->kind=2;q->key=rounded_mask((unsigned)b.width,(unsigned)b.height,radius);if(!q->key)return 0;q->iw=q->sw=(unsigned)b.width;q->ih=q->sh=(unsigned)b.height;}}
  if(kind==SC_TEXT||kind==SC_BUTTON||kind==SC_ICON){if(!paint->opacity)continue;if(kind!=SC_ICON&&(!paint->value.text||!*paint->value.text))continue;unsigned key=glyph_asset(scene,paint,n,&b);if(!key)return 0;struct gp_command *q=command(&p,b,clip);if(!q)return 0;q->kind=2;q->key=key;q->color=ink;q->alpha=paint->opacity;q->iw=q->sw=b.width;q->ih=q->sh=b.height;continue;}
  if(kind==SC_OUTLINE){int z=(int)n[SC_BORDER_WIDTH];mp_ui_bounds edges[]={{b.x-z,b.y-z,b.width+2*z,z},{b.x-z,b.y+b.height,b.width+2*z,z},{b.x-z,b.y,z,b.height},{b.x+b.width,b.y,z,b.height}};for(unsigned e=0;e<4;e++){struct gp_command *q=command(&p,edges[e],clip);if(!q)return 0;q->color=sc_color(n[SC_BORDER],mp_theme_color(MP_TC_ACCENT));q->alpha=paint->opacity;}continue;}
  if(kind!=SC_IMAGE)return 0;const mp_ui_scene_image *im=&paint->value.image;int dmabuf=!!(paint->value.flags&MP_UI_SCENE_IMAGE_DMABUF);mp_ui_scene_image frame_size;unsigned external=0;
  if(dmabuf){const mp_ui_scene_dmabuf *d=&paint->value.image_dmabuf;frame_size=(mp_ui_scene_image){NULL,NULL,d->width,d->height,MP_UI_SCENE_RGB,1,(ptrdiff_t)d->width};im=&frame_size;}
  if((!im->pixels&&!dmabuf)||!paint->opacity)continue;unsigned live=(paint->value.flags&MP_UI_SCENE_IMAGE_LIVE)?paint->node+1:0;unsigned key=dmabuf?dmabuf_asset(&paint->value,live,&external):image_asset(scene,im,paint->value.detail,(paint->value.flags&MP_UI_SCENE_IMAGE_SOURCE)?paint->value.image_fd:-1,paint->value.image_offset,live);if(!key)return 0;struct gp_command *q=command(&p,b,clip);if(!q)return 0;q->kind=dmabuf?(external?GP_KIND_EXTERNAL:3):im->format==MP_UI_SCENE_MASK?2:im->x_stride==1&&im->y_stride==(ptrdiff_t)im->width?(im->format==MP_UI_SCENE_RGB?3:im->format==MP_UI_SCENE_RGBA?4:im->format==MP_UI_SCENE_INDEXED?5:1):1;if(q->kind==5){q->palette=palette_asset(im,paint->value.detail);if(!q->palette)return 0;}q->color=ink;q->key=key;q->iw=im->width;q->ih=im->height;q->sw=im->width;q->sh=im->height;q->alpha=paint->opacity;
  if(n[SC_FIT]==0){if((uint64_t)im->width*b.height>(uint64_t)im->height*b.width){q->sw=(unsigned)((uint64_t)im->height*b.width/b.height);if(!q->sw)q->sw=1;q->sx=(im->width-q->sw)/2;}else{q->sh=(unsigned)((uint64_t)im->width*b.height/b.width);if(!q->sh)q->sh=1;q->sy=(im->height-q->sh)/2;}}
  else if(n[SC_FIT]==1){if((uint64_t)im->width*b.height>(uint64_t)im->height*b.width)q->h=(int)((uint64_t)b.width*im->height/im->width);else q->w=(int)((uint64_t)b.height*im->width/im->height);q->x+=(b.width-q->w)/2;q->y+=(b.height-q->h)/2;}
  if(n[SC_FIT]==3){q->sampling=1;q->sw=q->w;q->sh=(int)(((uint64_t)q->w*im->height+im->width-1)/im->width);if(q->sh<q->h){q->sh=q->h;q->sw=(int)(((uint64_t)q->h*im->width+im->height-1)/im->height);}q->sx=(q->sw-q->w)/2;q->sy=(q->sh-q->h)/2;}
  if(n[SC_FLAGS]&SC_CURVED){q->mask=curved_mask(n,(unsigned)q->w,(unsigned)q->h);if(!q->mask)return 0;}else for(unsigned f=0;f<4;f++)q->fade[f]=n[SC_FADE_L+f];
 }
 uint64_t prepared_at=milliseconds();struct gp_reply reply={0};int rc=exchange(&p,target,&reply);if(!access("/run/minpocket-render-profile-enable",F_OK)){FILE *f=fopen("/run/minpocket-gpu-detail","a");if(f){fprintf(f,"frame=%u compose_ms=%llu prepare_ms=%llu worker_us=%u upload_rpc_us=%llu upload_worker_us=%llu uploaded_bytes=%u uploaded_count=%u cache_bytes=%u commands=%u evicted=%u drop_rpc_us=%llu drop_worker_us=%llu pid=%d\n",frame,(unsigned long long)(milliseconds()-composed_at),(unsigned long long)(prepared_at-composed_at),reply.usec,(unsigned long long)upload_rpc_us,(unsigned long long)upload_worker_us,uploaded_bytes,uploaded_count,cache_bytes,p.count,evicted_count,(unsigned long long)drop_rpc_us,(unsigned long long)drop_worker_us,(int)getpid());fclose(f);}}if(rc){report("GPU frame rejected; CPU fallback");if(connection>=0)disconnect(0);return 0;}report("GPU composed shared Clay scene");gpu_frame=1;preload(scene);return 1;
}
int sc_gpu_commands(const Clay_RenderCommandArray *a,const mp_ui_canvas *c,mp_ui_custom_painter painter,void *context){static unsigned calls,drawn;if(painter!=sc_paint||target<0)return 0;int result=compose(a,c,painter,context);calls++;drawn+=result;if(!access("/run/minpocket-render-profile-enable",F_OK)){FILE *f=fopen("/run/minpocket-gpu-render-profile","a");if(f){fprintf(f,"gpu_scene=%d calls=%u drawn=%u pid=%d\n",result,calls,drawn,(int)getpid());fclose(f);}}return result;}
#else
#include "scene-internal.h"
unsigned mp_ui_scene_prepare(mp_ui_scene *s,const mp_ui_scene_model *m,unsigned ms){(void)s;(void)m;(void)ms;return 0;}
void mp_ui_scene_dma_target(int fd,unsigned fb,unsigned pitch){(void)fd;(void)fb;(void)pitch;}
int sc_gpu_frame_done(void){return 0;}
int sc_gpu_commands(const Clay_RenderCommandArray *a,const mp_ui_canvas *c,mp_ui_custom_painter p,void *x){(void)a;(void)c;(void)p;(void)x;return 0;}
#endif
