/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_MINPOCKET_CHECKPOINT_H
#define MP_MINPOCKET_CHECKPOINT_H
#include "minpocket.h"
#include <errno.h>
#include <string.h>
/* Optional POWER_ACK payload. A success arms this package-owned opaque token;
 * an error cancels normal shutdown. Ordinary zero-payload ACKs stay valid. */
struct mp_checkpoint_reply {uint32_t version;int32_t error;char token[65];unsigned char reserved[3];};
static inline int mp_client_power_checkpoint(mp_client *client,unsigned request_id,unsigned power_serial,int error,const char *token){
 struct mp_checkpoint_reply reply={.version=1,.error=error};
 if(error<0||error>4095||(!error&&(!token||strlen(token)<32||strlen(token)>64))){errno=EINVAL;return -1;}
 if(!error){for(size_t i=0;token[i];i++)if(!((token[i]>='0'&&token[i]<='9')||(token[i]>='a'&&token[i]<='f'))){errno=EINVAL;return -1;}memcpy(reply.token,token,strlen(token));}
 return mp_client_system_request(client,request_id,MP_SYSTEM_POWER_ACK,(int)power_serial,&reply,sizeof reply);
}
static inline int mp_client_resume_ready(mp_client *client,unsigned request_id,int error){if(error<0||error>4095){errno=EINVAL;return -1;}return mp_client_system_request(client,request_id,MP_SYSTEM_RESUME_READY,error,NULL,0);}
#endif
