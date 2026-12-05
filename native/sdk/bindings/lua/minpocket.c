/* SPDX-License-Identifier: GPL-2.0-only */
#include <lua.h>
#include <lauxlib.h>
#include <limits.h>
#include <string.h>
#include "minpocket.h"
#define CONTEXT "MinPocket.Context.v1"
static mp_client **handle(lua_State *L){return luaL_checkudata(L,1,CONTEXT);}
static mp_client *live(lua_State *L){mp_client *c=*handle(L);luaL_argcheck(L,c!=NULL,1,"closed context");return c;}
static int integer(lua_State *L,int n){lua_Integer i=luaL_checkinteger(L,n);luaL_argcheck(L,i>=INT_MIN&&i<=INT_MAX,n,"integer exceeds C int range");return (int)i;}
static unsigned natural(lua_State *L,int n){lua_Integer i=luaL_checkinteger(L,n);luaL_argcheck(L,i>=0&&(lua_Unsigned)i<=UINT_MAX,n,"integer exceeds unsigned range");return (unsigned)i;}
static const char *text(lua_State *L,int n){size_t len;const char *s=luaL_checklstring(L,n,&len);luaL_argcheck(L,strlen(s)==len,n,"embedded NUL");return s;}
static int close_context(lua_State *L){mp_client **c=handle(L);if(*c){mp_client_close(*c);*c=NULL;}return 0;}
static int now_ms(lua_State *L){lua_pushinteger(L,(lua_Integer)mp_client_now_ms());return 1;}
static int open_context(lua_State *L){int headless=lua_toboolean(L,1);mp_client **c=lua_newuserdatauv(L,sizeof *c,0);*c=NULL;luaL_setmetatable(L,CONTEXT);*c=mp_client_open(headless);if(!*c)return luaL_error(L,"Cannot connect to the MinPocket session");return 1;}
static int poll_context(lua_State *L){mp_event e;int rc=mp_client_poll(live(L),&e,(int)luaL_optinteger(L,2,250));if(rc<0)return luaL_error(L,"MinPocket session disconnected");if(!rc){lua_pushnil(L);return 1;}lua_createtable(L,0,7);
#define FIELD(name) lua_pushinteger(L,e.name);lua_setfield(L,-2,#name)
 FIELD(type);FIELD(serial);FIELD(a);FIELD(b);FIELD(c);
#undef FIELD
 lua_pushstring(L,e.text);lua_setfield(L,-2,"text");return 1;}
static int begin_context(lua_State *L){lua_pushboolean(L,mp_client_begin_frame(live(L))!=NULL);return 1;}
static int audio_context(lua_State *L){mp_client *c=live(L);luaL_checktype(L,2,LUA_TTABLE);luaL_argcheck(L,lua_rawlen(L,2)==960,2,"480 stereo frames required");int16_t samples[960];for(int i=0;i<960;i++){lua_rawgeti(L,2,i+1);int v=integer(L,-1);luaL_argcheck(L,v>=INT16_MIN&&v<=INT16_MAX,2,"PCM sample exceeds int16");samples[i]=(int16_t)v;lua_pop(L,1);}lua_pushinteger(L,mp_client_audio(c,samples,480));return 1;}
static int notify_context(lua_State *L)
{
 mp_client *client=live(L);
 int type=integer(L,2);
 const char *message=text(L,3);
 const uint8_t *icon=NULL;
 if(!lua_isnoneornil(L,4)){
  size_t length;
  icon=(const uint8_t *)luaL_checklstring(L,4,&length);
  luaL_argcheck(L,length==MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE,4,"32x32 alpha mask required");
 }
 lua_pushinteger(L,mp_client_notify(client,type,message,icon));
 return 1;
}
static int system_request(lua_State *L)
{
 size_t length=0;
 const char *data=luaL_optlstring(L,5,NULL,&length);
 int result=mp_client_system_request(live(L),natural(L,2),integer(L,3),integer(L,4),data,length);
 lua_pushinteger(L,result);
 return 1;
}
static int system_data(lua_State *L)
{
 char data[MP_SYSTEM_DATA_MAX];
 int size=mp_client_system_data(live(L),data,sizeof data);
 if(size<0)return luaL_error(L,"Cannot read system response");
 lua_pushlstring(L,data,(size_t)size);
 volatile char *clear=data;
 for(int i=0;i<size;i++)clear[i]=0;
 return 1;
}
static int call_context(lua_State *L){mp_client *c=live(L);int rc=-1;switch((int)lua_tointeger(L,lua_upvalueindex(1))){
 case 0:rc=mp_client_focused(c);break;
 case 1:rc=mp_client_present(c);break;
 case 2:rc=mp_client_clear(c,natural(L,2));break;
 case 3:rc=mp_client_rect(c,integer(L,2),integer(L,3),integer(L,4),integer(L,5),natural(L,6));break;
 case 4:rc=mp_client_home(c);break;
 case 5:rc=mp_client_tray(c,integer(L,2),integer(L,3),text(L,4));break;
 case 6:rc=mp_client_tray_text(c,integer(L,2),text(L,3),lua_toboolean(L,4));break;
 case 7:rc=mp_client_subscribe(c,text(L,2));break;
 case 8:rc=mp_client_unsubscribe(c,text(L,2));break;
 case 9:rc=mp_client_publish(c,text(L,2),integer(L,3));break;
 case 10:rc=mp_client_watch(c,natural(L,2),natural(L,3),text(L,4));break;
 case 11:rc=mp_client_unwatch(c,natural(L,2));break;
 case 12:rc=mp_client_cron(c,natural(L,2),text(L,3));break;
 case 13:rc=mp_client_interval(c,natural(L,2),natural(L,3));break;
 case 14:rc=mp_client_open_file(c,natural(L,2),natural(L,3),text(L,4),natural(L,5));break;
 case 15:rc=mp_client_take_fd(c);break;
 case 17:rc=mp_client_wait(c,integer(L,2),integer(L,3));break;
 case 18:rc=mp_client_progress(c,integer(L,2),text(L,3));break;
 case 16:rc=mp_client_text(c,integer(L,2),integer(L,3),natural(L,4),text(L,5),natural(L,6));break;
 }lua_pushinteger(L,rc);return 1;}
int luaopen_minpocket(lua_State *L)
{
 if(mp_client_abi()!=1)return luaL_error(L,"Unsupported MinPocket C ABI");
 luaL_newmetatable(L,CONTEXT);lua_pushcfunction(L,close_context);lua_setfield(L,-2,"__gc");lua_pushcfunction(L,close_context);lua_setfield(L,-2,"__close");lua_pushvalue(L,-1);lua_setfield(L,-2,"__index");lua_pushcfunction(L,close_context);lua_setfield(L,-2,"close");lua_pushcfunction(L,poll_context);lua_setfield(L,-2,"poll");lua_pushcfunction(L,begin_context);lua_setfield(L,-2,"begin_frame");lua_pushcfunction(L,audio_context);lua_setfield(L,-2,"audio");
 lua_pushcfunction(L,notify_context);lua_setfield(L,-2,"notify");
 lua_pushcfunction(L,system_request);lua_setfield(L,-2,"system_request");
 lua_pushcfunction(L,system_data);lua_setfield(L,-2,"system_data");
 const char *names[]={"focused","present","clear","rect","home","tray","tray_text","subscribe","unsubscribe","publish","watch","unwatch","cron","interval","open_file","take_fd","text","wait","progress"};for(unsigned i=0;i<sizeof names/sizeof names[0];i++){lua_pushinteger(L,i);lua_pushcclosure(L,call_context,1);lua_setfield(L,-2,names[i]);}lua_pop(L,1);
 lua_newtable(L);lua_pushcfunction(L,now_ms);lua_setfield(L,-2,"now_ms");lua_pushcfunction(L,open_context);lua_setfield(L,-2,"open");
 const char *notification_names[]={"NOTIFICATION_NEUTRAL","NOTIFICATION_INFO","NOTIFICATION_ALERT","NOTIFICATION_WARNING","NOTIFICATION_ERROR"};
 for(int i=MP_NOTIFICATION_NEUTRAL;i<=MP_NOTIFICATION_ERROR;i++){lua_pushinteger(L,i);lua_setfield(L,-2,notification_names[i]);}
 const char *system_names[]={"CLIPBOARD_GET","CLIPBOARD_SET","STORAGE_LIST","STORAGE_MOUNT","STORAGE_UNMOUNT","STORAGE_EJECT",
                            "POWER_WATCH","POWER_ACK","LOG","NETWORK_STATUS","NETWORK_PROBE","SECRET_GET","SECRET_SET","SECRET_DELETE"};
 for(unsigned i=0;i<sizeof system_names/sizeof system_names[0];i++){lua_pushinteger(L,i+1);lua_setfield(L,-2,system_names[i]);}
 lua_pushinteger(L,MP_SYSTEM_INSTALL_REQUEST);lua_setfield(L,-2,"INSTALL_REQUEST");
 lua_pushinteger(L,MP_EVENT_SYSTEM_REPLY);lua_setfield(L,-2,"SYSTEM_REPLY");
 lua_pushinteger(L,MP_EVENT_POWER_PREPARE);lua_setfield(L,-2,"POWER_PREPARE");
 lua_pushinteger(L,MP_EVENT_POWER_RESUMED);lua_setfield(L,-2,"POWER_RESUMED");
 lua_pushinteger(L,MP_POWER_SLEEP);lua_setfield(L,-2,"POWER_SLEEP");
 lua_pushinteger(L,MP_POWER_SHUTDOWN);lua_setfield(L,-2,"POWER_SHUTDOWN");
 const char *constants[]={"INPUT","FOCUS","FRAME_DONE","QUIT","SYSTEM","TIMER","FILE","RESULT","WIDTH","HEIGHT","TASK","DOWNLOAD","WARNING","HIDDEN","BUSY","ERROR","APP","LIBRARY","READ","WRITE","APPEND","LIST","COMMAND_SUBSCRIBE","COMMAND_UNSUBSCRIBE","COMMAND_PUBLISH","COMMAND_WATCH","COMMAND_UNWATCH","COMMAND_CRON","COMMAND_INTERVAL","COMMAND_OPEN_FILE"};int values[]={4,5,6,9,18,23,25,27,960,720,0,1,2,-1,-2,13,0,1,0,1,2,3,15,16,17,19,20,21,22,24};for(unsigned i=0;i<sizeof values/sizeof values[0];i++){lua_pushinteger(L,values[i]);lua_setfield(L,-2,constants[i]);}return 1;
}
