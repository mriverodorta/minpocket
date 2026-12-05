/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
static volatile sig_atomic_t stopped;
static void stop(int signal_number){(void)signal_number;stopped=1;}
static int connect_control(char *local,size_t capacity)
{
 int fd=socket(AF_UNIX,SOCK_DGRAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);if(fd<0)return -1;
 struct sockaddr_un address={.sun_family=AF_UNIX};
 snprintf(local,capacity,"/run/minpocket-system/wifi-events-%ld",(long)getpid());
 snprintf(address.sun_path,sizeof address.sun_path,"%s",local);unlink(local);
 if(bind(fd,(struct sockaddr *)&address,sizeof address)){close(fd);return -1;}
 snprintf(address.sun_path,sizeof address.sun_path,"/run/launchpad/network/wpa/wlan0");
 if(connect(fd,(struct sockaddr *)&address,sizeof address)){close(fd);unlink(local);return -1;}
 return fd;
}
static int command(int fd,const char *text,char *reply,size_t capacity)
{
 if(send(fd,text,strlen(text),0)!=(ssize_t)strlen(text))return -1;
 struct pollfd p={.fd=fd,.events=POLLIN};if(poll(&p,1,2000)<=0)return -1;
 ssize_t n=recv(fd,reply,capacity-1,0);if(n<0)return -1;reply[n]=0;return 0;
}
static void publish(const char *event,unsigned generation)
{
 char message[80];int n=snprintf(message,sizeof message,"%s %u\n",event,generation);
 int fd=open("/run/minpocket-system/network-control",O_WRONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return;
 struct stat st;if(!fstat(fd,&st)&&S_ISFIFO(st.st_mode))(void)write(fd,message,(size_t)n);
 close(fd);
}
static const char *station_event(char *event)
{
 if(*event=='<'){char *priority=strchr(event,'>');if(!priority)return NULL;event=priority+1;}
 if(!strncmp(event,"CTRL-EVENT-CONNECTED ",21))return "station-connected";
 if(!strncmp(event,"CTRL-EVENT-DISCONNECTED ",24))return "station-disconnected";
 if(!strncmp(event,"CTRL-EVENT-TERMINATING",22))return "terminated";
 return NULL;
}
int main(int argc,char **argv)
{
 if(geteuid()||argc!=2)return 2;umask(077);
 int reassociate=!strcmp(argv[1],"--reassociate");char *end=NULL;errno=0;
 unsigned long value=reassociate?0:strtoul(argv[1],&end,10);
 if(!reassociate&&(!*argv[1]||*end||errno||value>UINT_MAX))return 2;
 struct sigaction action={.sa_handler=stop};sigemptyset(&action.sa_mask);sigaction(SIGTERM,&action,NULL);sigaction(SIGINT,&action,NULL);
 while(!stopped){
  char path[108],reply[4096];int fd=connect_control(path,sizeof path);
  if(fd<0){if(reassociate)return 1;struct timespec delay={1,0};nanosleep(&delay,NULL);continue;}
  if(reassociate){int ok=!command(fd,"REASSOCIATE",reply,sizeof reply)&&!strncmp(reply,"OK",2);close(fd);unlink(path);return ok?0:1;}
  if(command(fd,"ATTACH",reply,sizeof reply)||strncmp(reply,"OK",2)){close(fd);unlink(path);struct timespec delay={1,0};nanosleep(&delay,NULL);continue;}
  while(!stopped){
   struct pollfd p={.fd=fd,.events=POLLIN};int ready=poll(&p,1,2000);if(ready<0){if(errno==EINTR)continue;break;}if(!ready)continue;
   if(p.revents&(POLLERR|POLLHUP|POLLNVAL))break;
   ssize_t n=recv(fd,reply,sizeof reply-1,0);if(n<=0)break;reply[n]=0;
   const char *event=station_event(reply);
   if(event&&!strcmp(event,"terminated"))break;
   if(event)publish(event,(unsigned)value);
  }
  close(fd);unlink(path);
 }
 return 0;
}
