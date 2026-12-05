/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include "../asset-cache.h"
#include "../asset-codec.h"
#include "../home-layout.h"
#include "../theme.h"
#include <png.h>
#include <jpeglib.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR < 3
#define mbedtls_sha256_starts mbedtls_sha256_starts_ret
#define mbedtls_sha256_update mbedtls_sha256_update_ret
#define mbedtls_sha256_finish mbedtls_sha256_finish_ret
#endif
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
struct jpeg_failure {struct jpeg_error_mgr errors;jmp_buf jump;};
struct jpeg_job {struct jpeg_decompress_struct decoder;struct jpeg_failure failure;unsigned char *pixels,*row;};
static void jpeg_fail(j_common_ptr decoder){struct jpeg_failure *f=(struct jpeg_failure *)decoder->err;longjmp(f->jump,1);}
static int dimensions(unsigned w,unsigned h){return w&&h&&w<=8192&&h<=8192&&(uint64_t)w*h<=16*1024*1024;}
static int store_art(const char *path,struct mp_art_header *header,uint32_t *pixels,char identity[65]){
 size_t count=(size_t)header->width*header->height,rgb_bytes=count*4,index_bytes=1024+count;
 unsigned char *file=malloc(sizeof *header+rgb_bytes);if(!file)return -1;
 unsigned char *body=file+sizeof *header;uint32_t palette[256];unsigned colors=0;
 /* MSE 40 is approximately 32.1 dB PSNR. Images below this quality floor
  * retain RGB. Existing <=256-color images remain completely lossless. */
 if(index_bytes<rgb_bytes)colors=mp_asset_palette(pixels,count,palette,body+1024,40);
 if(colors){memcpy(body,palette,sizeof palette);memcpy(header->magic,"MPART1\0",8);header->bytes=(unsigned)index_bytes;for(size_t i=0;i<count;i++)pixels[i]=palette[body[1024+i]];}
 else{memcpy(body,pixels,rgb_bytes);memcpy(header->magic,"MPART2\0",8);header->bytes=(unsigned)rgb_bytes;}
 /* Hash the pixels actually stored, so stale full-RGB derivatives cannot be
  * reused after quantization. Representation-only changes keep their key. */
 unsigned char sum[32];mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);
 int rc=mbedtls_sha256_starts(&hash,0)||mbedtls_sha256_update(&hash,(unsigned char *)&header->width,sizeof header->width)||mbedtls_sha256_update(&hash,(unsigned char *)&header->height,sizeof header->height)||mbedtls_sha256_update(&hash,(unsigned char *)pixels,rgb_bytes)||mbedtls_sha256_finish(&hash,sum);mbedtls_sha256_free(&hash);
 if(rc){free(file);return -1;}for(unsigned i=0;i<32;i++)snprintf(identity+i*2,3,"%02x",sum[i]);memcpy(header->identity,identity,64);
 header->crc=ss_crc32(body,header->bytes);memcpy(file,header,sizeof *header);
 rc=ss_atomic(path,file,sizeof *header+header->bytes);free(file);return rc;
}
static unsigned char *decode(const void *data,size_t bytes,unsigned *width,unsigned *height){
 if(bytes>=8&&!png_sig_cmp((const png_byte *)data,0,8)){
  png_image image={.version=PNG_IMAGE_VERSION};if(!png_image_begin_read_from_memory(&image,data,bytes))return NULL;
  if(!dimensions(image.width,image.height)){png_image_free(&image);return NULL;}image.format=PNG_FORMAT_RGBA;unsigned char *pixels=malloc(PNG_IMAGE_SIZE(image));
  if(!pixels||!png_image_finish_read(&image,NULL,pixels,0,NULL)){free(pixels);png_image_free(&image);return NULL;}*width=image.width;*height=image.height;png_image_free(&image);return pixels;
 }
 if(bytes<3||((const unsigned char *)data)[0]!=0xff||((const unsigned char *)data)[1]!=0xd8)return NULL;
 struct jpeg_job *job=calloc(1,sizeof *job);if(!job)return NULL;job->decoder.err=jpeg_std_error(&job->failure.errors);job->failure.errors.error_exit=jpeg_fail;
 if(setjmp(job->failure.jump)){jpeg_destroy_decompress(&job->decoder);free(job->pixels);free(job->row);free(job);return NULL;}
 jpeg_create_decompress(&job->decoder);jpeg_mem_src(&job->decoder,data,(unsigned long)bytes);jpeg_read_header(&job->decoder,TRUE);
 if(!dimensions(job->decoder.image_width,job->decoder.image_height)){jpeg_destroy_decompress(&job->decoder);free(job);return NULL;}
 job->decoder.out_color_space=JCS_RGB;jpeg_start_decompress(&job->decoder);unsigned w=job->decoder.output_width,h=job->decoder.output_height;
 if(job->decoder.output_components!=3){jpeg_destroy_decompress(&job->decoder);free(job);return NULL;}job->pixels=malloc((size_t)w*h*4);if(!job->pixels){jpeg_destroy_decompress(&job->decoder);free(job);return NULL;}
 unsigned char *row=job->row=malloc((size_t)w*3);if(!row){jpeg_destroy_decompress(&job->decoder);free(job->pixels);free(job);return NULL;}
 while(job->decoder.output_scanline<h){unsigned y=job->decoder.output_scanline;JSAMPROW rows[]={row};jpeg_read_scanlines(&job->decoder,rows,1);for(unsigned x=0;x<w;x++){unsigned char *p=job->pixels+((size_t)y*w+x)*4;memcpy(p,row+x*3,3);p[3]=255;}}
 free(row);job->row=NULL;jpeg_finish_decompress(&job->decoder);jpeg_destroy_decompress(&job->decoder);unsigned char *pixels=job->pixels;free(job);*width=w;*height=h;return pixels;
}
int ss_image_scaled(const void *data,size_t size,const char *path,char identity[65],unsigned max_width,unsigned max_height){
 unsigned sw=0,sh=0;unsigned char *source=decode(data,size,&sw,&sh);if(!source)return -1;
 unsigned w=sw,h=sh;if(!max_width||!max_height||max_width>1600||max_height>1200){free(source);return -1;}if(w>max_width){h=(unsigned)((uint64_t)h*max_width/w);w=max_width;}if(h>max_height){w=(unsigned)((uint64_t)w*max_height/h);h=max_height;}if(!w)w=1;if(!h)h=1;
 size_t bytes=(size_t)w*h*4;struct mp_art_header header={.magic="MPART2",.width=w,.height=h,.bytes=(unsigned)bytes};unsigned char *file=malloc(sizeof header+bytes);if(!file){free(source);return -1;}uint32_t *pixels=(uint32_t *)(file+sizeof header);
 for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
  uint64_t qx=((uint64_t)x*sw<<16)/w,qy=((uint64_t)y*sh<<16)/h;unsigned x0=(unsigned)(qx>>16),y0=(unsigned)(qy>>16),x1=x0+1<sw?x0+1:x0,y1=y0+1<sh?y0+1:y0;
  unsigned fx=(unsigned)qx&65535,fy=(unsigned)qy&65535;uint32_t color=0;unsigned channels[4];
  for(unsigned c=0;c<4;c++){uint64_t a=(uint64_t)source[((size_t)y0*sw+x0)*4+c]*(65536-fx)+(uint64_t)source[((size_t)y0*sw+x1)*4+c]*fx;uint64_t b=(uint64_t)source[((size_t)y1*sw+x0)*4+c]*(65536-fx)+(uint64_t)source[((size_t)y1*sw+x1)*4+c]*fx;channels[c]=(unsigned)((a*(65536-fy)+b*fy+(UINT64_C(1)<<31))>>32);}
  for(unsigned c=0;c<3;c++){unsigned shift=(2-c)*8,bg=(mp_theme_default.status.box.background>>shift)&255;unsigned v=(channels[c]*channels[3]+bg*(255-channels[3])+127)/255;color|=v<<shift;}pixels[(size_t)y*w+x]=color;
 }
 free(source);int rc=store_art(path,&header,pixels,identity);free(file);return rc;
}
int ss_prepare(const char *path,const char *identity,int background){
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;struct stat st;if(fstat(fd,&st)||st.st_size<(off_t)sizeof(struct mp_art_header)||st.st_size>8*1024*1024){close(fd);return -1;}
 void *data=malloc((size_t)st.st_size);if(!data){close(fd);return -1;}size_t at=0;while(at<(size_t)st.st_size){ssize_t n=read(fd,(char *)data+at,(size_t)st.st_size-at);if(n<=0)break;at+=(size_t)n;}close(fd);struct mp_art_header h;memcpy(&h,data,sizeof h);
 int indexed=!memcmp(h.magic,"MPART1\0",8),rgb=!memcmp(h.magic,"MPART2\0",8);
 size_t expected=indexed?1024+(size_t)h.width*h.height:(size_t)h.width*h.height*4;
 if(at!=(size_t)st.st_size||(!indexed&&!rgb)||!h.width||!h.height||h.width>1600||h.height>1200||h.bytes!=expected||at!=sizeof h+h.bytes||ss_crc32((char *)data+sizeof h,h.bytes)!=h.crc){free(data);return -1;}
 struct mp_game_art art={h.width,h.height,(const uint8_t *)data+sizeof h+(indexed?1024:0),indexed?(const uint32_t *)((const char *)data+sizeof h):NULL};struct mp_asset_spec spec={.source=&art,.identity=identity,.kind=background?MP_ASSET_CURVED_BACKGROUND:MP_ASSET_CARD,.width=960,.height=720};int rc=0;
 if(background){spec.background=mp_theme_default.status.box.background;spec.fade_left=mp_home_layout_default.mask_clear_left_percent;spec.fade_bottom=mp_home_layout_default.mask_vertical_inset_percent;spec.top_contrast=mp_home_layout_default.mask_text_shade_percent;rc=mp_asset_prepare_file(SS_ROOT MP_DATA_CACHE "/Assets/v1",&spec);}
 else for(unsigned selected=0;selected<2&&!rc;selected++){
  unsigned maxw=mp_home_layout_default.card_width*(selected?mp_home_layout_default.focus_percent:100)/100,maxh=mp_home_layout_default.card_height*(selected?mp_home_layout_default.focus_percent:100)/100;
  spec.width=maxw;spec.height=(unsigned)((uint64_t)maxw*art.height/art.width);if(spec.height>maxh){spec.height=maxh;spec.width=(unsigned)((uint64_t)maxh*art.width/art.height);}rc=mp_asset_prepare_file(SS_ROOT MP_DATA_CACHE "/Assets/v1",&spec);
 }
 free(data);return rc;
}

int ss_image(const void *data,size_t bytes,const char *path,char identity[65])
{return ss_image_scaled(data,bytes,path,identity,1600,1200);}
