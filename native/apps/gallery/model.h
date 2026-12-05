// SPDX-License-Identifier: GPL-2.0-only
#ifndef MP_GALLERY_MODEL_H
#define MP_GALLERY_MODEL_H
#include "../../sdk/include/minpocket-gallery.h"
#include "../../sdk/include/minpocket-media.h"
#include <stdint.h>
#include <time.h>

/* Screenshots folder model: the JPEG files written by M + R1 ("<label> YYYYMMDD-HHMMSS[-n].jpg"), newest first,
 * with thumbnails and the full image decoded through the SDK media jobs. */
enum { GM_NAME = 256, GM_CAPTION = 96, GM_DETAIL = 48, GM_LIMIT = 4096, GM_THUMB_JOBS = 2, GM_THUMB_CACHE = 48 };
enum gm_state { GM_IDLE, GM_RUNNING, GM_READY, GM_FAILED };

struct gm_shot {
    char name[GM_NAME];
    char caption[GM_CAPTION]; /* the label: game or screen name */
    char date[GM_DETAIL];     /* "4 Dec 2026 08:31" */
    char time[GM_DETAIL];     /* "4 Dec 08:31" (tile caption) */
    time_t stamp;
    unsigned sequence;        /* n of a "-n" name: later shots of the same second */
    enum gm_state thumb;
    mp_media_decode *job;
    mp_media_image image;
};

struct gm_model {
    char dir[512];
    struct gm_shot *shots;
    unsigned count, capacity;
    unsigned thumb_width, thumb_height;
    struct timespec dir_mtime;
    int dir_seen;
    /* Full-size image for the viewer. */
    mp_media_decode *full;
    char full_name[GM_NAME];
    enum gm_state full_state;
    mp_media_image full_image;
};

void gm_init(struct gm_model *, const char *dir, unsigned thumb_width, unsigned thumb_height);
void gm_close(struct gm_model *);
/* Re-reads the folder (keeping decoded thumbnails of files that are still there). Returns the new count. */
unsigned gm_scan(struct gm_model *);
/* 1 when the folder changed since the last scan (cheap: one stat). */
int gm_changed(struct gm_model *);
int gm_find(const struct gm_model *, const char *name);
/* Starts thumbnail jobs for first .. first + count - 1 (then the next row ahead), drops far thumbnails. */
void gm_schedule(struct gm_model *, unsigned first, unsigned count, unsigned columns);
/* Asks for the full image of index (the viewer); a different image's job is stopped. */
void gm_request_full(struct gm_model *, unsigned index);
void gm_drop_full(struct gm_model *);
/* Collects finished jobs. Returns 1 when something changed on screen. */
int gm_poll(struct gm_model *);
int gm_busy(const struct gm_model *);
mp_ui_image gm_thumbnail(const struct gm_model *, unsigned index);
mp_ui_image gm_full(const struct gm_model *, unsigned index);
/* Removes the file and the entry. 0 or an errno value. */
int gm_delete(struct gm_model *, unsigned index);
/* Splits a screenshot file name into the caption (label), time and "-n" sequence (may be NULL); 0 when it has the
 * M + R1 stamp, else -1 with the caption set to the name without its extension. */
int gm_parse_name(const char *name, char *caption, size_t caption_size, struct tm *when, unsigned *sequence);
#endif
