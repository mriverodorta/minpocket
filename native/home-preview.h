/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_HOME_PREVIEW_H
#define MP_HOME_PREVIEW_H
/* Home preview videos (T099). After the selected game has stayed selected for the configured delay, its scraped
 * preview video (Media/<id>/video-normalized-*.mp4) fades in over the background artwork and loops. Moving to
 * another game removes the video at once (the artwork is back immediately); its sound fades out over
 * MP_HOME_PREVIEW_AUDIO_FADE_MS. R2 toggles preview sound while a video is visible, also with that fade; the choice
 * is a system setting kept by the caller. Playback uses the SDK media player (child process, VPU + RGA). */
#include "home-view.h"
#include "sdk/include/minpocket-media.h"
#include "session/protocol.h"
#include <poll.h>
#include <stdint.h>
#include <sys/types.h>

/* While a video plays the games carousel fades to 35% (89/255) over 1.5 s from the first frame, so the video shows
 * through it; it is opaque again at once when the selection moves. */
enum { MP_HOME_PREVIEW_VIDEO_FADE_MS = 500, MP_HOME_PREVIEW_AUDIO_FADE_MS = 1500, MP_HOME_PREVIEW_ID = 80,
       MP_HOME_PREVIEW_CAROUSEL_FADE_MS = 1500, MP_HOME_PREVIEW_CAROUSEL_OPACITY = 89 };
#define MP_HOME_PREVIEW_GAIN_ONE (1u << 24)

struct mp_home_preview_audio {
    unsigned gain, target; /* MP_HOME_PREVIEW_GAIN_ONE = full */
};
struct mp_home_preview {
    mp_media_video *player, *leaving;
    struct mp_home_preview_audio voice, leaving_voice;
    char selected[MP_HOME_PREVIEW_ID], playing[MP_HOME_PREVIEW_ID], missing[MP_HOME_PREVIEW_ID];
    uint64_t selected_ms, shown_ms;
    unsigned opacity, sequence, carousel;
    int active, audio, flushed;
    int16_t packet[MP_AUDIO_SAMPLES];
    unsigned packet_frames;
    /* Test seam: where the videos live (defaults to the library Media directory). */
    const char *media_root;
};
struct mp_session;

void mp_home_preview_init(struct mp_home_preview *);
/* Runs every loop iteration. active: Home is on screen and awake with no modal, switcher or game. selected: the
 * selected game id (NULL for none). delay_s 0 turns previews off. audio: the saved preview-sound setting.
 * Fills video for the Home scene and returns 1 when Home has to be redrawn, 2 when the only change is a new video
 * frame (Home can then redraw just the video with mp_home_view_draw_live), else 0. */
int mp_home_preview_tick(struct mp_home_preview *, int active, const char *selected, unsigned delay_s, int audio,
                         uint64_t now_ms, struct mp_session *session, struct mp_home_video *video);
/* Milliseconds until the next tick has work without descriptor activity (UINT_MAX = none). */
unsigned mp_home_preview_wait(const struct mp_home_preview *, unsigned delay_s, uint64_t now_ms);
/* Adds the player's descriptors (POLLIN) and returns how many were added. */
unsigned mp_home_preview_pollfds(const struct mp_home_preview *, struct pollfd *, unsigned capacity);
/* Visible video: R2 belongs to the preview. */
int mp_home_preview_visible(const struct mp_home_preview *);
/* R2: returns the new sound setting (the caller saves it); the sound fades to it. */
int mp_home_preview_toggle_audio(struct mp_home_preview *);
int mp_home_preview_reaped(struct mp_home_preview *, pid_t pid, int status);
void mp_home_preview_stop(struct mp_home_preview *, struct mp_session *);
/* Applies the gain ramp to interleaved stereo frames in place (exposed for the component check). */
void mp_home_preview_fade(struct mp_home_preview_audio *, int16_t *samples, unsigned frames);
/* Finds the preview video of a game; returns 0 and fills path. */
int mp_home_preview_find(const char *media_root, const char *id, char *path, size_t size);
#endif
