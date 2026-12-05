/* SPDX-License-Identifier: MIT */
#include <minpocket-checkpoint.h>
/* Supply these application-specific operations. Each returns zero or errno. */
int application_commit_checkpoint(char token[65]);
void application_pause(int);
int application_power_event(mp_client *client,const mp_event *event)
{
 if(event->type==MP_EVENT_POWER_RESUMED){application_pause(0);return 0;}
 if(event->type!=MP_EVENT_POWER_PREPARE)return 0;
 application_pause(1);
 if(event->a==MP_POWER_SLEEP)return mp_client_system_request(client,1,MP_SYSTEM_POWER_ACK,(int)event->serial,NULL,0);
 char token[65]={0};int error=application_commit_checkpoint(token);
 return mp_client_power_checkpoint(client,1,event->serial,error,token);
}
