/* SPDX-License-Identifier: GPL-2.0-only */
/* This broker uses the authenticated app slot, never an identity supplied by an app. */
#define MP_SYSTEM_STORE "/var/lib/minpocket/applications"
#define MP_JOURNAL_LIMIT (128 * 1024)
#define MP_POWER_GRACE_MS 2000u

static void wipe(void *data,size_t size)
{
 volatile unsigned char *bytes=data;
 while(size--) *bytes++=0;
}

static void journal(const struct mp_session *m,const char *source,const char *message)
{
 if(!m->packages_ready)return;
 char line[400],clean[256];
 size_t length=strnlen(message,sizeof clean-1);
 for(size_t i=0;i<length;i++)clean[i]=(unsigned char)message[i]<32||message[i]==127?' ':message[i];
 clean[length]=0;
 int n=snprintf(line,sizeof line,"%lld %llu %s %s\n",(long long)time(NULL),
                (unsigned long long)mp_session_now_ms(),source,clean);
 if(n<=0||(size_t)n>=sizeof line)return;
 const char path[]=MP_SYSTEM_STORE "/logs/system.log"; /* logs/ is writable on read-only apps (layout v2) */
 struct stat st;
 if(!lstat(path,&st)&&st.st_size+n>MP_JOURNAL_LIMIT)
  (void)rename(path,MP_SYSTEM_STORE "/logs/system.log.1");
 int fd=open(path,O_WRONLY|O_APPEND|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd>=0){(void)write(fd,line,(size_t)n);close(fd);}
}

static void system_reply(int fd,const struct mp_packet *request,int error,const void *data,size_t size)
{
 struct mp_packet response={.type=MP_APP_SYSTEM_REPLY,.serial=request->serial,
                            .a=error,.b=request->a,.c=(int)size};
 size_t at=offsetof(struct mp_packet,text);
 if(size)memcpy((unsigned char *)&response+at,data,size);
 (void)send_message(fd,&response,at+size<MP_PACKET_HEADER?MP_PACKET_HEADER:at+size);
 wipe((unsigned char *)&response+at,size);
}

/* Only simple key names are accepted. Backend files belong to root and are
 * selected by the authenticated session, including for headless applications. */
static int secret_key(const char *name,size_t size)
{
 if(!size||size>=48||name[0]=='.')return 0;
 for(size_t i=0;i<size;i++)
  if(!isalnum((unsigned char)name[i])&&name[i]!='.'&&name[i]!='-'&&name[i]!='_')return 0;
 return 1;
}

static int secret_io(const char *root,const struct app *app,int operation,const char *data,size_t size,
                     char *answer,size_t *written)
{
 if(!app->installed)return EACCES;
 const char *end=memchr(data,0,size);
 if(!end||!secret_key(data,(size_t)(end-data)))return EINVAL;
 size_t length=size-(size_t)(end-data)-1;
 if(operation!=MP_SYSTEM_SECRET_SET&&length)return EINVAL;
 if(mkdir(root,0700)&&errno!=EEXIST)return errno;
 int vault=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 if(vault<0)return errno;
 const char *id=app->package.id;
 if(mkdirat(vault,id,0700)&&errno!=EEXIST){int error=errno;close(vault);return error;}
 int dir=openat(vault,id,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
 int error=errno;
 close(vault);
 if(dir<0)return error;
 error=0;
 if(operation==MP_SYSTEM_SECRET_DELETE){
  if(unlinkat(dir,data,0)||fsync(dir))error=errno;
 }else if(operation==MP_SYSTEM_SECRET_GET){
  int fd=openat(dir,data,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
  if(fd<0)error=errno;
  else {
   ssize_t n=read(fd,answer,MP_SYSTEM_DATA_MAX);
   if(n<0)error=errno;
   else *written=(size_t)n;
   close(fd);
  }
 }else{
  struct stat existing;
  if(fstatat(dir,data,&existing,AT_SYMLINK_NOFOLLOW)&&errno==ENOENT){
   int scan=dup(dir);
   DIR *items=scan>=0?fdopendir(scan):NULL;
   unsigned count=0;
   if(!items){if(scan>=0)close(scan);error=EIO;}
   else{
    struct dirent *entry;
    while((entry=readdir(items)))if(entry->d_name[0]!='.')count++;
    closedir(items);
    if(count>=32)error=ENOSPC;
   }
  }
  if(!error){
   const char temporary[]=".write";
   (void)unlinkat(dir,temporary,0);
   int fd=openat(dir,temporary,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
   if(fd<0)error=errno;
   else{
    ssize_t n=write(fd,end+1,length);
    if(n!=(ssize_t)length)error=n<0?errno:EIO;
    if(!error&&fsync(fd))error=errno;
    if(close(fd)&&!error)error=errno;
    if(!error&&(renameat(dir,temporary,dir,data)||fsync(dir)))error=errno;
    if(error)(void)unlinkat(dir,temporary,0);
   }
  }
 }
 close(dir);
 return error;
}

static size_t storage_list(char *answer)
{
 FILE *file=fopen("/proc/self/mountinfo","r");
 if(!file)return 0;
 char line[4096],path[128],options[128];
 glob_t cards={0};
 int inserted=!glob("/sys/bus/platform/devices/fe000000.mmc/mmc_host/mmc*/mmc*:*/block/mmcblk*",0,NULL,&cards)&&cards.gl_pathc==1;
 globfree(&cards);
 size_t used=(size_t)snprintf(answer,MP_SYSTEM_DATA_MAX,"sd2 %s\n",inserted?"inserted":"absent");
 while(fgets(line,sizeof line,file)){
  if(sscanf(line,"%*u %*u %*s %*s %127s %127s",path,options)!=2)continue;
  if(strcmp(path,MP_DATA_ROOT)&&strcmp(path,MP_GAMES_ROOT)&&
     (strncmp(path,MP_SD2_ROOT "/",sizeof MP_SD2_ROOT)||!mp_library_sd2_volume(path+sizeof MP_SD2_ROOT)))continue;
  int n=snprintf(answer+used,MP_SYSTEM_DATA_MAX-used,"%s %s\n",path,
                 !strncmp(options,"ro,",3)||!strcmp(options,"ro")?"ro":"rw");
  if(n<0||(size_t)n>=MP_SYSTEM_DATA_MAX-used)break;
  used+=(size_t)n;
 }
 fclose(file);
 return used;
}

static int network_state(const struct mp_session *m)
{
 if(!m->network_link)return MP_NETWORK_OFFLINE;
 FILE *file=fopen("/proc/net/route","r");
 if(!file)return MP_NETWORK_LINK;
 char line[256],device[32];unsigned long destination,flags,mask;
 int state=MP_NETWORK_LINK;
 while(fgets(line,sizeof line,file))
  if(sscanf(line,"%31s %lx %*s %lx %*u %*u %*u %lx",device,&destination,&flags,&mask)==4&&
     !destination&&!mask&&(flags&1)&&!strcmp(device,"wlan0")){state=MP_NETWORK_ROUTED;break;}
 fclose(file);
 return state;
}

static int start_probe(struct app *app,const struct mp_packet *p,const char *data,size_t size,uint64_t now)
{
 if(app->network_deadline)return EBUSY;
 if(!size||size>=INET_ADDRSTRLEN||memchr(data,0,size)||p->b<1||p->b>65535)return EINVAL;
 char address[INET_ADDRSTRLEN];
 memcpy(address,data,size);address[size]=0;
 struct sockaddr_in peer={.sin_family=AF_INET,.sin_port=htons((uint16_t)p->b)};
 if(inet_pton(AF_INET,address,&peer.sin_addr)!=1)return EINVAL;
 int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
 if(fd<0)return errno;
 if(!connect(fd,(struct sockaddr *)&peer,sizeof peer)){close(fd);return 0;}
 int error=errno;
 if(error!=EINPROGRESS){close(fd);return error;}
 app->network_fd=fd;app->network_id=p->serial;app->network_deadline=now+3000;
 return EINPROGRESS;
}

static int app_running(const struct mp_session *m,const char *id)
{
 for(unsigned i=1;i<m->count;i++)
  if(m->apps[i].pid>0&&!strcmp(m->apps[i].descriptor.id,id))return 1;
 return 0;
}

/* The games partition stays writable while File Manager or a File Transfers copy runs, then
 * returns to read-only (retried every 2 s while a file is still open for writing). */
static void games_tick(struct mp_session *m,uint64_t now)
{
 if(!m->games_writable||m->storage_pid||now<m->games_retry||m->power_action)return;
 if(app_running(m,"org.minpocket.file-manager")||app_running(m,"org.minpocket.file-transfers"))return;
 char *args[]={"minpocket-library","storage","games-readonly","",NULL};
 if(posix_spawn(&m->storage_pid,MP_SYSTEM_LIBRARY_TOOL,NULL,NULL,args,environ)){m->storage_pid=0;m->games_retry=now+2000;return;}
 m->storage_slot=UINT_MAX;m->storage_app=0;m->storage_id=0;m->storage_operation=MP_SYSTEM_STORAGE_GAMES_READONLY;
}

static void system_tick(struct mp_session *m,uint64_t now)
{
 games_tick(m,now);
 for(unsigned i=1;i<m->count;i++){
  struct app *app=&m->apps[i];
  if(!app->network_deadline)continue;
  struct pollfd fd={app->network_fd,POLLOUT,0};
  int error=0;
  if(poll(&fd,1,0)>0){socklen_t size=sizeof error;
   if(getsockopt(fd.fd,SOL_SOCKET,SO_ERROR,&error,&size))error=errno;
  }else if(now>=app->network_deadline)error=ETIMEDOUT;
  else continue;
  close(fd.fd);app->network_deadline=0;
  struct mp_packet request={.a=MP_SYSTEM_NETWORK_PROBE,.serial=app->network_id};
  system_reply(app->fd,&request,error,NULL,0);
 }
}

static int storage_change(struct mp_session *m,unsigned slot,const struct mp_packet *p,
                          const char *volume,size_t size)
{
 if(slot!=m->foreground)return EACCES;
 if(m->storage_pid)return EBUSY;
 const char *operation=p->a==MP_SYSTEM_STORAGE_MOUNT?"mount":
                       p->a==MP_SYSTEM_STORAGE_EJECT?"eject":
                       p->a==MP_SYSTEM_STORAGE_GAMES_WRITABLE?"games-writable":
                       p->a==MP_SYSTEM_STORAGE_GAMES_READONLY?"games-readonly":"unmount";
 if(size>=64||memchr(volume,0,size))return EINVAL;
 char name[64];memcpy(name,volume,size);name[size]=0;
 if(p->a==MP_SYSTEM_STORAGE_UNMOUNT?!mp_library_sd2_volume(name):size!=0)return EINVAL;
 char *args[]={"minpocket-library","storage",(char *)operation,name,NULL};
 int error=posix_spawn(&m->storage_pid,MP_SYSTEM_LIBRARY_TOOL,NULL,NULL,args,environ);
 if(error){m->storage_pid=0;return error;}
 m->storage_slot=slot;m->storage_app=m->apps[slot].pid;
 m->storage_id=p->serial;m->storage_operation=p->a;
 return EINPROGRESS;
}

static void system_request(struct mp_session *m,unsigned slot,struct mp_packet *p,size_t bytes,uint64_t now)
{
 const size_t at=offsetof(struct mp_packet,text);
 char *data=(char *)p+at;
 if(p->c<0||p->c>MP_SYSTEM_DATA_MAX)return;
 size_t size=(size_t)p->c,written=0;
 if(bytes!=(at+size<MP_PACKET_HEADER?MP_PACKET_HEADER:at+size))return;
 struct app *app=&m->apps[slot];
 int error=0;
 char answer[MP_SYSTEM_DATA_MAX];
 switch(p->a){
 case MP_SYSTEM_CLIPBOARD_GET:
  if(slot!=m->foreground){error=EACCES;break;}
  written=m->clipboard_size;memcpy(answer,m->clipboard,written);break;
 case MP_SYSTEM_CLIPBOARD_SET:
  if(slot!=m->foreground){error=EACCES;break;}
  if(memchr(data,0,size)){error=EINVAL;break;}
  wipe(m->clipboard,m->clipboard_size);
  memcpy(m->clipboard,data,size);m->clipboard_size=size;break;
 case MP_SYSTEM_STORAGE_LIST:
  written=storage_list(answer);break;
 case MP_SYSTEM_STORAGE_MOUNT: case MP_SYSTEM_STORAGE_UNMOUNT: case MP_SYSTEM_STORAGE_EJECT:
 case MP_SYSTEM_STORAGE_GAMES_WRITABLE: case MP_SYSTEM_STORAGE_GAMES_READONLY:
  error=storage_change(m,slot,p,data,size);break;
 case MP_SYSTEM_POWER_WATCH:
  app->power_watch=p->b!=0;break;
 case MP_SYSTEM_POWER_ACK:
  if(!m->power_action||(uint32_t)p->b!=m->power_token)error=EINVAL;
  else if(size)error=checkpoint_power_ack(m,slot,data,size);
  else {if(m->power_action==MP_POWER_SHUTDOWN&&slot==power_target(m)&&app->descriptor.emulator)m->checkpoint_error=ENOTSUP;m->power_waiting&=~(1u<<slot);}
  break;
 case MP_SYSTEM_RESUME_READY:
  if(m->boot_slot!=(int)slot||m->boot_done||size||p->b<0||p->b>4095)error=EINVAL;
  else {m->boot_error=p->b;m->boot_done=!p->b;if(!p->b){journal(m,app->descriptor.id,"boot checkpoint restored");m->dirty=1;}}
  break;
 case MP_SYSTEM_LOG:
  if(!size||size>255||memchr(data,0,size)){error=EINVAL;break;}
  if(now<app->log_after){error=EAGAIN;break;}
  app->log_after=now+250;
  memcpy(answer,data,size);answer[size]=0;journal(m,app->descriptor.id,answer);break;
 case MP_SYSTEM_NETWORK_STATUS:
  answer[0]=(char)network_state(m);written=1;break;
 case MP_SYSTEM_NETWORK_PROBE:
  error=start_probe(app,p,data,size,now);break;
 case MP_SYSTEM_SECRET_GET: case MP_SYSTEM_SECRET_SET: case MP_SYSTEM_SECRET_DELETE:
  if(now<app->secret_after){error=EAGAIN;break;}
  app->secret_after=now+125;
  error=secret_io(MP_SYSTEM_STORE "/vault",app,p->a,data,size,answer,&written);break;
 case MP_SYSTEM_INSTALL_REQUEST:
  error=install_request(m,slot,p,data,size);break;
 default:error=ENOTSUP;break;
 }
 if(error!=EINPROGRESS)system_reply(app->fd,p,error,answer,error?0:written);
 wipe(data,size);
 wipe(answer,sizeof answer);
}
