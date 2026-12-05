/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "controller-catalog.h"
#include <stdio.h>
#include <string.h>
int mp_controller_id_valid(const char *id){return id&&*id&&strlen(id)<64&&strspn(id,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==strlen(id);}
unsigned mp_controller_ordered(const struct mp_controller_order *order,const mp_controller_info *devices,unsigned count,mp_controller_info *out)
{
 if(!order||!devices||!out||count>MP_CONTROLLERS_MAX||order->count>MP_CONTROLLERS_MAX)return 0;
 unsigned n=0,used=0;
 for(unsigned pass=0;pass<=order->count;pass++)for(unsigned i=0;i<count;i++){
  if(used&(1u<<i)||!mp_controller_id_valid(devices[i].id))continue;
  if(pass<order->count&&strcmp(order->ids[pass],devices[i].id))continue;
  int duplicate=0;for(unsigned j=0;j<n;j++)if(!strcmp(out[j].id,devices[i].id))duplicate=1;
  used|=1u<<i;if(duplicate)continue;out[n]=devices[i];out[n].player=n+1;n++;
 }return n;
}
int mp_controller_move(struct mp_controller_order *order,const mp_controller_info *devices,unsigned count,const char *id,unsigned player)
{
 mp_controller_info rows[MP_CONTROLLERS_MAX];unsigned n=mp_controller_ordered(order,devices,count,rows),at=n;
 if(!player||player>n)return -1;
 for(unsigned i=0;i<n;i++)if(!strcmp(rows[i].id,id))at=i;
 if(at==n)return -1;
 mp_controller_info swap=rows[player-1];rows[player-1]=rows[at];rows[at]=swap;
 /* Replace connected positions, retaining disconnected identities for reconnect. */
 unsigned next=0;struct mp_controller_order result=*order;
 for(unsigned i=0;i<result.count;i++)for(unsigned j=0;j<n;j++)if(!strcmp(result.ids[i],rows[j].id)){snprintf(result.ids[i],64,"%s",rows[next++].id);break;}
 while(next<n&&result.count<MP_CONTROLLERS_MAX){snprintf(result.ids[result.count++],64,"%s",rows[next++].id);}
 if(next!=n)return -1;
 *order=result;return 0;
}
