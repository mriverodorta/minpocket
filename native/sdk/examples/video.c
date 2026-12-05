/* SPDX-License-Identifier: GPL-2.0-only */
/* Video example: plays a local MP4 for a few seconds with the SDK player, the way a frame loop would (poll the
 * player's descriptors, update, show the newest frame, pull the PCM), and reports what it got. With a third argument
 * it writes the last frame as a PPM image. The manifest declares "requires": {"base": 1, "gstreamer": 1}. An app
 * that plays the sound hands the PCM (48 kHz stereo S16) to its own audio output.
 *
 * SDK 1.12: with "--dmabuf" first, the player keeps the frames in the decoder's NV12 dmabufs (what a GPU or the UI
 * scene's MP_UI_SCENE_IMAGE_DMABUF imports without a copy); it still falls back to pixels on older runtimes. */
#include "minpocket-media.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned long long milliseconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (unsigned long long)now.tv_sec * 1000 + (unsigned long long)now.tv_nsec / 1000000;
}

int main(int argc, char **argv)
{
    unsigned flags = 0;
    if (argc > 1 && !strcmp(argv[1], "--dmabuf")) {
        flags = MP_MEDIA_VIDEO_DMABUF;
        ++argv;
        --argc;
    }
    if (argc < 2) {
        fprintf(stderr, "usage: %s [--dmabuf] /path/video.mp4 [SECONDS] [last-frame.ppm]\n", argv[0]);
        return 2;
    }
    unsigned seconds = argc > 2 ? (unsigned)atoi(argv[2]) : 5;
    mp_media_video *video = mp_media_video_open_with(argv[1], &(mp_media_video_options){640, 480, 1, 1}, flags);
    if (!video) {
        perror("mp_media_video_open");
        return 1;
    }
    unsigned long long end = milliseconds() + seconds * 1000ull;
    unsigned frames = 0;
    size_t audio = 0;
    int16_t pcm[2 * 1024];
    while (milliseconds() < end) {
        int fds[3];
        struct pollfd wait[3];
        unsigned n = mp_media_video_descriptors(video, fds);
        for (unsigned i = 0; i < n; ++i)
            wait[i] = (struct pollfd){fds[i], POLLIN, 0};
        (void)poll(wait, n, 50);
        int state = mp_media_video_update(video);
        if (state == MP_MEDIA_VIDEO_ENDED)
            break;
        if (state == MP_MEDIA_VIDEO_FRAME)
            ++frames; /* a UI draws mp_media_video_latest() here */
        size_t got;
        while ((got = mp_media_video_audio(video, pcm, 1024)))
            audio += got; /* a UI writes pcm to its audio output here */
    }
    /* Prefer the dmabuf frame; the player hands out pixels instead when the runtime or the file cannot. */
    mp_media_video_dmabuf decoded;
    if (!mp_media_video_latest_dmabuf(video, &decoded)) {
        printf("%u frames of %ux%u as NV12 dmabufs (pitch %u, %s %s range), %zu audio frames (%.1f s)\n", frames,
               decoded.width, decoded.height, decoded.pitch[0], decoded.matrix ? "BT.709" : "BT.601",
               decoded.full_range ? "full" : "narrow", audio, audio / 48000.0);
        mp_media_video_close(video);
        return 0;
    }
    mp_media_video_frame frame;
    int shown = !mp_media_video_latest(video, &frame);
    if (shown)
        printf("%u frames of %ux%u, %zu audio frames (%.1f s)\n", frames, frame.width, frame.height, audio,
               audio / 48000.0);
    else
        printf("no frame decoded\n");
    if (shown && argc > 3) {
        FILE *out = fopen(argv[3], "wb");
        if (out) {
            fprintf(out, "P6\n%u %u\n255\n", frame.width, frame.height);
            for (unsigned i = 0; i < frame.width * frame.height; ++i) {
                unsigned char rgb[3] = {frame.pixels[i] >> 16, frame.pixels[i] >> 8, frame.pixels[i]};
                fwrite(rgb, 1, 3, out);
            }
            fclose(out);
        }
    }
    mp_media_video_close(video);
    return shown ? 0 : 1;
}
