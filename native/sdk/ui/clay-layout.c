#define _GNU_SOURCE
/* SPDX-License-Identifier: GPL-2.0-only */
#include "../include/minpocket-layout.h"
#include <stdlib.h>
#include <math.h>
#include <pthread.h>
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#endif
#define CLAY_IMPLEMENTATION
#include "../../vendor/clay/clay.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
struct layout_thread { Clay_Context *context;void *arena;mp_ui_layout_metrics metrics;unsigned error; };
static _Thread_local struct layout_thread engine;
static pthread_mutex_t clay_lock;
static pthread_once_t clay_once=PTHREAD_ONCE_INIT;
static void clay_mutex_init(void){pthread_mutexattr_t attr;pthread_mutexattr_init(&attr);pthread_mutexattr_settype(&attr,PTHREAD_MUTEX_RECURSIVE);pthread_mutex_init(&clay_lock,&attr);pthread_mutexattr_destroy(&attr);}
void mp_ui_clay_lock(void){pthread_once(&clay_once,clay_mutex_init);pthread_mutex_lock(&clay_lock);}
void mp_ui_clay_unlock(void){pthread_mutex_unlock(&clay_lock);}
static void clay_error(Clay_ErrorData error){(void)error;engine.error=1;}
static int prepare(void)
{
 if(engine.context)return 0;
 Clay_SetCurrentContext(NULL);Clay_SetMaxElementCount(128);Clay_SetMaxMeasureTextCacheWordCount(128);
 size_t bytes=Clay_MinMemorySize();engine.arena=malloc(bytes);if(!engine.arena)return -1;
 engine.context=Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(bytes,engine.arena),(Clay_Dimensions){960,720},(Clay_ErrorHandler){clay_error,NULL});
 if(!engine.context||engine.error){free(engine.arena);engine.arena=NULL;engine.context=NULL;return -1;}
 engine.metrics.arena_bytes=bytes;return 0;
}
static int snap_pixel(float value,enum mp_ui_layout_snap snap)
{return (int)floorf(value+(snap==MP_UI_LAYOUT_NEAREST?.5f:0));}
int mp_ui_layout_arrange(mp_ui_bounds box,enum mp_ui_layout_axis axis,unsigned gap,
 enum mp_ui_layout_align main_align,enum mp_ui_layout_align cross_align,enum mp_ui_layout_snap snap,
 const mp_ui_layout_item *items,unsigned count,mp_ui_bounds *result)
{
 if(!items||!result||!count||count>64||box.width<0||box.height<0||box.width>8192||box.height>8192||gap>8192||(unsigned)axis>MP_UI_LAYOUT_COLUMN||(unsigned)main_align>MP_UI_LAYOUT_END||(unsigned)cross_align>MP_UI_LAYOUT_END||(unsigned)snap>MP_UI_LAYOUT_NEAREST||box.x < -8192||box.x>8192||box.y < -8192||box.y>8192)return -1;
 unsigned fixed=gap*(count-1),weight=0;
 for(unsigned i=0;i<count;i++){if(items[i].size>8192||items[i].weight>8192||items[i].cross>8192)return -1;fixed+=items[i].size;if(!items[i].size)weight+=items[i].weight;}
 mp_ui_clay_lock();
 Clay_Context *previous=Clay_GetCurrentContext();engine.error=0;
 if(prepare()){Clay_SetCurrentContext(previous);engine.metrics.failures++;mp_ui_clay_unlock();return -1;}
 Clay_SetCurrentContext(engine.context);Clay_SetLayoutDimensions((Clay_Dimensions){box.width,box.height});Clay_BeginLayout();
 unsigned span=axis==MP_UI_LAYOUT_ROW?(unsigned)box.width:(unsigned)box.height;
 unsigned remaining=span>fixed?span-fixed:0;
 unsigned clay_align[]={0,2,1};
 Clay_LayoutAlignmentX ax=(Clay_LayoutAlignmentX)clay_align[axis==MP_UI_LAYOUT_ROW?main_align:cross_align];
 Clay_LayoutAlignmentY ay=(Clay_LayoutAlignmentY)clay_align[axis==MP_UI_LAYOUT_ROW?cross_align:main_align];
 CLAY({.id=CLAY_ID("sdk-layout-root"),.layout={.sizing={CLAY_SIZING_FIXED(box.width),CLAY_SIZING_FIXED(box.height)},.childGap=(uint16_t)gap,.childAlignment={ax,ay},.layoutDirection=axis==MP_UI_LAYOUT_ROW?CLAY_LEFT_TO_RIGHT:CLAY_TOP_TO_BOTTOM}}){
  for(unsigned i=0;i<count;i++){
   float size=(float)items[i].size;
   if(!size)size=weight?(float)remaining*items[i].weight/weight:0;
   Clay_Sizing sizing=axis==MP_UI_LAYOUT_ROW?(Clay_Sizing){CLAY_SIZING_FIXED(size),items[i].cross?CLAY_SIZING_FIXED(items[i].cross):CLAY_SIZING_GROW(0)}:(Clay_Sizing){items[i].cross?CLAY_SIZING_FIXED(items[i].cross):CLAY_SIZING_GROW(0),CLAY_SIZING_FIXED(size)};
   CLAY({.id=CLAY_IDI("sdk-layout-child",i),.layout={.sizing=sizing}}){}
  }
 }
 (void)Clay_EndLayout();
 for(unsigned i=0;i<count;i++){Clay_ElementData data=Clay_GetElementData(CLAY_IDI("sdk-layout-child",i));if(!data.found){engine.error=1;break;}Clay_BoundingBox b=data.boundingBox;result[i]=(mp_ui_bounds){box.x+snap_pixel(b.x,snap),box.y+snap_pixel(b.y,snap),snap_pixel(b.x+b.width,snap)-snap_pixel(b.x,snap),snap_pixel(b.y+b.height,snap)-snap_pixel(b.y,snap)};}
 Clay_SetCurrentContext(previous);mp_ui_clay_unlock();engine.metrics.layouts++;if(engine.error){engine.metrics.failures++;return -1;}return 0;
}
mp_ui_layout_metrics mp_ui_layout_get_metrics(void){return engine.metrics;}
void mp_ui_layout_release(void){mp_ui_clay_lock();if(Clay_GetCurrentContext()==engine.context)Clay_SetCurrentContext(NULL);free(engine.arena);engine=(struct layout_thread){0};mp_ui_clay_unlock();}
