/* SPDX-License-Identifier: GPL-2.0-only */
/* Home preview controller (T099, T127 play step): gain ramp, video lookup, selection delay, the R2 legend offer that
 * starts no player, R2 play with the video and carousel fades and sound fading in, R2 stop that frees the player,
 * a selection change that stops and frees everything at once, stop/flush, and the frame-only redraw signal (T110). The SDK player runs a fake gst-launch that plays a 4x2 clip with two seconds of constant PCM. */
#define _GNU_SOURCE
#include "../home-preview.h"
#include "../session/session.h"
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define LEVEL 0x1010 /* every PCM byte of the fake clip is 0x10 */

static unsigned packets, flushes;
static int16_t first_packet[MP_AUDIO_SAMPLES], last_packet[MP_AUDIO_SAMPLES];

/* Stands in for the session client: records what the launcher would send to the audio service. */
int mp_session_home_audio(struct mp_session *session, const int16_t *samples)
{
    (void)session;
    if (!samples) {
        ++flushes;
        return 0;
    }
    if (!packets++)
        memcpy(first_packet, samples, sizeof first_packet);
    memcpy(last_packet, samples, sizeof last_packet);
    return 0;
}

static const char fake[] =
    "#!/bin/sh\n"
    "printf '/GstPlayBin:playbin0/GstFdSink:mpvideo.GstPad:sink: caps = video/x-raw, format=(string)BGRx, "
    "width=(int)4, height=(int)2\\n'\n"
    "head -c 32 /dev/zero | tr '\\0' A >&4\n"
    "head -c 384000 /dev/zero | tr '\\0' '\\020' >&5\n"
    "sleep 1\n";

static void write_file(const char *path, const char *text, mode_t mode)
{
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f) && !chmod(path, mode));
}

/* One launcher loop iteration: wait on the player's descriptors (at most 10 ms), then tick. */
static int step(struct mp_home_preview *pv, const char *selected, uint64_t *now, struct mp_home_video *video)
{
    struct pollfd fds[6];
    unsigned n = mp_home_preview_pollfds(pv, fds, 6);
    (void)poll(fds, n, 10);
    *now += 10;
    return mp_home_preview_tick(pv, 1, selected, 1, *now, (struct mp_session *)pv, video);
}

int main(void)
{
    /* Gain ramp: silence to full over 1500 ms at 48 kHz, in either direction, never past the target. */
    struct mp_home_preview_audio ramp = {0, MP_HOME_PREVIEW_GAIN_ONE};
    int16_t block[2 * 24000];
    for (unsigned i = 0; i < 2 * 24000; ++i)
        block[i] = 10000;
    mp_home_preview_fade(&ramp, block, 24000);
    assert(block[0] == 0 && block[2 * 24000 - 1] > 3200 && block[2 * 24000 - 1] < 3400 && ramp.gain < ramp.target);
    for (unsigned k = 0; k < 3; ++k) { /* 233 per frame: full after 72005 frames */
        for (unsigned i = 0; i < 2 * 24000; ++i)
            block[i] = 10000;
        mp_home_preview_fade(&ramp, block, 24000);
    }
    assert(ramp.gain == MP_HOME_PREVIEW_GAIN_ONE && block[2 * 24000 - 1] == 10000);
    ramp.target = 0;
    for (unsigned k = 0; k < 4; ++k)
        mp_home_preview_fade(&ramp, block, 24000);
    assert(ramp.gain == 0 && block[2 * 24000 - 1] == 0);

    char dir[] = "/tmp/minpocket-home-preview-XXXXXX", path[PATH_MAX], file[PATH_MAX];
    assert(mkdtemp(dir));
    snprintf(path, sizeof path, "%s/bin", dir);
    assert(!mkdir(path, 0700));
    snprintf(file, sizeof file, "%s/bin/gst-launch-1.0", dir);
    write_file(file, fake, 0700);
    setenv("MP_GSTREAMER_ROOT", dir, 1);
    snprintf(path, sizeof path, "%s/Media", dir);
    assert(!mkdir(path, 0700));
    snprintf(path, sizeof path, "%s/Media/game1", dir);
    assert(!mkdir(path, 0700));
    snprintf(file, sizeof file, "%s/Media/game1/video-normalized-wor.mp4", dir);
    write_file(file, "x", 0600);
    snprintf(file, sizeof file, "%s/Media/game1/video-normalized-us.mp4", dir);
    write_file(file, "x", 0600);
    snprintf(file, sizeof file, "%s/Media/game1/video-normalized-eu.mp4", dir);
    write_file(file, "", 0600); /* empty files never count */
    snprintf(file, sizeof file, "%s/Media/game1/video.mp4", dir);
    write_file(file, "x", 0600);

    /* Lookup: the first non-empty video-normalized-*.mp4 by name; ids cannot leave the media directory. */
    snprintf(path, sizeof path, "%s/Media", dir);
    char found[PATH_MAX];
    assert(!mp_home_preview_find(path, "game1", found, sizeof found));
    assert(strstr(found, "/Media/game1/video-normalized-us.mp4"));
    assert(mp_home_preview_find(path, "game2", found, sizeof found) && mp_home_preview_find(path, "..", found, sizeof found));
    assert(mp_home_preview_find(path, "game1/..", found, sizeof found) && mp_home_preview_find(path, "", found, sizeof found));
    assert(mp_home_preview_find(path, "game1", found, 8));

    struct mp_home_preview pv;
    mp_home_preview_init(&pv);
    char media[PATH_MAX];
    snprintf(media, sizeof media, "%s/Media", dir);
    pv.media_root = media;
    struct mp_home_video video = {0};
    video.fd = -1;
    video.dmabuf.fd = -1;

    /* Previews off or Home inactive: nothing is offered and nothing waits. */
    assert(!mp_home_preview_tick(&pv, 1, "game1", 0, 0, (struct mp_session *)&pv, &video));
    assert(mp_home_preview_wait(&pv, 0, 0) == UINT_MAX && !pv.player && !pv.offered);
    assert(!mp_home_preview_tick(&pv, 0, "game1", 1, 0, (struct mp_session *)&pv, &video) && !pv.player);

    /* Selected for less than the delay: no offer yet, the wait ends at the delay; R2 does nothing. */
    uint64_t now = 1000;
    mp_home_preview_tick(&pv, 1, "game1", 1, now, (struct mp_session *)&pv, &video);
    assert(!pv.offered && mp_home_preview_wait(&pv, 1, now) == 1000 && !video.pixels && !video.hint);
    assert(!mp_home_preview_offered(&pv) && !mp_home_preview_toggle(&pv, (struct mp_session *)&pv) && !pv.player);
    now += 999;
    mp_home_preview_tick(&pv, 1, "game1", 1, now, (struct mp_session *)&pv, &video);
    assert(!pv.offered && mp_home_preview_wait(&pv, 1, now) == 1);

    /* Delay reached: the R2 + play legend fades in over 500 ms; no player starts (no decoding, no battery cost). */
    now += 1;
    assert(mp_home_preview_tick(&pv, 1, "game1", 1, now, (struct mp_session *)&pv, &video) == 0);
    assert(pv.offered && !pv.player && video.hint == 0 && mp_home_preview_wait(&pv, 1, now) == 16);
    now += 250;
    assert(mp_home_preview_tick(&pv, 1, "game1", 1, now, (struct mp_session *)&pv, &video) == 1);
    assert(video.hint > 100 && video.hint < 155 && !video.playing && mp_home_preview_offered(&pv));
    now += 250;
    mp_home_preview_tick(&pv, 1, "game1", 1, now, (struct mp_session *)&pv, &video);
    assert(video.hint == 255 && !pv.player && mp_home_preview_wait(&pv, 1, now) == UINT_MAX);
    for (int i = 0; i < 50; ++i) /* the offer stays without a player */
        assert(step(&pv, "game1", &now, &video) == 0);
    assert(!pv.player && video.hint == 255 && !packets);

    /* R2: the player starts; the video fades in over 500 ms after its first frame; the legend shows stop. */
    assert(mp_home_preview_toggle(&pv, (struct mp_session *)&pv) == 1 && pv.player && !mp_home_preview_visible(&pv));
    unsigned redraws = 0, partial = 0;
    for (int i = 0; i < 200 && video.opacity < 255; ++i) {
        redraws += (unsigned)step(&pv, "game1", &now, &video);
        if (video.opacity && video.opacity < 255)
            partial = 1;
    }
    assert(video.opacity == 255 && partial && redraws && mp_home_preview_visible(&pv));
    assert(video.playing && video.hint == 255 && video.audio == 1);
    /* The carousel fades with the video's first frame: still part way at 500 ms, 35% (89) after 1.5 s. */
    assert(video.carousel < 255 && video.carousel > MP_HOME_PREVIEW_CAROUSEL_OPACITY);
    for (int i = 0; i < 200 && video.carousel > MP_HOME_PREVIEW_CAROUSEL_OPACITY; ++i)
        step(&pv, "game1", &now, &video);
    assert(video.carousel == MP_HOME_PREVIEW_CAROUSEL_OPACITY && now - pv.shown_ms >= 1490 &&
           now - pv.shown_ms <= 1530);
    /* T110: with both fades done, a new frame (the looped clip starting again) is the only change: the tick returns
     * 2 (redraw just the video), never 1. */
    int frame_only = 0;
    struct timespec started, current;
    clock_gettime(CLOCK_MONOTONIC, &started);
    do {
        int result = step(&pv, "game1", &now, &video);
        assert(result != 1);
        frame_only |= result == 2;
        clock_gettime(CLOCK_MONOTONIC, &current);
    } while (!frame_only && current.tv_sec - started.tv_sec < 5);
    assert(frame_only && video.opacity == 255);
    assert(video.pixels && video.width == 4 && video.height == 2 && video.pixels[0] == 0x41414141u && video.fd >= 0);
    assert(packets);
    /* Sound is always on and fades in: the first packet starts near silence and stays below the full level. */
    assert(abs(first_packet[0]) < 8 && first_packet[MP_AUDIO_SAMPLES - 1] < LEVEL);
    for (int i = 0; i < 300 && pv.voice.gain < MP_HOME_PREVIEW_GAIN_ONE / 2; ++i)
        step(&pv, "game1", &now, &video);
    assert(pv.voice.gain >= MP_HOME_PREVIEW_GAIN_ONE / 2);

    /* R2 again: the player is freed and the sound flushed at once; the legend stays and shows play again. */
    unsigned flushed = flushes;
    assert(mp_home_preview_toggle(&pv, (struct mp_session *)&pv) == 0);
    assert(!pv.player && flushes == flushed + 1 && pv.offered && !pv.voice.gain);
    assert(step(&pv, "game1", &now, &video) == 1);
    assert(!video.pixels && video.opacity == 0 && !video.playing && video.hint == 255 && video.carousel == 255);
    assert(mp_home_preview_pollfds(&pv, (struct pollfd[6]){0}, 6) == 0);
    /* And R2 plays it again. */
    assert(mp_home_preview_toggle(&pv, (struct mp_session *)&pv) == 1 && pv.player);
    for (int i = 0; i < 200 && !mp_home_preview_visible(&pv); ++i)
        step(&pv, "game1", &now, &video);
    assert(mp_home_preview_visible(&pv));

    /* Another game: the video, its sound and the legend go at once and the player is freed; no video for game2, so
     * game2 is never offered and R2 does nothing there. */
    flushed = flushes;
    assert(step(&pv, "game2", &now, &video) == 1);
    assert(!pv.player && !pv.offered && flushes == flushed + 1 && !video.pixels && video.opacity == 0 && !video.hint);
    assert(video.carousel == 255 && !mp_home_preview_visible(&pv)); /* opaque again at once */
    for (int i = 0; i < 120; ++i)
        step(&pv, "game2", &now, &video);
    assert(!pv.player && !pv.offered && !strcmp(pv.missing, "game2") && mp_home_preview_wait(&pv, 1, now) == UINT_MAX);
    assert(!mp_home_preview_toggle(&pv, (struct mp_session *)&pv) && !pv.player);

    /* Back to game1: offered again after the delay; leaving Home withdraws it and flushes the audio ring once. */
    step(&pv, "game1", &now, &video);
    for (int i = 0; i < 160 && video.hint < 255; ++i)
        step(&pv, "game1", &now, &video);
    assert(pv.offered && video.hint == 255);
    assert(mp_home_preview_toggle(&pv, (struct mp_session *)&pv) == 1);
    for (int i = 0; i < 50; ++i)
        step(&pv, "game1", &now, &video);
    flushed = flushes;
    mp_home_preview_tick(&pv, 0, "game1", 1, now, (struct mp_session *)&pv, &video);
    mp_home_preview_tick(&pv, 0, "game1", 1, now + 10, (struct mp_session *)&pv, &video);
    assert(flushes <= flushed + 1 && !pv.player && !pv.offered && !video.pixels && !video.hint);

    char command[PATH_MAX + 16];
    snprintf(command, sizeof command, "rm -rf '%s'", dir);
    assert(!system(command));
    puts("Home preview: gain ramps, video lookup, selection delay, R2 legend offer without a player, R2 play with "
         "video/carousel/sound fades, R2 stop that frees the player, instant stop on a selection change, stop/flush "
         "and frame-only redraws passed.");
    return 0;
}
