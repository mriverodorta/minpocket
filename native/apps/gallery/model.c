// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "model.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

void gm_init(struct gm_model *m, const char *dir, unsigned thumb_width, unsigned thumb_height)
{
    memset(m, 0, sizeof *m);
    snprintf(m->dir, sizeof m->dir, "%s", dir);
    m->thumb_width = thumb_width;
    m->thumb_height = thumb_height;
}

static void forget_thumb(struct gm_shot *s)
{
    mp_media_decode_close(s->job);
    s->job = NULL;
    s->thumb = GM_IDLE;
    memset(&s->image, 0, sizeof s->image);
}

void gm_drop_full(struct gm_model *m)
{
    mp_media_decode_close(m->full);
    m->full = NULL;
    m->full_name[0] = 0;
    m->full_state = GM_IDLE;
    memset(&m->full_image, 0, sizeof m->full_image);
}

void gm_close(struct gm_model *m)
{
    for (unsigned i = 0; i < m->count; ++i)
        forget_thumb(&m->shots[i]);
    gm_drop_full(m);
    free(m->shots);
    m->shots = NULL;
    m->count = m->capacity = 0;
}

static int jpeg_name(const char *name)
{
    size_t n = strlen(name);
    return name[0] != '.' && ((n > 4 && !strcasecmp(name + n - 4, ".jpg")) ||
                              (n > 5 && !strcasecmp(name + n - 5, ".jpeg")));
}

static int digits(const char *s, unsigned count, unsigned *value)
{
    *value = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!isdigit((unsigned char)s[i]))
            return -1;
        *value = *value * 10 + (unsigned)(s[i] - '0');
    }
    return 0;
}

int gm_parse_name(const char *name, char *caption, size_t caption_size, struct tm *when, unsigned *sequence)
{
    char base[GM_NAME];
    snprintf(base, sizeof base, "%s", name);
    char *dot = strrchr(base, '.');
    if (dot && dot != base)
        *dot = 0;
    char *space = strrchr(base, ' ');
    const char *stamp = space ? space + 1 : base;
    unsigned year, month, day, hour, minute, second;
    int ok = strlen(stamp) >= 15 && !digits(stamp, 4, &year) && !digits(stamp + 4, 2, &month) &&
             !digits(stamp + 6, 2, &day) && stamp[8] == '-' && !digits(stamp + 9, 2, &hour) &&
             !digits(stamp + 11, 2, &minute) && !digits(stamp + 13, 2, &second) &&
             (stamp[15] == 0 || stamp[15] == '-') && month >= 1 && month <= 12 && day >= 1 && day <= 31 &&
             hour < 24 && minute < 60 && second < 61;
    unsigned n = 0;
    if (ok && stamp[15] == '-') {
        for (const char *p = stamp + 16; ok && *p; ++p)
            ok = isdigit((unsigned char)*p) && p - stamp < 21;
        if (ok)
            n = (unsigned)atoi(stamp + 16);
    }
    if (sequence)
        *sequence = ok ? n : 0;
    if (ok) {
        memset(when, 0, sizeof *when);
        when->tm_year = (int)year - 1900;
        when->tm_mon = (int)month - 1;
        when->tm_mday = (int)day;
        when->tm_hour = (int)hour;
        when->tm_min = (int)minute;
        when->tm_sec = (int)second;
        when->tm_isdst = -1;
        if (space)
            *space = 0;
        else
            base[0] = 0;
    }
    /* Labels come from the session (game or screen name); keep them printable. */
    size_t used = 0;
    for (const char *p = base; *p && used + 1 < caption_size; ++p)
        caption[used++] = (unsigned char)*p < 32 ? '?' : *p;
    caption[used] = 0;
    if (!used)
        snprintf(caption, caption_size, "Screenshot");
    return ok ? 0 : -1;
}

static void describe(struct gm_shot *s, time_t modified)
{
    struct tm when;
    if (gm_parse_name(s->name, s->caption, sizeof s->caption, &when, &s->sequence)) {
        localtime_r(&modified, &when);
        s->stamp = modified;
    } else {
        struct tm copy = when;
        s->stamp = mktime(&copy);
    }
    snprintf(s->date, sizeof s->date, "%d %s %d %02d:%02d", when.tm_mday, months[when.tm_mon % 12],
             when.tm_year + 1900, when.tm_hour, when.tm_min);
    snprintf(s->time, sizeof s->time, "%d %s %02d:%02d", when.tm_mday, months[when.tm_mon % 12], when.tm_hour,
             when.tm_min);
}

static int newest_first(const void *a, const void *b)
{
    const struct gm_shot *x = a, *y = b;
    if (x->stamp != y->stamp)
        return x->stamp < y->stamp ? 1 : -1;
    if (x->sequence != y->sequence)
        return x->sequence < y->sequence ? 1 : -1;
    return strcmp(x->name, y->name);
}

int gm_find(const struct gm_model *m, const char *name)
{
    for (unsigned i = 0; i < m->count; ++i)
        if (!strcmp(m->shots[i].name, name))
            return (int)i;
    return -1;
}

int gm_changed(struct gm_model *m)
{
    struct stat st;
    int seen = !stat(m->dir, &st);
    if (seen != m->dir_seen)
        return 1;
    return seen && (st.st_mtim.tv_sec != m->dir_mtime.tv_sec || st.st_mtim.tv_nsec != m->dir_mtime.tv_nsec);
}

unsigned gm_scan(struct gm_model *m)
{
    struct stat st;
    m->dir_seen = !stat(m->dir, &st);
    if (m->dir_seen)
        m->dir_mtime = st.st_mtim;
    struct gm_shot *fresh = NULL;
    unsigned count = 0, capacity = 0;
    DIR *dir = m->dir_seen ? opendir(m->dir) : NULL;
    for (struct dirent *e; dir && (e = readdir(dir)) && count < GM_LIMIT;) {
        if (!jpeg_name(e->d_name) || strlen(e->d_name) >= GM_NAME)
            continue;
        if (fstatat(dirfd(dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) || !st.st_size)
            continue;
        if (count == capacity) {
            unsigned grow = capacity ? capacity * 2 : 64;
            struct gm_shot *bigger = realloc(fresh, sizeof *fresh * grow);
            if (!bigger)
                break;
            fresh = bigger;
            capacity = grow;
        }
        struct gm_shot *s = &fresh[count++];
        memset(s, 0, sizeof *s);
        snprintf(s->name, sizeof s->name, "%s", e->d_name);
        describe(s, st.st_mtim.tv_sec);
        /* Keep a decoded or running thumbnail of the same file. */
        int old = gm_find(m, s->name);
        if (old >= 0) {
            struct gm_shot *o = &m->shots[old];
            s->thumb = o->thumb;
            s->job = o->job;
            s->image = o->image;
            o->job = NULL;
            o->thumb = GM_IDLE;
        }
    }
    if (dir)
        closedir(dir);
    for (unsigned i = 0; i < m->count; ++i)
        forget_thumb(&m->shots[i]);
    free(m->shots);
    if (count)
        qsort(fresh, count, sizeof *fresh, newest_first);
    m->shots = fresh;
    m->count = count;
    m->capacity = capacity;
    if (m->full_name[0] && gm_find(m, m->full_name) < 0)
        gm_drop_full(m);
    return count;
}

static int path_of(const struct gm_model *m, const char *name, char *path, size_t size)
{
    return snprintf(path, size, "%s/%s", m->dir, name) < (int)size ? 0 : -1;
}

static unsigned running(const struct gm_model *m)
{
    unsigned n = 0;
    for (unsigned i = 0; i < m->count; ++i)
        n += m->shots[i].thumb == GM_RUNNING;
    return n;
}

static void start_thumb(struct gm_model *m, struct gm_shot *s)
{
    char path[1024];
    if (path_of(m, s->name, path, sizeof path)) {
        s->thumb = GM_FAILED;
        return;
    }
    s->job = mp_media_decode_start(path, &(mp_media_decode_options){m->thumb_width, m->thumb_height});
    s->thumb = s->job ? GM_RUNNING : GM_FAILED;
}

void gm_schedule(struct gm_model *m, unsigned first, unsigned count, unsigned columns)
{
    if (!m->count)
        return;
    /* Visible tiles first, then one row ahead and one row behind. */
    unsigned begin = first > columns ? first - columns : 0, end = first + count + columns;
    if (end > m->count)
        end = m->count;
    unsigned busy = running(m);
    for (unsigned pass = 0; pass < 2 && busy < GM_THUMB_JOBS; ++pass) {
        unsigned from = pass ? begin : first, to = pass ? end : first + count;
        for (unsigned i = from; i < to && i < m->count && busy < GM_THUMB_JOBS; ++i)
            if (m->shots[i].thumb == GM_IDLE) {
                start_thumb(m, &m->shots[i]);
                busy += m->shots[i].thumb == GM_RUNNING;
            }
    }
    /* Keep at most GM_THUMB_CACHE thumbnails: drop the ones farthest from the visible page. */
    unsigned kept = 0;
    for (unsigned i = 0; i < m->count; ++i)
        kept += m->shots[i].thumb == GM_READY;
    while (kept > GM_THUMB_CACHE) {
        unsigned far = 0, distance = 0;
        for (unsigned i = 0; i < m->count; ++i) {
            if (m->shots[i].thumb != GM_READY)
                continue;
            unsigned d = i < begin ? begin - i : i >= end ? i - end + 1 : 0;
            if (d > distance) {
                distance = d;
                far = i;
            }
        }
        if (!distance)
            break;
        forget_thumb(&m->shots[far]);
        --kept;
    }
}

void gm_request_full(struct gm_model *m, unsigned index)
{
    if (index >= m->count)
        return;
    const char *name = m->shots[index].name;
    if (m->full_name[0] && !strcmp(m->full_name, name))
        return;
    gm_drop_full(m);
    snprintf(m->full_name, sizeof m->full_name, "%s", name);
    char path[1024];
    m->full = path_of(m, name, path, sizeof path) ? NULL
                                                  : mp_media_decode_start(path, &(mp_media_decode_options){960, 720});
    m->full_state = m->full ? GM_RUNNING : GM_FAILED;
}

static int collect(mp_media_decode *job, enum gm_state *state, mp_media_image *image)
{
    if (*state != GM_RUNNING)
        return 0;
    int result = mp_media_decode_wait(job, 0);
    if (result == MP_MEDIA_RUNNING)
        return 0;
    *state = result > 0 && !mp_media_decode_image(job, image) ? GM_READY : GM_FAILED;
    return 1;
}

int gm_poll(struct gm_model *m)
{
    int changed = 0;
    for (unsigned i = 0; i < m->count; ++i) {
        struct gm_shot *s = &m->shots[i];
        if (collect(s->job, &s->thumb, &s->image)) {
            changed = 1;
            if (s->thumb == GM_FAILED) {
                mp_media_decode_close(s->job);
                s->job = NULL;
            }
        }
    }
    if (m->full && collect(m->full, &m->full_state, &m->full_image))
        changed = 1;
    return changed;
}

int gm_busy(const struct gm_model *m)
{
    return running(m) || m->full_state == GM_RUNNING;
}

static mp_ui_image as_image(enum gm_state state, const mp_media_image *image)
{
    if (state == GM_READY)
        return (mp_ui_image){image->pixels, image->width, image->height, image->stride, MP_UI_IMAGE_READY};
    return (mp_ui_image){.state = state == GM_FAILED ? MP_UI_IMAGE_FAILED : MP_UI_IMAGE_LOADING};
}

mp_ui_image gm_thumbnail(const struct gm_model *m, unsigned index)
{
    if (index >= m->count)
        return (mp_ui_image){.state = MP_UI_IMAGE_FAILED};
    return as_image(m->shots[index].thumb, &m->shots[index].image);
}

mp_ui_image gm_full(const struct gm_model *m, unsigned index)
{
    if (index >= m->count || strcmp(m->full_name, m->shots[index].name))
        return (mp_ui_image){.state = MP_UI_IMAGE_LOADING};
    return as_image(m->full_state, &m->full_image);
}

int gm_delete(struct gm_model *m, unsigned index)
{
    if (index >= m->count)
        return ENOENT;
    char path[1024];
    if (path_of(m, m->shots[index].name, path, sizeof path))
        return ENAMETOOLONG;
    if (unlink(path) && errno != ENOENT)
        return errno;
    if (!strcmp(m->full_name, m->shots[index].name))
        gm_drop_full(m);
    forget_thumb(&m->shots[index]);
    memmove(&m->shots[index], &m->shots[index + 1], sizeof *m->shots * (m->count - index - 1));
    --m->count;
    struct stat st;
    if (!stat(m->dir, &st))
        m->dir_mtime = st.st_mtim; /* our own change needs no rescan */
    return 0;
}
