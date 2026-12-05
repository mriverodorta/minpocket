/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "platform-common.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

void fail(const char *format,...)
{
 va_list args;va_start(args,format);fputs("MinPocket: ",stderr);vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);exit(1);
}
void path(char *out,const char *format,...)
{
 va_list args;va_start(args,format);int n=vsnprintf(out,4096,format,args);va_end(args);if(n<0||n>=4096)fail("Path too long");
}
void directory(const char *name,mode_t mode)
{
 char copy[4096];path(copy,"%s",name);
 for(char *p=copy+1;;p++)if(*p=='/'||!*p){char end=*p;*p=0;struct stat st;if(mkdir(copy,mode)&&errno!=EEXIST)fail("mkdir %s: %s",copy,strerror(errno));if(lstat(copy,&st)||!S_ISDIR(st.st_mode))fail("Not a directory: %s",copy);*p=end;if(!end)break;}
}
int token(const char *s,size_t max)
{if(!s||!*s||strlen(s)>max||!strcmp(s,".")||!strcmp(s,".."))return 0;for(;*s;s++)if(!islower((unsigned char)*s)&&!isdigit((unsigned char)*s)&&!strchr(".-_",*s))return 0;return 1;}
int version_string(const char *s)
{if(!s||strlen(s)>31)return 0;for(int i=0;i<3;i++){if(!isdigit((unsigned char)*s))return 0;while(isdigit((unsigned char)*s))s++;if(i<2&&*s++!='.')return 0;}if(*s=='-'){s++;const char *start=s;while(isalnum((unsigned char)*s)||*s=='.'||*s=='-')s++;if(s==start)return 0;}if(*s=='+'){s++;const char *start=s;while(isalnum((unsigned char)*s)||*s=='.'||*s=='-')s++;if(s==start)return 0;}return !*s;}
int relative(const char *s,int dot)
{
 if(dot&&!strcmp(s,"."))return 1;if(!s||!*s||*s=='/'||strlen(s)>1024||strchr(s,'\\'))return 0;
 const char *p=s;for(;;){const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);if(!n||(n==1&&p[0]=='.')||(n==2&&!memcmp(p,"..",2)))return 0;for(size_t i=0;i<n;i++)if((unsigned char)p[i]<32)return 0;if(!end)return 1;p=end+1;}
}
uint64_t now_ms(void){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return (uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000;}
void full_write(int fd,const void *data,size_t bytes)
{size_t at=0;while(at<bytes){ssize_t n=write(fd,(const char *)data+at,bytes-at);if(n<0&&errno==EINTR)continue;if(n<=0)fail("Write failed: %s",strerror(errno));at+=(size_t)n;}}
void sync_parent(const char *name)
{char parent[4096];path(parent,"%s",name);char *p=strrchr(parent,'/');if(!p)return;*p=0;int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0||fsync(fd))fail("Directory synchronization failed");close(fd);}
void atomic_json(const char *name,json_object *value)
{
 char tmp[4096];path(tmp,"%s.tmp-%ld",name,(long)getpid());int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)fail("Create %s: %s",tmp,strerror(errno));
 const char *s=json_object_to_json_string_ext(value,JSON_C_TO_STRING_PRETTY);full_write(fd,s,strlen(s));full_write(fd,"\n",1);if(fsync(fd)||close(fd)||rename(tmp,name))fail("Publish metadata: %s",strerror(errno));sync_parent(name);
}
static void unique_json_keys(const char *body,size_t bytes)
{
 struct scope{char **names;size_t count;} scopes[64]={{0}};unsigned depth=0;
 for(size_t i=0;i<bytes;i++){
  if(body[i]=='{'||body[i]=='['){if(++depth==64)fail("JSON nesting limit");}
  else if(body[i]=='}'||body[i]==']'){if(!depth)fail("JSON nesting");for(size_t n=0;n<scopes[depth].count;n++)free(scopes[depth].names[n]);free(scopes[depth].names);scopes[depth]=(struct scope){0};depth--;}
  else if(body[i]=='"'){size_t begin=i++;for(;i<bytes;i++){if(body[i]=='\\'){i++;continue;}if(body[i]=='"')break;}if(i>=bytes)fail("JSON string");size_t after=i+1;while(after<bytes&&isspace((unsigned char)body[after]))after++;if(after<bytes&&body[after]==':'){
    char *raw=strndup(body+begin,i-begin+1);json_object *key=json_tokener_parse(raw);free(raw);if(!key)fail("JSON key");const char *s=json_object_get_string(key);if((int)strlen(s)!=json_object_get_string_len(key))fail("NUL JSON key");struct scope *scope=&scopes[depth];for(size_t n=0;n<scope->count;n++)if(!strcmp(scope->names[n],s))fail("Duplicate JSON key: %s",s);if(scope->count>=1024)fail("Too many JSON keys");char **next=realloc(scope->names,(scope->count+1)*sizeof *next);if(!next)fail("Out of memory");scope->names=next;scope->names[scope->count++]=strdup(s);json_object_put(key);
   }}
 }
}
json_object *read_json_fd(int fd,const char *name,int authority)
{
 struct stat st;if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<2||st.st_size>65536||
  (authority&&(st.st_uid||(st.st_mode&0022)||st.st_nlink!=1)))fail("Invalid metadata: %s",name);
 char *body=calloc(1,(size_t)st.st_size+1);if(!body)fail("Out of memory");size_t at=0;while(at<(size_t)st.st_size){ssize_t n=read(fd,body+at,(size_t)st.st_size-at);if(n<=0)fail("Read metadata");at+=(size_t)n;}close(fd);
 struct json_tokener *tok=json_tokener_new();json_tokener_set_flags(tok,JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);json_object *v=json_tokener_parse_ex(tok,body,(int)at);
 if(!v||json_tokener_get_error(tok)!=json_tokener_success||!json_object_is_type(v,json_type_object))fail("Invalid JSON: %s",name);
 size_t end=json_tokener_get_parse_end(tok);while(end<at&&isspace((unsigned char)body[end]))end++;if(end!=at||memchr(body,0,at))fail("Trailing metadata: %s",name);
 unique_json_keys(body,at);json_tokener_free(tok);free(body);return v;
}
json_object *read_json(const char *name)
{return read_json_fd(open(name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC),name,0);}
json_object *field(json_object *o,const char *key,enum json_type type,int required)
{json_object *v=NULL;if(!json_object_object_get_ex(o,key,&v)){if(required)fail("Missing field: %s",key);return NULL;}if(!v||!json_object_is_type(v,type))fail("Wrong field type: %s",key);return v;}
const char *string(json_object *o,const char *key,int required)
{json_object *v=field(o,key,json_type_string,required);if(!v)return NULL;const char *s=json_object_get_string(v);if((int)strlen(s)!=json_object_get_string_len(v))fail("NUL in %s",key);return s;}
void keys(json_object *o,const char *allowed)
{json_object_object_foreach(o,key,v){(void)v;char k[256];snprintf(k,sizeof k,"|%s|",key);if(!strstr(allowed,k))fail("Unknown field: %s",key);}}
void platform_json_init(void){json_global_set_string_hash(JSON_C_STR_HASH_PERLLIKE);}
void store_ready(void)
{
#ifdef MP_TMP_FIXTURE_STORE
 /* Host fixtures keep the synthetic store on the test filesystem. */
 return;
#endif
 struct statfs fs;if(statfs(STORE,&fs)||(unsigned long)fs.f_type!=0xef53UL)fail("Application storage is not ready");}
void regular_inside(const char *root,const char *name,int directory_only,char *resolved)
{
 if(!relative(name,directory_only))fail("Invalid package-relative path");char full[4096],canonical[4096];path(full,"%s/%s",root,name);if(!realpath(full,resolved)||!realpath(root,canonical))fail("Missing package path: %s",name);size_t n=strlen(canonical);if(strncmp(resolved,canonical,n)||(resolved[n]&&resolved[n]!='/'))fail("Package path escapes installation");struct stat st;if(stat(resolved,&st)||(directory_only?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode)))fail("Wrong package file type");
}
int integrated(json_object *m)
{
 json_object *i=field(m,"integration",json_type_object,0);if(!i)return 0;
 const char *d=string(i,"display",0),*a=string(i,"audio",0);
 return (d&&strcmp(d,"none"))||(a&&strcmp(a,"none"))||json_object_get_boolean(field(i,"tray",json_type_boolean,0))||json_object_get_boolean(field(i,"events",json_type_boolean,0))||json_object_get_boolean(field(i,"watch",json_type_boolean,0))||json_object_get_boolean(field(i,"schedule",json_type_boolean,0))||json_object_get_boolean(field(i,"library_read",json_type_boolean,0));
}
/* The runtime.json of a pinned runtime: inside a store runtime, or the OS descriptor for root /usr. */
void runtime_manifest(char *out,const char *id,const char *root)
{if(!strcmp(root,MP_SYSTEM_ROOT))path(out,MP_SYSTEM_RUNTIMES "/%s.json",id);else path(out,"%s/runtime.json",root);}
