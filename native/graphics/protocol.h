/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GPU_PROTOCOL
#define MP_GPU_PROTOCOL
#include <stdint.h>
#define GP_MAGIC 0x4d504734u
#define GP_LIMIT 128u
#define GP_CACHE_ENTRIES 64u
#define GP_CACHE_BYTES (32u*1024u*1024u)
#define GP_STAGE_BYTES (8u*1024u*1024u)
#define GP_UPLOAD_ALPHA 1u
#define GP_UPLOAD_STAGED 2u
#ifndef GP_SOCKET
#define GP_SOCKET "/run/minpocket-gpu.sock"
#endif
/* Packet types: 1 upload (memfd/staged pixels), 2 frame, 3 drop, 4 import a dmabuf (graphics 1.3.0-r3, T113):
 * key/width/height as for an upload, struct gp_dmabuf in the bytes of commands[0], the dmabuf as the descriptor.
 * Frame command kinds: 0 fill, 1 image, 2 alpha mask, 3 XRGB image, 4 RGBA image, 5 indexed, 6 dmabuf (external). */
#define GP_TYPE_DMABUF 4u
#define GP_KIND_EXTERNAL 6u
#define GP_FOURCC_NV12 0x3231564eu
struct gp_dmabuf {uint32_t fourcc,offset[2],pitch[2],matrix,full_range;};
struct gp_command {uint32_t kind,key;int32_t x,y,w,h,cx,cy,cw,ch,sx,sy,sw,sh;uint32_t color,alpha,iw,ih,mask,sampling,palette,fade[4];};
struct gp_packet {uint32_t magic,type,key,width,height,pitch,count;struct gp_command commands[GP_LIMIT];};
_Static_assert(sizeof(struct gp_dmabuf)<=sizeof(struct gp_command),"gp_dmabuf fits in a command");
struct gp_reply {int32_t status;uint32_t frames,usec,bytes;};
#endif
