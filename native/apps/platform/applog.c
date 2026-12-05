/* SPDX-License-Identifier: GPL-2.0-only */
/* minpocket-applog: per-app log writer (s6-log/svlogd pattern). Copies stdin (the app's output pipe) to stdout
 * (the app's log file, opened O_APPEND by minpocket-app-exec), prefixing every line with the time since boot in
 * milliseconds ("[   1234.567] "), truncating the log when it would exceed 1 MiB, and exits at end of
 * output. libc only. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define LIMIT (1024 * 1024)
static int full_write(const char *data, size_t n)
{
    for (size_t at = 0; at < n;) {
        ssize_t w = write(1, data + at, n - at);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return -1;
        at += (size_t)w;
    }
    return 0;
}
int main(void)
{
    char buffer[16384], out[16384 + 8192];
    int line_start = 1;
    for (;;) {
        ssize_t n = read(0, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        struct timespec now;
        clock_gettime(CLOCK_BOOTTIME, &now);
        char stamp[32];
        int stamp_length = snprintf(stamp, sizeof stamp, "[%8lld.%03ld] ", (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000,
                                    (now.tv_nsec / 1000) % 1000);
        size_t used = 0;
        for (ssize_t i = 0; i < n; ++i) {
            if (line_start) {
                if (used + (size_t)stamp_length > sizeof out)
                    break;
                for (int k = 0; k < stamp_length; ++k)
                    out[used++] = stamp[k];
                line_start = 0;
            }
            out[used++] = buffer[i];
            if (buffer[i] == '\n')
                line_start = 1;
            if (used + (size_t)stamp_length + 1 >= sizeof out) {
                if (full_write(out, used))
                    return 1;
                used = 0;
            }
        }
        struct stat st;
        if (!fstat(1, &st) && st.st_size + (off_t)used > LIMIT && ftruncate(1, 0))
            break;
        if (full_write(out, used))
            return 1;
    }
    return fsync(1) ? 1 : 0;
}
