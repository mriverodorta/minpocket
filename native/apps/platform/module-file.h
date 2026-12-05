/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_PLATFORM_MODULE_FILE_H
#define MP_PLATFORM_MODULE_FILE_H
/* The caller supplies authoritative installed metadata, never client digests.
 * Run in a bounded disposable worker. Nothing calls this during game startup. */
#include <errno.h>
#include <fcntl.h>
#include <mbedtls/sha256.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define MP_MODULE_LIMIT (16u * 1024u * 1024u)
#define MP_MODULE_COUNT 16u
#define MP_MODULE_KEY_MAX 40u

static inline int mp_module_key_valid(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (!n || n > MP_MODULE_KEY_MAX || !strcmp(s, ".") || !strcmp(s, ".."))
        return 0;
    for (size_t i = 0; i < n; ++i)
        if (!((s[i] >= 'a' && s[i] <= 'z') ||
              (s[i] >= '0' && s[i] <= '9') || strchr("-_.", s[i])))
            return 0;
    return 1;
}

static inline int mp_module_path_valid(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (!n || n > 1023 || s[0] == '/')
        return 0;
    const char *part = s;
    for (size_t i = 0; i <= n; ++i) {
        if (!s[i] || s[i] == '/') {
            size_t length = (size_t)(s + i - part);
            if (!length || (length == 1 && part[0] == '.') ||
                (length == 2 && part[0] == '.' && part[1] == '.'))
                return 0;
            part = s + i + 1;
        } else if (!((s[i] >= 'a' && s[i] <= 'z') ||
                     (s[i] >= 'A' && s[i] <= 'Z') ||
                     (s[i] >= '0' && s[i] <= '9') || strchr("-_+.", s[i])))
            return 0;
    }
    return 1;
}

static inline int mp_module_digest_valid(const char *digest)
{
    return digest && strlen(digest) == 64 &&
        strspn(digest, "0123456789abcdef") == 64;
}

static inline int mp_module_directory_at(int parent, const char *relative)
{
    struct stat st;
    if (!mp_module_path_valid(relative)) { errno = EINVAL; return -1; }
    if (fstat(parent, &st)) return -1;
    if (!S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 0022)) {
        errno = EACCES; return -1;
    }
    int fd = fcntl(parent, F_DUPFD_CLOEXEC, 3);
    if (fd < 0) return -1;
    char path[1024]; strcpy(path, relative);
    char *save = NULL;
    for (char *part = strtok_r(path, "/", &save); part; part = strtok_r(NULL, "/", &save)) {
        int next = openat(fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int error = errno;
        close(fd);
        if (next < 0) { errno = error; return -1; }
        if (fstat(next, &st)) { error = errno; close(next); errno = error; return -1; }
        if (!S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 0022)) {
            close(next); errno = EACCES; return -1;
        }
        fd = next;
    }
    return fd;
}

/* rootfd itself must come from an authoritative installed directory. Every
 * directory and file below it must remain root-owned and not publicly writable.
 * The returned copy, rather than a re-opened pathname, is hashed and sealed. */
static inline int mp_module_seal_at(int rootfd, const char *relative,
                             uint64_t bytes, const char *digest)
{
    int source = -1, result = -1, directory = -1, error = EINVAL;
    struct stat st;
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    if (!mp_module_path_valid(relative) || !bytes || bytes > MP_MODULE_LIMIT ||
        !mp_module_digest_valid(digest))
        goto done;
    if (fstat(rootfd, &st)) { error = errno; goto done; }
    if (!S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 0022)) {
        error = EACCES; goto done;
    }
    directory = fcntl(rootfd, F_DUPFD_CLOEXEC, 3);
    if (directory < 0) { error = errno; goto done; }
    char path[1024];
    strcpy(path, relative);
    char *save = NULL, *part = strtok_r(path, "/", &save);
    while (part) {
        char *next = strtok_r(NULL, "/", &save);
        int fd = openat(directory, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC |
                        O_NONBLOCK | (next ? O_DIRECTORY : 0));
        if (fd < 0) { error = errno; goto done; }
        if (fstat(fd, &st)) { error = errno; close(fd); goto done; }
        if (st.st_uid || (st.st_mode & 0022) ||
            (next ? !S_ISDIR(st.st_mode) : !S_ISREG(st.st_mode))) {
            close(fd); error = EACCES; goto done;
        }
        if (next) { close(directory); directory = fd; }
        else source = fd;
        part = next;
    }
    if (source < 0 || st.st_size < 0 || (uint64_t)st.st_size != bytes ||
        st.st_nlink != 1) { error = EINVAL; goto done; }
    result = memfd_create("minpocket-module", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (result < 0) { error = errno; goto done; }
    if (mbedtls_sha256_starts(&hash, 0)) { error = EIO; goto done; }
    unsigned char buffer[65536], actual[32];
    uint64_t offset = 0;
    while (offset < bytes) {
        size_t count = bytes - offset > sizeof buffer ? sizeof buffer : (size_t)(bytes - offset);
        ssize_t n = pread(source, buffer, count, (off_t)offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { error = n < 0 ? errno : EIO; goto done; }
        size_t at = 0;
        while (at < (size_t)n) {
            ssize_t written = write(result, buffer + at, (size_t)n - at);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { error = written < 0 ? errno : EIO; goto done; }
            at += (size_t)written;
        }
        if (mbedtls_sha256_update(&hash, buffer, (size_t)n)) { error = EIO; goto done; }
        offset += (uint64_t)n;
    }
    if (mbedtls_sha256_finish(&hash, actual)) { error = EIO; goto done; }
    char encoded[65];
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < 32; ++i) {
        encoded[i * 2] = hex[actual[i] >> 4];
        encoded[i * 2 + 1] = hex[actual[i] & 15];
    }
    encoded[64] = 0;
    if (strcmp(encoded, digest)) { error = EBADMSG; goto done; }
    struct stat after;
    if (fstat(source, &after)) { error = errno; goto done; }
    if (after.st_size != st.st_size || after.st_mtim.tv_sec != st.st_mtim.tv_sec ||
        after.st_mtim.tv_nsec != st.st_mtim.tv_nsec ||
        after.st_ctim.tv_sec != st.st_ctim.tv_sec || after.st_ctim.tv_nsec != st.st_ctim.tv_nsec) {
        error = ESTALE; goto done;
    }
    /* dlopen reopens /proc/self/fd/N in the unprivileged owning app.
     * Keep the inode root-owned and immutable, but allow that read/exec open.
     * The four seals, rather than writable permission bits, forbid mutation. */
    if (fchmod(result, 0555) || lseek(result, 0, SEEK_SET) < 0 ||
        fcntl(result, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL)) {
        error = errno; goto done;
    }
    error = 0;
done:
    if (source >= 0) close(source);
    if (directory >= 0) close(directory);
    mbedtls_sha256_free(&hash);
    if (error && result >= 0) { close(result); result = -1; }
    if (error) errno = error;
    return result;
}
#endif
