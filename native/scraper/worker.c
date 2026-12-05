/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include "../home-layout.h"
#include "../theme.h"
#include "../sdk/include/minpocket-worker.h"
#include <png.h>
#include <ctype.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdarg.h>
#include <ucontext.h>
static int diagnostic_fd=-1;
static pthread_mutex_t diagnostic_mutex=PTHREAD_MUTEX_INITIALIZER;
static _Thread_local unsigned char fatal_stack[32768];
static void log_event(const char *format,...){
 if(diagnostic_fd<0)return;char line[512];struct timespec now;clock_gettime(CLOCK_REALTIME,&now);
 int at=snprintf(line,sizeof line,"%lld ",(long long)now.tv_sec);va_list args;va_start(args,format);int n=vsnprintf(line+at,sizeof line-(size_t)at,format,args);va_end(args);if(n<0)return;
 size_t bytes=(size_t)at+(size_t)n;if(bytes>=sizeof line-1)bytes=sizeof line-2;line[bytes++]='\n';
 pthread_mutex_lock(&diagnostic_mutex);ssize_t ignored=write(diagnostic_fd,line,bytes);(void)ignored;pthread_mutex_unlock(&diagnostic_mutex);
}
static unsigned fatal_number(char *out,unsigned at,unsigned long long value){
 static const char digits[]="0123456789abcdef";char reversed[16];unsigned n=0;do{reversed[n++]=digits[value&15];value>>=4;}while(value&&n<sizeof reversed);while(n)out[at++]=reversed[--n];return at;
}
static void fatal_signal(int sig,siginfo_t *info,void *context){
 (void)info;(void)context;char line[160]="worker-fatal signal=0x";unsigned n=sizeof "worker-fatal signal=0x"-1;n=fatal_number(line,n,(unsigned)sig);
#if defined(__aarch64__)
 ucontext_t *state=context;const char pc[]=" pc=0x",sp[]=" sp=0x";memcpy(line+n,pc,sizeof pc-1);n+=sizeof pc-1;n=fatal_number(line,n,state->uc_mcontext.pc);memcpy(line+n,sp,sizeof sp-1);n+=sizeof sp-1;n=fatal_number(line,n,state->uc_mcontext.sp);
#endif
 line[n++]='\n';if(diagnostic_fd>=0){ssize_t ignored=write(diagnostic_fd,line,n);(void)ignored;}_exit(128+sig);
}
static void diagnostic_stack(void){stack_t alt={.ss_sp=fatal_stack,.ss_size=sizeof fatal_stack};if(sigaltstack(&alt,NULL))log_event("alternate-signal-stack failed errno=%d",errno);}
static void diagnostics_start(void){
 const char *path=SS_ROOT MP_DATA_DIAGNOSTICS "/screenscraper.log";struct stat st;
 if(!lstat(path,&st)&&S_ISREG(st.st_mode)&&st.st_size>512*1024)(void)rename(path,SS_ROOT MP_DATA_DIAGNOSTICS "/screenscraper.log.1");
 diagnostic_fd=open(path,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0600);
 diagnostic_stack();struct sigaction action={.sa_sigaction=fatal_signal,.sa_flags=SA_SIGINFO|SA_ONSTACK};sigemptyset(&action.sa_mask);
 const int signals[]={SIGSEGV,SIGBUS,SIGILL,SIGABRT,SIGFPE};for(unsigned i=0;i<sizeof signals/sizeof *signals;i++)(void)sigaction(signals[i],&action,NULL);
 log_event("worker-start protocol=%u pid=%ld",MP_SCRAPER_VERSION,(long)getpid());
}
void ss_message(struct ss_context *c,const char *title,const char *stage,const char *message){if(stage&&*stage)log_event("stage=%s",stage);if(c->failure[0])log_event("failure=%s message=%s",c->failure,message?message:""); /* after a failed request only */pthread_mutex_lock(&c->mutex);if(title)snprintf(c->status.title,sizeof c->status.title,"%s",title);if(stage)snprintf(c->status.stage,sizeof c->status.stage,"%s",stage);if(message)snprintf(c->status.message,sizeof c->status.message,"%s",message);pthread_mutex_unlock(&c->mutex);}
int ss_checkpoint(struct ss_context *c){pthread_mutex_lock(&c->mutex);while(atomic_load(&c->paused)&&!atomic_load(&c->cancel)&&!atomic_load(&c->quit))pthread_cond_wait(&c->condition,&c->mutex);int stop=atomic_load(&c->cancel)||atomic_load(&c->quit);pthread_mutex_unlock(&c->mutex);return stop?-1:0;}
static void state(struct ss_context *c,unsigned value){log_event("state=%u",value);pthread_mutex_lock(&c->mutex);c->status.state=value;pthread_mutex_unlock(&c->mutex);}
static json_object *parse(const struct ss_buffer *b){const char *data=(char *)b->data;size_t size=b->size;if(size>=3&&(unsigned char)data[0]==0xef&&(unsigned char)data[1]==0xbb&&(unsigned char)data[2]==0xbf){data+=3;size-=3;}struct json_tokener *tok=json_tokener_new_ex(32);if(!tok)return NULL;json_object *o=json_tokener_parse_ex(tok,data,(int)size);if(json_tokener_get_error(tok)!=json_tokener_success){if(o)json_object_put(o);o=NULL;}json_tokener_free(tok);return o;}
/* T111: ScreenScraper can list a region as an alias of another (Mega Man X2: sstitle "us" has the crc of "wor" and
 * its url asks for media=sstitle(wor); media=sstitle(us) answers NOMEDIA). The listed url's media parameter is
 * what to request; clean() keeps it as "media" (the url itself carries credentials and is cut at '?'). */
static int media_from_url(const char *url,char out[96]){
 const char *p=url?strstr(url,"?media="):NULL;if(!p&&url)p=strstr(url,"&media=");if(!p)return 0;p+=7;size_t n=0;
 while(*p&&*p!='&'&&n<95){char ch=*p++;if(ch=='%'&&p[0]&&p[1]){char hex[3]={p[0],p[1],0};char *end;long v=strtol(hex,&end,16);if(*end)return 0;ch=(char)v;p+=2;}else if(ch=='+')ch=' ';
  if(!((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_'||ch=='('||ch==')'))return 0;out[n++]=ch;}
 if(*p&&*p!='&')return 0;out[n]=0;return n>0;
}
static void media_parameter(json_object *entry,const char *type,const char *region,char out[96]){
 char listed[96];const char *stored=ss_string(entry,"media");size_t t=strlen(type);
 if(*stored&&strlen(stored)<96)snprintf(listed,sizeof listed,"%s",stored);else if(!media_from_url(ss_string(entry,"url"),listed))listed[0]=0;
 if(listed[0]&&!strncmp(listed,type,t)&&(listed[t]==0||listed[t]=='(')&&strspn(listed,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_()")==strlen(listed)){snprintf(out,96,"%s",listed);return;}
 snprintf(out,96,"%s%s%s%s",type,*region?"(":"",region,*region?")":"");
}
static json_object *clean(json_object *o,unsigned depth){
 if(!o||depth>32)return NULL;
 enum json_type type=json_object_get_type(o);
 if(type==json_type_object){json_object *copy=json_object_new_object();char listed[96];if(!ss_field(o,"media")&&media_from_url(ss_string(o,"url"),listed))json_object_object_add(copy,"media",json_object_new_string(listed));json_object_object_foreach(o,key,value){if(!strcasecmp(key,"devid")||!strcasecmp(key,"devpassword")||!strcasecmp(key,"ssid")||!strcasecmp(key,"sspassword")||!strcasecmp(key,"devdebugpassword"))continue;json_object *v=clean(value,depth+1);if(v)json_object_object_add(copy,key,v);}return copy;}
 if(type==json_type_array){json_object *copy=json_object_new_array();for(size_t i=0;i<json_object_array_length(o);i++)json_object_array_add(copy,clean(json_object_array_get_idx(o,i),depth+1));return copy;}
 if(type==json_type_string){const char *s=json_object_get_string(o);if(!strncmp(s,"http://",7)||!strncmp(s,"https://",8)){const char *q=strchr(s,'?');return q?json_object_new_string_len(s,(int)(q-s)):json_object_get(o);}if(strstr(s,"devpassword=")||strstr(s,"sspassword=")||strstr(s,"devdebugpassword="))return json_object_new_string("Private request omitted");}
 return json_object_get(o);
}
static const char *localized(json_object *array,const char *key,const char *preferred){
 if(!array||json_object_get_type(array)!=json_type_array)return "";const char *fallback="";
 for(size_t i=0;i<json_object_array_length(array);i++){json_object *item=json_object_array_get_idx(array,i);const char *value=ss_string(item,"text");if(!*fallback&&*value)fallback=value;if(!strcmp(ss_string(item,key),preferred)&&*value)return value;}
 return fallback;
}
static unsigned system_for(const struct mp_disk_game *g){return ss_system_for(g);}
static void fingerprint(const struct mp_disk_game *g,char out[128]){struct stat st;if(g->rom[0]){int fd=ss_safe_rom(g->rom);if(fd>=0&&!fstat(fd,&st)){snprintf(out,128,"%llu:%lld:%ld",(unsigned long long)st.st_size,(long long)st.st_mtim.tv_sec,st.st_mtim.tv_nsec);close(fd);return;}if(fd>=0)close(fd);snprintf(out,128,"missing");}else snprintf(out,128,"provider-id");}
static int request_retry(struct ss_context *c,const char *endpoint,const char *query,struct ss_buffer *b,unsigned limit){
 if(c->offline_only){memset(b,0,sizeof *b);return -4;}
 for(unsigned attempt=0;attempt<=c->options.retries;attempt++){
  if(ss_checkpoint(c))return -3;

  int code=ss_fetch(c,endpoint,query,NULL,limit,b);++c->used_day;
  if(code==200||code==404)return code;
  free(b->data);memset(b,0,sizeof *b);
  if(code==-3){if(ss_checkpoint(c))return -3;attempt--;continue;}
  if(code==429||code==430||code==431){c->quota_until=code==429?time(NULL)+60:(time(NULL)/86400+1)*86400;atomic_store(&c->paused,1);state(c,MP_SCRAPE_PAUSED);ss_message(c,NULL,code==429?"Service rate limit":"Daily quota reached","Scraping paused. Resume when the limit resets.");if(ss_checkpoint(c))return -3;attempt--;continue;}
  if(code==401||code==403||code==426||code==-2){ss_message(c,NULL,"Scraping stopped","ScreenScraper rejected this account or application.");return code;}
  ss_message(c,NULL,"Connection interrupted","Retrying the current download...");
  for(unsigned i=0;i<c->options.retry_seconds*10;i++){if(ss_checkpoint(c))return -3;usleep(100000);}
 }
 return -1;
}
#define SS_MEDIA_CANDIDATES 16
/* Every listed file of one media type, best region first (preferred, wor, eu, others; listing order within a rank).
 * ScreenScraper lists some regions it cannot serve (Mega Man X2 "sstitle(us)" answers 200 with a text body), so a
 * download falls back to the next candidate instead of failing the game. */
static unsigned media_candidates(json_object *game,const char *type,const char *preferred,int fallback,json_object *out[SS_MEDIA_CANDIDATES]){
 json_object *array=ss_field(game,"medias");unsigned n=0;if(!array||json_object_get_type(array)!=json_type_array)return 0;
 for(unsigned rank=0;rank<4;rank++){if(!fallback&&rank>0)break;
  for(size_t i=0;i<json_object_array_length(array)&&n<SS_MEDIA_CANDIDATES;i++){json_object *item=json_object_array_get_idx(array,i);if(strcmp(ss_string(item,"type"),type))continue;const char *region=ss_string(item,"region"),*format=ss_string(item,"format");if(strcmp(format,"png")&&strcmp(format,"jpg")&&strcmp(format,"jpeg")&&strcmp(format,"mp4"))continue;unsigned r=!strcmp(region,preferred)?0:!strcmp(region,"wor")?1:!strcmp(region,"eu")?2:3;if(r==rank)out[n++]=item;}
 }
 return n;
}
static json_object *media_choice_for(json_object *game,const char *type,const char *preferred,int fallback){
 json_object *list[SS_MEDIA_CANDIDATES];return media_candidates(game,type,preferred,fallback,list)?list[0]:NULL;
}
static json_object *media_choice(json_object *game,const char *type){return media_choice_for(game,type,"us",1);}
static int cached_media(json_object *media,const char *type,const char *directory,char result[1024]){
 const char *region=ss_string(media,"region");if(strlen(region)>8||strspn(region,"abcdefghijklmnopqrstuvwxyz0123456789")!=strlen(region))return -1;
 /* Reuse only complete original image files from the same provider record. */
 const char *extensions[]={"png","jpg","mp4"};
 for(unsigned i=0;i<3;i++){
  snprintf(result,1024,"%s/%s-%s.%s",directory,type,*region?region:"default",extensions[i]);
  int fd=open(result,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd>=0){unsigned char header[8];struct stat st;ssize_t n=read(fd,header,sizeof header);int valid=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>8&&st.st_size<=64*1024*1024&&((n==8&&!memcmp(header,"\x89PNG\r\n\x1a\n",8))||(n>=2&&header[0]==0xff&&header[1]==0xd8)||(n==8&&!memcmp(header+4,"ftyp",4)));close(fd);if(valid)return 0;}
 }
 result[0]=0;return 1;
}
/* 0: one listed file of this type is on the card (result), 1: none (or none listed). */
static int cached_any(json_object *game,const char *type,const char *preferred,int fallback,const char *directory,char result[1024]){
 json_object *list[SS_MEDIA_CANDIDATES];unsigned n=media_candidates(game,type,preferred,fallback,list);
 for(unsigned i=0;i<n;i++)if(!cached_media(list[i],type,directory,result))return 0;
 result[0]=0;return 1;
}
static int cached_assets(const struct mp_disk_game *disk){
 char path[1024];const char *roles[]={"card","background"};for(unsigned i=0;i<2;i++){snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Assets/%s.%s.mps",disk->asset,roles[i]);if(access(path,R_OK))return 0;}return 1;
}
static int local_game(const struct mp_disk_game *disk){
 char path[1024],mark[128];fingerprint(disk,mark);snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Metadata/%s.json",disk->id);json_object *saved=ss_json_file(path,3*1024*1024);
 int ok=saved&&ss_number(saved,"complete")&&!strcmp(ss_string(saved,"fingerprint"),mark);
 if(ok&&ss_number(saved,"asset_version")==3&&cached_assets(disk)){json_object_put(saved);return 1;}
 json_object *game=ss_field(saved,"jeu");ok=ok&&game;char directory[256];snprintf(directory,sizeof directory,SS_ROOT MP_DATA_LIBRARY "/Media/%s",disk->id);
 const char *types[]={"box-2D","ss","fanart"};for(unsigned i=0;i<3&&ok;i++)if(media_choice(game,types[i])&&cached_any(game,types[i],"us",1,directory,path))ok=0;
 if(saved)json_object_put(saved);return ok;
}
enum {SS_VIDEO,SS_SCREENSHOT,SS_TITLE_IMAGE,SS_COVER,SS_BACK_COVER,SS_FANART,SS_MEDIA_COUNT};
static const struct {const char *type,*key;unsigned bit;} media_types[]={
 {"video-normalized","video",MP_SS_VIDEOS},{"ss","screenshot",MP_SS_SCREENSHOTS},
 {"sstitle","title_image",MP_SS_TITLE_IMAGES},{"box-2D","cover",MP_SS_COVERS},
 {"box-2D-back","back_cover",MP_SS_BACK_COVERS},{"fanart","fanart",MP_SS_FANART}
};
static const char *background_original(char originals[SS_MEDIA_COUNT][1024],const char **kind){
 const unsigned preference[]={SS_FANART,SS_TITLE_IMAGE,SS_COVER};
 for(unsigned i=0;i<sizeof preference/sizeof *preference;i++)if(originals[preference[i]][0]){*kind=media_types[preference[i]].type;return originals[preference[i]];}
 *kind="none";return "";
}
static int current_cached(struct ss_context *c,const struct mp_disk_game *disk){
 char path[1024],mark[128];fingerprint(disk,mark);snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Metadata/%s.json",disk->id);json_object *record=ss_json_file(path,3*1024*1024);
 unsigned mask=(unsigned)ss_number(record,"content");
 if(record&&!ss_field(record,"content")&&local_game(disk))mask=MP_SS_NAMES|MP_SS_DETAILS|MP_SS_SCREENSHOTS|MP_SS_COVERS;
 int ready=record&&ss_number(record,"complete")&&!strcmp(ss_string(record,"fingerprint"),mark)&&((mask&c->options.content)==c->options.content);
 if(ready&&(c->options.content&MP_SS_ART_CONTENT)&&(ss_number(record,"artwork_policy")!=2||(disk->asset[0]&&!cached_assets(disk))))ready=0;
 if(record)json_object_put(record);return ready;
}
static int can_work_offline(struct ss_context *c,const struct mp_disk_game *disk){
 if(c->options.replace)return 0;if(current_cached(c,disk))return 1;
 char path[1024],mark[128],directory[1024];fingerprint(disk,mark);snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Metadata/%s.json",disk->id);json_object *record=ss_json_file(path,3*1024*1024),*game=ss_field(record,"jeu");
 int ready=game&&!strcmp(ss_string(record,"fingerprint"),mark);
 snprintf(directory,sizeof directory,SS_ROOT MP_DATA_LIBRARY "/Media/%s",disk->id);
 for(unsigned i=0;i<SS_MEDIA_COUNT&&ready;i++)if(c->options.content&media_types[i].bit){if(media_choice_for(game,media_types[i].type,ss_region(c),c->options.fallback_regions)&&cached_any(game,media_types[i].type,ss_region(c),c->options.fallback_regions,directory,path))ready=0;}
 if(record)json_object_put(record);return ready;
}
static void media_log(struct ss_context *c,const char *type,const char *region,int code,const struct ss_buffer *b,const char *outcome){
 char head[41];size_t n=0;for(size_t i=0;b&&b->data&&i<b->size&&n<sizeof head-1;i++){unsigned char ch=(unsigned char)b->data[i];head[n++]=ch>=32&&ch<127&&ch!='"'?(char)ch:'.';}head[n]=0;
 log_event("media type=%s region=%s code=%d bytes=%zu%s%s%s%s%s -> %s",type,*region?region:"-",code,b?b->size:0,n?" head=\"":"",head,n?"\"":"",c->failure[0]?" failure=":"",c->failure,outcome);
}
static int media_download(struct ss_context *c,json_object *game,unsigned gameid,unsigned system,const char *type,const char *directory,char result[1024]){
 json_object *list[SS_MEDIA_CANDIDATES];unsigned n=media_candidates(game,type,ss_region(c),c->options.fallback_regions,list);if(!n)return 1;
 if(!c->options.replace&&!cached_any(game,type,ss_region(c),c->options.fallback_regions,directory,result))return 0;
 for(unsigned i=0;i<n;i++){
  const char *region=ss_string(list[i],"region");if(strlen(region)>8||strspn(region,"abcdefghijklmnopqrstuvwxyz0123456789")!=strlen(region))continue;
  char parameter[96];media_parameter(list[i],type,region,parameter);char *escaped=curl_easy_escape(NULL,parameter,0);if(!escaped)return -1;char query[512];snprintf(query,sizeof query,"systemeid=%u&jeuid=%u&media=%s",system,gameid,escaped);curl_free(escaped);
  struct ss_buffer bytes={0};c->failure[0]=0;int code=request_retry(c,"mediaJeu.php",query,&bytes,!strcmp(type,"video-normalized")?64*1024*1024:16*1024*1024);
  if(code==-3){free(bytes.data);return -3;}
  if(code!=200&&code!=404){int rc=(code==401||code==403||code==426||code==-2)?-2:-1;media_log(c,type,region,code,&bytes,"failed");free(bytes.data);return rc;}
  int png=code==200&&bytes.size>=8&&!memcmp(bytes.data,"\x89PNG\r\n\x1a\n",8),jpeg=code==200&&bytes.size>2&&bytes.data[0]==0xff&&bytes.data[1]==0xd8;
  int mp4=code==200&&bytes.size>=8&&!memcmp(bytes.data+4,"ftyp",4)&&!strcmp(type,"video-normalized");
  /* 404 or a 200 text answer (for example NOMEDIA): this region is not served, try the next listed one. */
  if(!png&&!jpeg&&!mp4){media_log(c,type,region,code,&bytes,i+1<n?"unavailable, next region":"unavailable");free(bytes.data);continue;}
  snprintf(result,1024,"%s/%s-%s.%s",directory,type,*region?region:"default",png?"png":mp4?"mp4":"jpg");int rc=ss_atomic(result,bytes.data,bytes.size);free(bytes.data);if(rc)result[0]=0;return rc;
 }
 result[0]=0;return 1;
}
static void phase(struct ss_context *c,unsigned value){pthread_mutex_lock(&c->mutex);if(c->status.total)c->status.percent=(c->status.done*100+value)/c->status.total;pthread_mutex_unlock(&c->mutex);}
static int prepare_image(struct ss_context *c,const char *source,const char *target,char identity[65],int background){
 if(ss_checkpoint(c))return -3;int fd=open(source,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;struct stat st;if(fstat(fd,&st)||st.st_size<=0||st.st_size>16*1024*1024){close(fd);return -1;}void *data=malloc((size_t)st.st_size);if(!data){close(fd);return -1;}size_t done=0;while(done<(size_t)st.st_size){ssize_t n=read(fd,(char *)data+done,(size_t)st.st_size-done);if(n<0&&errno==EINTR)continue;if(n<=0)break;done+=(size_t)n;}close(fd);int rc=done==(size_t)st.st_size?ss_image_scaled(data,done,target,identity,background?1600:mp_home_layout_default.card_width*mp_home_layout_default.focus_percent/100,background?1200:mp_home_layout_default.card_height*mp_home_layout_default.focus_percent/100):-1;free(data);
 if(!rc&&ss_checkpoint(c))return -3;if(!rc){ss_message(c,NULL,background?"Preparing screen background":"Preparing carousel artwork","Optimizing artwork for the MP1 screen.");rc=ss_prepare(target,identity,background);}return rc;
}
static int prepared_identity(const char *path,char identity[65]){
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return -1;struct stat st;struct mp_art_header h;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<(off_t)sizeof h||st.st_size>8*1024*1024||read(fd,&h,sizeof h)!=(ssize_t)sizeof h){close(fd);return -1;}
 int rgb=!memcmp(h.magic,"MPART2\0",8),indexed=!memcmp(h.magic,"MPART1\0",8);size_t expected=(size_t)h.width*h.height*(rgb?4:1)+(indexed?1024:0);
 if((!rgb&&!indexed)||!h.width||!h.height||h.width>1600||h.height>1200||h.bytes!=expected||st.st_size!=(off_t)(sizeof h+expected)){close(fd);return -1;}
 for(unsigned i=0;i<64;i++)if(!isxdigit((unsigned char)h.identity[i])){close(fd);return -1;}
 unsigned char *body=malloc(expected);if(!body){close(fd);return -1;}size_t n=0;while(n<expected){ssize_t got=read(fd,body+n,expected-n);if(got<0&&errno==EINTR)continue;if(got<=0)break;n+=(size_t)got;}close(fd);int ok=n==expected&&ss_crc32(body,expected)==h.crc;free(body);if(!ok)return -1;
 memcpy(identity,h.identity,64);identity[64]=0;return 0;
}
static int retained_asset(const struct mp_disk_game *disk,const char *role,char path[1024],char identity[65]){
 if(!disk->asset[0])return -1;snprintf(path,1024,SS_ROOT MP_DATA_LIBRARY "/Assets/%s.%s.mps",disk->asset,role);return prepared_identity(path,identity);
}
static int publish_prepared(const char *source,const char *asset,const char *role){
 char target[1024];snprintf(target,sizeof target,SS_ROOT MP_DATA_LIBRARY "/Assets/%s.%s.mps",asset,role);if(!link(source,target)||errno==EEXIST)return 0;
 int fd=open(source,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);struct stat st;if(fd<0)return -1;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||st.st_size>8*1024*1024){close(fd);return -1;}
 size_t bytes=(size_t)st.st_size;void *data=malloc(bytes);if(!data){close(fd);return -1;}size_t n=0;while(n<bytes){ssize_t got=read(fd,(char *)data+n,bytes-n);if(got<0&&errno==EINTR)continue;if(got<=0)break;n+=(size_t)got;}close(fd);int rc=n==bytes?ss_atomic(target,data,bytes):-1;free(data);return rc;
}
static int plain_background(const char *target,char identity[65]){
 uint32_t color=mp_theme_default.status.box.background;unsigned char pixel[]={color>>16&255,color>>8&255,color&255,255},png[128];png_alloc_size_t size=sizeof png;
 png_image image={.version=PNG_IMAGE_VERSION,.width=1,.height=1,.format=PNG_FORMAT_RGBA};
 if(!png_image_write_to_memory(&image,png,&size,0,pixel,0,NULL)||ss_image(png,size,target,identity))return -1;return ss_prepare(target,identity,1);
}
static int process_game(struct ss_context *c,struct mp_disk_game *disk){
 log_event("game-start id=%s offline=%d",disk->id,c->offline_only);
 char metadata_path[1024],directory[256],mark[128];fingerprint(disk,mark);snprintf(metadata_path,sizeof metadata_path,SS_ROOT MP_DATA_LIBRARY "/Metadata/%s.json",disk->id);json_object *saved=ss_json_file(metadata_path,3*1024*1024);
 unsigned gameid=(unsigned)ss_number(saved,"gameid"),system=(unsigned)ss_number(saved,"systemid");if(!system)system=system_for(disk);
 if(!c->options.replace&&current_cached(c,disk)){if(saved)json_object_put(saved);return 1;}
 if(!gameid&&!disk->rom[0]){if(saved)json_object_put(saved);return -1;}
 if(!system){if(saved)json_object_put(saved);return -1;}
 phase(c,5);ss_message(c,disk->title,"Fetching game information","Looking up the game on ScreenScraper.");json_object *game=saved?ss_field(saved,"jeu"):NULL;int reused=!c->options.replace&&game&&(!disk->rom[0]||!strcmp(ss_string(saved,"fingerprint"),mark));
 json_object *response=NULL;struct ss_buffer bytes={0};
 if(reused)game=json_object_get(game);
 else{
  int code=ss_game_request(c,disk,gameid,system,&bytes);
  if(code!=200){free(bytes.data);if(saved)json_object_put(saved);if(code==-3){if(ss_checkpoint(c))return -3;return 2;}if(code==429||code==430||code==431){c->quota_until=code==429?time(NULL)+60:(time(NULL)/86400+1)*86400;atomic_store(&c->paused,1);state(c,MP_SCRAPE_PAUSED);ss_message(c,NULL,"ScreenScraper limit reached","Resume after the service limit resets.");if(ss_checkpoint(c))return -3;return 2;}if(code==401||code==403||code==426||code==-2)return -2;if(code==-1){atomic_store(&c->paused,1);state(c,MP_SCRAPE_PAUSED);ss_message(c,NULL,"Connection interrupted","Check Wi-Fi, then resume scraping.");if(ss_checkpoint(c))return -3;return 2;}return -1;}
  ++c->used_day;response=parse(&bytes);free(bytes.data);game=ss_field(ss_field(response,"response"),"jeu");if(game)json_object_get(game);
 }
 json_object *record=saved&&reused?clean(saved,0):json_object_new_object();
 if(saved)json_object_put(saved);if(response)json_object_put(response);
 if(!game||!ss_number(game,"id")){if(game)json_object_put(game);json_object_put(record);return -1;}gameid=(unsigned)ss_number(game,"id");unsigned returned_system=(unsigned)ss_number(ss_field(game,"systeme"),"id");if(returned_system&&returned_system!=system){json_object_put(game);json_object_put(record);return -1;}
 json_object_object_add(record,"complete",json_object_new_int(0));json_object_object_add(record,"provider",json_object_new_string("ScreenScraper"));json_object_object_add(record,"gameid",json_object_new_int64(gameid));json_object_object_add(record,"systemid",json_object_new_int64(system));json_object_object_add(record,"fingerprint",json_object_new_string(mark));json_object_object_add(record,"jeu",clean(game,0));
 const char *json=json_object_to_json_string_ext(record,JSON_C_TO_STRING_PRETTY);if(ss_atomic(metadata_path,json,strlen(json))){json_object_put(game);json_object_put(record);return -1;}
 snprintf(directory,sizeof directory,SS_ROOT MP_DATA_LIBRARY "/Media/%s",disk->id);if(ss_mkdir(directory)){json_object_put(game);json_object_put(record);return -1;}
 phase(c,15);ss_message(c,NULL,"Downloading content","");char cover[1024]={0},card[1024]={0},background[1024]={0};
 char originals[SS_MEDIA_COUNT][1024]={{0}};int media_error=0;
 for(unsigned i=0;i<SS_MEDIA_COUNT;i++)if(c->options.content&media_types[i].bit){
  int m=media_download(c,game,gameid,system,media_types[i].type,directory,originals[i]);
  if(m==-2||m==-3){json_object_put(record);json_object_put(game);return m;}if(m<0)media_error=1;
 }
 /* Disabled download choices do not discard originals already on the card. */
 for(unsigned i=0;i<SS_MEDIA_COUNT;i++)if(!originals[i][0])(void)cached_any(game,media_types[i].type,ss_region(c),c->options.fallback_regions,directory,originals[i]);
 const char *background_kind;snprintf(background,sizeof background,"%s",background_original(originals,&background_kind));
 snprintf(cover,sizeof cover,"%s",originals[SS_COVER]);
 json_object *previous_files=ss_field(record,"media_files");
 int changed=strcmp(background,ss_string(previous_files,"background"))||strcmp(originals[SS_SCREENSHOT],ss_string(previous_files,"screenshot"));
 int artwork=(c->options.content&MP_SS_ART_CONTENT)&&(background[0]||originals[SS_SCREENSHOT][0]||cover[0]||disk->asset[0])&&(c->options.replace||!disk->asset[0]||!cached_assets(disk)||ss_number(record,"artwork_policy")!=2||changed);
 char card_file[1024],bg_file[1024],card_id[65]={0},bg_id[65]={0};snprintf(card_file,sizeof card_file,"%s/card.mps",directory);snprintf(bg_file,sizeof bg_file,"%s/background.mps",directory);
 /* A download that failed (network, server error) leaves the game incomplete so the next job retries it, but the
  * files and text already here are still published: one missing image must not hide the rest (Mega Man X2). */
 int rc=0;
 if(!rc&&artwork){
  char retained[1024];
  if(originals[SS_SCREENSHOT][0])snprintf(card,sizeof card,"%s",originals[SS_SCREENSHOT]);
  else if(!retained_asset(disk,"card",retained,card_id))snprintf(card_file,sizeof card_file,"%s",retained);
  else snprintf(card,sizeof card,"%s",cover[0]?cover:background);
  phase(c,60);log_event("artwork-carousel begin");if(card[0])rc=prepare_image(c,card,card_file,card_id,0);
  if(!rc&&!card_id[0])rc=-1;
  if(!rc){phase(c,75);log_event("artwork-background begin");rc=background[0]?prepare_image(c,background,bg_file,bg_id,1):plain_background(bg_file,bg_id);}
  if(!rc){char asset[80];snprintf(asset,sizeof asset,"ss3-%.30s%.30s",card_id,bg_id);rc=publish_prepared(card_file,asset,"card");if(!rc)rc=publish_prepared(bg_file,asset,"background");if(!rc)snprintf(disk->asset,sizeof disk->asset,"%s",asset);}
 }
 if(c->options.content&MP_SS_ART_CONTENT){json_object_object_add(record,"artwork_policy",json_object_new_int(2));json_object_object_add(record,"background_type",json_object_new_string(background_kind));}
 if(!rc){
  const char *title=localized(ss_field(game,"noms"),"region",ss_region(c));
  if((c->options.content&MP_SS_NAMES)&&*title&&(c->options.replace||!disk->title[0]))snprintf(disk->title,sizeof disk->title,"%s",title);
  const char *description=localized(ss_field(game,"synopsis"),"langue",ss_language(c));
  if((c->options.content&MP_SS_DETAILS)&&*description&&(c->options.replace||!disk->description[0]))snprintf(disk->description,sizeof disk->description,"%s",description);
  if((c->options.content&MP_SS_DETAILS)&&(c->options.replace||!strstr(disk->metadata," / "))){
   const char *date=localized(ss_field(game,"dates"),"region",ss_region(c));
   const char *console=system==12?"GBA":system==4?"SNES":system==57?"PS1":system==10?"GBC":system==9?"GB":system==3?"NES":ss_string(ss_field(game,"systeme"),"nomcourt");
   json_object *genres=ss_field(game,"genres");const char *genre="";if(genres&&json_object_get_type(genres)==json_type_array&&json_object_array_length(genres))genre=localized(ss_field(json_object_array_get_idx(genres,0),"noms"),"langue",ss_language(c));
   snprintf(disk->metadata,sizeof disk->metadata,"%.4s%s%s%s%.100s",date,*date?" / ":"",console,*genre?" / ":"",genre);
  }
  if(ss_checkpoint(c))rc=-3;else rc=ss_update_game(disk);
 }
 if(!rc){
  json_object *previous_fields=ss_field(record,"fields"),*fields=previous_fields?clean(previous_fields,0):json_object_new_object();
  const char *title=localized(ss_field(game,"noms"),"region",ss_region(c));
  if((c->options.content&MP_SS_NAMES)&&*title&&(c->options.replace||!ss_field(fields,"name")))json_object_object_add(fields,"name",json_object_new_string(title));
  json_object *rating=ss_field(game,"note");if((c->options.content&MP_SS_RATINGS)&&rating&&(c->options.replace||!ss_field(fields,"rating")))json_object_object_add(fields,"rating",clean(rating,0));
  if(c->options.content&MP_SS_DETAILS){const char *description=localized(ss_field(game,"synopsis"),"langue",ss_language(c)),*date=localized(ss_field(game,"dates"),"region",ss_region(c));if(*description&&(c->options.replace||!ss_field(fields,"description")))json_object_object_add(fields,"description",json_object_new_string(description));if(*date&&(c->options.replace||!ss_field(fields,"date")))json_object_object_add(fields,"date",json_object_new_string(date));}
  json_object_object_add(record,"fields",fields);
 }
 if(!rc){json_object_object_add(record,"complete",json_object_new_int(!media_error));json_object_object_add(record,"asset_version",json_object_new_int(3));json_object_object_add(record,"updated_at",json_object_new_int64(time(NULL)));json_object *old_files=ss_field(record,"media_files");json_object *files=old_files?clean(old_files,0):json_object_new_object();if(cover[0])json_object_object_add(files,"cover",json_object_new_string(cover));if(card[0])json_object_object_add(files,"card",json_object_new_string(card));if(c->options.content&MP_SS_ART_CONTENT)json_object_object_add(files,"background",json_object_new_string(background));for(unsigned i=0;i<SS_MEDIA_COUNT;i++)if(originals[i][0])json_object_object_add(files,media_types[i].key,json_object_new_string(originals[i]));json_object_object_add(record,"content",json_object_new_int(c->options.content|(unsigned)ss_number(record,"content")));json_object_object_add(record,"media_files",files);json=json_object_to_json_string_ext(record,JSON_C_TO_STRING_PRETTY);rc=ss_atomic(metadata_path,json,strlen(json));}
 if(!rc&&media_error)rc=-1;
 log_event("game-end id=%s result=%d media_error=%d",disk->id,rc,media_error);json_object_put(game);json_object_put(record);return rc;
}
void *ss_job(void *arg){
 struct ss_context *c=arg;
 diagnostic_stack();pthread_attr_t actual;if(!pthread_getattr_np(pthread_self(),&actual)){size_t bytes=0;pthread_attr_getstacksize(&actual,&bytes);log_event("job-thread stack_bytes=%zu",bytes);pthread_attr_destroy(&actual);}
 for(;;){
  pthread_mutex_lock(&c->mutex);while(!atomic_load(&c->running)&&!atomic_load(&c->quit))pthread_cond_wait(&c->condition,&c->mutex);pthread_mutex_unlock(&c->mutex);if(atomic_load(&c->quit))break;
  if(c->operation==MP_SCRAPE_TEST_ACCOUNT){
   c->offline_only=0;int rc=ss_account_check(c);if(!rc&&ss_credentials_save(c)){ss_message(c,NULL,"Account could not be saved","Check the Data card and try again.");rc=-1;}
   pthread_mutex_lock(&c->mutex);c->status.account=rc?MP_SS_ACCOUNT_ERROR:MP_SS_ACCOUNT_CONNECTED;c->status.state=MP_SCRAPE_READY;
   if(!rc){snprintf(c->status.user,sizeof c->status.user,"%s",c->user);snprintf(c->status.stage,sizeof c->status.stage,"Connected");c->status.message[0]=0;}pthread_mutex_unlock(&c->mutex);
   explicit_bzero(c->password,sizeof c->password);atomic_store(&c->running,0);continue;
  }
  struct mp_disk_game *games=NULL;unsigned count=0;if(ss_catalog(&games,&count)){ss_message(c,NULL,"Library unavailable","Wait for the SD card and try again.");state(c,MP_SCRAPE_ERROR);atomic_store(&c->running,0);continue;}
  unsigned char selected[MP_LIBRARY_MAX]={0};pthread_mutex_lock(&c->mutex);c->status.total=0;c->status.done=c->status.failed=c->status.cached=c->status.percent=0;for(unsigned i=0;i<count;i++)if((selected[i]=(unsigned char)ss_game_selected(&c->options,&games[i])))c->status.total++;pthread_mutex_unlock(&c->mutex);
  int failed=0,account_checked=0;
  for(unsigned i=0;i<count&&!ss_checkpoint(c);i++){
   if(!selected[i])continue;c->offline_only=can_work_offline(c,&games[i]);
   if(!c->offline_only&&!account_checked){int account_rc;do{account_rc=ss_account(c);if(account_rc!=-3)break;}while(!ss_checkpoint(c));if(account_rc){failed=1;break;}account_checked=1;}
   ss_message(c,games[i].title,c->offline_only?"Preparing cached artwork":"Checking cached information","");int rc=process_game(c,&games[i]);
   if(rc==2){i--;continue;}if(rc==-3)break;if(rc==-2){ss_message(c,NULL,"ScreenScraper rejected the request","Check account or application credentials.");failed=1;break;}
   pthread_mutex_lock(&c->mutex);c->status.done++;if(rc==1)c->status.cached++;else if(rc)c->status.failed++;c->status.percent=c->status.total?c->status.done*100/c->status.total:100;pthread_mutex_unlock(&c->mutex);
  }
  free(games);if(atomic_load(&c->cancel)){state(c,MP_SCRAPE_CANCELLED);ss_message(c,NULL,"Job stopped","Completed games remain cached. Start again to continue.");}else if(failed)state(c,MP_SCRAPE_ERROR);else{state(c,MP_SCRAPE_FINISHED);ss_message(c,NULL,"Job complete",c->status.failed?"Finished. Some games could not be updated.":"Metadata and artwork are ready in your library.");}
  pthread_mutex_lock(&c->mutex);ss_summary(c);pthread_mutex_unlock(&c->mutex);
  explicit_bzero(c->password,sizeof c->password);atomic_store(&c->running,0);
 }
 return NULL;
}
int main(void){
 signal(SIGPIPE,SIG_IGN);for(int fd=MP_WORKER_JOB_FD+1;fd<1024;fd++)close(fd); /* fd 3: app channel, fd 4: job channel (T109) */
 if(curl_global_init(CURL_GLOBAL_DEFAULT))return 1;
 struct ss_context c={.mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER,.status={.magic=MP_SCRAPER_MAGIC,.version=MP_SCRAPER_VERSION,.state=MP_SCRAPE_READY}};
 const char *dirs[]={SS_ROOT MP_DATA_SYSTEM,SS_ROOT MP_DATA_LIBRARY,SS_ROOT MP_DATA_LIBRARY "/Metadata",SS_ROOT MP_DATA_LIBRARY "/Media",SS_ROOT MP_DATA_LIBRARY "/Assets",SS_ROOT MP_DATA_CACHE,SS_ROOT MP_DATA_CACHE "/Assets",SS_ROOT MP_DATA_CACHE "/Assets/v1",SS_ROOT MP_DATA_SETTINGS,SS_ROOT MP_DATA_DIAGNOSTICS};
 for(unsigned i=0;i<sizeof dirs/sizeof dirs[0];i++)if(ss_mkdir(dirs[i])){c.status.state=MP_SCRAPE_ERROR;snprintf(c.status.message,sizeof c.status.message,"SD card is unavailable. Reopen the app after it mounts.");}
 diagnostics_start();ss_options_load(&c.options);ss_summary(&c);
 if(!ss_credentials_read(&c)){c.status.account=MP_SS_ACCOUNT_SAVED;snprintf(c.status.user,sizeof c.status.user,"%s",c.user);explicit_bzero(c.password,sizeof c.password);}
 pthread_attr_t attr;int thread_error=pthread_attr_init(&attr);if(thread_error){log_event("job-thread attributes failed code=%d",thread_error);return 1;}
 /* musl's default 128 KiB cannot hold the nested image/asset conversion frames. */
 thread_error=pthread_attr_setstacksize(&attr,1024*1024);if(!thread_error)thread_error=pthread_create(&c.thread,&attr,ss_job,&c);pthread_attr_destroy(&attr);
 if(thread_error){log_event("job-thread start failed code=%d",thread_error);return 1;}struct mp_scrape_status previous={0};
 /* T109: a scrape is a background job (sdk/include/minpocket-worker.h). While it runs the app may close; the
  * session keeps this channel open and shows the job in the status bar. hung_up: the app side is gone for good. */
 int job=0,job_percent=-1,job_icon=-1,hung_up=0;
 for(;;){
  int job_fd=mp_worker_job_fd();
  struct pollfd p[2]={{hung_up?-1:3,POLLIN,0},{job_fd,POLLIN,0}};int rc=poll(p,job_fd>=0?2:1,atomic_load(&c.running)?200:1000);if(rc<0&&errno!=EINTR)break;
  if(job_fd>=0&&(p[1].revents&POLLIN)&&mp_worker_job_poll()==1&&job){log_event("job-stop requested");pthread_mutex_lock(&c.mutex);atomic_store(&c.cancel,1);atomic_store(&c.paused,0);pthread_cond_broadcast(&c.condition);pthread_mutex_unlock(&c.mutex);}
  if(!hung_up&&(p[0].revents&(POLLHUP|POLLERR|POLLNVAL))){if(!job)break;hung_up=1;log_event("app channel closed; finishing the background job");}
  if(!hung_up&&(p[0].revents&POLLIN)){struct mp_scrape_request r;ssize_t n=recv(3,&r,sizeof r,MSG_DONTWAIT|MSG_TRUNC);if(n<=0)break;if(n!=(ssize_t)sizeof r||r.magic!=MP_SCRAPER_MAGIC||r.version!=MP_SCRAPER_VERSION)continue;
   log_event("command=%u",r.command);
   pthread_mutex_lock(&c.mutex);
   if(r.command==MP_SCRAPE_START&&!atomic_load(&c.running)){
    ss_summary(&c);
    if(!c.options.content||!c.status.matching){c.status.state=MP_SCRAPE_ERROR;snprintf(c.status.message,sizeof c.status.message,!c.options.content?"Choose content to download.":"No games match these options.");}
    else{c.operation=MP_SCRAPE_START;atomic_store(&c.cancel,0);atomic_store(&c.paused,0);atomic_store(&c.running,1);c.status.state=MP_SCRAPE_RUNNING;c.status.title[0]=c.status.message[0]=0;pthread_cond_broadcast(&c.condition);}
   }
   else if(r.command==MP_SCRAPE_CONFIGURE&&!atomic_load(&c.running)){
    if(!ss_options_valid(&r.options)||ss_options_save(&r.options)){c.status.state=MP_SCRAPE_ERROR;snprintf(c.status.message,sizeof c.status.message,"Options could not be saved. Check the Data card.");}
    else{c.options=r.options;c.status.state=MP_SCRAPE_READY;c.status.message[0]=0;ss_summary(&c);}
   }
   else if(r.command==MP_SCRAPE_TEST_ACCOUNT&&!atomic_load(&c.running)&&memchr(r.user,0,sizeof r.user)&&memchr(r.password,0,sizeof r.password)){
    int valid=!!r.user[0];
    if(!r.password[0]){if(ss_credentials_read(&c)||strcmp(c.user,r.user))valid=0;}
    else snprintf(c.password,sizeof c.password,"%s",r.password);
    if(!valid||!c.password[0]){c.status.account=MP_SS_ACCOUNT_ERROR;snprintf(c.status.message,sizeof c.status.message,"Enter your username and password.");explicit_bzero(c.password,sizeof c.password);}
    else{snprintf(c.user,sizeof c.user,"%s",r.user);c.operation=MP_SCRAPE_TEST_ACCOUNT;c.status.account=MP_SS_ACCOUNT_TESTING;c.status.state=MP_SCRAPE_TESTING;c.status.message[0]=0;snprintf(c.status.stage,sizeof c.status.stage,"Testing connection...");atomic_store(&c.cancel,0);atomic_store(&c.paused,0);atomic_store(&c.running,1);pthread_cond_broadcast(&c.condition);}
   }
   else if(r.command==MP_SCRAPE_PAUSE&&atomic_load(&c.running)&&c.operation==MP_SCRAPE_START){atomic_store(&c.paused,1);c.status.state=MP_SCRAPE_PAUSED;}
   else if(r.command==MP_SCRAPE_RESUME&&atomic_load(&c.running)&&c.operation==MP_SCRAPE_START){if(c.quota_until>time(NULL))snprintf(c.status.message,sizeof c.status.message,"The service limit has not reset yet.");else{atomic_store(&c.paused,0);c.status.state=MP_SCRAPE_RUNNING;pthread_cond_broadcast(&c.condition);}}
   else if(r.command==MP_SCRAPE_CANCEL){atomic_store(&c.cancel,1);atomic_store(&c.paused,0);pthread_cond_broadcast(&c.condition);}
   else if(r.command==MP_SCRAPE_QUIT){atomic_store(&c.quit,1);atomic_store(&c.cancel,1);atomic_store(&c.paused,0);pthread_cond_broadcast(&c.condition);}
   else if(r.command==MP_SCRAPE_STATUS){memset(&previous,0,sizeof previous);if(!atomic_load(&c.running))ss_summary(&c);}
   pthread_mutex_unlock(&c.mutex);explicit_bzero(&r,sizeof r);
  }
  if(atomic_load(&c.quit))break;
  pthread_mutex_lock(&c.mutex);struct mp_scrape_status next=c.status;int scraping=atomic_load(&c.running)&&c.operation==MP_SCRAPE_START;pthread_mutex_unlock(&c.mutex);
  if(scraping){
   int percent=next.percent>99?99:(int)next.percent,icon=next.state==MP_SCRAPE_PAUSED?MP_WORKER_JOB_WARNING:MP_WORKER_JOB_DOWNLOAD;
   if(!job||percent!=job_percent||icon!=job_icon){if(!job)log_event("job-begin");(void)mp_worker_job_progress("ScreenScraper",percent,icon);job=1;job_percent=percent;job_icon=icon;}
  }else if(job){(void)mp_worker_job_end();{int swept=ss_sweep_assets();if(swept)log_event("assets-removed count=%d",swept);}log_event("job-end");job=0;job_percent=job_icon=-1;if(hung_up)break;}
  if(!hung_up&&memcmp(&previous,&next,sizeof next)){if(send(3,&next,sizeof next,MSG_DONTWAIT|MSG_NOSIGNAL)==(ssize_t)sizeof next)previous=next;}
 }
 if(job)(void)mp_worker_job_end();
 atomic_store(&c.quit,1);atomic_store(&c.cancel,1);atomic_store(&c.paused,0);pthread_mutex_lock(&c.mutex);pthread_cond_broadcast(&c.condition);pthread_mutex_unlock(&c.mutex);pthread_join(c.thread,NULL);curl_global_cleanup();explicit_bzero(c.password,sizeof c.password);log_event("worker-stop clean");if(diagnostic_fd>=0)close(diagnostic_fd);return 0;
}
