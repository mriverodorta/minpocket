/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include "../screenscraper-auth.h"
#include <curl/curl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
struct transfer {struct ss_context *context;struct ss_buffer *buffer;};
static size_t receive(char *data,size_t size,size_t count,void *arg){struct transfer *t=arg;if(count&&size>SIZE_MAX/count)return 0;size_t bytes=size*count;struct ss_buffer *b=t->buffer;if(bytes>b->limit-b->size)return 0;void *p=realloc(b->data,b->size+bytes+1);if(!p)return 0;b->data=p;memcpy(b->data+b->size,data,bytes);b->size+=bytes;b->data[b->size]=0;return bytes;}
static int progress(void *arg,curl_off_t total,curl_off_t current,curl_off_t up_total,curl_off_t uploaded){(void)total;(void)current;(void)up_total;(void)uploaded;struct transfer *t=arg;return atomic_load(&t->context->quit)||atomic_load(&t->context->cancel)||atomic_load(&t->context->paused);}
int ss_url_allowed(const char *url){CURLU *u=curl_url();if(!u)return 0;char *host=NULL,*scheme=NULL,*user=NULL,*port=NULL;int ok=!curl_url_set(u,CURLUPART_URL,url,0)&&!curl_url_get(u,CURLUPART_HOST,&host,0)&&!curl_url_get(u,CURLUPART_SCHEME,&scheme,0);if(ok){size_t n=strlen(host);ok=!strcmp(scheme,"https")&&(!strcmp(host,"screenscraper.fr")||(n>17&&!strcmp(host+n-17,".screenscraper.fr")));if(!curl_url_get(u,CURLUPART_USER,&user,0))ok=0;if(!curl_url_get(u,CURLUPART_PORT,&port,0)&&strcmp(port,"443"))ok=0;}curl_free(host);curl_free(scheme);curl_free(user);curl_free(port);curl_url_cleanup(u);return ok;}
int ss_fetch(struct ss_context *c,const char *endpoint,const char *query,const char *unused,unsigned limit,struct ss_buffer *out){
 (void)unused;memset(out,0,sizeof *out);out->limit=limit;c->failure[0]=0;
 if(c->offline_only)return -4;
 struct timespec clock;clock_gettime(CLOCK_MONOTONIC,&clock);uint64_t now=(uint64_t)clock.tv_sec*1000+clock.tv_nsec/1000000;
 unsigned delay=c->request_delay_ms?c->request_delay_ms:1000;
 while(c->last_request_ms&&now-c->last_request_ms<delay){if(ss_checkpoint(c))return -3;usleep(50000);clock_gettime(CLOCK_MONOTONIC,&clock);now=(uint64_t)clock.tv_sec*1000+clock.tv_nsec/1000000;}
 c->last_request_ms=now;
 if(strcmp(endpoint,"ssuserInfos.php")&&strcmp(endpoint,"jeuInfos.php")&&strcmp(endpoint,"mediaJeu.php"))return -1;
 struct mp_ss_app_auth auth;if(!mp_ss_app_auth_read(&auth)){snprintf(c->failure,sizeof c->failure,"application credentials missing");return -2;}
 CURL *curl=curl_easy_init();if(!curl){mp_ss_app_auth_clear(&auth);return -1;}
 char *id=curl_easy_escape(curl,auth.id,0),*password=curl_easy_escape(curl,auth.password,0),*user=curl_easy_escape(curl,c->user,0),*pass=curl_easy_escape(curl,c->password,0);char *url=NULL;
 if(id&&password&&user&&pass){size_t bytes=strlen(id)+strlen(password)+strlen(user)+strlen(pass)+(query?strlen(query):0)+256;url=malloc(bytes);if(url)snprintf(url,bytes,"https://api.screenscraper.fr/api2/%s?devid=%s&devpassword=%s&softname=MinPocket&output=json&ssid=%s&sspassword=%s&%s",endpoint,id,password,user,pass,query?query:"");}
 curl_free(id);curl_free(password);curl_free(user);curl_free(pass);mp_ss_app_auth_clear(&auth);
 int result=-1;struct transfer transfer={c,out};
 curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);curl_easy_setopt(curl,CURLOPT_CAINFO,SS_CA_STORE);curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,12L);curl_easy_setopt(curl,CURLOPT_TIMEOUT,45L);curl_easy_setopt(curl,CURLOPT_LOW_SPEED_LIMIT,64L);curl_easy_setopt(curl,CURLOPT_LOW_SPEED_TIME,15L);curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,progress);curl_easy_setopt(curl,CURLOPT_XFERINFODATA,&transfer);curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,receive);curl_easy_setopt(curl,CURLOPT_WRITEDATA,&transfer);curl_easy_setopt(curl,CURLOPT_USERAGENT,"MinPocket/1.0");curl_easy_setopt(curl,CURLOPT_PROXY,"");
 for(unsigned redirect=0;url&&redirect<5;redirect++){
  if(!ss_url_allowed(url))break;
  curl_easy_setopt(curl,CURLOPT_URL,url);CURLcode rc=curl_easy_perform(curl);long code=0;curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&code);
  if(rc){result=rc==CURLE_ABORTED_BY_CALLBACK?-3:-1;if(result==-1)snprintf(c->failure,sizeof c->failure,"curl %d: %s",(int)rc,curl_easy_strerror(rc));break;}
  if(code>=300&&code<400){char *target=NULL;curl_easy_getinfo(curl,CURLINFO_REDIRECT_URL,&target);char *next=target?strdup(target):NULL;free(url);url=next;free(out->data);out->data=NULL;out->size=0;continue;}
  result=(int)code;if(code!=200)snprintf(c->failure,sizeof c->failure,"HTTP %ld",code);break;
 }
 if(url){volatile char *p=url;for(size_t i=0,n=strlen(url);i<n;i++)p[i]=0;free(url);}curl_easy_cleanup(curl);return result;
}
int ss_game_request(struct ss_context *c,const struct mp_disk_game *game,unsigned provider,unsigned system,struct ss_buffer *out){
 char query[2200];
 if(provider)snprintf(query,sizeof query,"gameid=%u&systemeid=%u",provider,system);
 else{
  int fd=ss_safe_rom(game->rom);if(fd<0)return -4;struct stat st;if(fstat(fd,&st)||st.st_size<=0){close(fd);return -4;}
  uint32_t crc=~0u;unsigned char data[65536];ssize_t n;
  int hash=c->options.hash_search&&(uint64_t)st.st_size<=(uint64_t)c->options.hash_max_mib*1024*1024;
  n=0;while(hash&&(n=read(fd,data,sizeof data))>0){if(ss_checkpoint(c)){close(fd);return -3;}for(ssize_t i=0;i<n;i++){crc^=data[i];for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);}}
  close(fd);if(n<0)return -4;
  const char *name=strrchr(game->rom,'/');name=name?name+1:game->rom;if(c->options.metadata_names&&game->title[0])name=game->title;char *escaped=curl_easy_escape(NULL,name,0);if(!escaped)return -1;
  char checksum[32]="";if(hash)snprintf(checksum,sizeof checksum,"&crc=%08X",~crc);
  snprintf(query,sizeof query,"systemeid=%u&romtype=rom&romnom=%s&romtaille=%llu%s",system,escaped,(unsigned long long)st.st_size,checksum);curl_free(escaped);
 }
 return ss_fetch(c,"jeuInfos.php",query,NULL,2*1024*1024,out);
}
