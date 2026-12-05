/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_TEMPORARY_SOURCE_H
#define MP_TEMPORARY_SOURCE_H
#include <errno.h>
#include <unistd.h>
/* Only successful atomic removal proves that the source had no entries.
 * Every failed probe retains ordinary copy/synchronization semantics. */
static inline int mp_tmp_empty_source(const char *source)
{
 int saved=errno;int empty=rmdir(source)==0;errno=saved;return empty;
}
#endif
