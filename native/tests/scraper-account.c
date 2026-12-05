/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../scraper/scraper.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static const char *reply;
static int response=200;
int ss_fetch(struct ss_context *c,const char *endpoint,const char *query,const char *unused,unsigned limit,struct ss_buffer *out){
 (void)query;(void)unused;assert(!strcmp(endpoint,"ssuserInfos.php"));if(response!=200)snprintf(c->failure,sizeof c->failure,response<0?"curl 6: Could not resolve hostname":"HTTP %d",response);else c->failure[0]=0;assert(limit>=strlen(reply));memset(out,0,sizeof *out);out->data=(unsigned char *)strdup(reply);out->size=strlen(reply);return response;
}
void ss_message(struct ss_context *c,const char *title,const char *stage,const char *message){(void)title;(void)stage;snprintf(c->status.message,sizeof c->status.message,"%s",message?message:"");}
int main(void){
 assert(!ss_mkdir(SS_ROOT));assert(!ss_mkdir(SS_ROOT MP_DATA_SYSTEM));assert(!ss_mkdir(SS_ROOT MP_DATA_SETTINGS));
 struct ss_context c={0};snprintf(c.user,sizeof c.user,"fixture-user");snprintf(c.password,sizeof c.password,"fixture-secret");
 reply="{\"response\":{\"ssuser\":{\"id\":\"fixture-user\",\"maxthreads\":\"1\",\"maxrequestsperday\":\"2000\",\"requeststoday\":\"12\",\"maxrequestspermin\":\"30\"}}}";
 assert(!ss_account_check(&c)&&c.max_day==2000&&c.used_day==12&&c.request_delay_ms==2000);assert(!ss_credentials_save(&c));
 struct ss_context stored={0};assert(!ss_credentials_read(&stored)&&!strcmp(stored.user,c.user)&&!strcmp(stored.password,c.password));
 struct stat st;assert(!stat(SS_ROOT MP_DATA_SETTINGS "/screenscraper.json",&st)&&!(st.st_mode&0077));
 response=401;assert(ss_account_check(&c));assert(!strstr(c.status.message,"fixture-secret")&&strstr(c.status.message,"(HTTP 401)"));
 response=-1;assert(ss_account_check(&c)&&strstr(c.status.message,"(curl 6: Could not resolve hostname)"));
 response=200;reply="{\"response\":{\"ssuser\":{\"id\":\"someone-else\",\"maxthreads\":\"1\"}}}";assert(ss_account_check(&c));
 reply="{\"response\":{\"ssuser\":{\"id\":\"fixture-user\",\"maxthreads\":\"0\"}}}";assert(ss_account_check(&c));
 reply="not json";assert(ss_account_check(&c));reply="{\"password\":\"fixture-secret\"}";assert(ss_account_check(&c)&&!strstr(c.status.message,"fixture-secret"));
 assert(!ss_credentials_read(&stored)&&!strcmp(stored.user,"fixture-user"));
 puts("Scraper account: mocked success, quota pacing, rejection with its HTTP/curl detail, malformed response, credential persistence and redaction passed.");return 0;
}
