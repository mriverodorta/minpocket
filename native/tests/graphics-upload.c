/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../graphics/upload-stage.h"
#include "../graphics/upload-map.h"
#include "../graphics/validate.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int main(void){
 struct gp_upload_stage sender={0},other={0};struct gp_upload_mapping receiver={0};unsigned char data[256];for(unsigned i=0;i<256;i++)data[i]=(unsigned char)i;
 assert(gp_upload_stage_write(&sender,NULL,1)<0);assert(gp_upload_stage_write(&sender,data,GP_STAGE_BYTES+1)<0);
 int fd=gp_upload_stage_write(&sender,data,sizeof data);assert(fd>=0&&fcntl(fd,F_GETFD)&FD_CLOEXEC);struct stat st;assert(!fstat(fd,&st));struct gp_packet p={.key=1,.width=8,.height=8,.pitch=GP_UPLOAD_STAGED};assert(!gp_validate_upload(&p,st.st_size));const void *mapped=gp_upload_mapping_get(&receiver,fd,&st);assert(mapped&&!memcmp(mapped,data,sizeof data));
 for(unsigned i=0;i<100;i++){memset(data,(int)i,sizeof data);assert(gp_upload_stage_write(&sender,data,sizeof data)==fd);assert(gp_upload_mapping_get(&receiver,fd,&st)==mapped);assert(!memcmp(mapped,data,sizeof data));}
 p.pitch=GP_UPLOAD_STAGED|GP_UPLOAD_ALPHA;assert(!gp_validate_upload(&p,GP_STAGE_BYTES));p.count=1;assert(gp_validate_upload(&p,GP_STAGE_BYTES));p.count=0;assert(gp_validate_upload(&p,GP_STAGE_BYTES-1));p.pitch=4;assert(gp_validate_upload(&p,GP_STAGE_BYTES));
 int second=gp_upload_stage_write(&other,data,sizeof data);assert(second>=0&&second!=fd);assert(!fstat(second,&st));assert(gp_upload_mapping_get(&receiver,second,&st));assert(!memcmp(receiver.data,data,sizeof data));
 int unsafe=memfd_create("unsealed",MFD_CLOEXEC);assert(unsafe>=0&&!ftruncate(unsafe,GP_STAGE_BYTES)&&!fstat(unsafe,&st));assert(!gp_upload_mapping_get(&receiver,unsafe,&st));close(unsafe);
 gp_upload_mapping_clear(&receiver);gp_upload_mapping_clear(&receiver);gp_upload_stage_clear(&sender);gp_upload_stage_clear(&other);assert(!sender.data&&!sender.fd_plus_one&&!receiver.data);puts("GPU staged uploads: sealed extent, repeated shared mapping, acknowledged reuse, replacement, validation and cleanup passed.");return 0;
}
