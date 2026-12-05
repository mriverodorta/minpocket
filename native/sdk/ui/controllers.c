/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-controllers.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
const char *mp_ui_controller_transport(unsigned t){return t==MP_CONTROLLER_BUILTIN?"Built-in":t==MP_CONTROLLER_USB?"USB":t==MP_CONTROLLER_BLUETOOTH?"Bluetooth":"Unknown";}
int mp_ui_controllers_read(mp_controller_info *out,size_t capacity)
{
 if(!out&&capacity)return -1;int fd=open(MP_CONTROLLERS_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid||st.st_size<1||st.st_size>2048){close(fd);return -1;}
 FILE *f=fdopen(fd,"r");if(!f){close(fd);return -1;}unsigned version,count;char line[256],extra;int ok=fgets(line,sizeof line,f)&&sscanf(line,"%u %u %c",&version,&count,&extra)==2&&version==1&&count<=MP_CONTROLLERS_MAX;
 mp_controller_info result[MP_CONTROLLERS_MAX]={0};
 for(unsigned i=0;ok&&i<count;i++){
  ok=fgets(line,sizeof line,f)&&sscanf(line,"%63s %u %u %63[^\n]",result[i].id,&result[i].player,&result[i].transport,result[i].name)==4;
  if(!ok||strspn(result[i].id,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=strlen(result[i].id)||result[i].player!=i+1||result[i].transport>MP_CONTROLLER_BLUETOOTH)ok=0;
  for(unsigned j=0;j<i;j++)if(!strcmp(result[i].id,result[j].id))ok=0;
 }
 if(ok&&fgets(line,sizeof line,f))ok=0;fclose(f);if(!ok)return -1;
 size_t n=count<capacity?count:capacity;if(n)memcpy(out,result,n*sizeof *out);return (int)n;
}
