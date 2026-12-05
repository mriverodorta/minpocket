// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "copy-files.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

enum { COPY_DEPTH = 64, CHUNK = 128 * 1024 };

struct copy {
    struct copy_state *state;
    char *buffer;
    uint64_t total, copied;
    ino_t stage_inode;
    dev_t stage_device;
    int fat_names;
};

/* exFAT and FAT reject  " * / : < > ? \ |  and control characters, and Linux drops trailing dots.
 * Copies to those volumes replace each such character (and trailing spaces or dots) with '_'.
 * Returns the name to create; *changed is set when it differs from the source name. */
static const char *target_name(const struct copy *copy, const char *name, char out[256], int *changed)
{
    *changed = 0;
    if (!copy->fat_names)
        return name;
    size_t length = strnlen(name, 255);
    memcpy(out, name, length);
    out[length] = 0;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)out[i];
        if (c < 32 || strchr("\"*:<>?\\|", c)) {
            out[i] = '_';
            *changed = 1;
        }
    }
    for (size_t i = length; i && (out[i - 1] == '.' || out[i - 1] == ' '); i--) {
        out[i - 1] = '_';
        *changed = 1;
    }
    return out;
}

static int same_file(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

static int unchanged(const struct stat *a, const struct stat *b)
{
    return same_file(a, b) && a->st_size == b->st_size &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
           a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
           a->st_ctim.tv_sec == b->st_ctim.tv_sec &&
           a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

static int open_source(int parent, const char *name, struct stat *info)
{
    struct stat before;
    if (fstatat(parent, name, &before, AT_SYMLINK_NOFOLLOW))
        return -1;
    if (!S_ISREG(before.st_mode) && !S_ISDIR(before.st_mode)) {
        errno = EOPNOTSUPP;
        return -1;
    }
    int fd = openat(parent, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK |
                    (S_ISDIR(before.st_mode) ? O_DIRECTORY : 0));
    if (fd < 0)
        return -1;
    int error = fstat(fd, info) ? errno :
                !unchanged(&before, info) || info->st_mode != before.st_mode ? ESTALE : 0;
    if (error) {
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

static DIR *list_directory(int fd)
{
    int scan = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (scan < 0)
        return NULL;
    DIR *dir = fdopendir(scan);
    if (!dir) {
        int error = errno;
        close(scan);
        errno = error;
    }
    return dir;
}

static int dot_entry(const char *name)
{
    return !strcmp(name, ".") || !strcmp(name, "..");
}

static int copy_regular(struct copy *copy, int input, int output, uint64_t remaining)
{
    while (remaining) {
        if (atomic_load(&copy->state->cancel))
            return ECANCELED;
        size_t chunk = remaining > CHUNK ? CHUNK : (size_t)remaining;
        ssize_t size = read(input, copy->buffer, chunk);
        if (size < 0 && errno == EINTR)
            continue;
        if (size <= 0)
            return size < 0 ? errno : ESTALE;
        for (ssize_t offset = 0; offset < size;) {
            ssize_t written = write(output, copy->buffer + offset, (size_t)(size - offset));
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0)
                return written < 0 ? errno : EIO;
            offset += written;
        }
        remaining -= (uint64_t)size;
        copy->copied += (uint64_t)size;
        long double percent = copy->total ? (long double)copy->copied * 99 / copy->total : 0;
        atomic_store(&copy->state->percent, percent < 99 ? (unsigned)percent : 99);
    }
    return 0;
}

/* A negative target measures the source tree. A real target writes into staging. */
static int walk(struct copy *copy, int source, const struct stat *info, int target,
                const char *name, unsigned depth)
{
    if (atomic_load(&copy->state->cancel))
        return ECANCELED;
    if (info->st_dev == copy->stage_device && info->st_ino == copy->stage_inode)
        return EINVAL;
    int directory = S_ISDIR(info->st_mode);
    if (directory && depth == COPY_DEPTH)
        return ELOOP;
    if (!directory && target < 0) {
        if (info->st_size < 0 || (uint64_t)info->st_size > UINT64_MAX - copy->total)
            return EFBIG;
        copy->total += (uint64_t)info->st_size;
        return 0;
    }

    int output = -1;
    char safe[256];
    int changed = 0;
    if (target >= 0) {
        name = target_name(copy, name, safe, &changed);
        if (changed)
            copy->state->renamed++;
        if (directory && mkdirat(target, name, 0777))
            return errno;
        output = openat(target, name, O_CLOEXEC | O_NOFOLLOW |
                       (directory ? O_RDONLY | O_DIRECTORY : O_WRONLY | O_CREAT | O_EXCL), 0666);
        if (output < 0)
            return errno;
    }

    int error = 0;
    if (!directory) {
        error = copy_regular(copy, source, output, (uint64_t)info->st_size);
    } else {
        DIR *dir = list_directory(source);
        if (!dir)
            error = errno;
        while (!error) {
            if (atomic_load(&copy->state->cancel)) {
                error = ECANCELED;
                break;
            }
            errno = 0;
            struct dirent *entry = readdir(dir);
            if (!entry) {
                error = errno;
                break;
            }
            if (dot_entry(entry->d_name))
                continue;
            struct stat child;
            int fd = open_source(source, entry->d_name, &child);
            if (fd < 0) {
                error = errno;
                break;
            }
            error = child.st_dev != info->st_dev ? EXDEV :
                    walk(copy, fd, &child, output, entry->d_name, depth + 1);
            close(fd);
        }
        if (dir)
            closedir(dir);
    }

    struct stat after;
    if (!error && fstat(source, &after))
        error = errno;
    if (!error && !unchanged(info, &after))
        error = ESTALE;
    if (output >= 0) {
        if (!error && fsync(output))
            error = errno;
        if (close(output) && !error)
            error = errno;
    }
    return error;
}

static int inside_source(int target, const struct stat *source)
{
    int fd = fcntl(target, F_DUPFD_CLOEXEC, 3);
    if (fd < 0)
        return errno;
    int error = 0;
    for (;;) {
        struct stat here, above;
        if (fstat(fd, &here)) {
            error = errno;
            break;
        }
        if (same_file(source, &here)) {
            error = EINVAL;
            break;
        }
        int parent = openat(fd, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (parent < 0) {
            error = errno;
            break;
        }
        if (fstat(parent, &above))
            error = errno;
        close(fd);
        fd = parent;
        if (error || same_file(&here, &above))
            break;
    }
    close(fd);
    return error;
}

/* Only names created under the private staging directory reach this cleanup. */
static int remove_staged(int parent, const char *name)
{
    if (!unlinkat(parent, name, 0) || errno == ENOENT)
        return 0;
    if (errno != EISDIR)
        return errno;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return errno;
    DIR *dir = list_directory(fd);
    int error = dir ? 0 : errno;
    while (dir) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (!error)
                error = errno;
            break;
        }
        if (!dot_entry(entry->d_name)) {
            int child_error = remove_staged(fd, entry->d_name);
            if (!error)
                error = child_error;
        }
    }
    if (dir)
        closedir(dir);
    close(fd);
    if (unlinkat(parent, name, AT_REMOVEDIR) && !error)
        error = errno;
    return error;
}

static int copy_item(struct copy *, int, const struct stat *, int, const char *, unsigned);

static int merge_directory(struct copy *copy, int source, const struct stat *info,
                           int target, unsigned depth)
{
    DIR *dir = list_directory(source);
    if (!dir)
        return errno;
    int error = 0;
    while (!error) {
        if (atomic_load(&copy->state->cancel)) {
            error = ECANCELED;
            break;
        }
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            error = errno;
            break;
        }
        if (dot_entry(entry->d_name))
            continue;
        struct stat child;
        int fd = open_source(source, entry->d_name, &child);
        if (fd < 0) {
            error = errno;
            break;
        }
        error = child.st_dev != info->st_dev ? EXDEV :
                copy_item(copy, fd, &child, target, entry->d_name, depth + 1);
        close(fd);
    }
    closedir(dir);
    return error;
}

/* Publish a replacement only after its entire contents have been staged.
 * exFAT may lack RENAME_EXCHANGE. Keep the old tree until the new name is in place. */
static int replace_item(int stage, int target, const char *name, const struct stat *expected,
                        int source_is_directory, int *keep_backup)
{
    struct stat found;
    if (fstatat(target, name, &found, AT_SYMLINK_NOFOLLOW))
        return errno;
    if (!unchanged(expected, &found))
        return ESTALE;
    if (!source_is_directory && !S_ISDIR(found.st_mode))
        return renameat(stage, "item", target, name) ? errno : 0;
    if (!renameat2(stage, "item", target, name, RENAME_EXCHANGE))
        return 0;
    if (errno != EINVAL && errno != EOPNOTSUPP && errno != ENOSYS)
        return errno;
    if (renameat2(target, name, stage, "previous", RENAME_NOREPLACE))
        return errno;
    if (!renameat2(stage, "item", target, name, RENAME_NOREPLACE))
        return 0;
    int error = errno;
    if (renameat2(stage, "previous", target, name, RENAME_NOREPLACE))
        *keep_backup = 1;
    return error;
}

static int copy_item(struct copy *copy, int source, const struct stat *info, int target,
                     const char *name, unsigned depth)
{
    if (depth == COPY_DEPTH)
        return ELOOP;
    if (atomic_load(&copy->state->cancel))
        return ECANCELED;
    char safe[256];
    int renamed = 0;
    name = target_name(copy, name, safe, &renamed);
    struct stat existing;
    int collision = !fstatat(target, name, &existing, AT_SYMLINK_NOFOLLOW);
    if (!collision && errno != ENOENT)
        return errno;
    enum copy_choice choice = COPY_REPLACE;
    if (collision) {
        struct stat parent;
        if (fstat(target, &parent))
            return errno;
        if (S_ISDIR(existing.st_mode) && existing.st_dev != parent.st_dev)
            return EXDEV;
        int directories = S_ISDIR(info->st_mode) && S_ISDIR(existing.st_mode);
        choice = same_file(&existing, info) || !copy->state->conflict ? COPY_SKIP :
                 copy->state->conflict(copy->state->context, name, directories);
        if (choice == COPY_CANCEL || atomic_load(&copy->state->cancel))
            return ECANCELED;
        if (choice == COPY_SKIP) {
            copy->state->skipped++;
            if (S_ISREG(info->st_mode))
                copy->copied += (uint64_t)info->st_size;
            return 0;
        }
        if (choice == COPY_MERGE && directories) {
            int destination = openat(target, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            if (destination < 0)
                return errno;
            struct stat now;
            int error = fstat(destination, &now) ? errno :
                        !unchanged(&existing, &now) ? ESTALE : inside_source(destination, info);
            if (!error)
                error = merge_directory(copy, source, info, destination, depth);
            close(destination);
            return error;
        }
        if (choice != COPY_REPLACE)
            return EINVAL;
    }

    char temporary[80];
    snprintf(temporary, sizeof temporary, ".minpocket-copy-%ld", (long)getpid());
    if (mkdirat(target, temporary, 0700))
        return errno;
    int stage = openat(target, temporary, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    struct stat where;
    int error = stage < 0 || fstat(stage, &where) ? errno : 0;
    int keep_backup = 0;
    if (!error) {
        copy->stage_device = where.st_dev;
        copy->stage_inode = where.st_ino;
        error = walk(copy, source, info, stage, "item", 0);
    }
    if (!error && atomic_load(&copy->state->cancel))
        error = ECANCELED;
    if (!error) {
        error = collision ? replace_item(stage, target, name, &existing, S_ISDIR(info->st_mode), &keep_backup) :
                renameat2(stage, "item", target, name, RENAME_NOREPLACE) ? errno : 0;
        if (!error) {
            copy->state->completed++;
            copy->state->renamed += (unsigned)renamed;
        }
    }
    if (stage >= 0)
        close(stage);
    /* A concurrent writer can occupy the original name during rollback. */
    if (keep_backup)
        return EUCLEAN;
    int cleanup = remove_staged(target, temporary);
    if (!cleanup && fsync(target))
        cleanup = errno;
    return cleanup ? cleanup : error;
}

int copy_files(const struct transfer_message *message, const int folders[2], struct copy_state *state)
{
    if (!message->count || message->count > FM_COPY_LIMIT)
        return EINVAL;
    struct copy copy = {.state = state, .buffer = malloc(CHUNK)};
    if (!copy.buffer)
        return ENOMEM;
    struct statfs volume;
    copy.fat_names = !fstatfs(folders[1], &volume) &&
                     ((unsigned long)volume.f_type == 0x2011bab0UL || (unsigned long)volume.f_type == 0x4d44UL);
    int sources[FM_COPY_LIMIT];
    struct stat info[FM_COPY_LIMIT];
    for (unsigned i = 0; i < message->count; i++)
        sources[i] = -1;

    int error = 0;
    for (unsigned i = 0; i < message->count && !error; i++) {
        const char *name = message->names[i];
        if (!memchr(name, 0, sizeof message->names[i]) || !*name || strchr(name, '/') || dot_entry(name)) {
            error = EINVAL;
            break;
        }
        if (atomic_load(&state->cancel)) {
            error = ECANCELED;
            break;
        }
        sources[i] = open_source(folders[0], name, &info[i]);
        if (sources[i] < 0) {
            error = errno;
            break;
        }
        if (S_ISDIR(info[i].st_mode))
            error = inside_source(folders[1], &info[i]);
        if (!error)
            error = walk(&copy, sources[i], &info[i], -1, name, 0);
    }
    for (unsigned i = 0; i < message->count && !error; i++)
        if (sources[i] >= 0)
            error = atomic_load(&state->cancel) ? ECANCELED :
                    copy_item(&copy, sources[i], &info[i], folders[1], message->names[i], 0);
    for (unsigned i = 0; i < message->count; i++)
        if (sources[i] >= 0)
            close(sources[i]);
    free(copy.buffer);
    return error;
}
