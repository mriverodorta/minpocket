/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
int ss_credentials_read(struct ss_context *c){
 json_object *o=ss_json_file(SS_ROOT MP_DATA_SETTINGS "/screenscraper.json",4096);if(!o)return -1;const char *u=ss_string(o,"user"),*p=ss_string(o,"password");int ok=*u&&*p&&strlen(u)<sizeof c->user&&strlen(p)<sizeof c->password;if(ok){snprintf(c->user,sizeof c->user,"%s",u);snprintf(c->password,sizeof c->password,"%s",p);}json_object_put(o);return ok?0:-1;
}
int ss_credentials_save(struct ss_context *c){
 json_object *o=json_object_new_object();json_object_object_add(o,"user",json_object_new_string(c->user));json_object_object_add(o,"password",json_object_new_string(c->password));json_object_object_add(o,"verified",json_object_new_boolean(1));const char *text=json_object_to_json_string_ext(o,JSON_C_TO_STRING_PRETTY);int rc=ss_atomic(SS_ROOT MP_DATA_SETTINGS "/screenscraper.json",text,strlen(text));json_object_put(o);return rc;
}
int ss_account_check(struct ss_context *c){
 if(!c->user[0]||!c->password[0]){ss_message(c,NULL,"Account required","Enter your username and password.");return -1;}
 struct ss_buffer b;int code=ss_fetch(c,"ssuserInfos.php",NULL,NULL,256*1024,&b);
 if(code==-3){free(b.data);return -3;}
 if(code!=200){
  free(b.data);char message[192];
  if(code==-2)snprintf(message,sizeof message,"Application API credentials are not configured.");
  else if(c->failure[0])snprintf(message,sizeof message,"Cannot connect to ScreenScraper (%s). Check Wi-Fi and account settings.",c->failure);
  else snprintf(message,sizeof message,"Cannot connect to ScreenScraper. Check Wi-Fi and account settings.");
  ss_message(c,NULL,"Account unavailable",message);return -1;
 }
 const char *data=(const char *)b.data;size_t size=b.size;if(size>=3&&(unsigned char)data[0]==0xef&&(unsigned char)data[1]==0xbb&&(unsigned char)data[2]==0xbf){data+=3;size-=3;}struct json_tokener *tok=json_tokener_new_ex(32);json_object *o=tok?json_tokener_parse_ex(tok,data,(int)size):NULL;free(b.data);if(tok)json_tokener_free(tok);
 json_object *response=ss_field(o,"response"),*user=ss_field(response,"ssuser");
 int ok=!strcasecmp(ss_string(user,"id"),c->user)&&ss_number(user,"maxthreads")>0;
 if(ok){c->max_day=ss_number(user,"maxrequestsperday");c->used_day=ss_number(user,"requeststoday");unsigned long per_minute=ss_number(user,"maxrequestspermin");c->request_delay_ms=per_minute&&per_minute<60?(unsigned)((60000+per_minute-1)/per_minute):1000;}
 if(o)json_object_put(o);if(!ok)ss_message(c,NULL,"Account not accepted","Check your ScreenScraper account settings.");return ok?0:-1;
}
int ss_account(struct ss_context *c){
 if(ss_credentials_read(c)){ss_message(c,NULL,"Account required","Enter your ScreenScraper account.");return -1;}return ss_account_check(c);
}
