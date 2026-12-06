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

/* A system surface on its own display plane (mp1_display_overlay_show). */
/* SYSTEM: UI 2 toasts + Hud (system-overlay.c). FADE: a full-screen picture whose plane alpha the display lowers, so a
 * modal's backdrop fades without repainting (mp1_display_fade_buffer). */
enum { MP1_OVERLAYS = 3, MP1_OVERLAY_VOLUME = 0, MP1_OVERLAY_SYSTEM = 1, MP1_OVERLAY_FADE = 2 };
/* Plane properties of an overlay update: FB_ID, CRTC_ID, CRTC_X/Y/W/H, SRC_X/Y/W/H and alpha (optional). */
enum { MP1_PLANE_PROPS = 11, MP1_PLANE_ALPHA = 10, MP1_ALPHA_OPAQUE = 65535 };
enum mp1_overlay_format { MP1_OVERLAY_OPAQUE = 0, MP1_OVERLAY_ALPHA = 1 };
struct mp1_overlay {
    int fd;                      /* the DRM file that owns the buffers and the plane state; -1 when unbound */
    uint32_t plane, props[MP1_PLANE_PROPS];
    struct mp1_frame frame[2];
    unsigned front, retries, width, height, format; /* width/height: the buffers' size (landscape, with room to spare) */
    int visible, legacy, painted;
    unsigned shown_width, shown_height; /* the surface's size in the last update */
};

struct mp1_display {
    struct mp1_flip_submit *submit_worker;
    struct mp1_present *present; /* the present mailbox server while a direct-AV game runs (display-present.inc) */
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
    int game_fd, game_active;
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
    struct mp1_overlay overlay[MP1_OVERLAYS];
    int overlay_volume; /* volume + 1 painted on the MP1_OVERLAY_VOLUME plane, 0 when none */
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
/* Shows a system surface (a toast, a HUD, the volume indicator) on its own overlay plane over whatever is on screen,
 * Home, an app or a game, without touching the frame below. slot < MP1_OVERLAYS; each slot holds its own plane.
 * x, y, width and height are landscape screen coordinates; the part outside the screen is cropped. paint draws the
 * whole width x height surface upright; the buffer is stored portrait for the panel and starts cleared to 0.
 * MP1_OVERLAY_OPAQUE shows the pixels as XRGB, MP1_OVERLAY_ALPHA as premultiplied ARGB. A NULL paint moves the last
 * picture (same size and format) without repainting. Returns 0 when the plane took the update; -1 when it must be
 * retried a little later (a flip is pending) or no plane is free, in which case the caller draws the surface into its
 * own frame instead. Surfaces are hidden when the display moves between the launcher and a game; show them again. */
int mp1_display_overlay_show(struct mp1_display *display, unsigned slot, int x, int y, unsigned width,
                             unsigned height, unsigned format, void (*paint)(const struct mp_font_surface *, void *),
                             void *context);
/* Hides the slot's surface; 0 when it is hidden (or was not shown), -1 to retry later. */
int mp1_display_overlay_hide(struct mp1_display *display, unsigned slot);
int mp1_display_overlay_visible(const struct mp1_display *display, unsigned slot);
int mp1_display_volume(struct mp1_display *display, int y, int volume,
                       void (*paint)(const struct mp_font_surface *, int, int, int));
/* Hardware fade (T124): a full-screen picture, opaque, on the overlay plane above the launcher's frame. The caller
 * paints it into the buffer from mp1_display_fade_buffer (portrait as stored for the panel, *pitch bytes per row),
 * shows it with mp1_display_fade_show, presents its next frame below it and then lowers the plane's alpha with
 * mp1_display_fade_alpha until it is gone: each step is one plane property, nothing is repainted. Only while the
 * launcher owns the display, nothing else is on an overlay plane and the plane has an alpha property; NULL / -1
 * otherwise (the caller fades the usual way). */
uint32_t *mp1_display_fade_buffer(struct mp1_display *display, unsigned *pitch);
int mp1_display_fade_show(struct mp1_display *display);
/* 0 (gone) .. MP1_ALPHA_OPAQUE. 0 when the plane took it, -1 to try again at the next loop (a commit is pending). */
int mp1_display_fade_alpha(struct mp1_display *display, unsigned alpha);
/* Takes the picture down (a blocking commit when it is still shown) and frees its buffer. */
void mp1_display_fade_end(struct mp1_display *display);
int mp1_display_fade_active(const struct mp1_display *display);

#endif
