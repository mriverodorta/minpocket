/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-document.h"
int main(void){
 mp_client *client=mp_client_open(0);mp_ui_document *document=mp_ui_document_create(64,128);
 if(!client||!document){mp_ui_document_destroy(document);if(client)mp_client_close(client);return 1;}
 int dirty=1,status=0;
 for(;;){
  if(dirty){uint32_t *pixels=mp_client_begin_frame(client);if(pixels){
   if(mp_ui_document_begin(document,MP_WIDTH,MP_HEIGHT)){status=1;break;}
   CLAY({.layout={.sizing={CLAY_SIZING_FIXED(MP_WIDTH),CLAY_SIZING_FIXED(MP_HEIGHT)},.padding=CLAY_PADDING_ALL(32),.layoutDirection=CLAY_TOP_TO_BOTTOM,.childGap=24},.backgroundColor=mp_ui_clay_color(MP_TC_BACKGROUND)}){
    CLAY_TEXT(CLAY_STRING("Shared SDK theme"),CLAY_TEXT_CONFIG({.fontSize=28,.textColor=mp_ui_clay_color(MP_TC_TEXT)}));
    Clay_String name={.length=(int)0,.chars=mp_theme_get()->name};while(name.chars[name.length])name.length++;
    CLAY_TEXT(name,CLAY_TEXT_CONFIG({.fontSize=21,.textColor=mp_ui_clay_color(MP_TC_ACCENT)}));
   }
   mp_ui_canvas canvas={pixels,MP_WIDTH,MP_HEIGHT,1,MP_WIDTH};
   if(mp_ui_document_end(document,&canvas,NULL,NULL)||mp_client_present(client)){status=1;break;}dirty=0;
  }}
  mp_event event;int ready=mp_client_poll(client,&event,250);if(ready<0){status=1;break;}if(!ready)continue;
  if(event.type==MP_EVENT_QUIT)break;
  if(event.type==MP_EVENT_THEME||event.type==MP_EVENT_STYLE||event.type==MP_EVENT_FOCUS)dirty=1;
 }
 mp_ui_document_destroy(document);mp_client_close(client);return status;
}
