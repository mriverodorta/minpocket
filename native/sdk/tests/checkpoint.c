/* SPDX-License-Identifier: MIT */
#include <minpocket-checkpoint.h>
#include <assert.h>
static struct mp_checkpoint_reply saved;
static enum mp_system_operation operation;
static int argument;
int mp_client_system_request(mp_client *c,unsigned id,enum mp_system_operation op,int arg,const void *data,size_t size){(void)c;(void)id;operation=op;argument=arg;if(size){assert(size==sizeof saved);memcpy(&saved,data,size);}return 0;}
int main(void){assert(mp_client_power_checkpoint(NULL,1,2,0,"../invalid")==-1);assert(!mp_client_power_checkpoint(NULL,1,2,0,"0123456789abcdef0123456789abcdef"));assert(operation==MP_SYSTEM_POWER_ACK&&argument==2&&saved.version==1&&!saved.error&&!strcmp(saved.token,"0123456789abcdef0123456789abcdef"));assert(!mp_client_power_checkpoint(NULL,1,2,EIO,NULL)&&saved.error==EIO);assert(mp_client_power_checkpoint(NULL,1,2,-1,NULL)==-1);assert(!mp_client_resume_ready(NULL,4,0)&&operation==MP_SYSTEM_RESUME_READY&&argument==0);return 0;}
