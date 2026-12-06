/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SYSTEM_OVERLAY_H
#define MP_SYSTEM_OVERLAY_H
/* The system overlay (T124, UI 2 phase 4): system toasts and the volume Hud drawn with the UI 2 components
 * (libminpocket-ui.so.2, loaded on first use after the second display refresh) into one transparent surface on the
 * MP1_OVERLAY_SYSTEM display plane, over Home, apps and games. Until it loads, or when it cannot, the launcher keeps
 * its own drawing. */
#include <stdint.h>

struct mp1_display;
struct mp_system_overlay;
struct mp_task_view;

/* Loads the library and creates the overlay, empty at now_ms (so the first toast or Hud animates in); NULL when it is not available (the caller keeps its own drawing). */
struct mp_system_overlay *mp_system_overlay_load(uint64_t now_ms);
/* A system toast: type is an enum mp_notification_type (the same values as the UI 2 toast types), icon NULL or a
 * 32x32 alpha mask. */
void mp_system_overlay_toast(struct mp_system_overlay *, unsigned type, const char *message, const uint8_t *icon);
/* The volume changed (0-100): shows the Hud with that value. */
void mp_system_overlay_volume(struct mp_system_overlay *, int volume);
/* The brightness changed to level (1-maximum): the same Hud, in the same place, labelled Brightness. */
void mp_system_overlay_brightness(struct mp_system_overlay *, int level, int maximum);
/* Logical pixels kept free above the toasts (the status bar's bottom edge), 0 for the margin. */
void mp_system_overlay_top(struct mp_system_overlay *, int top);
/* A game owns the screen (1) or not (0). Over a game every plane update costs the game a frame (the launcher and
 * the game commit to the same CRTC), so toasts and the Hud then appear, change and leave without animating. */
void mp_system_overlay_game(struct mp_system_overlay *, int game);
/* Steps and renders at now_ms, then shows, moves or hides the plane surface. Returns the milliseconds until it
 * needs another call (UINT32_MAX when idle). */
unsigned mp_system_overlay_update(struct mp_system_overlay *, struct mp1_display *, uint64_t now_ms);
/* Something is on screen or about to be. */
int mp_system_overlay_visible(const struct mp_system_overlay *);


/* M5: the power dialog and the task switcher with the UI 2 components, drawn into the launcher's own frame (not the
 * plane) over a Backdrop: a blurred copy of the frame below, taken by the first paint after one opens. The caller
 * keeps their input and state and passes the state in each loop; the setters return 1 when the drawing changed,
 * 0 when not and -1 when this library cannot draw them (the caller keeps its own drawing). */
enum mp_system_modal { MP_SYSTEM_MODAL_NONE, MP_SYSTEM_MODAL_POWER, MP_SYSTEM_MODAL_SWITCHER };
/* pending: 0 none, else the dialog shows message without actions while that action runs. */
int mp_system_overlay_power(struct mp_system_overlay *, const char *message, int pending, uint64_t now_ms);
int mp_system_overlay_switcher(struct mp_system_overlay *, const struct mp_task_view *tasks, unsigned count,
                               unsigned selected, uint64_t now_ms);
/* Neither is open (any more). Returns 1 when one closed. */
int mp_system_overlay_modal_close(struct mp_system_overlay *);
/* The screen below changed (a game handed over a new frame): the next paint takes it again. */
void mp_system_overlay_modal_recapture(struct mp_system_overlay *);
/* The screen below has not been captured yet. */
int mp_system_overlay_modal_needs_below(const struct mp_system_overlay *);
/* Hardware fade (T124): while reduced, the modal draws its finished picture at once (no fade, no Backdrop crossfade)
 * and the display fades it in. 0 when set, -1 when the library cannot (the modal then fades by itself). */
int mp_system_overlay_modal_motion(struct mp_system_overlay *, int reduced);
/* While reduced: one step and render without the Backdrop's blur, i.e. the modal over the sharp screen below, for
 * the plane the display fades out (the next mp_system_overlay_modal_paint draws the blurred, finished frame). */
unsigned mp_system_overlay_modal_paint_first(struct mp_system_overlay *, uint32_t *pixels, unsigned pitch,
                                             uint64_t now_ms);
/* Copies the screen below the open modal (960x720 stored on the portrait panel, pitch bytes per stored row): the
 * frame on screen, or a paused game's last frame. Needed once after it opens and after each recapture. */
int mp_system_overlay_modal_capture(struct mp_system_overlay *, const uint32_t *pixels, unsigned pitch);
/* Draws the open modal into a 960x720 frame stored on the portrait panel (pitch bytes per stored row of 720 pixels).
 * It draws only after a capture. Returns the
 * milliseconds until the next paint is due (UINT32_MAX when nothing moves). */
unsigned mp_system_overlay_modal_paint(struct mp_system_overlay *, uint32_t *pixels, unsigned pitch, uint64_t now_ms);
/* While none is open: lets the closed one finish and frees its copies. Returns the milliseconds until it needs
 * another call (UINT32_MAX when done). */
unsigned mp_system_overlay_modal_idle(struct mp_system_overlay *, uint64_t now_ms);

#endif
