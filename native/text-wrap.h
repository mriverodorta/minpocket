// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_TEXT_WRAP_H
#define MP_TEXT_WRAP_H
#include "font.h"
#include <ctype.h>
#include <string.h>
enum {MP_TEXT_LINES=16,MP_TEXT_LINE_BYTES=256};
enum mp_text_overflow {MP_TEXT_CLIP=0,MP_TEXT_SENTENCE_ELLIPSIS=1,MP_TEXT_ELLIPSIS=2};
struct mp_text_layout {char lines[MP_TEXT_LINES][MP_TEXT_LINE_BYTES];unsigned count,height,line_height,box_height,ink_height;int ink_top,truncated,sentence_end;};
/* Shared by the launcher and the screen-document renderer. Source text stays intact. */
static inline size_t mp_text_utf8_step(const char *s)
{
 size_t n=1;while(n<4&&s[n]&&((unsigned char)s[n]&0xc0)==0x80)++n;return n;
}
static inline size_t mp_text_trim_right(char *s)
{size_t n=strlen(s);while(n&&isspace((unsigned char)s[n-1]))s[--n]=0;return n;}
static inline size_t mp_text_sentence_boundary(const char *line)
{
 size_t result=0;
 for(size_t i=0;line[i];i++){
  if(line[i]!='.'&&line[i]!='!'&&line[i]!='?')continue;
  if(line[i]=='.'){
   if((i&&line[i-1]=='.')||line[i+1]=='.')continue;
   size_t start=i;while(start&&(isalnum((unsigned char)line[start-1])||line[start-1]=='.'))--start;
   size_t n=i-start;char word[16]={0};
   if(n==1&&isupper((unsigned char)line[start]))continue;
   if(n<sizeof word){
    for(size_t k=0;k<n;k++)word[k]=(char)tolower((unsigned char)line[start+k]);
    const char *abbreviations[]={"mr","mrs","ms","dr","prof","st","vs","etc","e.g","i.e","no","vol","co"};
    int abbreviated=0;for(unsigned k=0;k<sizeof abbreviations/sizeof abbreviations[0];k++)if(!strcmp(word,abbreviations[k]))abbreviated=1;
    if(abbreviated)continue;
   }
  }
  size_t end=i+1;
  while(line[end]=='\"'||line[end]=='\''||line[end]==')'||line[end]==']')++end;
  if(!strncmp(line+end,"”",3)||!strncmp(line+end,"’",3))end+=3;
  if(!line[end]||isspace((unsigned char)line[end]))result=end;
 }
 return result;
}
static inline void mp_text_wrap(const char *source,unsigned width,unsigned height,unsigned max_lines,int truncate,struct mp_text_layout *layout)
{
 memset(layout,0,sizeof *layout);
 if(!source||!height||height>112||!width)return;
 if(max_lines>MP_TEXT_LINES)max_lines=MP_TEXT_LINES;
 unsigned advance=(MP_FONT_ADVANCE*height+3)/MP_FONT_CAP_HEIGHT;
 const char *cursor=source;
 while(*cursor&&layout->count<max_lines){
  while(*cursor==' '||*cursor=='\t')++cursor;
  if(!*cursor)break;
  unsigned n=0,take=0,space=0,pen=0,extent=0;
  while(cursor[n]&&cursor[n]!='\n'&&n<MP_TEXT_LINE_BYTES-5){
   size_t length=mp_text_utf8_step(cursor+n);unsigned end=n+(unsigned)length;if(end>=MP_TEXT_LINE_BYTES)break;
   char glyph[5];memcpy(glyph,cursor+n,length);glyph[length]=0;
   unsigned candidate=pen+mp_font_width_px(glyph,height);if(candidate<extent)candidate=extent;
   if(candidate>width)break;
   if(cursor[n]==' '||cursor[n]=='\t')space=n;
   take=end;n=end;extent=candidate;pen+=advance;
  }
  if(!take)break;
  if(cursor[take]&&cursor[take]!='\n'&&!isspace((unsigned char)cursor[take])&&space)take=space;
  char *line=layout->lines[layout->count++];memcpy(line,cursor,take);line[take]=0;mp_text_trim_right(line);
  cursor+=take;if(*cursor=='\n'||*cursor==' '||*cursor=='\t')++cursor;
 }
 while(isspace((unsigned char)*cursor))++cursor;
 layout->truncated=!!*cursor;
 if(truncate&&layout->truncated&&layout->count){
  char *last=layout->lines[layout->count-1];size_t boundary=truncate==MP_TEXT_SENTENCE_ELLIPSIS?mp_text_sentence_boundary(last):0;
  if(boundary){last[boundary]=0;layout->sentence_end=1;}
  else {
   size_t n=mp_text_trim_right(last);char marked[MP_TEXT_LINE_BYTES];
   for(;;){
    if(n+4<=sizeof marked){memcpy(marked,last,n);memcpy(marked+n,"...",4);if(mp_font_width_px(marked,height)<=width){memcpy(last,marked,n+4);break;}}
    if(!n){last[0]=0;break;}
    size_t word=n;while(word&&!isspace((unsigned char)last[word-1]))--word;
    if(word){n=word;while(n&&isspace((unsigned char)last[n-1]))--n;}
    else {--n;while(n&&((unsigned char)last[n]&0xc0)==0x80)--n;}
    last[n]=0;
   }
  }
 }
 if(layout->count){
  int first=0,last=0,found=0;unsigned pitch=mp_font_line_height_px(height);
  for(unsigned i=0;i<layout->count;i++){
   int top,bottom;mp_font_ink_bounds_px(layout->lines[i],height,&top,&bottom);
   if(bottom<=top)continue;
   top+=(int)(i*pitch);bottom+=(int)(i*pitch);
   if(!found||top<first)first=top;
   if(!found||bottom>last)last=bottom;
   found=1;
  }
  layout->ink_top=first;layout->ink_height=(unsigned)(last-first);
  layout->line_height=pitch;layout->height=layout->box_height=layout->count*pitch;
 }
}
static inline unsigned mp_text_last_line_offset(const struct mp_text_layout *layout,unsigned height)
{return layout&&layout->count?(layout->count-1)*mp_font_line_height_px(height):0;}

#endif
