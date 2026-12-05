/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../ui-performance.h"
#include <assert.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
static void value(const char *path,unsigned n){FILE *f=fopen(path,"w");assert(f&&fprintf(f,"%u\n",n)>0&&!fclose(f));}
static unsigned current(const char *path){FILE *f=fopen(path,"r");unsigned n=0;assert(f&&fscanf(f,"%u",&n)==1);fclose(f);return n;}
static void wait_for(unsigned n){for(unsigned i=0;i<100;i++){if(current(MP_UI_CPU_POLICY)==n)return;usleep(10000);}assert(!"CPU policy transition timed out");}
int main(void)
{
 if(geteuid()){puts("CPU worker policy-file checks require root.");return 0;}
 value(MP_UI_CPU_POLICY,408000);value(MP_UI_CPU_MAX_POLICY,2100000);value(MP_UI_GPU_POLICY,200000000);
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));pid_t pid=fork();assert(pid>=0);
 if(!pid){if(pair[0]!=3)close(pair[0]);assert(dup2(pair[1],3)==3);if(pair[1]!=3)close(pair[1]);_exit(mp_ui_performance_worker());}
 close(pair[1]);unsigned char hint=1;assert(send(pair[0],&hint,1,0)==1);wait_for(1104000);
 hint=2;assert(send(pair[0],&hint,1,0)==1);wait_for(2100000);
 value(MP_UI_CPU_MAX_POLICY,1200000);assert(send(pair[0],&hint,1,0)==1);wait_for(1200000);
 hint=0;assert(send(pair[0],&hint,1,0)==1);wait_for(408000);assert(current(MP_UI_GPU_POLICY)==200000000);
 value(MP_UI_CPU_MAX_POLICY,2100000);hint=2;assert(send(pair[0],&hint,1,0)==1);wait_for(2100000);
 usleep(450000);wait_for(408000);assert(current(MP_UI_GPU_POLICY)==200000000);
 assert(send(pair[0],&hint,1,0)==1);wait_for(2100000);value(MP_UI_CPU_POLICY,600000);
 hint=0;assert(send(pair[0],&hint,1,0)==1);usleep(50000);assert(current(MP_UI_CPU_POLICY)==600000);
 value(MP_UI_CPU_POLICY,408000);hint=2;assert(send(pair[0],&hint,1,0)==1);wait_for(2100000);close(pair[0]);
 int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&!WEXITSTATUS(status));assert(current(MP_UI_CPU_POLICY)==408000&&current(MP_UI_GPU_POLICY)==200000000);
 unlink(MP_UI_CPU_POLICY);unlink(MP_UI_CPU_MAX_POLICY);unlink(MP_UI_GPU_POLICY);unlink(MP_UI_CPU_LOCK);
 puts("UI/startup maximum, changed policy ceiling, expiry, external policy ownership and disconnect restoration passed.");return 0;
}
