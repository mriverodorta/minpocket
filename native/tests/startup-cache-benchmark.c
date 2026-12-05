/* SPDX-License-Identifier: GPL-2.0-only */
/* Diagnostic executable only. Timing is outside the production decoder. */
#define _GNU_SOURCE
#define mp_crc32_ieee mp_crc32_unobserved
#include "../crc32.h"
#undef mp_crc32_ieee
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static uint64_t full_crc_wall_ns,full_crc_cpu_ns,full_crc_bytes;
static unsigned full_crc_calls;
static uint64_t now_ns(clockid_t clock)
{
 struct timespec t;assert(!clock_gettime(clock,&t));
 return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;
}
static uint32_t mp_crc32_ieee(const void *data,size_t size)
{
 /* Decoder blocks are at most1MiB. Only complete larger files enter here.
  * Header checks remain unobserved. This fixture uses no such mutable globals
  * from worker threads: their block calls return through the early branch. */
 if(size<=1048576)return mp_crc32_unobserved(data,size);
 uint64_t wall=now_ns(CLOCK_MONOTONIC),cpu=now_ns(CLOCK_THREAD_CPUTIME_ID);
 uint32_t result=mp_crc32_unobserved(data,size);
 full_crc_cpu_ns+=now_ns(CLOCK_THREAD_CPUTIME_ID)-cpu;
 full_crc_wall_ns+=now_ns(CLOCK_MONOTONIC)-wall;
 full_crc_calls++;full_crc_bytes+=size;
 return result;
}
/* Keep this observer in one translation unit so the compiler cannot silently
 * route the production whole-file call around the wrapper. */
#include "../session/startup-cache.c"

int main(int argc,char **argv)
{
 if(argc!=3){fprintf(stderr,"Usage: %s CAPSULE REPETITIONS\n",argv[0]);return 2;}
 char *end;errno=0;unsigned long count=strtoul(argv[2],&end,10);
 if(errno||*end||count<1||count>100)return 2;
 int input=open(argv[1],O_RDONLY|O_CLOEXEC);if(input<0){perror("capsule");return 1;}
 for(unsigned long run=0;run<count;run++){
  struct mp_startup_header header;int outputs[MP_STARTUP_FILES];
  full_crc_wall_ns=full_crc_cpu_ns=full_crc_bytes=0;full_crc_calls=0;
  uint64_t wall=now_ns(CLOCK_MONOTONIC),cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID);
  int error=mp_startup_decode(input,&header,outputs);
  cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;wall=now_ns(CLOCK_MONOTONIC)-wall;
  if(error){fprintf(stderr,"decode: %d\n",error);close(input);return 1;}
  uint64_t raw=0;
  for(unsigned i=0;i<header.count;i++){
   assert(fcntl(outputs[i],F_GET_SEALS)==(F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
   raw+=header.files[i].raw_bytes;close(outputs[i]);
  }
  printf("{\"run\":%lu,\"combine\":%d,\"packed_bytes\":%"PRIu64",\"raw_bytes\":%"PRIu64
   ",\"decode_wall_ns\":%"PRIu64",\"decode_process_cpu_ns\":%"PRIu64
   ",\"full_crc_wall_ns\":%"PRIu64",\"full_crc_thread_cpu_ns\":%"PRIu64
   ",\"full_crc_bytes\":%"PRIu64",\"full_crc_calls\":%u}\n",
   run,MP_STARTUP_CRC_COMBINE,header.bytes,raw,wall,cpu,full_crc_wall_ns,full_crc_cpu_ns,full_crc_bytes,full_crc_calls);
 }
 close(input);return 0;
}
