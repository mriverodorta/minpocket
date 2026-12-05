/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned be16(const unsigned char *p){return (unsigned)p[0]*256+p[1];}
static uint32_t be32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static void put16(unsigned char *p,unsigned v){p[0]=v>>8;p[1]=v;}
static void put32(unsigned char *p,unsigned v){p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
#include "../../font-resource-check.inc"
static unsigned char *table(unsigned char *p,const char *tag){for(unsigned i=0;i<be16(p+4);i++)if(!memcmp(p+12+i*16,tag,4))return p+12+i*16;assert(0);return NULL;}
int main(int argc,char **argv){
 assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0&&!fseek(f,0,SEEK_SET));unsigned char *original=malloc(size),*p=malloc(size);assert(original&&p&&fread(original,1,size,f)==(size_t)size);fclose(f);unsigned units=0;assert(font_resource_safe(original,size,&units));
 for(unsigned test=0;test<8;test++){
  memcpy(p,original,size);unsigned char *record;
  switch(test){
  case 0:record=table(p,"maxp");put32(record+8,size);put32(record+12,0);break;
  case 1:record=table(p,"head");put32(record+12,2);break;
  case 2:record=table(p,"cmap");put32(p+be32(record+8)+8,size);break;
  case 3:record=table(p,"hhea");put16(p+be32(record+8)+34,65535);break;
  case 4:record=table(p,"loca");put32(record+12,0);break;
  case 5:record=table(p,"glyf");put32(record+12,0);break;
  case 6:record=table(p,"cmap");memcpy(record,"GPOS",4);break;
  default:put16(p+4,65535);break;
  }
  assert(!font_resource_safe(p,size,&units));
 }
 free(p);free(original);puts("Restricted font validation: eight internal-offset/table-size regressions passed.");return 0;
}
