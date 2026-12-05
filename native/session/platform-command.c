/* SPDX-License-Identifier: GPL-2.0-only */
/* /sbin/minpocket-appctl: the session's entry for platform jobs (mount, recover-images, export-module).
 * The /usr system image is mounted after the second refresh; this boot-image wrapper mounts it if needed and
 * then runs /usr/sbin/appctl with the same arguments. Apps start through /usr/libexec/minpocket-app-exec. */
#define _GNU_SOURCE
#include "../system-image.h"
#include "../startup-trace.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>
int main(int argc,char **argv)
{
 mp_startup_trace("runner_entry");
 if(geteuid()!=0||argc<2)return 126;
 /* --mount-system: mount /usr only (session start, right after the second refresh). */
 /* The SD card's partitions appear only after the late SD driver probe (~0.45 s after Linux starts): wait
  * for them (up to 5 s) instead of failing, so /usr is mounted as soon as the card is readable. */
 if(!strcmp(argv[1],"--mount-system")){
  for(unsigned attempt=0;attempt<500;attempt++){if(!mp_system_image_mount())return 0;if(errno!=ENODEV)return 1;usleep(10000);}
  return 1;
 }
 if(access("/run/minpocket-session.sock",F_OK))return 126;
 if(mp_system_image_mount())return 126;
 argv[0]="appctl";execv(MP_SYSTEM_APPCTL,argv);return 126;
}
