/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <unistd.h>
static int journal(void)
{
 const char *paths[]={"/var/lib/minpocket/applications/logs/system.log.1",
                      "/var/lib/minpocket/applications/logs/system.log"};
 int found=0;
 for(unsigned i=0;i<sizeof paths/sizeof paths[0];i++){
  int fd=open(paths[i],O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
  if(fd<0){if(errno==ENOENT)continue;perror(paths[i]);return 1;}
  found=1;
  char data[4096];
  ssize_t length;
  while((length=read(fd,data,sizeof data))>0)
   if(fwrite(data,1,(size_t)length,stdout)!=(size_t)length){close(fd);return 1;}
  close(fd);
  if(length<0)return 1;
 }
 if(!found)fputs("No system journal entries.\n",stderr);
 return fflush(stdout)!=0;
}
int main(int argc,char **argv)
{
 if(argc<2||argc>8){fputs("Usage: minpocket-sessionctl list|start|focus|suspend|resume|stop|audio [ID|POLICY]\n"
  "       minpocket-sessionctl enable|disable|unschedule ID, schedule ID MINUTE HOUR DAY MONTH WEEKDAY, automation\n"
  "       minpocket-sessionctl journal\n",stderr);return 2;}
 if(argc==2&&!strcmp(argv[1],"journal"))return journal();
 int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);if(fd<0)return 1;
 struct sockaddr_un address={.sun_family=AF_UNIX};strcpy(address.sun_path,"/run/minpocket-session.sock");
 struct timeval timeout={3,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
 if(connect(fd,(struct sockaddr *)&address,sizeof address)){perror("session service");close(fd);return 1;}
 char command[256];int n=snprintf(command,sizeof command,"%s",argv[1]);
 for(int i=2;i<argc&&n>0&&(size_t)n<sizeof command;i++)n+=snprintf(command+n,sizeof command-(size_t)n," %s",argv[i]);
 if(argc==2&&n>0&&(size_t)n<sizeof command)n+=snprintf(command+n,sizeof command-(size_t)n," ");
 if(n<0||(size_t)n>=sizeof command||n>255){fputs("minpocket-sessionctl: command too long\n",stderr);close(fd);return 2;}
 if(send(fd,command,(size_t)n,MSG_NOSIGNAL)!=n){close(fd);return 1;}
 char reply[8192];ssize_t bytes=recv(fd,reply,sizeof reply-1,0);close(fd);
 if(bytes<=0)return 1;
 reply[bytes]=0;puts(reply);return !strncmp(reply,"ERR",3);
}
