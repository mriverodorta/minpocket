/* SPDX-License-Identifier: GPL-2.0-only */
#include "../graphics/validate.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
int main(void){
 struct gp_packet p={.width=720,.height=960,.pitch=2880,.count=1};
 p.commands[0]=(struct gp_command){.w=960,.h=720,.cw=960,.ch=720,.alpha=255};
 assert(!gp_validate_frame(&p));p.count=GP_LIMIT+1;assert(gp_validate_frame(&p));p.count=0;assert(gp_validate_frame(&p));p.count=1;
 p.commands[0].cx=INT_MAX;assert(gp_validate_frame(&p));p.commands[0].cx=0;
 p.commands[0].alpha=256;assert(gp_validate_frame(&p));p.commands[0].alpha=255;
 p.commands[0].kind=1;p.commands[0].key=1;p.commands[0].iw=8;p.commands[0].ih=8;p.commands[0].sw=8;p.commands[0].sh=8;assert(!gp_validate_frame(&p));
 p.commands[0].sx=INT_MAX;assert(gp_validate_frame(&p));p.commands[0].sx=0;
 p.commands[0].sw=9;assert(gp_validate_frame(&p));p.commands[0].sw=8;p.pitch=0;assert(gp_validate_frame(&p));
 p.pitch=2880;p.commands[0].kind=5;assert(gp_validate_frame(&p));p.commands[0].palette=2;assert(!gp_validate_frame(&p));p.commands[0].kind=1;assert(gp_validate_frame(&p));
 struct gp_packet upload={.key=1,.width=1600,.height=900,.count=1120,.pitch=1};
 assert(!gp_validate_upload(&upload,1120+1600*900));assert(gp_validate_upload(&upload,1119+1600*900));
 upload.count=1048577;assert(gp_validate_upload(&upload,20000000));upload.count=0;upload.width=UINT_MAX;assert(gp_validate_upload(&upload,UINT64_MAX));
 upload.width=1920;upload.height=1440;upload.pitch=0;assert(gp_validate_upload(&upload,UINT64_MAX));
 puts("GPU protocol: bounds, count, alpha, crop and overflow guards passed");
}
