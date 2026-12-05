/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define EGL_EGLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <drm_fourcc.h>
#include <sys/socket.h>
#include <sys/prctl.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "protocol.h"
#include "upload-map.h"
#include "validate.h"
void *gbm_create_device(int);void gbm_device_destroy(void*);
static volatile sig_atomic_t stopped;static void stop(int n){(void)n;stopped=1;}
static uint64_t usec(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000+t.tv_nsec/1000;}
static struct gp_upload_mapping upload_mapping;
#include "texture-recycle.h"
static struct gp_texture_pool recycled;
struct image {GLuint texture;unsigned key,bytes,age,width,height,alpha,external;};static struct image images[GP_CACHE_ENTRIES];static unsigned clock_age,bytes;
struct target {GLuint texture,fbo;EGLImageKHR image;unsigned key;};static struct target targets[2];static unsigned target_next;
/* T113: imported NV12 dmabufs. A decoder rotates a handful of buffers, so each keeps its EGLImage while it is in use or
 * recently used; the entry holds the dmabuf open, so its inode cannot be reused by another buffer meanwhile. */
#define GP_DMABUFS 16u
struct dmabuf {int fd;dev_t device;ino_t inode;unsigned width,height,refs,age;struct gp_dmabuf layout;EGLImageKHR image;GLuint texture;};static struct dmabuf dmabufs[GP_DMABUFS];static unsigned dmabuf_age;
static EGLDisplay display;static GLuint program,quad_vao,quad_vbo;static GLint rect_loc,crop_loc,size_loc,color_loc,mode_loc,alpha_loc,mask_loc,fade_loc,sampling_loc;
static GLuint shader(GLenum kind,const char *source){GLuint s=glCreateShader(kind);glShaderSource(s,1,&source,0);glCompileShader(s);GLint ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char text[1024];glGetShaderInfoLog(s,sizeof text,0,text);fprintf(stderr,"shader:%s\n",text);return 0;}return s;}
static int init(void){int drm=open("/dev/dri/card0",O_RDWR|O_CLOEXEC);if(drm<0)return 1;void *gbm=gbm_create_device(drm);display=eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR,gbm,0);EGLint major,minor;if(!eglInitialize(display,&major,&minor))return 2;EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE},count;EGLConfig config;if(!eglChooseConfig(display,attrs,&config,1,&count)||!count)return 3;EGLint ca[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,0,EGL_NONE};EGLContext context=eglCreateContext(display,config,EGL_NO_CONTEXT,ca);if(!eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,context))return 4;
 const char *vs="#version 300 es\nlayout(location=0) in vec2 p;uniform vec4 r;void main(){vec2 q=r.xy+p*r.zw;gl_Position=vec4(q.y/360.0-1.0,1.0-q.x/480.0,0.0,1.0);}";
 const char *fs="#version 300 es\n#extension GL_OES_EGL_image_external_essl3 : require\nprecision highp float;precision highp int;out vec4 o;uniform sampler2D t;uniform samplerExternalOES e;uniform sampler2D m;uniform sampler2D palette;uniform vec4 r;uniform vec4 crop;uniform vec2 imageSize;uniform vec4 color;uniform int mode;uniform float alpha;uniform int useMask;uniform int sampling;uniform vec4 fade;void main(){vec4 c=color;if(mode!=0){vec2 logical=vec2(959.0-floor(gl_FragCoord.y),floor(gl_FragCoord.x));vec2 local=logical-r.xy;vec2 pixel=sampling==1?floor((local+crop.xy)*imageSize/crop.zw+vec2(0.0001)):floor(local*crop.zw/r.zw+vec2(0.0001))+crop.xy;vec2 at=clamp(pixel,vec2(0.0),imageSize-vec2(1.0));vec4 sampled=mode==6?texture(e,(at+vec2(0.5))/imageSize):texelFetch(t,ivec2(at),0);c=mode==6?vec4(sampled.rgb,1.0):mode==2?vec4(color.rgb,sampled.a):mode==3?vec4(sampled.bgr,1.0):mode==4?sampled.abgr:mode==5?vec4(texelFetch(palette,ivec2(int(floor(sampled.a*255.0+0.5)),0),0).bgr,1.0):sampled;float a=floor(c.a*alpha+0.5);if(useMask==1)a=floor(a*texture(m,(local+vec2(0.5))/r.zw).a+0.5);vec4 ext=floor(vec4(r.z,r.z,r.w,r.w)*fade/100.0);vec4 pos=vec4(local.x,r.z-1.0-local.x,local.y,r.w-1.0-local.y);if(ext.x>0.0&&pos.x<ext.x)a=floor(a*pos.x/ext.x);if(ext.y>0.0&&pos.y<ext.y)a=floor(a*pos.y/ext.y);if(ext.z>0.0&&pos.z<ext.z)a=floor(a*pos.z/ext.z);if(ext.w>0.0&&pos.w<ext.w)a=floor(a*pos.w/ext.w);c.a=a/255.0;}o=c;}";
 GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);if(!v||!f)return 5;program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)return 6;glUseProgram(program);rect_loc=glGetUniformLocation(program,"r");crop_loc=glGetUniformLocation(program,"crop");size_loc=glGetUniformLocation(program,"imageSize");color_loc=glGetUniformLocation(program,"color");mode_loc=glGetUniformLocation(program,"mode");alpha_loc=glGetUniformLocation(program,"alpha");sampling_loc=glGetUniformLocation(program,"sampling");mask_loc=glGetUniformLocation(program,"useMask");fade_loc=glGetUniformLocation(program,"fade");glUniform1i(glGetUniformLocation(program,"t"),0);glUniform1i(glGetUniformLocation(program,"m"),1);glUniform1i(glGetUniformLocation(program,"palette"),2);glUniform1i(glGetUniformLocation(program,"e"),3);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glDisable(GL_DITHER);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glEnable(GL_SCISSOR_TEST);const GLfloat quad[]={0,0,1,0,0,1,1,1};glGenVertexArrays(1,&quad_vao);glBindVertexArray(quad_vao);glGenBuffers(1,&quad_vbo);glBindBuffer(GL_ARRAY_BUFFER,quad_vbo);glBufferData(GL_ARRAY_BUFFER,sizeof quad,quad,GL_STATIC_DRAW);glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,0);glEnableVertexAttribArray(0);if(glGetError())return 7;fprintf(stderr,"Ready:Mali compositor EGL%d.%d %s %s\n",major,minor,glGetString(GL_RENDERER),glGetString(GL_VERSION));fflush(stderr);return 0;}
static void clear_dmabuf(struct dmabuf *d){if(d->image){glDeleteTextures(1,&d->texture);eglDestroyImageKHR(display,d->image);close(d->fd);}*d=(struct dmabuf){.fd=-1};}
static void clear_images(void){for(unsigned i=0;i<GP_DMABUFS;i++)clear_dmabuf(&dmabufs[i]);for(unsigned i=0;i<GP_CACHE_ENTRIES;i++){if(images[i].key&&!images[i].external)glDeleteTextures(1,&images[i].texture);images[i]=(struct image){0};}bytes=0;unsigned texture;while((texture=gp_pool_evict(&recycled)))glDeleteTextures(1,&texture);}
static void clear_targets(void){for(unsigned i=0;i<2;i++){if(targets[i].key){glDeleteFramebuffers(1,&targets[i].fbo);glDeleteTextures(1,&targets[i].texture);eglDestroyImageKHR(display,targets[i].image);}targets[i]=(struct target){0};}}
static int drop(unsigned key){for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(images[i].key==key&&images[i].external){struct dmabuf *d=&dmabufs[images[i].external-1];if(d->refs)d->refs--;images[i]=(struct image){0};return 0;}
 for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(images[i].key==key){struct image old=images[i];unsigned discard=gp_pool_keep(&recycled,(struct gp_recycled_texture){old.texture,old.width,old.height,old.alpha,old.bytes,0});if(discard)glDeleteTextures(1,&discard);bytes-=old.bytes;images[i]=(struct image){0};break;}return 0;}
static int upload(const struct gp_packet *p,int fd){
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||gp_validate_upload(p,(uint64_t)st.st_size))return 2;
 unsigned n=p->width*p->height*((p->pitch&GP_UPLOAD_ALPHA)?1:4);
 if(bytes+n>GP_CACHE_BYTES)return 3;unsigned slot=GP_CACHE_ENTRIES;for(unsigned i=0;i<GP_CACHE_ENTRIES;i++)if(!images[i].key){slot=i;break;}if(slot==GP_CACHE_ENTRIES)return 4;
 long page=sysconf(_SC_PAGESIZE);if(page<=0)return 5;off_t base=(off_t)(p->count/(unsigned)page)*(off_t)page;size_t delta=p->count-(size_t)base,mapped=n+delta;int staged=!!(p->pitch&GP_UPLOAD_STAGED);void *mapping=staged?gp_upload_mapping_get(&upload_mapping,fd,&st):mmap(0,mapped,PROT_READ,MAP_SHARED,fd,base);if(!mapping||mapping==MAP_FAILED)return 5;unsigned alpha=!!(p->pitch&GP_UPLOAD_ALPHA);GLuint texture=gp_pool_take(&recycled,p->width,p->height,alpha);int reused=!!texture;while(bytes+recycled.bytes+n>GP_CACHE_BYTES){unsigned old=gp_pool_evict(&recycled);if(!old)break;glDeleteTextures(1,&old);}glActiveTexture(GL_TEXTURE0);if(!texture)glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);GLenum format=alpha?GL_RED:GL_RGBA;if(!reused){glTexStorage2D(GL_TEXTURE_2D,1,alpha?GL_R8:GL_RGBA8,p->width,p->height);if(alpha){glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_R,GL_ZERO);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_G,GL_ZERO);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_B,GL_ZERO);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_SWIZZLE_A,GL_RED);}}glTexSubImage2D(GL_TEXTURE_2D,0,0,0,p->width,p->height,format,GL_UNSIGNED_BYTE,(char*)mapping+delta);if(!staged)munmap(mapping,mapped);if(glGetError()){glDeleteTextures(1,&texture);return 7;}images[slot]=(struct image){texture,p->key,n,++clock_age,p->width,p->height,alpha,0};bytes+=n;return 0;
}
static int import_dmabuf(const struct gp_packet *p,int fd){
 struct gp_dmabuf layout;memcpy(&layout,&p->commands[0],sizeof layout);struct stat st;off_t size=lseek(fd,0,SEEK_END);if(fstat(fd,&st)||size<=0)return 43;int valid=gp_validate_dmabuf(p,&layout,(uint64_t)size);if(valid)return valid;
 unsigned slot=GP_CACHE_ENTRIES;for(unsigned i=0;i<GP_CACHE_ENTRIES;i++){if(images[i].key==p->key)return 4;if(!images[i].key&&slot==GP_CACHE_ENTRIES)slot=i;}if(slot==GP_CACHE_ENTRIES)return 4;
 struct dmabuf *d=0;for(unsigned i=0;i<GP_DMABUFS;i++)if(dmabufs[i].image&&dmabufs[i].device==st.st_dev&&dmabufs[i].inode==st.st_ino&&dmabufs[i].width==p->width&&dmabufs[i].height==p->height&&!memcmp(&dmabufs[i].layout,&layout,sizeof layout)){d=&dmabufs[i];break;}
 if(!d){for(unsigned i=0;i<GP_DMABUFS;i++)if(!dmabufs[i].image){d=&dmabufs[i];break;}
  if(!d)for(unsigned i=0;i<GP_DMABUFS;i++)if(!dmabufs[i].refs&&(!d||dmabufs[i].age<d->age))d=&dmabufs[i];if(!d)return 44;clear_dmabuf(d);
  EGLint a[]={EGL_WIDTH,(EGLint)p->width,EGL_HEIGHT,(EGLint)p->height,EGL_LINUX_DRM_FOURCC_EXT,DRM_FORMAT_NV12,EGL_DMA_BUF_PLANE0_FD_EXT,fd,EGL_DMA_BUF_PLANE0_OFFSET_EXT,(EGLint)layout.offset[0],EGL_DMA_BUF_PLANE0_PITCH_EXT,(EGLint)layout.pitch[0],
   EGL_DMA_BUF_PLANE1_FD_EXT,fd,EGL_DMA_BUF_PLANE1_OFFSET_EXT,(EGLint)layout.offset[1],EGL_DMA_BUF_PLANE1_PITCH_EXT,(EGLint)layout.pitch[1],
   EGL_YUV_COLOR_SPACE_HINT_EXT,layout.matrix?EGL_ITU_REC709_EXT:EGL_ITU_REC601_EXT,EGL_SAMPLE_RANGE_HINT_EXT,layout.full_range?EGL_YUV_FULL_RANGE_EXT:EGL_YUV_NARROW_RANGE_EXT,EGL_NONE};
  EGLImageKHR image=eglCreateImageKHR(display,EGL_NO_CONTEXT,EGL_LINUX_DMA_BUF_EXT,0,a);if(image==EGL_NO_IMAGE_KHR)return 45;int kept=fcntl(fd,F_DUPFD_CLOEXEC,3);if(kept<0){eglDestroyImageKHR(display,image);return 46;}
  GLuint texture;glGenTextures(1,&texture);glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_EXTERNAL_OES,texture);glEGLImageTargetTexture2DOES(GL_TEXTURE_EXTERNAL_OES,image);glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);glActiveTexture(GL_TEXTURE0);
  if(glGetError()){glDeleteTextures(1,&texture);eglDestroyImageKHR(display,image);close(kept);return 47;}
  *d=(struct dmabuf){kept,st.st_dev,st.st_ino,p->width,p->height,0,0,layout,image,texture};}
 d->refs++;d->age=++dmabuf_age;images[slot]=(struct image){d->texture,p->key,0,++clock_age,p->width,p->height,0,(unsigned)(d-dmabufs)+1};return 0;
}
static struct target *target(const struct gp_packet *p,int fd){
 for(unsigned i=0;i<2;i++)if(targets[i].key==p->key)return &targets[i];if(p->width!=720||p->height!=960||p->pitch!=2880)return 0;unsigned slot=target_next++%2;struct target *t=&targets[slot];if(t->key){glDeleteFramebuffers(1,&t->fbo);glDeleteTextures(1,&t->texture);eglDestroyImageKHR(display,t->image);}
 EGLint a[]={EGL_WIDTH,720,EGL_HEIGHT,960,EGL_LINUX_DRM_FOURCC_EXT,DRM_FORMAT_XRGB8888,EGL_DMA_BUF_PLANE0_FD_EXT,fd,EGL_DMA_BUF_PLANE0_OFFSET_EXT,0,EGL_DMA_BUF_PLANE0_PITCH_EXT,2880,EGL_NONE};t->image=eglCreateImageKHR(display,EGL_NO_CONTEXT,EGL_LINUX_DMA_BUF_EXT,0,a);if(t->image==EGL_NO_IMAGE_KHR)return 0;glGenTextures(1,&t->texture);glBindTexture(GL_TEXTURE_2D,t->texture);glEGLImageTargetTexture2DOES(GL_TEXTURE_2D,t->image);glGenFramebuffers(1,&t->fbo);glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t->texture,0);if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return 0;t->key=p->key;return t;
}
static int frame(const struct gp_packet *p,int fd){
 int valid=gp_validate_frame(p);if(valid)return valid;GLuint textures[GP_LIMIT]={0},masks[GP_LIMIT]={0},palettes[GP_LIMIT]={0};for(unsigned i=0;i<p->count;i++)if(p->commands[i].kind){unsigned found=0;for(unsigned j=0;j<GP_CACHE_ENTRIES;j++)if(images[j].key==p->commands[i].key){if(!images[j].external!=(p->commands[i].kind!=GP_KIND_EXTERNAL))return 19;textures[i]=images[j].texture;images[j].age=++clock_age;found=1;break;}if(!found)return 11;}
 for(unsigned i=0;i<p->count;i++)if(p->commands[i].mask){unsigned found=0;for(unsigned j=0;j<GP_CACHE_ENTRIES;j++)if(images[j].key==p->commands[i].mask&&!images[j].external){masks[i]=images[j].texture;found=1;break;}if(!found)return 17;}
 for(unsigned i=0;i<p->count;i++)if(p->commands[i].palette){unsigned found=0;for(unsigned j=0;j<GP_CACHE_ENTRIES;j++)if(images[j].key==p->commands[i].palette&&!images[j].external){palettes[i]=images[j].texture;found=1;break;}if(!found)return 18;}
 struct target *t=target(p,fd);if(!t)return 12;glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);glViewport(0,0,720,960);glUseProgram(program);glBindVertexArray(quad_vao);
 for(unsigned i=0;i<p->count;i++){const struct gp_command *c=&p->commands[i];if(c->w<=0||c->h<=0||c->cw<=0||c->ch<=0)continue;glScissor(c->cy,960-c->cx-c->cw,c->ch,c->cw);glUniform4f(rect_loc,c->x,c->y,c->w,c->h);glUniform1i(mode_loc,c->kind);glUniform1i(sampling_loc,c->sampling);glUniform1i(mask_loc,masks[i]!=0);glUniform4f(fade_loc,c->fade[0],c->fade[1],c->fade[2],c->fade[3]);if(palettes[i]){glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,palettes[i]);}if(masks[i]){glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,masks[i]);}glActiveTexture(GL_TEXTURE0);if(c->kind){if(c->kind==2)glUniform4f(color_loc,(c->color>>16&255)/255.f,(c->color>>8&255)/255.f,(c->color&255)/255.f,1.f);if(c->kind==GP_KIND_EXTERNAL){glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_EXTERNAL_OES,textures[i]);glActiveTexture(GL_TEXTURE0);}else glBindTexture(GL_TEXTURE_2D,textures[i]);glUniform4f(crop_loc,c->sx,c->sy,c->sw,c->sh);glUniform2f(size_loc,c->iw,c->ih);glUniform1f(alpha_loc,c->alpha);}else glUniform4f(color_loc,(c->color>>16&255)/255.f,(c->color>>8&255)/255.f,(c->color&255)/255.f,c->alpha/255.f);glDrawArrays(GL_TRIANGLE_STRIP,0,4);}
 glFinish();return glGetError()?13:0;
}
int main(void){if(prctl(PR_SET_NAME,"mp-gpu-worker"))return 1;struct sigaction sa={.sa_handler=stop};sigemptyset(&sa.sa_mask);sigaction(SIGTERM,&sa,0);sigaction(SIGINT,&sa,0);for(unsigned i=0;i<GP_DMABUFS;i++)dmabufs[i].fd=-1;int rc=init();if(rc){fprintf(stderr,"init:%d EGL:%x GL:%x\n",rc,eglGetError(),glGetError());return rc;}int server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(server<0)return 20;struct sockaddr_un a={.sun_family=AF_UNIX};snprintf(a.sun_path,sizeof a.sun_path,"%s",GP_SOCKET);unlink(a.sun_path);if(bind(server,(void*)&a,sizeof a)||chmod(a.sun_path,0600)||listen(server,1))return 21;
 unsigned frames=0;while(!stopped){
 int client=accept4(server,0,0,SOCK_CLOEXEC);if(client<0)continue;
 struct ucred credentials;socklen_t length=sizeof credentials;
 if(getsockopt(client,SOL_SOCKET,SO_PEERCRED,&credentials,&length)||credentials.uid!=getuid()||credentials.pid!=getppid()){close(client);continue;}
 while(!stopped){
  struct gp_packet p={0};char control[CMSG_SPACE(sizeof(int)*4)]={0};struct iovec iov={&p,sizeof p};struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};ssize_t n=recvmsg(client,&msg,MSG_CMSG_CLOEXEC);if(n<=0)break;
  int fd=-1;unsigned descriptors=0;
  for(struct cmsghdr *c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c))if(c->cmsg_level==SOL_SOCKET&&c->cmsg_type==SCM_RIGHTS&&c->cmsg_len>=CMSG_LEN(0)){
   size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);int *files=(int *)CMSG_DATA(c);for(size_t i=0;i<count;i++){if(!descriptors)fd=files[i];else close(files[i]);descriptors++;}
  }
  uint64_t before=usec();struct gp_reply reply={.status=30,.frames=frames,.bytes=bytes};
  if(n==sizeof p&&!(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))&&p.magic==GP_MAGIC&&fd>=0&&descriptors==1){reply.status=p.type==1?upload(&p,fd):p.type==2?frame(&p,fd):p.type==3?drop(p.key):p.type==GP_TYPE_DMABUF?import_dmabuf(&p,fd):31;if(p.type==2&&!reply.status)reply.frames=++frames;}
  if(fd>=0)close(fd);reply.usec=(unsigned)(usec()-before);reply.bytes=bytes;if(send(client,&reply,sizeof reply,MSG_NOSIGNAL)!=sizeof reply)break;
  if(p.type==2&&(frames<=5||frames%3000==0)){fprintf(stderr,"frames:%u render_us:%u bytes:%u status:%d\n",frames,reply.usec,bytes,reply.status);fflush(stderr);}
 }
 close(client);clear_images();clear_targets();gp_upload_mapping_clear(&upload_mapping);}

 close(server);unlink(GP_SOCKET);glDeleteBuffers(1,&quad_vbo);glDeleteVertexArrays(1,&quad_vao);eglTerminate(display);return 0;}
