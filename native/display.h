// SPDX-License-Identifier: GPL-2.0-only
#ifndef MINPOCKET_DISPLAY_H
#define MINPOCKET_DISPLAY_H

#include <stddef.h>
#include <stdint.h>
#include <xf86drmMode.h>
#include "boot-profile.h"
#include "session/direct-volume.h"

enum { MP1_WIDTH = 960, MP1_HEIGHT = 720 };
struct mp_font_surface;

struct mp1_frame {
    uint32_t fb, pitch, handle;
    int dma_fd_plus_one;
    size_t size;
    uint32_t *pixels;
};

struct mp1_display {
    struct mp1_flip_submit *submit_worker;
    int fd;
    uint32_t connector, crtc;
    drmModeModeInfo mode, mode_60, mode_120;
    unsigned crtc_index;
    struct mp1_frame front, back;
    int flip_pending;
    uint64_t modeset_start_monotonic, flip_started_ns;
    uint32_t last_sequence;
    int monotonic_timestamps;
    unsigned pacing_fps;
    uint64_t presented_ns, deferred_flip_ns;
    int game_fd, game_active, game_overlay_visible;
    /* The game lost the display, but its last frame stays on screen until the launcher presents a new frame
     * (the next mp1_display_flip sets the CRTC). Showing the old front buffer would flash a stale launcher frame. */
    int show_pending;
    /* The game's last frame, copied when it loses the display (not when it exits), so a system modal (task switcher,
     * power dialog) can draw over it. Valid until the game is shown again or closed; the launcher clears it when no
     * modal is open. game_frame_serial changes whenever the content or validity changes. */
    uint32_t *game_frame;
    int game_frame_valid;
    unsigned game_frame_serial;
    int game_volume_fd, game_volume_percent;
    struct mp_direct_volume *game_volume;
    uint32_t game_overlay_plane, game_overlay_props[10];
    struct mp1_frame game_overlay[2];
    unsigned game_overlay_front, game_overlay_retries;
    int game_overlay_legacy;
    struct mp1_display_profile profile;
};

int mp1_display_open(struct mp1_display *display);
struct mp1_frame *mp1_display_back_buffer(struct mp1_display *display);
void mp1_display_pacing_prepare(struct mp1_display *);
void mp1_display_pacing_release(struct mp1_display *);
int mp1_display_frame_dma(struct mp1_display *, struct mp1_frame *);
int mp1_display_flip(struct mp1_display *display);
int mp1_display_service_flip(struct mp1_display *display);
unsigned mp1_display_flip_wait(struct mp1_display *display);
void mp1_display_dispatch(struct mp1_display *display);
int mp1_display_wait_refresh(struct mp1_display *display);
int mp1_display_confirm_first(struct mp1_display *display);
int mp1_display_show(struct mp1_display *display);
int mp1_display_set_refresh(struct mp1_display *display, unsigned hz);
int mp1_display_open_game(struct mp1_display *display, int *volume_fd);
int mp1_display_capture_game(struct mp1_display *display, uint32_t *frame);
int mp1_display_game_dma(struct mp1_display *display, unsigned *pitch, unsigned *offset);
int mp1_display_game_focus(struct mp1_display *display, int focused);
void mp1_display_drop_game_frame(struct mp1_display *display);
void mp1_display_close_game(struct mp1_display *display);
int mp1_display_volume(struct mp1_display *display, int y, int volume,
                       void (*paint)(const struct mp_font_surface *, int, int, int));

#endif
