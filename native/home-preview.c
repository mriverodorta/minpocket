/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "home-preview.h"
#include "library-paths.h"
#include "session/session.h"
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define PREVIEW_PREFIX "video-normalized-"
#define PREVIEW_SUFFIX ".mp4"
/* One gain step per stereo frame: silence to full in MP_HOME_PREVIEW_AUDIO_FADE_MS at 48 kHz. */
#define PREVIEW_GAIN_STEP (MP_HOME_PREVIEW_GAIN_ONE / (MP_HOME_PREVIEW_AUDIO_FADE_MS * 48u))

void mp_home_preview_init(struct mp_home_preview *pv)
{
    memset(pv, 0, sizeof *pv);
    pv->carousel = 255;
    pv->media_root = MP_DATA_ROOT MP_DATA_LIBRARY "/Media";
}

int mp_home_preview_find(const char *media_root, const char *id, char *path, size_t size)
{
    if (!media_root || !id || !*id || strlen(id) >= MP_HOME_PREVIEW_ID || strchr(id, '/') || !strcmp(id, ".") ||
        !strcmp(id, ".."))
        return -1;
    char directory[PATH_MAX];
    if (snprintf(directory, sizeof directory, "%s/%s", media_root, id) >= (int)sizeof directory)
        return -1;
    DIR *d = opendir(directory);
    if (!d)
        return -1;
    char best[256] = "";
    struct dirent *entry;
    while ((entry = readdir(d))) {
        size_t length = strlen(entry->d_name);
        if (length <= sizeof PREVIEW_PREFIX - 1 + sizeof PREVIEW_SUFFIX - 1 || length >= sizeof best ||
            strncmp(entry->d_name, PREVIEW_PREFIX, sizeof PREVIEW_PREFIX - 1) ||
            strcmp(entry->d_name + length - (sizeof PREVIEW_SUFFIX - 1), PREVIEW_SUFFIX))
            continue;
        struct stat st; /* a partial or empty download never counts */
        if (fstatat(dirfd(d), entry->d_name, &st, 0) || !S_ISREG(st.st_mode) || !st.st_size)
            continue;
        if (!best[0] || strcmp(entry->d_name, best) < 0)
            strcpy(best, entry->d_name);
    }
    closedir(d);
    if (!best[0] || snprintf(path, size, "%s/%s", directory, best) >= (int)size)
        return -1;
    return 0;
}

void mp_home_preview_fade(struct mp_home_preview_audio *a, int16_t *samples, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i) {
        if (a->gain < a->target)
            a->gain = a->target - a->gain > PREVIEW_GAIN_STEP ? a->gain + PREVIEW_GAIN_STEP : a->target;
        else if (a->gain > a->target)
            a->gain = a->gain - a->target > PREVIEW_GAIN_STEP ? a->gain - PREVIEW_GAIN_STEP : a->target;
        for (unsigned c = 0; c < 2; ++c)
            samples[i * 2 + c] = (int16_t)(((int64_t)samples[i * 2 + c] * a->gain) >> 24);
    }
}

static void close_player(mp_media_video **player)
{
    mp_media_video_close(*player);
    *player = NULL;
}

static void send_packet(struct mp_home_preview *pv, struct mp_session *session)
{
    if (session && !mp_session_home_audio(session, pv->packet))
        pv->flushed = 0;
    pv->packet_frames = 0;
}

/* Stops the playing video at once and frees the player; its sound is cut and the audio service's ring flushed. The
 * offer (legend) stays as it is. */
static void stop_player(struct mp_home_preview *pv, struct mp_session *session)
{
    if (pv->player)
        close_player(&pv->player);
    pv->voice = (struct mp_home_preview_audio){0, 0};
    pv->shown_ms = 0;
    pv->opacity = 0;
    pv->carousel = 255;
    pv->playing[0] = 0;
    pv->packet_frames = 0;
    if (!pv->flushed && session && !mp_session_home_audio(session, NULL))
        pv->flushed = 1;
}

static void withdraw(struct mp_home_preview *pv)
{
    pv->offered = 0;
    pv->offered_ms = 0;
    pv->hint = 0;
}

static void pump_audio(struct mp_home_preview *pv, struct mp_session *session)
{
    while (pv->player) {
        size_t available = mp_media_video_audio_frames(pv->player);
        if (!pv->voice.gain && !pv->voice.target) { /* not shown yet: drop the decoded sound */
            if (available)
                (void)mp_media_video_audio(pv->player, NULL, available);
            pv->packet_frames = 0;
            return;
        }
        size_t n = MP_AUDIO_FRAMES - pv->packet_frames;
        if (available < n)
            n = available;
        if (!n)
            return;
        int16_t *out = pv->packet + pv->packet_frames * 2;
        n = mp_media_video_audio(pv->player, out, n);
        if (!n)
            return;
        mp_home_preview_fade(&pv->voice, out, (unsigned)n);
        pv->packet_frames += (unsigned)n;
        if (pv->packet_frames == MP_AUDIO_FRAMES)
            send_packet(pv, session);
    }
    pv->packet_frames = 0;
}

void mp_home_preview_stop(struct mp_home_preview *pv, struct mp_session *session)
{
    stop_player(pv, session);
    withdraw(pv);
}

int mp_home_preview_tick(struct mp_home_preview *pv, int active, const char *selected, unsigned delay_s,
                         uint64_t now_ms, struct mp_session *session, struct mp_home_video *video)
{
    int redraw = 0, frame_only = 0;
    unsigned shown = pv->opacity, carousel = pv->carousel, hint = pv->hint;
    const struct mp_home_video before = *video;
    if (!selected)
        selected = "";
    if (!active || !delay_s) {
        if (pv->player || pv->offered || !pv->flushed)
            mp_home_preview_stop(pv, session);
        pv->active = 0;
    } else {
        if (!pv->active || strcmp(selected, pv->selected)) {
            mp_home_preview_stop(pv, session); /* another game: the old video and its sound end now */
            snprintf(pv->selected, sizeof pv->selected, "%s", selected);
            pv->selected_ms = now_ms;
            pv->active = 1;
        }
        /* Delay reached: offer the video (legend only; nothing is decoded until R2). */
        if (!pv->offered && pv->selected[0] && now_ms >= pv->selected_ms + (uint64_t)delay_s * 1000 &&
            strcmp(pv->missing, pv->selected)) {
            if (mp_home_preview_find(pv->media_root, pv->selected, pv->path, sizeof pv->path))
                snprintf(pv->missing, sizeof pv->missing, "%s", pv->selected);
            else {
                pv->offered = 1;
                pv->offered_ms = now_ms;
            }
        }
    }
    if (pv->player) {
        int state = mp_media_video_update(pv->player);
        if (state == MP_MEDIA_VIDEO_ENDED) { /* failed or empty file: back to the artwork, no retry */
            snprintf(pv->missing, sizeof pv->missing, "%s", pv->playing);
            mp_home_preview_stop(pv, session);
        } else if (state == MP_MEDIA_VIDEO_FRAME) {
            if (!pv->shown_ms) {
                pv->shown_ms = now_ms;
                redraw = 1;
            } else
                frame_only = 1;
        }
    }
    if (pv->offered) {
        uint64_t elapsed = now_ms - pv->offered_ms;
        pv->hint = elapsed >= MP_HOME_PREVIEW_HINT_FADE_MS ? 255
                                                            : (unsigned)(elapsed * 255 / MP_HOME_PREVIEW_HINT_FADE_MS);
    } else
        pv->hint = 0;
    if (pv->player && pv->shown_ms) {
        uint64_t elapsed = now_ms - pv->shown_ms;
        pv->opacity = elapsed >= MP_HOME_PREVIEW_VIDEO_FADE_MS
                          ? 255
                          : (unsigned)(elapsed * 255 / MP_HOME_PREVIEW_VIDEO_FADE_MS);
        pv->carousel = elapsed >= MP_HOME_PREVIEW_CAROUSEL_FADE_MS
                           ? MP_HOME_PREVIEW_CAROUSEL_OPACITY
                           : 255 - (unsigned)(elapsed * (255 - MP_HOME_PREVIEW_CAROUSEL_OPACITY) /
                                              MP_HOME_PREVIEW_CAROUSEL_FADE_MS);
    } else
        pv->carousel = 255; /* no video (or none shown yet, or the selection moved): opaque at once */
    pv->voice.target = pv->player && pv->shown_ms ? MP_HOME_PREVIEW_GAIN_ONE : 0;
    pump_audio(pv, session);

    int playing = pv->player != NULL;
    mp_media_video_frame frame;
    mp_media_video_dmabuf decoded;
    if (pv->player && pv->opacity && !mp_media_video_latest_dmabuf(pv->player, &decoded)) {
        /* T113: the decoder's NV12 frame goes to the GPU as it is (no RGA pass, no copy). */
        *video = (struct mp_home_video){NULL, decoded.width, decoded.height, decoded.sequence, pv->opacity,
                                        -1, playing, 0, "", pv->carousel,
                                        {decoded.fd, decoded.fourcc, decoded.width, decoded.height,
                                         {decoded.offset[0], decoded.offset[1]}, {decoded.pitch[0], decoded.pitch[1]},
                                         decoded.matrix, decoded.full_range}, pv->hint, playing};
    } else if (pv->player && pv->opacity && !mp_media_video_latest(pv->player, &frame)) {
        *video = (struct mp_home_video){frame.pixels, frame.width, frame.height, frame.sequence, pv->opacity,
                                        frame.fd, playing, frame.offset, "", pv->carousel,
                                        {.fd = -1}, pv->hint, playing};
    } else {
        video->pixels = NULL;
        video->dmabuf.fd = -1;
        video->opacity = 0;
        video->audio = playing;
        video->carousel = 255;
        video->hint = pv->hint;
        video->playing = playing;
    }
    if (pv->opacity != shown || pv->carousel != carousel || pv->hint != hint || before.playing != playing)
        redraw = 1;
    /* T110: a new frame with nothing else changed lets Home redraw only the video (mp_ui_scene_draw_live). */
    if (frame_only && (!mp_home_video_present(&before) || !mp_home_video_present(video) ||
                       !before.pixels != !video->pixels || before.width != video->width ||
                       before.height != video->height || before.opacity != video->opacity ||
                       before.carousel != video->carousel))
        redraw = 1;
    return redraw ? 1 : frame_only ? 2 : 0;
}

unsigned mp_home_preview_wait(const struct mp_home_preview *pv, unsigned delay_s, uint64_t now_ms)
{
    if (!pv->active || !delay_s)
        return UINT_MAX;
    if (pv->offered && pv->hint < 255)
        return 16;
    if (pv->player && pv->shown_ms && (pv->opacity < 255 || pv->carousel > MP_HOME_PREVIEW_CAROUSEL_OPACITY))
        return 16;
    int fds[3];
    if (pv->player && !mp_media_video_descriptors(pv->player, fds))
        return 50; /* between loop runs or finishing: no descriptor to wake us */
    if (!pv->offered && pv->selected[0] && strcmp(pv->missing, pv->selected)) {
        uint64_t due = pv->selected_ms + (uint64_t)delay_s * 1000;
        return due <= now_ms ? 0 : due - now_ms > UINT_MAX ? UINT_MAX : (unsigned)(due - now_ms);
    }
    return UINT_MAX;
}

unsigned mp_home_preview_pollfds(const struct mp_home_preview *pv, struct pollfd *out, unsigned capacity)
{
    unsigned n = 0;
    int fds[3];
    unsigned count = pv->player ? mp_media_video_descriptors(pv->player, fds) : 0;
    for (unsigned i = 0; i < count && n < capacity; ++i)
        out[n++] = (struct pollfd){fds[i], POLLIN, 0};
    return n;
}

int mp_home_preview_offered(const struct mp_home_preview *pv) { return pv->offered && pv->hint > 0; }

int mp_home_preview_visible(const struct mp_home_preview *pv) { return pv->player && pv->opacity > 0; }

int mp_home_preview_toggle(struct mp_home_preview *pv, struct mp_session *session)
{
    if (pv->player) {
        stop_player(pv, session);
        return 0;
    }
    if (!pv->offered)
        return 0;
    mp_media_video_options options = {960, 720, 1, 1};
    if (!(pv->player = mp_media_video_open_with(pv->path, &options, MP_MEDIA_VIDEO_DMABUF))) {
        snprintf(pv->missing, sizeof pv->missing, "%s", pv->selected);
        withdraw(pv);
        return 0;
    }
    snprintf(pv->playing, sizeof pv->playing, "%s", pv->selected);
    pv->shown_ms = 0;
    pv->opacity = 0;
    pv->voice = (struct mp_home_preview_audio){0, 0};
    return 1;
}

int mp_home_preview_reaped(struct mp_home_preview *pv, pid_t pid, int status)
{
    return mp_media_video_reaped(pv->player, pid, status);
}
