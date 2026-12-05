/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "../native/sdk/include/minpocket-startup-cache.h"
#include "../native/crc32.h"
#include "../native/vendor/lz4/lz4hc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int component(const char *s,size_t capacity)
{
 size_t n=strlen(s);if(!n||n>=capacity||s[0]=='.')return 0;
 for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||
    (s[i]>='0'&&s[i]<='9')||strchr("-_.+",s[i])))return 0;
 return 1;
}
int main(int argc,char **argv)
{
 if(argc<5||argc>4+(int)MP_STARTUP_FILES||!component(argv[1],40)||!component(argv[2],64))return 2;
 struct mp_startup_header h={.magic="MPSTRT1",.version=1,.count=(unsigned)argc-4};
 strcpy(h.app,argv[1]);strcpy(h.release,argv[2]);
 FILE *out=fopen(argv[3],"wbx");if(!out){perror("Create startup capsule");return 3;}
 int result=4;unsigned char *raw=malloc(MP_STARTUP_FILE_LIMIT),*packed=malloc((size_t)LZ4_compressBound(MP_STARTUP_BLOCK));
 uint64_t total=0;if(!raw||!packed||fwrite(&h,1,sizeof h,out)!=sizeof h)goto done;
 for(unsigned i=0;i<h.count;i++){
  char *spec=strdup(argv[i+4]),*equal=spec?strchr(spec,'='):NULL;if(!equal){free(spec);goto done;}*equal++=0;
  if(!component(spec,64)||strchr(spec,'+')){free(spec);goto done;}
  for(unsigned j=0;j<i;j++)if(!strcmp(spec,h.files[j].name)){free(spec);goto done;}
  FILE *in=fopen(equal,"rb");struct stat st;if(!in||fstat(fileno(in),&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>MP_STARTUP_FILE_LIMIT){if(in)fclose(in);free(spec);goto done;}
  struct mp_startup_file *f=&h.files[i];strcpy(f->name,spec);free(spec);f->raw_bytes=(uint64_t)st.st_size;total+=f->raw_bytes;
  if(total>MP_STARTUP_RAW_LIMIT||fread(raw,1,(size_t)f->raw_bytes,in)!=(size_t)f->raw_bytes){fclose(in);goto done;}fclose(in);
  f->offset=(uint64_t)ftello(out);f->crc=mp_crc32_ieee(raw,(size_t)f->raw_bytes);
  for(uint64_t at=0;at<f->raw_bytes;at+=MP_STARTUP_BLOCK){
   unsigned n=f->raw_bytes-at>MP_STARTUP_BLOCK?MP_STARTUP_BLOCK:(unsigned)(f->raw_bytes-at);
   int compressed=LZ4_compress_HC((char *)raw+at,(char *)packed,(int)n,LZ4_compressBound((int)n),12);if(compressed<=0)goto done;
   struct mp_startup_block b={.packed_bytes=(unsigned)compressed,.raw_bytes=n,.crc=mp_crc32_ieee(raw+at,n)};
   const void *data=packed;if((unsigned)compressed>=n){b.packed_bytes=n;b.flags=1;data=raw+at;}
   if(fwrite(&b,1,sizeof b,out)!=sizeof b||fwrite(data,1,b.packed_bytes,out)!=b.packed_bytes)goto done;f->blocks++;
  }
  f->packed_bytes=(uint64_t)ftello(out)-f->offset;
  fprintf(stderr,"%s raw=%llu packed=%llu blocks=%u\n",f->name,(unsigned long long)f->raw_bytes,(unsigned long long)f->packed_bytes,f->blocks);
 }
 h.bytes=(uint64_t)ftello(out);h.crc=mp_crc32_ieee(&h,sizeof h);
 if(h.bytes>MP_STARTUP_PACKED_LIMIT||fseeko(out,0,SEEK_SET)||fwrite(&h,1,sizeof h,out)!=sizeof h||fflush(out)||fsync(fileno(out)))goto done;
 result=0;
done:
 free(raw);free(packed);if(fclose(out))result=4;if(result)unlink(argv[3]);return result;
}
