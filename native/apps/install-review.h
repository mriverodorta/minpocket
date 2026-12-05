/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_INSTALL_REVIEW_H
#define MP_INSTALL_REVIEW_H
/* T046: the session's view of `appctl inspect` / `appctl pending` output (key=value lines, one block per archive)
 * and the text of the pending-install card and install dialog. Pure functions: no files, processes or drawing.
 * Header-only so the launcher and its host checks share one implementation without a new build unit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MP_REVIEW_MISSING 8
#define MP_PENDING_MAX 16
#define MP_REVIEW_RESERVE (32ull*1024*1024) /* appctl ensure_space margin */
struct mp_review_missing {char id[48],minimum[72],pack[128];};
struct mp_review {
 char file[128],sha256[65],package[16],id[48],name[80],version[72],kind[16],state[16],installed[72],error[160];
 unsigned long long archive_bytes,expanded_bytes,free_bytes;
 unsigned missing_count;struct mp_review_missing missing[MP_REVIEW_MISSING];
};
struct mp_pending_list {struct mp_review items[MP_PENDING_MAX];unsigned count;};
enum mp_review_verdict {MP_REVIEW_INSTALL=0,MP_REVIEW_INVALID,MP_REVIEW_CURRENT,MP_REVIEW_MISSING_RUNTIME,MP_REVIEW_NO_SPACE};

static inline int mp_review_copy(char *out,size_t size,const char *value)
{size_t n=strlen(value);if(n>=size)return -1;for(size_t i=0;i<n;i++)if((unsigned char)value[i]<32||value[i]==127)return -1;memcpy(out,value,n+1);return 0;}
static inline int mp_review_number(const char *value,unsigned long long *out)
{char *end;if(!*value||*value=='-')return -1;unsigned long long n=strtoull(value,&end,10);if(*end)return -1;*out=n;return 0;}
/* Parses lines until a blank line or the end; returns the number of bytes consumed, or -1. */
static inline long mp_review_parse_block(const char *text,struct mp_review *r)
{
 memset(r,0,sizeof *r);const char *at=text;unsigned seen=0;
 while(*at&&*at!='\n'){
  const char *end=strchr(at,'\n');size_t n=end?(size_t)(end-at):strlen(at);char line[512];if(n>=sizeof line)return -1;
  memcpy(line,at,n);line[n]=0;at+=n+(end?1:0);char *v=strchr(line,'=');if(!v)return -1;*v++=0;int bad=0;
  if(!strcmp(line,"file"))bad=mp_review_copy(r->file,sizeof r->file,v)||strchr(v,'/');
  else if(!strcmp(line,"sha256"))bad=strlen(v)!=64||strspn(v,"0123456789abcdef")!=64||mp_review_copy(r->sha256,sizeof r->sha256,v);
  else if(!strcmp(line,"package"))bad=(strcmp(v,"app")&&strcmp(v,"runtime"))||mp_review_copy(r->package,sizeof r->package,v);
  else if(!strcmp(line,"id"))bad=mp_review_copy(r->id,sizeof r->id,v);
  else if(!strcmp(line,"name"))bad=mp_review_copy(r->name,sizeof r->name,v);
  else if(!strcmp(line,"version"))bad=mp_review_copy(r->version,sizeof r->version,v);
  else if(!strcmp(line,"kind"))bad=mp_review_copy(r->kind,sizeof r->kind,v);
  else if(!strcmp(line,"state"))bad=mp_review_copy(r->state,sizeof r->state,v);
  else if(!strcmp(line,"installed"))bad=mp_review_copy(r->installed,sizeof r->installed,strcmp(v,"-")?v:"");
  else if(!strcmp(line,"error")){char clipped[sizeof r->error];snprintf(clipped,sizeof clipped,"%s",v);bad=mp_review_copy(r->error,sizeof r->error,clipped);}
  else if(!strcmp(line,"archive_bytes"))bad=mp_review_number(v,&r->archive_bytes);
  else if(!strcmp(line,"expanded_bytes"))bad=mp_review_number(v,&r->expanded_bytes);
  else if(!strcmp(line,"free_bytes"))bad=mp_review_number(v,&r->free_bytes);
  else if(!strcmp(line,"missing")){
   if(r->missing_count==MP_REVIEW_MISSING){return -1;}struct mp_review_missing *x=&r->missing[r->missing_count++];
   char id[64],minimum[80],pack[160];if(sscanf(v,"%63s %79s %159s",id,minimum,pack)!=3)return -1;
   bad=mp_review_copy(x->id,sizeof x->id,id)||mp_review_copy(x->minimum,sizeof x->minimum,strcmp(minimum,"-")?minimum:"")||
       mp_review_copy(x->pack,sizeof x->pack,strcmp(pack,"-")?pack:"")||strchr(pack,'/');
  }else continue; /* newer keys are ignored */
  if(bad){return -1;}seen|=1u;
 }
 if(!r->file[0]||!r->state[0])return -1;
 if(strcmp(r->state,"invalid")&&(!r->sha256[0]||!r->id[0]||!r->name[0]||!r->version[0]))return -1;
 if(!strcmp(r->state,"invalid")&&!r->name[0])snprintf(r->name,sizeof r->name,"%.79s",r->file);
 (void)seen;return (long)(at-text);
}
static inline int mp_review_parse(const char *text,struct mp_review *r){return mp_review_parse_block(text,r)<0?-1:0;}
/* `appctl pending`: "format=1" then blocks separated by blank lines. Invalid blocks are dropped. */
static inline int mp_pending_parse(const char *text,struct mp_pending_list *list)
{
 list->count=0;if(strncmp(text,"format=1\n",9))return -1;const char *at=text+9;
 while(*at){
  while(*at=='\n'){at++;}if(!*at)break;
  struct mp_review *r=&list->items[list->count];long used=mp_review_parse_block(at,r);
  if(used<0){const char *next=strstr(at,"\n\n");if(!next)break;at=next+2;continue;}
  at+=used;if(list->count<MP_PENDING_MAX)list->count++;
 }
 return 0;
}
static inline enum mp_review_verdict mp_review_verdict(const struct mp_review *r)
{
 if(!strcmp(r->state,"invalid")||!strcmp(r->state,"system"))return MP_REVIEW_INVALID;
 if(!strcmp(r->state,"installed")||!strcmp(r->state,"older"))return MP_REVIEW_CURRENT;
 for(unsigned i=0;i<r->missing_count;i++)if(!r->missing[i].pack[0])return MP_REVIEW_MISSING_RUNTIME;
 if(r->free_bytes<r->expanded_bytes+r->archive_bytes+MP_REVIEW_RESERVE)return MP_REVIEW_NO_SPACE;
 return MP_REVIEW_INSTALL;
}
static inline void mp_review_size(char *out,size_t size,unsigned long long bytes)
{if(bytes>=10ull*1024*1024*1024)snprintf(out,size,"%llu GB",bytes>>30);else if(bytes>=1024*1024)snprintf(out,size,"%llu MB",(bytes+(1<<19))>>20);else snprintf(out,size,"%llu KB",(bytes+1023)>>10);}
/* Apps collection label of a pending archive. */
static inline void mp_review_card(const struct mp_review *r,char *out,size_t size)
{
 enum mp_review_verdict v=mp_review_verdict(r);
 snprintf(out,size,"%s %s",v==MP_REVIEW_INSTALL?(!strcmp(r->state,"update")?"Update":"Install"):"Cannot install",r->name);
}
/* Dialog text within the SDK dialog limits (title < 96, message < 160, accept < 32 bytes).
 * Returns 1 for a confirmation (accept installs), 0 for an information-only dialog. */
static inline int mp_review_dialog(const struct mp_review *r,char *title,size_t title_size,char *message,size_t message_size,char *accept,size_t accept_size)
{
 enum mp_review_verdict v=mp_review_verdict(r);char need[32],have[32],names[96]="";
 mp_review_size(need,sizeof need,r->expanded_bytes);mp_review_size(have,sizeof have,r->free_bytes);
 for(unsigned i=0,used=0;i<r->missing_count;i++){
  if((v==MP_REVIEW_MISSING_RUNTIME)==!!r->missing[i].pack[0])continue;
  int n=snprintf(names+used,sizeof names-used,"%s%s%s%s",used?", ":"",r->missing[i].id,r->missing[i].minimum[0]?" ":"",r->missing[i].minimum);
  if(n<0||(size_t)n>=sizeof names-used){snprintf(names+used,sizeof names-used,used?", ...":"...");break;}used+=(unsigned)n;
 }
 snprintf(accept,accept_size,"%s",!strcmp(r->state,"update")?"Update":"Install");
 if(v==MP_REVIEW_INVALID){snprintf(title,title_size,"Cannot install %.60s",r->file);snprintf(message,message_size,"%s",r->error[0]?r->error:!strcmp(r->state,"system")?"This runtime is part of the system.":"The archive is not a valid MinPocket package.");return 0;}
 if(v==MP_REVIEW_CURRENT){snprintf(title,title_size,"%.70s is installed",r->name);snprintf(message,message_size,"Version %s is already installed.",r->installed[0]?r->installed:r->version);return 0;}
 if(v==MP_REVIEW_MISSING_RUNTIME){snprintf(title,title_size,"%.60s needs runtimes",r->name);snprintf(message,message_size,"Missing: %s. Copy the .runtime packs to System/RuntimePacks.",names);return 0;}
 if(v==MP_REVIEW_NO_SPACE){snprintf(title,title_size,"Not enough space for %.56s",r->name);snprintf(message,message_size,"Needs %s; %s free in app storage.",need,have);return 0;}
 if(!strcmp(r->state,"update"))snprintf(title,title_size,"Update %.70s?",r->name);else snprintf(title,title_size,"Install %.70s?",r->name);
 int n=!strcmp(r->state,"update")?snprintf(message,message_size,"%s to %s. Needs %s.",r->installed,r->version,need):snprintf(message,message_size,"Version %s. Needs %s.",r->version,need);
 if(n>0&&r->missing_count&&(size_t)n<message_size)snprintf(message+n,message_size-(size_t)n," Also installs %s.",names);
 return 1;
}
#endif
