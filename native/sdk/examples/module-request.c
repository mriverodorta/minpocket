/* SPDX-License-Identifier: GPL-2.0-only */
/* Integrate these functions into the application's existing SDK event loop.
 * The caller owns the one mp_client and dispatches all other events normally.
 * Initialize request with {.fd=-1}. After consuming/closing a successful fd,
 * reset it to -1 before starting another request. */
#include <minpocket.h>
#include <errno.h>
#include <unistd.h>

struct example_module_request {unsigned id;int pending,fd,error;};
int example_module_start(mp_client *client,struct example_module_request *request,
                          unsigned id,const char *key)
{
    if(!request||request->pending||request->fd>=0){errno=EBUSY;return -1;}
    if(mp_client_open_module(client,id,key))return -1;
    *request=(struct example_module_request){id,1,-1,0};
    return 0;
}
void example_module_event(mp_client *client,struct example_module_request *request,
                           const mp_event *event)
{
    if(!request||!event)return;
    if(event->type==MP_EVENT_POWER_PREPARE||event->type==MP_EVENT_QUIT||
       (event->type==MP_EVENT_FOCUS&&!event->a)){
        if(request->pending){mp_client_cancel_module(client,request->id);request->pending=0;request->error=ECANCELED;}
        /* The application's ordinary Power/focus/quit handler must still run. */
    }
    if(event->type==MP_EVENT_FILE&&(unsigned)event->a==request->id){
        int fd=mp_client_take_fd(client); /* Consume before the next SDK poll. */
        if(!request->pending){if(fd>=0)close(fd);return;}
        request->error=event->b>0?event->b:event->b<0?EIO:fd<0?EIO:0;
        request->pending=0;
        if(request->error){if(fd>=0)close(fd);}else request->fd=fd;
        /* Use the verified descriptor only with the module's documented ABI.
         * A library consumer must check its exact ABI/build identity before
         * invoking callbacks. Close fd after the loader has consumed it. */
    }
}
