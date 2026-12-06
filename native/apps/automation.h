/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_APP_AUTOMATION_H
#define MP_APP_AUTOMATION_H
/* T046: user-owned app automation. Which installed services start automatically, and which command apps run on a
 * local wall-clock schedule. The session keeps the file root-owned (Data/System/app-automation-v1, mode 0600):
 *   format=1
 *   service ID
 *   schedule ID MINUTE HOUR DAY MONTH WEEKDAY
 * Installing an app never adds a line; only the owner does (Apps screen or minpocket-sessionctl).
 * Pure functions: no files, processes or drawing. Cron syntax and matching come from apps/services.c. */
#include "services.h"
#include <stdio.h>
#include <string.h>
#define MP_AUTOMATION_SERVICES 32
#define MP_AUTOMATION_SCHEDULES 16
struct mp_automation_schedule {char id[48],expression[64];struct mp_cron cron;long long last;};
struct mp_automation {
 char services[MP_AUTOMATION_SERVICES][48];unsigned service_count;
 struct mp_automation_schedule schedules[MP_AUTOMATION_SCHEDULES];unsigned schedule_count;
};
static inline int mp_automation_id(const char *id)
{
 size_t n=strlen(id);if(!n||n>40||*id=='.'||*id=='-')return 0;
 for(size_t i=0;i<n;i++){char c=id[i];if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'))return 0;}
 return 1;
}
static inline int mp_automation_service(const struct mp_automation *a,const char *id)
{for(unsigned i=0;i<a->service_count;i++)if(!strcmp(a->services[i],id))return 1;return 0;}
static inline const struct mp_automation_schedule *mp_automation_schedule_of(const struct mp_automation *a,const char *id)
{for(unsigned i=0;i<a->schedule_count;i++)if(!strcmp(a->schedules[i].id,id))return &a->schedules[i];return NULL;}
/* Returns 0, or -1 for an invalid ID or a full list. */
static inline int mp_automation_set_service(struct mp_automation *a,const char *id,int enabled)
{
 if(!mp_automation_id(id))return -1;
 for(unsigned i=0;i<a->service_count;i++)if(!strcmp(a->services[i],id)){
  if(!enabled){memmove(a->services[i],a->services[i+1],(a->service_count-i-1)*sizeof a->services[0]);a->service_count--;}
  return 0;
 }
 if(!enabled){return 0;}if(a->service_count==MP_AUTOMATION_SERVICES){return -1;}
 snprintf(a->services[a->service_count++],sizeof a->services[0],"%.40s",id);return 0;
}
/* One schedule per app. An empty or NULL expression removes it. */
static inline int mp_automation_set_schedule(struct mp_automation *a,const char *id,const char *expression)
{
 if(!mp_automation_id(id)){return -1;}struct mp_cron cron={0};
 int remove=!expression||!*expression;if(!remove&&(strlen(expression)>63||mp_cron_parse(expression,&cron)))return -1;
 for(unsigned i=0;i<a->schedule_count;i++)if(!strcmp(a->schedules[i].id,id)){
  if(remove){memmove(&a->schedules[i],&a->schedules[i+1],(a->schedule_count-i-1)*sizeof a->schedules[0]);a->schedule_count--;}
  else{snprintf(a->schedules[i].expression,sizeof a->schedules[i].expression,"%s",expression);a->schedules[i].cron=cron;a->schedules[i].last=-1;}
  return 0;
 }
 if(remove){return 0;}if(a->schedule_count==MP_AUTOMATION_SCHEDULES){return -1;}
 struct mp_automation_schedule *s=&a->schedules[a->schedule_count++];memset(s,0,sizeof *s);
 snprintf(s->id,sizeof s->id,"%.40s",id);snprintf(s->expression,sizeof s->expression,"%s",expression);s->cron=cron;s->last=-1;return 0;
}
/* Invalid lines are dropped so one bad edit cannot disable the rest. Returns -1 without the format line. */
static inline int mp_automation_parse(const char *text,struct mp_automation *a)
{
 memset(a,0,sizeof *a);if(strncmp(text,"format=1\n",9))return -1;const char *at=text+9;
 while(*at){
  size_t n=strcspn(at,"\n");char line[160];
  if(n<sizeof line){
   memcpy(line,at,n);line[n]=0;char id[64],rest[128];
   if(sscanf(line,"service %63s",id)==1&&!strncmp(line,"service ",8)&&!strchr(line+8,' '))(void)mp_automation_set_service(a,id,1);
   else if(!strncmp(line,"schedule ",9)&&sscanf(line+9,"%63s %127[^\n]",id,rest)==2&&!mp_automation_schedule_of(a,id))(void)mp_automation_set_schedule(a,id,rest);
  }
  at+=n;if(*at)at++;
 }
 return 0;
}
/* Returns the number of bytes written, or -1 when OUT is too small. */
static inline int mp_automation_format(const struct mp_automation *a,char *out,size_t size)
{
 size_t used=0;int n=snprintf(out,size,"format=1\n");if(n<0||(size_t)n>=size)return -1;used=(size_t)n;
 for(unsigned i=0;i<a->service_count;i++){n=snprintf(out+used,size-used,"service %s\n",a->services[i]);if(n<0||(size_t)n>=size-used)return -1;used+=(size_t)n;}
 for(unsigned i=0;i<a->schedule_count;i++){n=snprintf(out+used,size-used,"schedule %s %s\n",a->schedules[i].id,a->schedules[i].expression);if(n<0||(size_t)n>=size-used)return -1;used+=(size_t)n;}
 return (int)used;
}
/* Due in local minute WALL/60: matches the expression and has not run in that minute. Missed minutes (device off or
 * asleep) are skipped, never replayed. Marks the minute as handled. */
/* Due once per matching minute; missed minutes are not replayed. A wall clock set back by up to 3 hours (a time
 * correction) does not run a job again inside minutes it already passed; set back further (the MP1 RTC ran 11 days
 * ahead before it was corrected), the schedule starts over from the new clock instead of waiting for it to catch up. */
#define MP_AUTOMATION_CLOCK_BACK_MINUTES 180
static inline int mp_automation_due(struct mp_automation_schedule *s,long long minute,const struct tm *local)
{
 if(s->last>=0&&minute<s->last-MP_AUTOMATION_CLOCK_BACK_MINUTES)s->last=-1;
 if(minute<=s->last||!mp_cron_matches(&s->cron,local))return 0;
 s->last=minute;
 return 1;
}
#endif
