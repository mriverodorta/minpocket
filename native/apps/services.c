/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "services.h"
#include "../library-paths.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
#define JOBS 64
#define WATCHES 32
#define SUBS 4
struct job {char owner[64],expression[64];unsigned id,interval;uint64_t due;int64_t last;struct mp_cron cron;};
struct watch {int wd;unsigned slot,id;};
struct mp_services {struct mp_service_host host;char root[512];int notify;struct job jobs[JOBS];struct watch watches[WATCHES];char topics[MP_SESSION_MAX][SUBS][64];uint64_t period[MP_SESSION_MAX];unsigned published[MP_SESSION_MAX],dropped,lost[MP_SESSION_MAX];int loaded;struct {char name[64];int value;} retained[16];};
static int field(char *text,unsigned low,unsigned high,uint64_t *mask)
{
 *mask=0;char *save;for(char *s=strtok_r(text,",",&save);s;s=strtok_r(NULL,",",&save)){
  char *step=strchr(s,'/');unsigned increment=1;if(step){*step++=0;char *end;unsigned long v=strtoul(step,&end,10);if(!*step||*end||!v||v>high-low+1)return -1;increment=(unsigned)v;}
  unsigned a=low,b=high;if(strcmp(s,"*")){char *end;unsigned long v=strtoul(s,&end,10);if(end==s||v<low||v>high)return -1;a=b=(unsigned)v;if(*end=='-'){char *last;v=strtoul(end+1,&last,10);if(last==end+1||*last||v<a||v>high)return -1;b=(unsigned)v;}else if(*end)return -1;else if(step)b=high;}
  for(unsigned i=a;i<=b;i+=increment)*mask|=UINT64_C(1)<<(i-low);
 }return *mask?0:-1;
}
int mp_cron_parse(const char *text,struct mp_cron *c)
{
 if(!text||strlen(text)>63)return -1;
 char copy[64];strcpy(copy,text);char *parts[5],*save;unsigned n=0;for(char *p=strtok_r(copy," \t",&save);p;p=strtok_r(NULL," \t",&save)){if(n==5)return -1;parts[n++]=p;}if(n!=5)return -1;
 memset(c,0,sizeof *c);c->day_star=parts[2][0]=='*';c->weekday_star=parts[4][0]=='*';return field(parts[0],0,59,&c->minute)||field(parts[1],0,23,&c->hour)||field(parts[2],1,31,&c->day)||field(parts[3],1,12,&c->month)||field(parts[4],0,6,&c->weekday)?-1:0;
}
int mp_cron_matches(const struct mp_cron *c,const struct tm *t)
{
 if(t->tm_min<0||t->tm_min>59||t->tm_hour<0||t->tm_hour>23||t->tm_mday<1||t->tm_mday>31||t->tm_mon<0||t->tm_mon>11||t->tm_wday<0||t->tm_wday>6)return 0;
 int d=(c->day>>(t->tm_mday-1))&1,w=(c->weekday>>t->tm_wday)&1;return ((c->minute>>t->tm_min)&1)&&((c->hour>>t->tm_hour)&1)&&((c->month>>t->tm_mon)&1)&&((c->day_star||c->weekday_star)?d&&w:d||w);
}
static int topic(const char *s,int pattern)
{size_t n=strlen(s);if(!n||n>63)return 0;for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i])&&!strchr("._-",s[i])&&!(pattern&&s[i]=='*'&&i==n-1))return 0;return 1;}
static int match(const char *pattern,const char *text)
{size_t n=strlen(pattern);return n&&pattern[n-1]=='*'?!strncmp(pattern,text,n-1):!strcmp(pattern,text);}
static int deliver(struct mp_services *s,unsigned slot,struct mp_packet *p,int fd)
{if(s->lost[slot]){struct mp_packet gap={.type=MP_APP_EVENT,.a=(int)s->lost[slot]};strcpy(gap.text,"system.events.overflow");if(!s->host.send(s->host.context,slot,&gap,-1))s->lost[slot]=0;}if(s->host.send(s->host.context,slot,p,fd)){s->dropped++;s->lost[slot]++;return -1;}return 0;}
static void reply(struct mp_services *s,unsigned slot,const struct mp_packet *request,int result)
{struct mp_packet p={.type=MP_APP_SERVICE_RESULT,.serial=request->serial,.a=request->a,.b=(int)request->type,.c=result};deliver(s,slot,&p,-1);}
struct mp_services *mp_services_open(struct mp_service_host host,const char *root)
{if(!root||strlen(root)>400)return NULL;struct mp_services *s=calloc(1,sizeof *s);if(!s)return NULL;s->host=host;strcpy(s->root,root);s->notify=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);for(unsigned i=0;i<WATCHES;i++)s->watches[i].wd=-1;return s;}
int mp_services_fd(struct mp_services *s){return s?s->notify:-1;}
void mp_services_close(struct mp_services *s){if(s){if(s->notify>=0)close(s->notify);free(s);}}
static void save_jobs(struct mp_services *s)
{
 char dir[640],path[680],temporary[700];snprintf(dir,sizeof dir,"%s/System",s->root);mkdir(dir,0700);snprintf(path,sizeof path,"%s/app-jobs-v1",dir);snprintf(temporary,sizeof temporary,"%s.tmp",path);int fd=open(temporary,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return;FILE *f=fdopen(fd,"w");if(!f){close(fd);return;}
 for(unsigned i=0;i<JOBS;i++){struct job *j=&s->jobs[i];if(j->owner[0])fprintf(f,"%s %u %u %lld %s\n",j->owner,j->id,j->interval,(long long)j->last,j->expression[0]?j->expression:"-");}int good=!fflush(f)&&!fsync(fd);if(fclose(f))good=0;if(good){rename(temporary,path);int parent=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(parent>=0){fsync(parent);close(parent);}}else unlink(temporary);
}
void mp_services_load(struct mp_services *s)
{
 if(!s||s->loaded)return;
 s->loaded=1;char path[640];snprintf(path,sizeof path,"%s/System/app-jobs-v1",s->root);FILE *f=fopen(path,"r");if(!f)return;
 char line[256];unsigned n=0;while(n<JOBS&&fgets(line,sizeof line,f)){struct job j={0};long long last;int used=0;if(sscanf(line,"%63s %u %u %lld %n",j.owner,&j.id,&j.interval,&last,&used)!=4||!topic(j.owner,0)||!j.id||j.id>255||(j.interval&&(j.interval<60||j.interval>86400)))continue;char *e=line+used;e[strcspn(e,"\r\n")]=0;if(strlen(e)>63)continue;strcpy(j.expression,!strcmp(e,"-")?"":e);if(!j.interval&&mp_cron_parse(j.expression,&j.cron))continue;j.last=last;s->jobs[n++]=j;}fclose(f);
}
static int set_job(struct mp_services *s,const char *owner,unsigned id,unsigned interval,const char *expression,int persist)
{
 if(!owner||!id||id>255||(interval&&(interval<60||interval>86400)))return -1;
 struct mp_cron cron={0};if(expression&&*expression&&mp_cron_parse(expression,&cron))return -1;
 struct job *j=NULL;for(unsigned i=0;i<JOBS;i++)if(s->jobs[i].owner[0]&&!strcmp(s->jobs[i].owner,owner)&&s->jobs[i].id==id){j=&s->jobs[i];break;}if(!j){unsigned owned=0;for(unsigned i=0;i<JOBS;i++)if(!strcmp(s->jobs[i].owner,owner))owned++;if(owned>=8)return -1;}if(!j)for(unsigned i=0;i<JOBS;i++)if(!s->jobs[i].owner[0]){j=&s->jobs[i];break;}if(!j)return -1;
 if(!interval&&(!expression||!*expression)){memset(j,0,sizeof *j);if(persist)save_jobs(s);return 0;}
 if(!strcmp(j->owner,owner)&&j->interval==interval&&!strcmp(j->expression,expression?expression:""))return 0;
 memset(j,0,sizeof *j);snprintf(j->owner,sizeof j->owner,"%s",owner);j->id=id;j->interval=interval;j->last=-1;j->cron=cron;snprintf(j->expression,sizeof j->expression,"%s",expression?expression:"");if(persist)save_jobs(s);return 0;
}
void mp_services_configure(struct mp_services *s,const struct mp_package *p)
{if(!s||!p->background||!(p->permissions&MP_PERMISSION_SCHEDULE))return;if(p->interval)set_job(s,p->id,254,p->interval,NULL,0);if(p->daily<1440){char expression[40];snprintf(expression,sizeof expression,"%u %u * * *",p->daily%60,p->daily/60);set_job(s,p->id,255,0,expression,0);}}
static int scoped_root(struct mp_services *s,unsigned slot,unsigned scope)
{
 const char *owner=s->host.owner(s->host.context,slot);if(!owner||!topic(owner,0)||!strcmp(owner,".")||!strcmp(owner,"..")){errno=EPERM;return -1;}
 char path[640];if(scope==MP_FILE_LIBRARY){if(!(s->host.permissions(s->host.context,slot)&MP_PERMISSION_LIBRARY)){errno=EPERM;return -1;}snprintf(path,sizeof path,"%s" MP_DATA_LIBRARY,s->root);}
 else if(scope==MP_FILE_OWN){snprintf(path,sizeof path,"%s" MP_DATA_APPDATA,s->root);mkdir(path,0700);snprintf(path,sizeof path,"%s" MP_DATA_APPDATA "/%s",s->root,owner);mkdir(path,0700);}else{errno=EINVAL;return -1;}
 return open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}
static int file_relative(const char *path)
{if(!path||!*path||*path=='/'||strlen(path)>MP_SERVICE_PATH_MAX)return 0;const char *p=path;for(;;){const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);if(!n||n>255||(n==1&&p[0]=='.')||(n==2&&!memcmp(p,"..",2)))return 0;for(size_t i=0;i<n;i++)if((unsigned char)p[i]<32||p[i]=='\\')return 0;if(!end)return 1;p=end+1;}}
static int beneath(int root,const char *path,int flags,int create_dirs)
{
 if(!file_relative(path)){close(root);errno=EINVAL;return -1;}char copy[MP_SERVICE_PATH_MAX+1];strcpy(copy,path);char *save,*part=strtok_r(copy,"/",&save);
 while(part){char *next=strtok_r(NULL,"/",&save);if(!next){int fd=openat(root,part,flags|O_NOFOLLOW|O_CLOEXEC,0600);close(root);return fd;}if(create_dirs)mkdirat(root,part,0700);int fd=openat(root,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);close(root);if(fd<0)return -1;root=fd;part=next;}close(root);return -1;
}
static void unwatch(struct mp_services *s,unsigned index)
{int wd=s->watches[index].wd;s->watches[index].wd=-1;for(unsigned i=0;i<WATCHES;i++)if(s->watches[i].wd==wd)return;if(wd>=0)inotify_rm_watch(s->notify,wd);}
void mp_services_detach(struct mp_services *s,unsigned slot)
{if(!s||slot>=MP_SESSION_MAX)return;memset(s->topics[slot],0,sizeof s->topics[slot]);for(unsigned i=0;i<WATCHES;i++)if(s->watches[i].wd>=0&&s->watches[i].slot==slot)unwatch(s,i);}
void mp_services_publish(struct mp_services *s,const char *name,int value)
{
 if(!s||!topic(name,0))return;
 if(!strncmp(name,"system.",7)){unsigned at=16;for(unsigned i=0;i<16;i++)if(!strcmp(s->retained[i].name,name)){at=i;break;}else if(at==16&&!s->retained[i].name[0])at=i;if(at<16){snprintf(s->retained[at].name,64,"%s",name);s->retained[at].value=value;}}struct mp_packet p={.type=MP_APP_EVENT,.a=value};snprintf(p.text,sizeof p.text,"%s",name);
 for(unsigned i=1;i<MP_SESSION_MAX;i++)for(unsigned k=0;k<SUBS;k++)if(s->topics[i][k][0]&&match(s->topics[i][k],name)){deliver(s,i,&p,-1);break;}
 if(s->host.event)s->host.event(s->host.context,name,value);
}
int mp_services_packet(struct mp_services *s,unsigned slot,struct mp_packet *p,size_t bytes)
{
 if(!s||!slot||slot>=MP_SESSION_MAX)return 0;
 if(p->type<MP_APP_SUBSCRIBE||p->type>MP_APP_FILE_OPEN||p->type==MP_APP_EVENT||p->type==MP_APP_TIMER)return 0;
 const char *path=(const char *)p+offsetof(struct mp_packet,text);size_t text_bytes=sizeof p->text;if((p->type==MP_APP_FILE_OPEN||p->type==MP_APP_WATCH)&&p->serial){text_bytes=p->serial;if(text_bytes>MP_SERVICE_PATH_MAX+1||bytes<offsetof(struct mp_packet,text)+text_bytes){reply(s,slot,p,-1);return 1;}}if(!memchr(path,0,text_bytes)){reply(s,slot,p,-1);return 1;}unsigned permission=s->host.permissions(s->host.context,slot);const char *owner=s->host.owner(s->host.context,slot);int result=-1;
 if(p->type==MP_APP_FILE_OPEN&&p->b==MP_FILE_MODULE){
  int error=EINVAL;
  size_t length=strlen(path);
  int key=length>0&&length<=40&&strcmp(path,".")&&strcmp(path,"..")&&strspn(path,"abcdefghijklmnopqrstuvwxyz0123456789-_.")==length;
  if(p->a>0&&(p->c==MP_FILE_READ||p->c==MP_FILE_CANCEL)&&key)
   error=s->host.module?s->host.module(s->host.context,slot,(uint32_t)p->a,path,p->c==MP_FILE_CANCEL):ENOTSUP;
  if(error){struct mp_packet response={.type=MP_APP_FILE_RESULT,.a=p->a,.b=error};deliver(s,slot,&response,-1);}
  return 1;
 }
 if(p->type==MP_APP_SUBSCRIBE||p->type==MP_APP_UNSUBSCRIBE){if((permission&MP_PERMISSION_EVENTS)&&topic(p->text,1)){for(unsigned k=0;k<SUBS;k++)if(!strcmp(s->topics[slot][k],p->text)){s->topics[slot][k][0]=0;result=0;}if(p->type==MP_APP_SUBSCRIBE)for(unsigned k=0;k<SUBS;k++)if(!s->topics[slot][k][0]){strcpy(s->topics[slot][k],p->text);result=0;for(unsigned n=0;n<16;n++)if(s->retained[n].name[0]&&match(p->text,s->retained[n].name)){struct mp_packet snapshot={.type=MP_APP_EVENT,.a=s->retained[n].value,.c=1};strcpy(snapshot.text,s->retained[n].name);deliver(s,slot,&snapshot,-1);}break;}}}
 else if(p->type==MP_APP_PUBLISH){if((permission&MP_PERMISSION_EVENTS)&&owner&&topic(p->text,0)){size_t n=strlen(owner);if(strncmp(p->text,"system.",7)&&!strncmp(p->text,owner,n)&&p->text[n]=='.'&&s->published[slot]++<32){mp_services_publish(s,p->text,p->a);result=0;}}}
 else if(p->type==MP_APP_CRON||p->type==MP_APP_INTERVAL){if(permission&MP_PERMISSION_SCHEDULE)result=set_job(s,owner,(unsigned)p->a,p->type==MP_APP_INTERVAL?(unsigned)p->b:0,p->type==MP_APP_CRON?p->text:NULL,1);}
 else if(p->type==MP_APP_UNWATCH){for(unsigned i=0;i<WATCHES;i++)if(s->watches[i].wd>=0&&s->watches[i].slot==slot&&s->watches[i].id==(unsigned)p->a){unwatch(s,i);result=0;}}
 else if(p->type==MP_APP_WATCH){if((permission&MP_PERMISSION_WATCH)&&p->a>0&&p->a<=255&&s->notify>=0){unsigned owned=0;for(unsigned i=0;i<WATCHES;i++)if(s->watches[i].wd>=0&&s->watches[i].slot==slot&&s->watches[i].id!=(unsigned)p->a)owned++;if(owned>=4){reply(s,slot,p,-1);return 1;}unsigned at=WATCHES;for(unsigned i=0;i<WATCHES;i++){if(s->watches[i].wd>=0&&s->watches[i].slot==slot&&s->watches[i].id==(unsigned)p->a){unwatch(s,i);at=i;break;}if(at==WATCHES&&s->watches[i].wd<0)at=i;}int root=scoped_root(s,slot,(unsigned)p->b);int fd=root<0?-1:!strcmp(path,".")?root:beneath(root,path,O_RDONLY|O_NONBLOCK,0);if(fd>=0){char path[64];snprintf(path,sizeof path,"/proc/self/fd/%d",fd);int wd=at==WATCHES?-1:inotify_add_watch(s->notify,path,IN_CLOSE_WRITE|IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|IN_ATTRIB|IN_DELETE_SELF|IN_MOVE_SELF|IN_MASK_ADD);close(fd);if(wd>=0){s->watches[at]=(struct watch){wd,slot,(unsigned)p->a};result=0;}}}}
 else if(p->type==MP_APP_FILE_OPEN){int writing=p->c==MP_FILE_WRITE||p->c==MP_FILE_APPEND,listing=p->c==MP_FILE_LIST,fd=-1;errno=EINVAL;if((p->c==MP_FILE_READ||writing||listing)&&(!writing||p->b==MP_FILE_OWN)){int root=scoped_root(s,slot,(unsigned)p->b);if(root>=0)fd=listing&&!strcmp(path,".")?root:beneath(root,path,writing?O_WRONLY|O_CREAT|(p->c==MP_FILE_APPEND?O_APPEND:O_TRUNC):O_RDONLY|O_NONBLOCK|(listing?O_DIRECTORY:0),writing);}struct stat st;if(fd>=0&&(fstat(fd,&st)||(listing?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode)))){close(fd);fd=-1;errno=EINVAL;}struct mp_packet response={.type=MP_APP_FILE_RESULT,.a=p->a,.b=fd<0?errno:0};deliver(s,slot,&response,fd);if(fd>=0)close(fd);return 1;}
 reply(s,slot,p,result);return 1;
}
void mp_services_tick(struct mp_services *s,uint64_t now,time_t wall)
{
 if(!s)return;
 for(unsigned i=1;i<MP_SESSION_MAX;i++)if(now>=s->period[i]+1000){s->period[i]=now;s->published[i]=0;}
 char buffer[8192] __attribute__((aligned(8)));ssize_t bytes;
 for(unsigned turn=0;turn<4&&s->notify>=0&&(bytes=read(s->notify,buffer,sizeof buffer))>0;turn++)for(size_t at=0;at+sizeof(struct inotify_event)<=(size_t)bytes;){struct inotify_event *e=(struct inotify_event *)(buffer+at);size_t n=sizeof *e+e->len;if(n>(size_t)bytes-at)break;at+=n;
  for(unsigned i=0;i<WATCHES;i++)if(s->watches[i].wd>=0&&(e->wd==s->watches[i].wd||(e->mask&IN_Q_OVERFLOW))){struct mp_packet p={.type=MP_APP_EVENT,.a=(int)s->watches[i].id,.b=(int)e->mask};snprintf(p.text,sizeof p.text,"%s",(e->mask&IN_Q_OVERFLOW)||(e->len&&strlen(e->name)>=sizeof p.text)?"system.watch.overflow":e->len?e->name:"");deliver(s,s->watches[i].slot,&p,-1);if(e->mask&IN_IGNORED)s->watches[i].wd=-1;}
 }
 struct tm local;int valid=wall>=1577836800&&localtime_r(&wall,&local);int dirty=0;
 for(unsigned i=0;i<JOBS;i++){
  struct job *j=&s->jobs[i];if(!j->owner[0])continue;int due=0;
  if(j->interval){if(!j->due)j->due=now+(uint64_t)j->interval*1000;if(now>=j->due){due=1;j->due=now+(uint64_t)j->interval*1000;}}
  else if(valid&&wall/60>j->last&&mp_cron_matches(&j->cron,&local)){j->last=wall/60;dirty=1;due=1;}
  if(due){int slot=s->host.launch(s->host.context,j->owner);if(slot>0){struct mp_packet p={.type=MP_APP_TIMER,.a=(int)j->id};deliver(s,(unsigned)slot,&p,-1);}}
 }if(dirty)save_jobs(s);
}
unsigned mp_services_dropped(const struct mp_services *s){return s?s->dropped:0;}
