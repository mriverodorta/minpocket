/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "network-settings.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef SETTINGS
#define SETTINGS "/proc/1/root/var/lib/minpocket/applications/system-network/"
#endif
#define MANAGED SETTINGS "wifi-networks.conf"
#ifndef PROVISIONED  /* No build carries a network; saved networks live only in SETTINGS (Settings → Network). */
#define PROVISIONED NULL
#endif
#define WPA "/run/launchpad/network/wpa/wlan0"
#ifndef RUNTIME
#define RUNTIME "/run/minpocket-system/"
#endif
#define CONTROL RUNTIME "network-control"
#define BLOCK 4096
struct profile {struct mp_net_network info;char block[BLOCK];};
struct store {char header[BLOCK];unsigned count;struct profile profiles[MP_NET_MAX];};
struct mp_network_settings {int fd,operation,refresh_pending;pid_t child;struct mp_net_snapshot snapshot;};
static void wipe(void *data,size_t n){volatile unsigned char *p=data;while(n--)*p++=0;}
static uint64_t clock_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void pause_ms(unsigned n){struct timespec t={n/1000,(long)(n%1000)*1000000};while(nanosleep(&t,&t)&&errno==EINTR);}
static int ipv4(const char *s,uint32_t *out){struct in_addr a;if(!s||inet_pton(AF_INET,s,&a)!=1)return 0;uint32_t v=ntohl(a.s_addr);if(!v||(v>>24)==127||(v>>24)>=224)return 0;if(out)*out=v;return 1;}
const char *mp_network_validate_ip(const struct mp_net_ip *ip)
{
 if(!ip||(ip->manual!=0&&ip->manual!=1)||(ip->dns_manual!=0&&ip->dns_manual!=1))return "Choose Automatic or Manual.";
 if(ip->manual){uint32_t a,g=0;if(!ipv4(ip->address,&a))return "Enter a valid IPv4 address.";if(ip->prefix<1||ip->prefix>30)return "Subnet prefix must be 1 to 30.";
  uint32_t host=~(UINT32_MAX<<(32-ip->prefix));if(!(a&host)||(a&host)==host)return "Use a host address within the subnet.";
  if(*ip->gateway&&(!ipv4(ip->gateway,&g)||((a^g)&~host)||!(g&host)||(g&host)==host||a==g))return "Gateway must be another host in this subnet.";
  if(!ip->dns_manual)return "Static addressing requires manual DNS servers.";
 }
 if(ip->dns_manual&&(!ipv4(ip->dns1,NULL)||(*ip->dns2&&!ipv4(ip->dns2,NULL))))return "Enter valid DNS server addresses.";
 return NULL;
}
int mp_network_hostname_valid(const char *s)
{size_t n=s?strlen(s):0;if(!n||n>63||s[0]=='-'||s[n-1]=='-')return 0;for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='0'&&s[i]<='9')||s[i]=='-'))return 0;return 1;}
const char *mp_network_validate_join(const char *ssid,const char *password,int security)
{
 size_t n=ssid?strlen(ssid):0;if(!n||n>32)return "Network names must contain 1 to 32 bytes.";
 for(size_t i=0;i<n;i++)if((unsigned char)ssid[i]<32||(unsigned char)ssid[i]==127)return "Network names cannot contain control characters.";
 if(security==MP_NET_OPEN)return NULL;
 if(security!=MP_NET_PSK)return "This security type is not supported yet.";
 n=password?strlen(password):0;if(n==64){for(size_t i=0;i<n;i++)if(!isxdigit((unsigned char)password[i]))return "Use 8 to 63 characters, or a 64-digit hex key.";return NULL;}
 if(n<8||n>63)return "Passwords must contain 8 to 63 characters.";
 for(size_t i=0;i<n;i++)if((unsigned char)password[i]<32||(unsigned char)password[i]>126)return "Use printable ASCII characters for this WPA password.";
 return NULL;
}
static int decode(char *out,size_t capacity,const char *in,int quoted)
{
 size_t n=0;const char *p=in;if(quoted){if(*p!='"')return -1;p++;while(*p&&*p!='"'){
  unsigned char c=(unsigned char)*p++;if(c=='\\'){if(!*p)return -1;c=(unsigned char)*p++;if(c=='x'){if(!isxdigit((unsigned char)p[0])||!isxdigit((unsigned char)p[1]))return -1;char h[3]={p[0],p[1],0};c=(unsigned char)strtoul(h,NULL,16);p+=2;}else if(c=='n')c='\n';else if(c=='r')c='\r';else if(c=='t')c='\t';}
  if(!c||n+1>=capacity)return -1;
  out[n++]=(char)c;
 }if(*p!='"')return -1;
 }else{size_t len=strlen(p);if(len%2)return -1;while(*p){if(!isxdigit((unsigned char)p[0])||!isxdigit((unsigned char)p[1])||n+1>=capacity)return -1;char h[3]={p[0],p[1],0};unsigned c=(unsigned)strtoul(h,NULL,16);if(!c)return -1;out[n++]=(char)c;p+=2;}}
 out[n]=0;return (int)n;
}
static int unescape_ssid(char *out,const char *in)
{char quoted[260];if(strlen(in)>128)return -1;snprintf(quoted,sizeof quoted,"\"%s\"",in);return decode(out,MP_NET_SSID,quoted,1);}
static void hex(char *out,const char *in)
{static const char digits[]="0123456789abcdef";while(*in){unsigned c=(unsigned char)*in++;*out++=digits[c>>4];*out++=digits[c&15];}*out=0;}
static void quote(char *out,size_t capacity,const char *in)
{size_t n=0;out[n++]='"';while(*in&&n+3<capacity){if(*in=='"'||*in=='\\')out[n++]='\\';out[n++]=*in++;}out[n++]='"';out[n]=0;}
static int scan_compare(const void *a,const void *b)
{const struct mp_net_network *x=a,*y=b;if(x->signal!=y->signal)return y->signal-x->signal;int n=strcmp(x->ssid,y->ssid);return n?n:x->security-y->security;}
unsigned mp_network_parse_scan(char *text,struct mp_net_network *out,unsigned capacity)
{
 unsigned n=0;char *save,*line=strtok_r(text,"\n",&save);while((line=strtok_r(NULL,"\n",&save))){char *field[5];field[0]=line;int valid=1;for(unsigned i=1;i<5;i++){char *tab=strchr(field[i-1],'\t');if(!tab){valid=0;break;}*tab=0;field[i]=tab+1;}if(!valid||!*field[4])continue;
  char *signal_end;long level=strtol(field[2],&signal_end,10);if(*signal_end||level<-256||level>255)continue;struct mp_net_network item={.signal=(int)level};if(item.signal>0)item.signal-=256;if(item.signal<-127||item.signal>0||unescape_ssid(item.ssid,field[4])<1)continue;
  item.security=strstr(field[3],"PSK")?MP_NET_PSK:(strstr(field[3],"WPA")||strstr(field[3],"RSN")||strstr(field[3],"WEP")||strstr(field[3],"EAP")||strstr(field[3],"SAE")||strstr(field[3],"OWE")||strstr(field[3],"PRIVACY"))?MP_NET_UNSUPPORTED:MP_NET_OPEN;
  unsigned i=0;for(;i<n;i++)if(out[i].security==item.security&&!strcmp(out[i].ssid,item.ssid))break;
  if(i<n){if(item.signal>out[i].signal)out[i].signal=item.signal;}else if(n<capacity)out[n++]=item;
 }qsort(out,n,sizeof *out,scan_compare);return n;
}
static int field(const char *block,const char *name,char *out,size_t capacity)
{
 const char *p=block;size_t length=strlen(name);while(*p){while(*p==' '||*p=='\t')p++;const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);
  if(!strncmp(p,name,length)){const char *v=p+length;while(v<end&&isspace((unsigned char)*v))v++;if(v<end&&*v=='='){v++;while(v<end&&isspace((unsigned char)*v))v++;while(end>v&&isspace((unsigned char)end[-1]))end--;size_t n=(size_t)(end-v);if(n>=capacity)return -1;memcpy(out,v,n);out[n]=0;return 0;}}
  p=*end?end+1:end;
 }return -1;
}
static int set_field(char block[BLOCK],const char *name,const char *value)
{
 char result[BLOCK];size_t used=0;const char *p=block;int replaced=0;size_t nl=strlen(name);
 while(*p){const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);const char *key=p;while(key<end&&isspace((unsigned char)*key))key++;
  const char *v=key+((size_t)(end-key)>=nl?nl:0);while(v<end&&isspace((unsigned char)*v))v++;int match=(size_t)(end-key)>=nl&&!strncmp(key,name,nl)&&v<end&&*v=='=';
  int closing=key<end&&*key=='}';
  if(value&&(match||(!replaced&&closing))){int n=snprintf(result+used,sizeof result-used,"\t%s=%s\n",name,value);if(n<0||(size_t)n>=sizeof result-used)return -1;used+=(size_t)n;replaced=1;}
  if(!match){size_t n=(size_t)(end-p);if(used+n+2>sizeof result)return -1;memcpy(result+used,p,n);used+=n;result[used++]='\n';}
  p=*end?end+1:end;
 }result[used]=0;if(value&&!replaced)return -1;memcpy(block,result,used+1);wipe(result,sizeof result);return 0;
}
static int parse_store(struct store *store,const char *text)
{
 memset(store,0,sizeof *store);size_t header=0;const char *p=text;
 while(*p){const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);const char *key=p;while(key<end&&isspace((unsigned char)*key))key++;
  if(!strncmp(key,"network",7)){const char *b=key+7;while(b<end&&isspace((unsigned char)*b))b++;if(b<end&&*b=='='){b++;while(b<end&&isspace((unsigned char)*b))b++;if(b<end&&*b=='{'){
   if(store->count==MP_NET_MAX)return -1;
   const char *finish=b+1;int quoted=0,escaped=0,comment=0;
   for(;*finish;finish++){char c=*finish;if(comment){if(c=='\n')comment=0;continue;}if(escaped){escaped=0;continue;}if(quoted&&c=='\\'){escaped=1;continue;}if(c=='"'){quoted=!quoted;continue;}if(!quoted&&c=='#'){comment=1;continue;}if(!quoted&&c=='}')break;}
   if(*finish!='}'||(size_t)(finish-p)+2>=BLOCK)return -1;
   struct profile *profile=&store->profiles[store->count++];size_t n=(size_t)(finish-p)+1;memcpy(profile->block,p,n);profile->block[n]='\n';profile->block[n+1]=0;
   char value[256];if(field(profile->block,"ssid",value,sizeof value)||decode(profile->info.ssid,sizeof profile->info.ssid,value,*value=='"')<1)return -1;
   profile->info.automatic=field(profile->block,"disabled",value,sizeof value)||atoi(value)!=1;profile->info.priority=field(profile->block,"priority",value,sizeof value)?0:atoi(value);
   profile->info.security=field(profile->block,"key_mgmt",value,sizeof value)?MP_NET_PSK:!strcmp(value,"NONE")?MP_NET_OPEN:strstr(value,"PSK")?MP_NET_PSK:MP_NET_UNSUPPORTED;
   p=finish+1;while(*p=='\r'||*p=='\n')p++;continue;
  }}}
  size_t n=(size_t)(end-p);if(header+n+2>=sizeof store->header)return -1;memcpy(store->header+header,p,n);header+=n;store->header[header++]='\n';store->header[header]=0;p=*end?end+1:end;
 }return 0;
}
/* Why the system storage is missing, from minpocket-services' status (native/services.c), for the Settings message. */
static void storage_problem(char *out,size_t size)
{
 char stage[96]="";int fd=open(RUNTIME "status",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(fd>=0){ssize_t n=read(fd,stage,sizeof stage-1);close(fd);stage[n>0?n:0]=0;stage[strcspn(stage,"\n")]=0;}
 if(!stage[0])snprintf(out,size,"Protected network storage is unavailable. System services have not started.");
 else snprintf(out,size,"Protected network storage is unavailable. System services: %.60s.",stage);
}
static int ensure_storage(void)
{
 struct stat st;struct statfs fs;
 const char *parent="/proc/1/root/var/lib/minpocket/applications";
 if(lstat(parent,&st)||!S_ISDIR(st.st_mode)||st.st_uid||statfs(parent,&fs)||fs.f_type!=0xef53){errno=EACCES;return -1;}
 if(mkdir(SETTINGS,0700)&&errno!=EEXIST)return -1;
 const dev_t store=st.st_dev;(void)store;
 if(lstat(SETTINGS,&st)||!S_ISDIR(st.st_mode)||st.st_uid||(st.st_mode&0077)){errno=EACCES;return -1;}
#ifndef MP_NETWORK_SETTINGS_TEST
 /* The saved networks live on Data, bound over this folder by appctl; the folder underneath is not the store. */
 if(st.st_dev==store){errno=EAGAIN;return -1;}
#endif
 return 0;
}
static int atomic_text(const char *path,const char *text)
{
 char tmp[320];if(snprintf(tmp,sizeof tmp,"%s.XXXXXX",path)>=(int)sizeof tmp){errno=ENAMETOOLONG;return -1;}int fd=mkstemp(tmp);if(fd<0)return -1;if(fchmod(fd,0600)){close(fd);unlink(tmp);return -1;}size_t left=strlen(text),at=0;int rc=0;while(at<left){ssize_t n=write(fd,text+at,left-at);if(n<0&&errno==EINTR)continue;if(n<=0){rc=-1;break;}at+=(size_t)n;}if(!rc&&fsync(fd))rc=-1;if(close(fd))rc=-1;if(!rc&&rename(tmp,path))rc=-1;if(rc)unlink(tmp);else{char folder[320];snprintf(folder,sizeof folder,"%s",path);char *slash=strrchr(folder,'/');if(slash){*slash=0;int dir=open(folder,O_DIRECTORY|O_RDONLY|O_CLOEXEC);if(dir>=0){rc=fsync(dir);close(dir);}}}return rc;
}
static int load_store(struct store *store)
{
 const char *seed=PROVISIONED;int fd=open(MANAGED,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
 if(fd<0&&errno==ENOENT){if(!seed)return parse_store(store,"");fd=open(seed,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);}if(fd<0)return -1;
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0022)||st.st_size<0||st.st_size>MP_NET_MAX*BLOCK+BLOCK){close(fd);return -1;}
 size_t cap=(size_t)st.st_size+1;char *text=malloc(cap);if(!text){close(fd);return -1;}size_t used=0;while(used+1<cap){ssize_t n=read(fd,text+used,cap-used-1);if(n<0&&errno==EINTR)continue;if(n<=0)break;used+=(size_t)n;}close(fd);text[used]=0;int rc=used+1==cap?parse_store(store,text):-1;wipe(text,cap);free(text);return rc;
}
static int save_store(const struct store *store)
{
 size_t cap=BLOCK*(MP_NET_MAX+1);char *text=calloc(1,cap);if(!text)return -1;size_t used=strlen(store->header);memcpy(text,store->header,used);for(unsigned i=0;i<store->count;i++){size_t n=strlen(store->profiles[i].block);if(used+n+1>=cap){free(text);return -1;}memcpy(text+used,store->profiles[i].block,n);used+=n;}int rc=atomic_text(MANAGED,text);wipe(text,cap);free(text);return rc;
}
static int controller(const char *message)
{int fd=open(CONTROL,O_WRONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -1;struct stat st;int rc=fstat(fd,&st)||!S_ISFIFO(st.st_mode)||write(fd,message,strlen(message))!=(ssize_t)strlen(message);close(fd);return rc?-1:0;}
struct connection {int fd;char path[108];};
static int ctrl_open(struct connection *c)
{
 memset(c,0,sizeof *c);c->fd=socket(AF_UNIX,SOCK_DGRAM|SOCK_CLOEXEC,0);if(c->fd<0)return -1;static unsigned serial;struct sockaddr_un addr={.sun_family=AF_UNIX};snprintf(c->path,sizeof c->path,RUNTIME "settings-%ld-%u",(long)getpid(),++serial);snprintf(addr.sun_path,sizeof addr.sun_path,"%s",c->path);if(bind(c->fd,(struct sockaddr *)&addr,sizeof addr))goto fail;snprintf(addr.sun_path,sizeof addr.sun_path,"%s",WPA);if(connect(c->fd,(struct sockaddr *)&addr,sizeof addr))goto fail;return 0;
 fail:close(c->fd);unlink(c->path);c->fd=-1;return -1;
}
static void ctrl_close(struct connection *c){if(c->fd>=0)close(c->fd);unlink(c->path);c->fd=-1;}
static int command(struct connection *c,const char *request,char *reply,size_t capacity)
{if(c->fd<0||send(c->fd,request,strlen(request),MSG_NOSIGNAL)!=(ssize_t)strlen(request))return -1;struct pollfd p={c->fd,POLLIN,0};int n;do n=poll(&p,1,1500);while(n<0&&errno==EINTR);if(n<=0)return -1;ssize_t len=recv(c->fd,reply,capacity-1,0);if(len<=0)return -1;reply[len]=0;return !strncmp(reply,"FAIL",4)?-1:0;}
static int okay(struct connection *c,const char *request){char reply[256];return command(c,request,reply,sizeof reply)||strncmp(reply,"OK",2)?-1:0;}
static void status_value(const char *text,const char *key,char *out,size_t capacity)
{size_t n=strlen(key);const char *p=text;while(p&&*p){if(!strncmp(p,key,n)&&p[n]=='='){p+=n+1;size_t bytes=strcspn(p,"\r\n");if(bytes>=capacity)bytes=capacity-1;memcpy(out,p,bytes);out[bytes]=0;return;}p=strchr(p,'\n');if(p)p++;}*out=0;}
static void read_ip_config(struct mp_net_ip *ip)
{
 *ip=(struct mp_net_ip){.prefix=24};FILE *f=fopen(SETTINGS "network-ip.conf","r");if(f){int n=fscanf(f,"%d %15s %d %15s %d %15s %15s",&ip->manual,ip->address,&ip->prefix,ip->gateway,&ip->dns_manual,ip->dns1,ip->dns2);fclose(f);if(n!=7){*ip=(struct mp_net_ip){.prefix=24};return;}char *fields[]={ip->address,ip->gateway,ip->dns1,ip->dns2};for(unsigned i=0;i<4;i++)if(!strcmp(fields[i],"-"))fields[i][0]=0;if(mp_network_validate_ip(ip))*ip=(struct mp_net_ip){.prefix=24};}
}
static void read_details(struct connection *c,struct mp_net_snapshot *s,const struct store *store)
{
 s->associated=0;s->active_prefix=0;s->ssid[0]=s->address[0]=s->gateway[0]=s->dns[0]=s->security[0]=0;snprintf(s->state,sizeof s->state,"Disconnected");gethostname(s->hostname,sizeof s->hostname);s->hostname[sizeof s->hostname-1]=0;
 char reply[8192],value[64];if(c->fd>=0&&!command(c,"STATUS",reply,sizeof reply)){status_value(reply,"wpa_state",value,sizeof value);s->associated=!strcmp(value,"COMPLETED");snprintf(s->state,sizeof s->state,"%s",s->associated?"Connected":!strcmp(value,"DISCONNECTED")||!strcmp(value,"INACTIVE")?"Disconnected":"Connecting");status_value(reply,"ssid",s->ssid,sizeof s->ssid);status_value(reply,"ip_address",s->address,sizeof s->address);status_value(reply,"key_mgmt",s->security,sizeof s->security);}
 s->signal=0;if(c->fd>=0&&!command(c,"SIGNAL_POLL",reply,sizeof reply)){status_value(reply,"RSSI",value,sizeof value);s->signal=atoi(value);}
 int address_fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(address_fd>=0){struct ifreq interface={.ifr_name="wlan0"};if(!ioctl(address_fd,SIOCGIFNETMASK,&interface)){struct sockaddr_in mask;memcpy(&mask,&interface.ifr_netmask,sizeof mask);uint32_t bits=ntohl(mask.sin_addr.s_addr);while(bits&UINT32_C(0x80000000)){s->active_prefix++;bits<<=1;}}close(address_fd);}
 FILE *f=fopen("/proc/net/route","r");if(f){char line[512];while(fgets(line,sizeof line,f)){char dev[32];unsigned long dest,gw;unsigned flags;if(sscanf(line,"%31s %lx %lx %x",dev,&dest,&gw,&flags)==4&&!strcmp(dev,"wlan0")&&!dest&&(flags&2)){struct in_addr a={.s_addr=(uint32_t)gw};inet_ntop(AF_INET,&a,s->gateway,sizeof s->gateway);break;}}fclose(f);}
 f=fopen("/etc/resolv.conf","r");if(f){char line[256],server[64];size_t used=0;while(fgets(line,sizeof line,f))if(sscanf(line,"nameserver %63s",server)==1){int n=snprintf(s->dns+used,sizeof s->dns-used,"%s%s",used?", ":"",server);if(n<0||(size_t)n>=sizeof s->dns-used)break;used+=(size_t)n;}fclose(f);}
 s->saved_count=store->count;for(unsigned i=0;i<store->count;i++)s->saved[i]=store->profiles[i].info;
 if(s->ip_pending){FILE *pending=fopen(RUNTIME "network-ip-result","r");if(pending){char result[32];if(fgets(result,sizeof result,pending)&&(!strncmp(result,"failed",6)||!strncmp(result,"reverted",8))){s->ip_pending=0;snprintf(s->error,sizeof s->error,"%s",!strncmp(result,"failed",6)?"Network changes failed; previous settings restored.":"Unconfirmed network changes were restored.");}fclose(pending);}}
 if(!s->ip_pending)read_ip_config(&s->ip);
 s->ready=1;
}
static int runtime_id(struct connection *c,const char *ssid)
{
 char reply[16384];if(command(c,"LIST_NETWORKS",reply,sizeof reply))return -1;char *save,*line=strtok_r(reply,"\n",&save);while((line=strtok_r(NULL,"\n",&save))){char *tab=strchr(line,'\t');if(!tab)continue;*tab++=0;char *end=strchr(tab,'\t');if(!end)continue;*end=0;char decoded[MP_NET_SSID];if(unescape_ssid(decoded,tab)>=0&&!strcmp(decoded,ssid)){char *tail;long id=strtol(line,&tail,10);if(!*tail&&id>=0&&id<INT_MAX)return (int)id;}}return -1;
}
static int apply_profile_fields(struct connection *c,int id,const struct profile *profile)
{
 char request[512],value[256];int result=0;
 const char *keys[]={"ssid","psk","key_mgmt","scan_ssid","priority","proto","pairwise","group","ieee80211w","auth_alg","bssid"};
 for(unsigned i=0;i<sizeof keys/sizeof *keys;i++)if(!field(profile->block,keys[i],value,sizeof value)){
  if(strchr(value,'\r')||strchr(value,'\n')){result=-1;break;}
  snprintf(request,sizeof request,"SET_NETWORK %d %s %s",id,keys[i],value);if(okay(c,request)){result=-1;break;}
 }
 wipe(value,sizeof value);wipe(request,sizeof request);return result;
}
static int configure(struct connection *c,const struct profile *profile)
{
 char reply[128],request[96];if(command(c,"ADD_NETWORK",reply,sizeof reply))return -1;char *end;long id=strtol(reply,&end,10);if(id<0||id>INT_MAX||(*end&&*end!='\n'))return -1;
 if(!apply_profile_fields(c,(int)id,profile))return (int)id;
 snprintf(request,sizeof request,"REMOVE_NETWORK %ld",id);(void)okay(c,request);return -1;
}
static int cancel_requested(int fd)
{struct mp_net_request request;ssize_t n=recv(fd,&request,sizeof request,MSG_DONTWAIT);if(n<0)return 0;int stop=n==0||(n==(ssize_t)sizeof request&&request.operation==MP_NET_CANCEL);wipe(&request,sizeof request);return stop;}
static int connect_profile(struct connection *c,const struct profile *profile,int fd,int fresh,char error[144])
{
 if(c->fd<0){snprintf(error,144,"Enable Wi-Fi before connecting.");return -1;}
 char reply[8192],value[96],request[128];int previous=-1;if(!command(c,"STATUS",reply,sizeof reply)){status_value(reply,"id",value,sizeof value);if(*value)previous=atoi(value);}
 int old_id=runtime_id(c,profile->info.ssid);int id=fresh?-1:old_id,created=id<0;if(created)id=configure(c,profile);if(id<0){snprintf(error,144,"Could not configure this network.");return -1;}
 snprintf(request,sizeof request,"SELECT_NETWORK %d",id);if(okay(c,request)){snprintf(error,144,"Could not select this network.");goto fail;}
 uint64_t deadline=clock_ms()+20000;while(clock_ms()<deadline){if(cancel_requested(fd)){snprintf(error,144,"Connection canceled.");goto fail;}
  if(!command(c,"STATUS",reply,sizeof reply)){status_value(reply,"wpa_state",value,sizeof value);if(!strcmp(value,"COMPLETED")){status_value(reply,"ssid",value,sizeof value);if(!strcmp(value,profile->info.ssid)){status_value(reply,"id",value,sizeof value);if(*value&&atoi(value)==id){if(fresh&&old_id>=0&&old_id!=id){snprintf(request,sizeof request,"REMOVE_NETWORK %d",old_id);(void)okay(c,request);}return 0;}}}}
  pause_ms(200);
 }
 snprintf(error,144,"Connection timed out. Check the password and signal.");
 fail:if(created){snprintf(request,sizeof request,"REMOVE_NETWORK %d",id);(void)okay(c,request);}if(previous>=0){snprintf(request,sizeof request,"SELECT_NETWORK %d",previous);(void)okay(c,request);}else (void)okay(c,"RECONNECT");return -1;
}
static int scan(struct connection *c,struct mp_net_snapshot *s,int fd)
{
 if(c->fd<0){snprintf(s->error,sizeof s->error,"Enable Wi-Fi before scanning.");return -1;}
 struct connection monitor;if(ctrl_open(&monitor)){snprintf(s->error,sizeof s->error,"Wi-Fi scan service is unavailable.");return -1;}
 char reply[65536];int rc=okay(&monitor,"ATTACH");if(!rc)rc=okay(c,"SCAN");
 if(rc){ctrl_close(&monitor);snprintf(s->error,sizeof s->error,"Could not start a Wi-Fi scan. Try again.");return -1;}
 uint64_t until=clock_ms()+8000;int complete=0;
 while(clock_ms()<until){if(cancel_requested(fd))break;struct pollfd p={monitor.fd,POLLIN,0};if(poll(&p,1,150)>0){ssize_t n=recv(monitor.fd,reply,sizeof reply-1,0);if(n>0){reply[n]=0;if(strstr(reply,"CTRL-EVENT-SCAN-RESULTS")){complete=1;break;}}}}
 ctrl_close(&monitor);if(!complete){snprintf(s->error,sizeof s->error,"Scan did not finish. Try scanning again.");return -1;}
 if(command(c,"SCAN_RESULTS",reply,sizeof reply)){snprintf(s->error,sizeof s->error,"Could not read nearby networks.");return -1;}s->ap_count=mp_network_parse_scan(reply,s->aps,MP_NET_MAX);return 0;
}
static int gateway_check(const char *gateway)
{
 if(!ipv4(gateway,NULL))return -1;
 pid_t pid=fork();if(pid<0)return -1;if(!pid){int fd=open("/dev/null",O_WRONLY);if(fd>=0){dup2(fd,1);dup2(fd,2);close(fd);}execl("/bin/busybox","busybox","arping","-q","-f","-I","wlan0","-c","2","-w","2",gateway,(char *)NULL);_exit(127);}
 uint64_t until=clock_ms()+3500;int status;while(clock_ms()<until){pid_t n=waitpid(pid,&status,WNOHANG);if(n==pid)return WIFEXITED(status)&&!WEXITSTATUS(status)?0:-1;pause_ms(50);}kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR);return -1;
}
static int skip_dns(const unsigned char *data,size_t n,size_t *offset)
{unsigned labels=0;while(*offset<n&&labels++<128){unsigned c=data[(*offset)++];if(!c)return 0;if((c&0xc0)==0xc0){if(*offset>=n)return -1;(*offset)++;return 0;}if(c>63||*offset+c>n)return -1;*offset+=c;}return -1;}
static int dns_lookup(const char *server,const char *name,struct in_addr *answer)
{
 struct sockaddr_in remote={.sin_family=AF_INET,.sin_port=htons(53)};if(inet_pton(AF_INET,server,&remote.sin_addr)!=1)return -1;
 int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(fd<0)return -1;if(setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,"wlan0",6)){close(fd);return -1;}unsigned char packet[512]={0};unsigned id=(unsigned)(clock_ms()^(uint64_t)getpid());packet[0]=id>>8;packet[1]=id;packet[2]=1;packet[5]=1;size_t used=12;const char *p=name;
 while(*p){const char *end=strchr(p,'.');if(!end)end=p+strlen(p);size_t n=(size_t)(end-p);if(!n||n>63||used+n+6>sizeof packet){close(fd);return -1;}packet[used++]=(unsigned char)n;memcpy(packet+used,p,n);used+=n;p=*end?end+1:end;}packet[used++]=0;packet[used++]=0;packet[used++]=1;packet[used++]=0;packet[used++]=1;
 int result=-1;if(connect(fd,(struct sockaddr *)&remote,sizeof remote)||send(fd,packet,used,0)!=(ssize_t)used)goto done;struct pollfd poller={fd,POLLIN,0};if(poll(&poller,1,2000)<=0)goto done;
 unsigned char response[2048];ssize_t count=recv(fd,response,sizeof response,0);if(count<12||response[0]!=packet[0]||response[1]!=packet[1]||!(response[2]&0x80)||(response[3]&15))goto done;size_t n=(size_t)count,offset=12;unsigned questions=(unsigned)response[4]*256+response[5],answers=(unsigned)response[6]*256+response[7];if(questions!=1||skip_dns(response,n,&offset)||offset+4>n)goto done;offset+=4;
 for(unsigned i=0;i<answers&&i<64;i++){if(skip_dns(response,n,&offset)||offset+10>n)goto done;unsigned type=(unsigned)response[offset]*256+response[offset+1],klass=(unsigned)response[offset+2]*256+response[offset+3],len=(unsigned)response[offset+8]*256+response[offset+9];offset+=10;if(offset+len>n)goto done;if(type==1&&klass==1&&len==4){memcpy(answer,response+offset,4);result=0;break;}offset+=len;}
 done:close(fd);return result;
}
static int internet_check(struct in_addr address)
{
 int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);if(fd<0)return -1;if(setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,"wlan0",6)){close(fd);return -1;}struct sockaddr_in remote={.sin_family=AF_INET,.sin_port=htons(80),.sin_addr=address};int rc=connect(fd,(struct sockaddr *)&remote,sizeof remote);if(rc&&errno!=EINPROGRESS){close(fd);return -1;}
 struct pollfd p={fd,POLLOUT,0};int error=0;socklen_t bytes=sizeof error;if(poll(&p,1,2500)<=0||getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&bytes)||error){close(fd);return -1;}
 const char request[]="GET /generate_204 HTTP/1.1\r\nHost: connectivitycheck.gstatic.com\r\nConnection: close\r\n\r\n";if(send(fd,request,sizeof request-1,MSG_NOSIGNAL)!=(ssize_t)sizeof request-1){close(fd);return -1;}p.events=POLLIN;if(poll(&p,1,2500)<=0){close(fd);return -1;}char reply[128];ssize_t n=recv(fd,reply,sizeof reply-1,0);close(fd);if(n<12)return -1;reply[n]=0;int status=0;if(sscanf(reply,"HTTP/%*u.%*u %d",&status)!=1)return -1;return status;
}
static int resolve_configured(const struct mp_net_snapshot *s,const char *name,struct in_addr *address)
{
 char servers[96];snprintf(servers,sizeof servers,"%s",s->dns);char *save,*server=strtok_r(servers,", ",&save);unsigned count=0;
 while(server&&count++<3){if(!dns_lookup(server,name,address))return 0;server=strtok_r(NULL,", ",&save);}return -1;
}
static void diagnostics(struct mp_net_snapshot *s)
{
 snprintf(s->diagnostic_radio,sizeof s->diagnostic_radio,"%s",s->associated?"Associated":"Not associated");
 snprintf(s->diagnostic_gateway,sizeof s->diagnostic_gateway,"%s",!*s->gateway?"No gateway":gateway_check(s->gateway)?"No ARP response":"ARP response");
 struct in_addr a;
 int result=resolve_configured(s,"example.com",&a);snprintf(s->diagnostic_dns,sizeof s->diagnostic_dns,"%s",result?"No DNS response":"Resolved");
 if(resolve_configured(s,"connectivitycheck.gstatic.com",&a))snprintf(s->diagnostic_internet,sizeof s->diagnostic_internet,"DNS lookup failed");else{int status=internet_check(a);snprintf(s->diagnostic_internet,sizeof s->diagnostic_internet,"%s",status==204?"HTTP 204 passed":status<0?"Timed out":"Portal / filtered");}
}
static int write_ip_stage(const struct mp_net_ip *ip)
{char text[160];snprintf(text,sizeof text,"%d %s %d %s %d %s %s\n",ip->manual,*ip->address?ip->address:"-",ip->prefix,*ip->gateway?ip->gateway:"-",ip->dns_manual,*ip->dns1?ip->dns1:"-",*ip->dns2?ip->dns2:"-");int rc=atomic_text(SETTINGS "network-ip.pending",text);if(!rc)rc=atomic_text(RUNTIME "network-ip-result","requested\n");return rc;}
static const char *build_profile(const struct store *store,const struct mp_net_request *request,struct profile *candidate)
{
 const char *error=mp_network_validate_join(request->ssid,request->password,request->security);if(error)return error;
 unsigned index=0;for(;index<store->count;index++)if(!strcmp(store->profiles[index].info.ssid,request->ssid))break;
 if(index<store->count)*candidate=store->profiles[index];
 else{memset(candidate,0,sizeof *candidate);candidate->info.automatic=1;char encoded[65];hex(encoded,request->ssid);snprintf(candidate->block,sizeof candidate->block,"network={\n\tssid=%s\n\tkey_mgmt=%s\n\tscan_ssid=1\n\tpriority=0\n\tdisabled=0\n}\n",encoded,request->security==MP_NET_OPEN?"NONE":"WPA-PSK");}
 int old_security=candidate->info.security;snprintf(candidate->info.ssid,sizeof candidate->info.ssid,"%s",request->ssid);candidate->info.security=request->security;
 if(index<store->count&&old_security!=request->security&&set_field(candidate->block,"key_mgmt",request->security==MP_NET_OPEN?"NONE":"WPA-PSK"))return "Could not update network security.";
 if(request->security==MP_NET_PSK){char password[140],previous[256];quote(password,sizeof password,request->password);const char *value=strlen(request->password)==64?request->password:password;int changed=field(candidate->block,"psk",previous,sizeof previous)||strcmp(value,previous);if(changed&&set_field(candidate->block,"psk",value)){wipe(password,sizeof password);wipe(previous,sizeof previous);return "Could not update the password.";}wipe(password,sizeof password);wipe(previous,sizeof previous);}
 else if(set_field(candidate->block,"psk",NULL))return "Could not remove the previous password.";
 return NULL;
}
static int wait_ip_result(const char *expected,unsigned timeout)
{
 uint64_t until=clock_ms()+timeout;
 while(clock_ms()<until){FILE *f=fopen(RUNTIME "network-ip-result","r");if(f){char result[32];if(fgets(result,sizeof result,f)){fclose(f);if(!strncmp(result,expected,strlen(expected)))return 0;if(!strncmp(result,"failed",6))return -1;}else fclose(f);}pause_ms(80);}
 return -1;
}
static void worker(int fd)
{
 prctl(PR_SET_DUMPABLE,0);struct rlimit no_core={0,0};setrlimit(RLIMIT_CORE,&no_core);umask(077);
 struct store *store=calloc(1,sizeof *store);struct mp_net_snapshot *s=calloc(1,sizeof *s);if(!store||!s)_exit(1);
 int storage_ready=!ensure_storage();int loaded=storage_ready&&!load_store(store);snprintf(s->diagnostic_radio,sizeof s->diagnostic_radio,"Not checked");snprintf(s->diagnostic_gateway,sizeof s->diagnostic_gateway,"Not checked");snprintf(s->diagnostic_dns,sizeof s->diagnostic_dns,"Not checked");snprintf(s->diagnostic_internet,sizeof s->diagnostic_internet,"Not checked");
 for(;;){struct mp_net_request request;ssize_t n=recv(fd,&request,sizeof request,0);if(n<0&&errno==EINTR)continue;if(n!=(ssize_t)sizeof request)break;
  request.ssid[MP_NET_SSID-1]=request.password[64]=request.hostname[63]=0;request.ip.address[15]=request.ip.gateway[15]=request.ip.dns1[15]=request.ip.dns2[15]=0;
  struct connection c;ctrl_open(&c);if(request.operation!=MP_NET_REFRESH)s->error[0]=0;s->last_operation=request.operation;s->last_result=0;
  if(!storage_ready)storage_ready=!ensure_storage();
  if(!loaded){loaded=storage_ready&&!load_store(store);if(!loaded){if(storage_ready)snprintf(s->error,sizeof s->error,"Saved network configuration could not be read.");else storage_problem(s->error,sizeof s->error);}}
  int index=request.index,valid=index>=0&&(unsigned)index<store->count;
  read_details(&c,s,store);
  if(!loaded&&request.operation!=MP_NET_REFRESH&&request.operation!=MP_NET_SCAN&&request.operation!=MP_NET_DIAGNOSTICS)request.operation=MP_NET_CANCEL;
  switch(request.operation){
  case MP_NET_REFRESH:break;
  case MP_NET_SCAN:s->last_result=scan(&c,s,fd);break;
  case MP_NET_JOIN:case MP_NET_SAVE:case MP_NET_CONNECT:{
   const char *error=NULL;struct profile *candidate=calloc(1,sizeof *candidate);if(!candidate){snprintf(s->error,sizeof s->error,"Not enough memory to connect.");break;}
   if(request.operation==MP_NET_CONNECT){if(!valid)error="This saved network no longer exists.";else *candidate=store->profiles[index];}
   else error=build_profile(store,&request,candidate);
   if(error){snprintf(s->error,sizeof s->error,"%s",error);s->last_result=-1;}
   else if(request.operation!=MP_NET_SAVE&&connect_profile(&c,candidate,fd,request.operation==MP_NET_JOIN,s->error))s->last_result=-1;
   else if(request.operation==MP_NET_JOIN||request.operation==MP_NET_SAVE){unsigned at=0;for(;at<store->count;at++)if(!strcmp(store->profiles[at].info.ssid,request.ssid))break;if(at==MP_NET_MAX){snprintf(s->error,sizeof s->error,request.operation==MP_NET_SAVE?"Saved network storage is full.":"Connected. Saved network storage is full.");s->last_result=-1;}else{struct profile previous=store->profiles[at];unsigned count=store->count;store->profiles[at]=*candidate;if(at==count)store->count++;if(save_store(store)){store->profiles[at]=previous;store->count=count;snprintf(s->error,sizeof s->error,request.operation==MP_NET_SAVE?"The network could not be saved.":"Connected, but the network could not be saved.");s->last_result=-1;}else if(request.operation==MP_NET_SAVE&&c.fd>=0){
     int id=runtime_id(&c,candidate->info.ssid);if(id<0)id=configure(&c,candidate);
     if(id>=0&&!apply_profile_fields(&c,id,candidate)){char cmd[96];snprintf(cmd,sizeof cmd,"SET_NETWORK %d disabled %d",id,!candidate->info.automatic);(void)okay(&c,cmd);}

    }wipe(&previous,sizeof previous);}}
   if(!s->last_result&&request.operation!=MP_NET_SAVE){for(unsigned i=0;i<store->count;i++)if(store->profiles[i].info.automatic){int id=runtime_id(&c,store->profiles[i].info.ssid);if(id>=0){char cmd[96];snprintf(cmd,sizeof cmd,"SET_NETWORK %d disabled 0",id);(void)okay(&c,cmd);}}}
   wipe(candidate,sizeof *candidate);free(candidate);break;
  }
  case MP_NET_AUTOMATIC:case MP_NET_PRIORITY:{
   if(!valid){snprintf(s->error,sizeof s->error,"This saved network no longer exists.");break;}int auto_mode=request.operation==MP_NET_AUTOMATIC;
   if((auto_mode&&(request.value<0||request.value>1))||(!auto_mode&&(request.value<0||request.value>10))){snprintf(s->error,sizeof s->error,"Invalid network preference.");break;}
   struct profile previous=store->profiles[index];char value[16];snprintf(value,sizeof value,"%d",auto_mode?!request.value:request.value);
   if(set_field(store->profiles[index].block,auto_mode?"disabled":"priority",value)||save_store(store)){store->profiles[index]=previous;snprintf(s->error,sizeof s->error,"Could not save this network preference.");}
   else{if(auto_mode)store->profiles[index].info.automatic=request.value;else store->profiles[index].info.priority=request.value;int id=runtime_id(&c,previous.info.ssid);if(id>=0){char cmd[96];snprintf(cmd,sizeof cmd,"SET_NETWORK %d %s %s",id,auto_mode?"disabled":"priority",value);(void)okay(&c,cmd);}}wipe(&previous,sizeof previous);break;
  }
  case MP_NET_FORGET:if(valid){int id=runtime_id(&c,store->profiles[index].info.ssid);struct profile previous=store->profiles[index];memmove(store->profiles+index,store->profiles+index+1,(store->count-(unsigned)index-1)*sizeof *store->profiles);store->count--;if(save_store(store)){memmove(store->profiles+index+1,store->profiles+index,(store->count-(unsigned)index)*sizeof *store->profiles);store->profiles[index]=previous;store->count++;snprintf(s->error,sizeof s->error,"Could not forget this network.");}else if(id>=0){char cmd[64];snprintf(cmd,sizeof cmd,"REMOVE_NETWORK %d",id);(void)okay(&c,cmd);(void)okay(&c,"RECONNECT");}wipe(&previous,sizeof previous);}break;
  case MP_NET_HOSTNAME:if(!mp_network_hostname_valid(request.hostname))snprintf(s->error,sizeof s->error,"Use 1 to 63 lowercase letters, digits or hyphens.");else{char old[64];gethostname(old,sizeof old);if(sethostname(request.hostname,strlen(request.hostname))||atomic_text(SETTINGS "network-hostname",request.hostname)){(void)sethostname(old,strnlen(old,sizeof old));snprintf(s->error,sizeof s->error,"Could not save the device name.");}}break;
  case MP_NET_DIAGNOSTICS:diagnostics(s);break;
  case MP_NET_IP_APPLY:{const char *error=mp_network_validate_ip(&request.ip);if(error)snprintf(s->error,sizeof s->error,"%s",error);else if(write_ip_stage(&request.ip)||controller("ip apply\n"))snprintf(s->error,sizeof s->error,"Could not apply network settings.");else if(wait_ip_result("pending",10000)){(void)controller("ip revert\n");snprintf(s->error,sizeof s->error,"Network changes failed; previous settings were restored.");s->ip_pending=0;}else{s->ip=request.ip;s->ip_pending=1;}}break;
  case MP_NET_IP_KEEP:if(controller("ip keep\n")||wait_ip_result("kept",4000))snprintf(s->error,sizeof s->error,"Could not confirm network settings.");s->ip_pending=0;break;
  case MP_NET_IP_REVERT:if(controller("ip revert\n")||wait_ip_result("reverted",4000))snprintf(s->error,sizeof s->error,"Could not restore network settings.");s->ip_pending=0;break;
  case MP_NET_CANCEL:break;
  default:snprintf(s->error,sizeof s->error,"Unknown network action.");break;
  }
  if(s->error[0])s->last_result=-1;
  ctrl_close(&c);ctrl_open(&c);read_details(&c,s,store);ctrl_close(&c);s->busy=0;++s->revision;
  if(send(fd,s,sizeof *s,MSG_NOSIGNAL)!=(ssize_t)sizeof *s)break;
  wipe(&request,sizeof request);
 }
 wipe(store,sizeof *store);free(store);wipe(s,sizeof *s);free(s);close(fd);_exit(0);
}
struct mp_network_settings *mp_network_settings_open(void)
{
 struct mp_network_settings *m=calloc(1,sizeof *m);if(!m)return NULL;int pair[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)){free(m);return NULL;}pid_t parent=getpid();pid_t pid=fork();if(pid<0){close(pair[0]);close(pair[1]);free(m);return NULL;}
 if(!pid){close(pair[0]);prctl(PR_SET_PDEATHSIG,SIGTERM);if(getppid()!=parent)_exit(0);for(int i=3;i<1024;i++)if(i!=pair[1])close(i);if(chdir("/"))_exit(1);worker(pair[1]);}
 close(pair[1]);m->fd=pair[0];m->child=pid;fcntl(m->fd,F_SETFL,fcntl(m->fd,F_GETFL)|O_NONBLOCK);snprintf(m->snapshot.state,sizeof m->snapshot.state,"Loading");return m;
}
void mp_network_settings_close(struct mp_network_settings *m){if(m){if(m->fd>=0)close(m->fd);wipe(m,sizeof *m);free(m);}}
int mp_network_settings_fd(const struct mp_network_settings *m){return m?m->fd:-1;}
const struct mp_net_snapshot *mp_network_settings_snapshot(const struct mp_network_settings *m){return m?&m->snapshot:NULL;}
int mp_network_settings_poll(struct mp_network_settings *m)
{
 if(!m)return 0;
 struct mp_net_snapshot snapshot;ssize_t n=recv(m->fd,&snapshot,sizeof snapshot,MSG_DONTWAIT);if(n==(ssize_t)sizeof snapshot){if(snapshot.last_operation==MP_NET_REFRESH)m->refresh_pending=0;else if(snapshot.last_operation==m->operation)m->operation=0;snapshot.busy=m->operation!=0;m->snapshot=snapshot;return 1;}if(!n){close(m->fd);m->fd=-1;m->operation=m->refresh_pending=0;m->snapshot.busy=0;snprintf(m->snapshot.error,sizeof m->snapshot.error,"Network settings service stopped. Reopen Settings to retry.");return 1;}return 0;
}
int mp_network_settings_request(struct mp_network_settings *m,const struct mp_net_request *request)
{
 if(!m||!request||(m->operation&&request->operation!=MP_NET_CANCEL)||(request->operation==MP_NET_REFRESH&&m->refresh_pending))return -1;
 ssize_t n=send(m->fd,request,sizeof *request,MSG_DONTWAIT|MSG_NOSIGNAL);if(n!=(ssize_t)sizeof *request)return -1;
 if(request->operation==MP_NET_REFRESH)m->refresh_pending=1;else if(request->operation!=MP_NET_CANCEL){m->operation=request->operation;m->snapshot.error[0]=0;}
 m->snapshot.busy=m->operation!=0;return 0;
}
