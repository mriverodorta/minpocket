/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define MP_PLATFORM_LIBS_IMPLEMENTATION
#include "platform-libs.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

/* Resolved once per process. The loader searches --library-path / LD_LIBRARY_PATH as for
 * DT_NEEDED libraries, so the libraries stay in the shared platform directory. */
static void *open_library(const char *soname)
{
 void *handle=dlopen(soname,RTLD_NOW|RTLD_LOCAL);
 if(!handle){fprintf(stderr,"MinPocket: %s unavailable: %s\n",soname,dlerror());exit(1);}
 return handle;
}
static void *symbol(void *handle,const char *soname,const char *name)
{
 void *address=dlsym(handle,name);
 if(!address){fprintf(stderr,"MinPocket: %s lacks %s\n",soname,name);exit(1);}
 return address;
}
#define MP_LIB_RESOLVE(name) api.name=(__typeof__(api.name))symbol(handle,soname,#name);
const struct mp_archive_api *mp_archive_api(void)
{
 static struct mp_archive_api api;static int loaded;
 if(!loaded){const char *soname=MP_LIBARCHIVE_SONAME;void *handle=open_library(soname);MP_ARCHIVE_SYMBOLS(MP_LIB_RESOLVE)loaded=1;}
 return &api;
}
const struct mp_crypto_api *mp_crypto_api(void)
{
 static struct mp_crypto_api api;static int loaded;
 if(!loaded){const char *soname=MP_MBEDCRYPTO_SONAME;void *handle=open_library(soname);MP_CRYPTO_SYMBOLS(MP_LIB_RESOLVE)loaded=1;}
 return &api;
}
