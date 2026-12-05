/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
static char test_socket[108];
#define GP_SOCKET test_socket
#include "../ui/scene-gpu.c"
static int server;static struct gp_packet last_frame;static _Atomic unsigned frames;static _Atomic unsigned uploads;static unsigned char last_upload[1024*1024];static unsigned last_bytes;static _Atomic unsigned dmabuf_imports;static _Atomic int dmabuf_reply;static struct gp_packet last_dmabuf;
static void *mock(void *unused){(void)unused;int client=accept4(server,NULL,NULL,SOCK_CLOEXEC);assert(client>=0);for(;;){struct gp_packet packet;char control[CMSG_SPACE(sizeof(int))];struct iovec iov={&packet,sizeof packet};struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};ssize_t n=recvmsg(client,&msg,MSG_CMSG_CLOEXEC);if(n<=0)break;assert(n==sizeof packet);struct cmsghdr *c=CMSG_FIRSTHDR(&msg);assert(c);int fd;memcpy(&fd,CMSG_DATA(c),sizeof fd);if(packet.type==1){last_bytes=packet.width*packet.height*((packet.pitch&GP_UPLOAD_ALPHA)?1:4);assert(last_bytes<=sizeof last_upload);assert(pread(fd,last_upload,last_bytes,packet.count)==(ssize_t)last_bytes);uploads++;}if(packet.type==2){last_frame=packet;frames++;}struct gp_reply reply={0};if(packet.type==GP_TYPE_DMABUF){last_dmabuf=packet;dmabuf_imports++;reply.status=dmabuf_reply;}close(fd);assert(send(client,&reply,sizeof reply,MSG_NOSIGNAL)==sizeof reply);}close(client);return NULL;}
static unsigned selected,resolved;
static unsigned count(void *p,const char *source){(void)p;(void)source;return 3;}
static unsigned selection(void *p,const char *source){(void)p;(void)source;return selected;}
/* T110 live image: a 4x2 "video" whose frame changes; other_resolves counts every other lookup. */
static uint32_t video_pixels[8];static unsigned video_sequence=1,video_gone,other_resolves,video_dmabuf;static int video_fd=-1;static char video_detail[32];
static int resolve(void *p,const char *bind,const char *source,unsigned index,mp_ui_scene_value *v){(void)p;(void)source;
 if(!strcmp(bind,"live.video")){if(video_gone)return 0;snprintf(video_detail,sizeof video_detail,"video-%u",video_sequence);v->image=(mp_ui_scene_image){video_pixels,NULL,4,2,MP_UI_SCENE_RGB,1,4};v->detail=video_detail;v->flags=MP_UI_SCENE_IMAGE_LIVE;
  if(video_dmabuf){v->image.pixels=NULL;v->flags|=MP_UI_SCENE_IMAGE_DMABUF;v->image_dmabuf=(mp_ui_scene_dmabuf){video_fd,0x3231564eu,4,2,{0,8},{4,4},0,0};}return 1;}
 other_resolves++;if(strcmp(bind,"item.art"))return 0;resolved|=1u<<index;v->text=index==1?"one":"two";return 1;}
static void fixture(const char *path){unsigned char pixels[4*4*4];memset(pixels,255,sizeof pixels);unsigned h[6];memcpy(h,"MPASSET1",8);h[2]=h[3]=4;h[4]=sizeof pixels;unsigned crc=~0u;for(unsigned i=0;i<sizeof pixels;i++){crc^=pixels[i];for(unsigned b=0;b<8;b++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);}h[5]=~crc;FILE *f=fopen(path,"wb");assert(f);assert(fwrite(h,1,sizeof h,f)==sizeof h);assert(fwrite(pixels,1,sizeof pixels,f)==sizeof pixels);assert(!fclose(f));}
int main(int argc,char **argv){assert(argc==2);snprintf(test_socket,sizeof test_socket,"/tmp/mp-gpu-assets-%d.sock",(int)getpid());server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);assert(server>=0);struct sockaddr_un addr={.sun_family=AF_UNIX};snprintf(addr.sun_path,sizeof addr.sun_path,"%s",test_socket);assert(!bind(server,(void*)&addr,sizeof addr)&&!listen(server,1));pthread_t thread;assert(!pthread_create(&thread,NULL,mock,NULL));int fd=memfd_create("fake-framebuffer",MFD_CLOEXEC);assert(fd>=0);mp_ui_scene_dma_target(fd,1,2880);struct gp_packet hello={.magic=GP_MAGIC,.type=3};struct gp_reply reply;assert(!exchange(&hello,target,&reply));
 char path[1024];snprintf(path,sizeof path,"%s/assets",argv[1]);assert(!mkdir(path,0700)||errno==EEXIST);snprintf(path,sizeof path,"%s/assets/one.mpa",argv[1]);fixture(path);snprintf(path,sizeof path,"%s/assets/two.mpa",argv[1]);fixture(path);snprintf(path,sizeof path,"%s/layout.mpl",argv[1]);mp_ui_scene *s=mp_ui_scene_create();assert(s&&!mp_ui_scene_load(s,path));mp_ui_scene_model m={.resolve=resolve,.count=count,.selection=selection};
 unsigned n=mp_ui_scene_prepare(s,&m,8);assert(n==2&&uploads==2);selected=2;resolved=0;assert(mp_ui_scene_prepare(s,&m,8)==0&&uploads==2&&resolved==3);mp_ui_scene_value value={0};assert(sc_asset(s,"one",&value));assert(image_asset(s,&value.image,NULL,-1,0,0));assert(uploads==2);uint32_t *frame=calloc(960*720,4);assert(frame);mp_ui_canvas rotated={frame+959*720,960,720,-720,1};assert(!mp_ui_scene_draw(s,&m,&rotated)&&frames==1);int background=0;for(unsigned i=0;i<last_frame.count;i++)if(last_frame.commands[i].kind==0&&last_frame.commands[i].color==0x123456)background=1;assert(background);
 /* T110: a new live frame redraws from the kept command list. Only the live image is resolved again and uploaded;
  * the command count is unchanged. A vanished live image refuses until the next full draw. */
 {struct gp_packet first=last_frame;unsigned before=uploads,others=other_resolves;video_sequence++;video_pixels[0]=0xff0000;
  assert(!mp_ui_scene_draw_live(s,&m,&rotated)&&frames==2&&uploads==before+1&&other_resolves==others&&last_frame.count==first.count);
  int changed=0;for(unsigned i=0;i<last_frame.count;i++)if(last_frame.commands[i].key!=first.commands[i].key)changed++;assert(changed==1);
  video_gone=1;assert(mp_ui_scene_draw_live(s,&m,&rotated)==-1&&frames==2);video_gone=0;video_sequence++;assert(mp_ui_scene_draw_live(s,&m,&rotated)==-1&&frames==2);
  assert(!mp_ui_scene_draw(s,&m,&rotated)&&frames==3);video_sequence++;assert(!mp_ui_scene_draw_live(s,&m,&rotated)&&frames==4);
  mp_ui_canvas small={frame,720,960,1,720};assert(mp_ui_scene_draw_live(s,&m,&small)==-1&&frames==4);}
 /* T113: an NV12 dmabuf frame (4x2; Y 235 left half, 16 right half; neutral chroma). The worker imports it as an
  * external image (type 4, command kind 6, no pixel upload). A worker without the import (status 31) gets the frame
  * converted on the CPU: XRGB white/black uploaded as a kind 3 image. */
 {unsigned char nv12[12]={235,235,16,16,235,235,16,16,128,128,128,128};video_fd=memfd_create("fake-nv12",MFD_CLOEXEC);assert(video_fd>=0&&write(video_fd,nv12,sizeof nv12)==(ssize_t)sizeof nv12);
  video_dmabuf=1;video_sequence++;unsigned before=uploads;assert(!mp_ui_scene_draw(s,&m,&rotated));
  assert(dmabuf_imports==1&&uploads==before&&last_dmabuf.width==4&&last_dmabuf.height==2);struct gp_dmabuf d;memcpy(&d,&last_dmabuf.commands[0],sizeof d);assert(d.fourcc==GP_FOURCC_NV12&&d.offset[1]==8&&d.pitch[0]==4&&d.pitch[1]==4);
  int external=0;for(unsigned i=0;i<last_frame.count;i++)if(last_frame.commands[i].kind==GP_KIND_EXTERNAL&&last_frame.commands[i].key==last_dmabuf.key&&last_frame.commands[i].iw==4)external=1;assert(external);
  video_sequence++;assert(!mp_ui_scene_draw_live(s,&m,&rotated)&&dmabuf_imports==2&&uploads==before);
  dmabuf_reply=31;video_sequence++;assert(!mp_ui_scene_draw_live(s,&m,&rotated)&&dmabuf_imports==3&&uploads==before+1&&last_bytes==32);
  uint32_t converted[8];memcpy(converted,last_upload,sizeof converted);for(unsigned i=0;i<8;i++)assert(converted[i]==(i%4<2?0xffffffu:0u));
  int rgb=0;for(unsigned i=0;i<last_frame.count;i++)if(last_frame.commands[i].kind==3&&last_frame.commands[i].iw==4&&last_frame.commands[i].ih==2)rgb=1;assert(rgb);
  video_sequence++;assert(!mp_ui_scene_draw_live(s,&m,&rotated)&&dmabuf_imports==3&&uploads==before+2); /* no retry */
  /* The CPU renderer converts the frame itself. */
  uint32_t cpu[64*32];mp_ui_canvas canvas={cpu,64,32,1,64};mp_scene_paint *live=NULL;for(unsigned i=0;i<s->paint_count;i++)if(s->paint[i].value.flags&MP_UI_SCENE_IMAGE_DMABUF)live=&s->paint[i];assert(live);
  uint32_t white=0,black=0;memset(cpu,0x55,sizeof cpu);s->model=&m;sc_paint(&canvas,(mp_ui_bounds){0,0,64,32},live,0,s);s->model=NULL;for(unsigned i=0;i<64*32;i++){white+=(cpu[i]&0xffffff)==0xffffff;black+=(cpu[i]&0xffffff)==0;}assert(white==32*32&&black==32*32);
  video_dmabuf=0;close(video_fd);}
 free(frame);mp_ui_scene_destroy(s);
#ifdef MP_TEST_ROUND_MASK
 for(unsigned r=1;r<=12;r+=3){unsigned w=83,h=59;unsigned before=uploads;unsigned key=rounded_mask(w,h,r);assert(key&&uploads==before+1&&last_bytes==w*h);uint32_t expected[83*59]={0};mp_ui_canvas canvas={expected,w,h,1,w};mp_ui_panel_paint(&canvas,(mp_ui_bounds){0,0,(int)w,(int)h},255,r);for(unsigned i=0;i<w*h;i++)assert(last_upload[i]==(unsigned char)expected[i]);assert(rounded_mask(w,h,r)==key&&uploads==before+1);}
#endif
 disconnect(0);pthread_join(thread,NULL);close(server);unlink(test_socket);mp_ui_scene_dma_target(-1,0,0);close(fd);puts("GPU assets: loader-owned image preloading reuses visible identities; rounded masks match native coverage and cache reuse; live frames replay the kept command list; dmabuf video frames import in place or are converted when the worker cannot.");return 0;}
