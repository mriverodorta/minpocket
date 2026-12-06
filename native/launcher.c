// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "developer.h"
#include "app-policy.h"
#include "sdk/include/minpocket-controls.h"
#include "sdk/include/minpocket-keyboard-settings.h"
#include "controller-catalog.h"
#include "display.h"
#include "power-hold.h"
#include "ui-performance.h"
#include "graphics/service.h"
#include "graphics/driver.h"
#include "status-bar.h"
#include "indicators/battery.h"
#include "battery-policy.h"
#include "indicators/wifi.h"
#include "indicators/clock.h"
#include "indicators/inspector.h"
#include "font.h"
#include "pixelarticons.h"
#include "button-prompts.h"
#include "home.h"
#include "home-view.h"
#include "navigation-default.h"
#include "runtime-home.h"
#include "asset-platform.h"
#include "library-paths.h"
#include "session/session.h"
#include "session/notifications.h"
#include "system-overlay.h"
#include "session/startup-boot.h"
#include "session/clock.h"
#include "indicators/activity.h"
#include "launcher-supervisor.h"
#include "dev-network.h"
#include "sdk/ui/action-dialog.h"
#include "power-backdrop.h"
#include "task-view.h"
#include "system-settings.h"
#include "sdk/include/minpocket-appearance.h"
#include "direction-repeat.h"
#include "settings-view.h"
#include "scene-runtime.h"
#include "display-idle.h"
#include "storage-maintenance.h"
#include "save-backup.h"
#include "system-image.h"
#include "shutdown-storage.h"
#include "shutdown-trace.h"
#include <xf86drm.h>

#include <fcntl.h>
#include <stdarg.h>
#include <errno.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "sdk/include/minpocket-media.h"
#include "home-preview.h"

/* UI tuning is opt-in independently of Wi-Fi/SSH development services. */
#ifndef MP_UI_DEBUG
#define MP_UI_DEBUG 0
#endif
#ifndef MP_INPUT_SYSFS_DISCOVERY
#define MP_INPUT_SYSFS_DISCOVERY 0
#endif
#if MP_INPUT_SYSFS_DISCOVERY
#include "input-device.h"
#endif

enum page { HOME, LIBRARY, DISPLAY, GAME, SEARCH, FAVORITES, COLLECTIONS, DISCOVERY, SETTINGS, APPS, NETWORK };
static enum page game_parent = HOME;
static enum page apps_parent = HOME;
static unsigned animation_input;static uint64_t animation_input_ns;
static unsigned apps_selected, network_selected;
static struct mp_settings_view settings_view;
static struct mp_controller_service *controller_service;
static int settings_controls_page,settings_sound_page;
static unsigned settings_sound_parent_row;
static struct mp_sv_snapshot settings_snapshot;
static struct mp1_display *settings_display;
static time_t confirm_until;
static struct mp_display_idle display_idle;
static struct mp_storage_trim storage_trim,rom_cache_job;
static int preview_previous=60;
static int theme_preview=-1;static uint64_t theme_preview_until;
static struct mp_session *session;
static struct mp_settings *settings;
static void network_editor_reset(void);
static enum page destination(enum mp_home_action action)
{
    switch(action) {
    case MP_HOME_OPEN_GAME: game_parent=HOME; return GAME;
    case MP_HOME_OPEN_LIBRARY: return LIBRARY;
    case MP_HOME_OPEN_DISPLAY: mp_sv_init(&settings_view);settings_sound_page=0;network_editor_reset();return SETTINGS;
    case MP_HOME_OPEN_SEARCH: return SEARCH;
    case MP_HOME_OPEN_FAVORITES: return FAVORITES;
    case MP_HOME_OPEN_COLLECTIONS: return COLLECTIONS;
    case MP_HOME_OPEN_DISCOVERY: return DISCOVERY;
    case MP_HOME_OPEN_SETTINGS: mp_sv_init(&settings_view);settings_sound_page=0;network_editor_reset();return SETTINGS;
    case MP_HOME_OPEN_APPS: apps_parent=HOME;return APPS;
    default: return HOME;
    }
}
static struct mp_home_state home_view;
enum { NAV_HINT_DELAY_MS = 300, NAV_HINT_FADE_MS = 500, NAV_HINT_FRAME_MS = 16 };
static const unsigned nav_shortcut_keys[MP_NAV_COUNT] = {
    [MP_NAV_SEARCH] = BTN_NORTH, [MP_NAV_HOME] = BTN_EAST,
    [MP_NAV_LIBRARY] = BTN_SOUTH, [MP_NAV_FAVORITES] = BTN_WEST,
    [MP_NAV_COLLECTIONS] = BTN_TL, [MP_NAV_DISCOVERY] = BTN_TR,
    [MP_NAV_APPS] = BTN_SELECT, [MP_NAV_SETTINGS] = BTN_START
};
static int launch_library_game(enum mp_home_action action)
{
    if (action != MP_HOME_OPEN_GAME)
        return 0;
    const struct mp_home_card *card = &home_view.rows[home_view.row].cards[home_view.index[home_view.row]];
    const char *rom = mp_runtime_rom(card->id);
    if (!rom || !mp_library_default_core(rom))
        return 0;

    int result = mp_session_open_game(session, rom);
    if (result) {
        const char *message = result == -ENOENT ? "Install RetroArch to play this game." :
                              result == -ENODATA ? "The game file could not be found in Roms." :
                              result == -EBUSY ? "Quit RetroArch before starting another game." :
                              "Could not start RetroArch.";
        mp_session_notify(session, MP_NOTIFICATION_WARNING, message);
    }
    return 1;
}
static unsigned nav_hints_tick(uint64_t now, int *redraw)
{
    uint64_t pressed;
    unsigned opacity = 0, wait = UINT_MAX;
    if (mp_session_launcher_mode(session, &pressed)) {
        uint64_t start = pressed + NAV_HINT_DELAY_MS;
        unsigned fade=mp_ui_appearance_duration(NAV_HINT_FADE_MS,0);
        uint64_t end = start + fade;
        if (now < start) wait = (unsigned)(start - now);
        else if (now < end) {
            opacity = (unsigned)((now - start) * 255 / fade);
            wait = end - now < NAV_HINT_FRAME_MS ? (unsigned)(end - now) : NAV_HINT_FRAME_MS;
        } else opacity = 255;
    }
    if (home_view.shortcut_opacity != opacity) {
        home_view.shortcut_opacity = opacity;
        *redraw = 1;
    }
    return wait;
}
static int launcher_shortcut(unsigned code, enum page *page, uint64_t now)
{
    if (!mp_session_launcher_mode(session, NULL)) return 0;
    for (unsigned item = 0; item < MP_NAV_COUNT; ++item) {
        if (code != nav_shortcut_keys[item]) continue;
        *page = destination(mp_home_view_shortcut(&home_view, &mp_home_layout_default, item, now));
        return 1;
    }
    return 0;
}
static void take_toast(void *overlay, const struct mp_notification_entry *entry)
{
    mp_system_overlay_toast(overlay, (unsigned)entry->type, entry->message, entry->has_icon ? entry->icon : NULL);
}

static void paint_volume_panel(const struct mp_font_surface *surface, int x, int y, int volume)
{
    const struct mp_theme *theme = mp_theme_active();
    char percent[8];
    snprintf(percent, sizeof percent, "%d%%", volume);
    mp_ui_fill(surface, (struct mp_ui_rect){x, y, MP1_VOLUME_WIDTH, MP1_VOLUME_HEIGHT}, theme->status.box.frame.face);
    mp_ui_fill(surface, (struct mp_ui_rect){x + 1, y, MP1_VOLUME_WIDTH - 2, MP1_VOLUME_HEIGHT - 1},
               theme->status.box.background);
    mp_font_draw_px(surface, x + 16, y + 17, 21, "Volume", theme->colors.status_text);
    unsigned track_start = 32 + mp_font_width_px("Volume", 21);
    unsigned track_end = MP1_VOLUME_WIDTH - 32 - mp_font_width_px("100%", 21);
    struct mp_ui_rect track = {x + (int)track_start, y + 23, track_end - track_start, 8};
    mp_ui_fill(surface, track, theme->status.box.frame.recess);
    track.width = (track.width * (unsigned)volume + 50) / 100;
    if (track.width)
        mp_ui_fill(surface, track, theme->status.box.frame.highlight);
    int width = (int)mp_font_width_px(percent, 21);
    mp_font_draw_px(surface, x + MP1_VOLUME_WIDTH - 16 - width, y + 17, 21, percent, theme->colors.status_text);
}

static int open_game_display(void *context, int *volume_fd) { return mp1_display_open_game(context, volume_fd); }
static int focus_game_display(void *context, int focused)
{
    /* The screen changes hands: clock up now, not after schedutil notices (T136: up to 1.5 s of repeated frames). */
    mp_ui_performance_handoff_hint();
    return mp1_display_game_focus(context, focused);
}
static void close_game_display(void *context) { mp1_display_close_game(context); }

struct home_overlay { struct mp_status_bar *bar; struct mp_status_bar_cache *cache; int painted; };
static void paint_home_status(const struct mp_paint *paint,void *context)
{
    struct home_overlay *overlay=context;
    overlay->painted=mp_status_bar_paint(overlay->bar,&paint->surface,overlay->cache);

}

static unsigned font_mask(const struct mp_home_state *home,const struct mp_battery_indicator *battery,const struct mp_clock_indicator *clock)
{
 unsigned mask=mp_home_debug_visible(home,&mp_home_layout_default,MP1_WIDTH,MP1_HEIGHT);
 if(battery->ready)mask|=1u<<MP_HOME_FONT_BATTERY;
 if(clock->ready)mask|=1u<<MP_HOME_FONT_CLOCK;
 return mask;
}
static void report_fonts(const struct mp_home_state *home,unsigned visible)
{
 FILE *f=fopen("/run/minpocket-font-debug.tmp","w");if(!f)return;
 fprintf(f,"{\"version\":2,\"active\":\"%s\",\"modifiers\":%u,\"wrap_px\":%u,\"description_wrap_px\":%u,\"items\":{",mp_home_item_key(home->debug_target),home->debug_modifiers,mp_home_title_wrap_width(&mp_home_layout_default,MP1_WIDTH),mp_home_description_wrap_width(&mp_home_layout_default,MP1_WIDTH));
 for(unsigned i=0;i<MP_HOME_ITEM_COUNT;i++)fprintf(f,"%s\"%s\":{\"label\":\"%s\",\"has_font\":%s,\"px\":%u,\"margin_top_px\":%u,\"margin_bottom_px\":%u,\"visible\":%s}",i?",":"",mp_home_item_key((enum mp_home_item_role)i),mp_home_item_name((enum mp_home_item_role)i),mp_home_item_has_font((enum mp_home_item_role)i)?"true":"false",home->font_height[i],home->margin_top[i],home->margin_bottom[i],visible&(1u<<i)?"true":"false");
 fputs("}}\n",f);if(!fclose(f))(void)rename("/run/minpocket-font-debug.tmp","/run/minpocket-font-debug");
}
/* The private diagnostic kernel exposes a read-only hardware snapshot. */
static void log_rk817_before_poweroff(void)
{
    const char *arm = "/run/minpocket-system/rk817-off-test";
    if (unlink(arm) < 0)
        return;

    const char *path = "/sys/bus/i2c/devices/0-0020/minpocket_rk817_raw";
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    char snapshot[256];
    ssize_t size = read(fd, snapshot, sizeof(snapshot) - 1);
    close(fd);
    if (size <= 0)
        return;
    snapshot[size] = '\0';

    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) < 0)
        return;
    fd = open("/run/minpocket-storage-private/Data" MP_DATA_DIAGNOSTICS "/minpocket-rk817-before.txt",
              O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return;
    if (dprintf(fd, "unix=%lld.%09ld %s", (long long)now.tv_sec, now.tv_nsec,
                snapshot) > 0)
        (void)fsync(fd);
    close(fd);
}

static void power_off(void)
{
    sync();
    log_rk817_before_poweroff();
    unsigned sealed = mp_shutdown_storage_seal();
    reboot(RB_POWER_OFF);
    mp_shutdown_storage_unseal(sealed);
}

/* T131: the boot hold's clean finish (settings saved, storage synced and sealed, as the power dialog does). */
static void power_hold_finish(int off)
{
    if (settings) (void)mp_settings_flush(settings);
    sync();
    unsigned sealed = mp_shutdown_storage_seal();
    reboot(off ? RB_POWER_OFF : RB_AUTOBOOT);
    mp_shutdown_storage_unseal(sealed);
}

static const uint64_t power_hold_ms = 800, power_blur_ms = 500; /* PMIC reports the press 0.46-0.75 s late (T124) */
static const mp_ui_action_dialog power_options = {
    .title = "Power", .message = "Choose a power action.",
    .accept = "Power off", .alternate = "Restart", .back = "Cancel",
};
static void open_power_dialog(int *visible, int *redraw)
{
    mp_session_capture_input(session,1);
    *visible=1;
    *redraw=1;
}
/* A direct game owns the display, so the launcher cannot draw over it. Pause the game (the session keeps it as the
 * shutdown checkpoint target); losing the display keeps its last frame (display.game_frame), and the dialog draws
 * over that frame. Without a captured frame the dialog still opens over the launcher's own screen. */
static void open_power_dialog_over_game(struct mp1_display *display,int *visible,int *redraw)
{
    if(display->game_active&&mp_session_system_modal(session,1))return;
    open_power_dialog(visible,redraw);
}
/* M + R1 (session): the frame on screen, the game's while one owns the display, written as a JPEG in
 * /media/Data/Screenshots by the SDK media job (RGA turns the portrait scanout upright, VEPU encodes; CPU fallback).
 * The launcher only copies the frame; encoding runs in the job process. */
static mp_media_job screenshot_job;
static struct mp_home_preview home_preview;
static char screenshot_path[512];
static uint64_t screenshot_started;
/* Screenshot timing goes to the kernel log (dmesg); the launcher's stderr is the console. */
static void screenshot_log(const char *format,...) __attribute__((format(printf,1,2)));
static void screenshot_log(const char *format,...)
{
    char line[700];va_list args;va_start(args,format);int n=vsnprintf(line,sizeof line,format,args);va_end(args);
    if(n<0)return;
    int fd=open("/dev/kmsg",O_WRONLY|O_CLOEXEC);
    if(fd>=0){(void)dprintf(fd,"<6>minpocket-launcher: screenshot: %s\n",line);close(fd);}
}
/* T124 hardware fade timing, one line per modal opening (dmesg). */
static void fade_log(const char *format,...) __attribute__((format(printf,1,2)));
static void fade_log(const char *format,...)
{
    char line[200];va_list args;va_start(args,format);int n=vsnprintf(line,sizeof line,format,args);va_end(args);
    if(n<0)return;
    int fd=open("/dev/kmsg",O_WRONLY|O_CLOEXEC);
    if(fd>=0){(void)dprintf(fd,"<6>minpocket-launcher: modal fade: %s\n",line);close(fd);}
}
static void take_screenshot(struct mp1_display *display,const char *label)
{
    if(screenshot_job.pid>0||!display->front.pixels)return;
    const uint64_t started=mp1_boot_ns();screenshot_started=started;
    /* T107: Data belongs to the apps user (2000:2000, 0770) so the Screenshots app and File Manager can delete. */
    if(mkdir(MP_DATA_ROOT "/Screenshots",0770)==0||errno==EEXIST){(void)chown(MP_DATA_ROOT "/Screenshots",2000,2000);(void)chmod(MP_DATA_ROOT "/Screenshots",0770);}
    time_t now=time(NULL);struct tm local;localtime_r(&now,&local);
    char stamp[32];strftime(stamp,sizeof stamp,"%Y%m%d-%H%M%S",&local);
    snprintf(screenshot_path,sizeof screenshot_path,MP_DATA_ROOT "/Screenshots/%s %s.jpg",label,stamp);
    for(unsigned n=2;n<10&&!access(screenshot_path,F_OK);++n)
        snprintf(screenshot_path,sizeof screenshot_path,MP_DATA_ROOT "/Screenshots/%s %s-%u.jpg",label,stamp,n);
    /* T110: the RGA reads the shown buffer itself (launcher front buffer or the game's scanout buffer) and turns it
     * upright; the CPU copy of the uncached buffer below is the fallback. */
    unsigned pitch=display->front.pitch,offset=0;
    int owned=display->game_active,dma=owned?mp1_display_game_dma(display,&pitch,&offset):mp1_display_frame_dma(display,&display->front);
    if(dma>=0&&!offset){
        const mp_media_dmabuf source={dma,MP1_HEIGHT,MP1_WIDTH,pitch,90};
        int started_job=!mp_media_jpeg_start_dmabuf(&source,NULL,screenshot_path,&screenshot_job);
        int reason=errno;
        if(owned)close(dma);
        if(started_job){
            screenshot_log("%s rga %llu us, game %d",screenshot_path,(unsigned long long)(mp1_boot_ns()-started)/1000,display->game_active);
            return;
        }
        if(reason==ENOENT){
            screenshot_log("start failed: %s",strerror(reason));
            mp_session_notify(session,MP_NOTIFICATION_WARNING,"Screenshots need the GStreamer runtime.");
            return;
        }
        screenshot_log("rga unavailable (%s); copying",strerror(reason));
    }else if(dma>=0&&owned)close(dma);
    static uint32_t *frame;
    const size_t bytes=(size_t)display->front.pitch*MP1_WIDTH;
    if(!frame&&!(frame=malloc(bytes)))return;
    const uint64_t copy_started=mp1_boot_ns();
    if(display->game_active?mp1_display_capture_game(display,frame)!=0:(memcpy(frame,display->front.pixels,bytes),0)){
        mp_session_notify(session,MP_NOTIFICATION_WARNING,"Could not capture the screen.");
        return;
    }
    const uint64_t captured=mp1_boot_ns();
    const mp_media_image image={frame,MP1_HEIGHT,MP1_WIDTH,display->front.pitch/4,90};
    if(mp_media_jpeg_start(&image,NULL,screenshot_path,&screenshot_job)){
        screenshot_log("start failed: %s",strerror(errno));
        mp_session_notify(session,MP_NOTIFICATION_WARNING,errno==ENOENT?"Screenshots need the GStreamer runtime.":"Could not save the screenshot.");
        return;
    }
    screenshot_log("%s capture %llu us, start %llu us, game %d",screenshot_path,
            (unsigned long long)(captured-copy_started)/1000,(unsigned long long)(mp1_boot_ns()-captured)/1000,display->game_active);
}
static void screenshot_done(void)
{
    const int result=screenshot_job.result;
    screenshot_log("%s %s, %llu ms after the key",screenshot_path,result==MP_MEDIA_HARDWARE?"hardware":result==MP_MEDIA_SOFTWARE?"software":"failed",(unsigned long long)(mp1_boot_ns()-screenshot_started)/1000000);
    if(result>0){(void)chown(screenshot_path,2000,2000);(void)chmod(screenshot_path,0660);}
    mp_session_notify(session,result>0?MP_NOTIFICATION_INFO:MP_NOTIFICATION_WARNING,
                      result>0?"Screenshot saved.":"Could not save the screenshot.");
}
static void paint_power_dialog(const struct mp_font_surface *surface,const char *message,
                               enum mp_ui_dialog_action pending)
{
    mp_ui_action_dialog dialog=power_options;
    if(message)dialog.message=message;
    if(pending!=MP_UI_DIALOG_NONE){
        dialog.message=pending==MP_UI_DIALOG_ALTERNATE?"Restarting...":"Powering off...";
        dialog.accept=dialog.alternate=dialog.back=NULL;
    }
    mp_action_dialog_draw(&dialog,surface,NULL,0);
}

static const char brightness_path[] = "/sys/class/backlight/backlight/brightness";
static const char max_brightness_path[] = "/sys/class/backlight/backlight/max_brightness";
static int show_screen_edges;
static int show_status_edges;
static void status_outline(const struct mp_font_surface *surface, struct mp_ui_rect box)
{
    if (!box.width || !box.height) return;
    /* Prefer one diagnostic pixel outside the allocation. At a screen edge,
     * clamp onto the outermost display pixel so every side remains visible.
     * This runs only after the confirmed boot frames. */
    uint32_t color = mp_theme_active()->colors.boundary;
    int left = box.x - 1, top = box.y - 1;
    int right = box.x + (int)box.width, bottom = box.y + (int)box.height;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right >= (int)surface->width) right = (int)surface->width - 1;
    if (bottom >= (int)surface->height) bottom = (int)surface->height - 1;
    if (right < left || bottom < top) return;
    unsigned width = (unsigned)(right - left + 1), height = (unsigned)(bottom - top + 1);
    mp_ui_fill(surface, (struct mp_ui_rect){left, top, width, 1}, color);
    mp_ui_fill(surface, (struct mp_ui_rect){left, bottom, width, 1}, color);
    mp_ui_fill(surface, (struct mp_ui_rect){left, top, 1, height}, color);
    mp_ui_fill(surface, (struct mp_ui_rect){right, top, 1, height}, color);
}
static void fill(struct mp1_frame *d, unsigned x, unsigned y, unsigned w, unsigned h,
                 uint32_t color)
{
    /* The panel scans portrait rows in reverse logical X order. */
    for (unsigned i = x; i < x + w; ++i) {
        uint32_t *row = (uint32_t *)((char *)d->pixels + (MP1_WIDTH - 1 - i) * d->pitch);
        for (unsigned j = y; j < y + h; ++j)
            row[j] = color;
    }
}

/* All production text uses the embedded Monogram bitmap. Scale is integral;
 * Y remains the capital-top anchor so the existing layout stays stable. */
static void text(struct mp1_frame *d, unsigned x, unsigned y, unsigned scale,
                 const char *s, uint32_t color)
{
    struct mp_font_surface surface = {
        .pixels = (uint32_t *)((char *)d->pixels + (MP1_WIDTH - 1) * d->pitch),
        .width = MP1_WIDTH, .height = MP1_HEIGHT,
        .x_stride = -(ptrdiff_t)(d->pitch / sizeof(uint32_t)), .y_stride = 1
    };
    mp_font_draw(&surface, (int)x, (int)y, scale, s, color);
}

static int read_level(const char *path)
{
    int value = -1;
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%d", &value) != 1)
            value = -1;
        fclose(f);
    }
    return value;
}

static void adjust_brightness(int direction)
{
    int level = read_level(brightness_path);
    int max = read_level(max_brightness_path);
    if (level < 0 || max < 1 || level + direction < 1 || level + direction > max)
        return;
    int fd = open(brightness_path, O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        int written=dprintf(fd, "%d\n", level + direction);
        if(!close(fd)&&written>0)mp_settings_set(settings,MP_SETTING_BRIGHTNESS,level+direction);
    }
}

/* M + Volume (owner, 2026-12-06): one level of the backlight from the saved setting (not the dimmed sysfs value).
 * Returns the new level, or -1. The setting is applied by apply_display_settings. */
static int step_brightness(int direction, int *maximum)
{
    int value, max = read_level(max_brightness_path);
    if (max < 1 || mp_settings_get(settings, MP_SETTING_BRIGHTNESS, &value))
        return -1;
    value += direction;
    value = value < 1 ? 1 : value > max ? max : value;
    mp_settings_set(settings, MP_SETTING_BRIGHTNESS, value);
    *maximum = max;
    return value;
}

static int apply_display_settings(struct mp1_display *display)
{
 static int applied_brightness=-1,applied_refresh=-1;int value,changed=0;
 static int maximum;
 if(!mp_settings_get(settings,MP_SETTING_BRIGHTNESS,&value)){
  if(maximum<=0)maximum=read_level(max_brightness_path);
  if(maximum>0){
   if(value>maximum){value=maximum;mp_settings_set(settings,MP_SETTING_BRIGHTNESS,value);}
   value=mp_display_idle_level(&display_idle,value);
   int fd=value!=applied_brightness?open(brightness_path,O_WRONLY|O_CLOEXEC):-1;
   if(fd>=0){int written=dprintf(fd,"%d\n",value);if(!close(fd)&&written>0){applied_brightness=value;changed=1;}}
  }
 }
 if(!display->flip_pending&&!mp_settings_get(settings,MP_SETTING_REFRESH,&value)&&value!=applied_refresh){
  int current=display->mode.clock==99000?120:60;
  if(value==current||!mp1_display_set_refresh(display,(unsigned)value)){applied_refresh=value;changed=1;}
  else{mp_settings_set(settings,MP_SETTING_REFRESH,60);}
 }
 return changed;
}

static int write_power_state(const char *path, const char *state)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    size_t length = strlen(state);
    ssize_t result = write(fd, state, length);
    int error = result < 0 ? errno : EIO;
    close(fd);
    if (result == (ssize_t)length)
        return 0;
    errno = error;
    return -1;
}

static int suspend_to_ram(void)
{
    if (write_power_state("/sys/power/mem_sleep", "deep\n"))
        return -1;
    return write_power_state("/sys/power/state", "mem\n");
}

static int startup_resume_pending;
static uint64_t resume_settle_until; /* game second-frame settle after the resume report */

static void draw(struct mp1_frame *d, const struct mp1_display *display,
                 enum page page, unsigned selected, int confirming, const struct mp1_dev_network *network)
{
    const struct mp_theme *theme = mp_theme_active();
    const uint32_t ink = theme->colors.text, muted = theme->colors.muted, mint = theme->colors.accent;
    const struct mp_font_surface surface = {
        .pixels=(uint32_t *)((char *)d->pixels+(MP1_WIDTH-1)*d->pitch),
        .width=MP1_WIDTH,.height=MP1_HEIGHT,
        .x_stride=-(ptrdiff_t)(d->pitch/sizeof(uint32_t)),.y_stride=1
    };
    if(startup_resume_pending&&page==HOME){mp_ui_fill(&surface,(struct mp_ui_rect){0,0,MP1_WIDTH,MP1_HEIGHT},0);return;}
    const struct mp_button_legend back = {mp_ui_controls_back_glyph(), "Back", NULL};
    if(page==SETTINGS){mp_sv_draw(&settings_view,&settings_snapshot,theme,&surface);return;}
    if (page >= SEARCH) {
        const char *titles[]={"Search","Favorites","Collections","Discovery","Settings","Apps","Network"};
        mp_ui_fill(&surface,(struct mp_ui_rect){0,0,MP1_WIDTH,MP1_HEIGHT},theme->status.box.background);
        mp_font_draw_px(&surface,60,100,36,titles[page-SEARCH],theme->colors.status_text);
        if(page==APPS) {
            mp_session_paint_apps(session,&surface,&apps_selected);
        } else if (page == NETWORK && network) {
            const struct mp_button_legend legends[] = {
                {mp_ui_controls_confirm_glyph(), "Toggle", NULL}, back
            };
            if (network->available) {
                const char *labels[] = {"Wi-Fi", "SSH"};
                const int values[] = {network->wifi, network->ssh};
                for (unsigned i = 0; i < 2; ++i) {
                    int y = 210 + (int)i * 74;
                    int active = network_selected == i;
                    uint32_t foreground = active ? theme->status.box.frame.recess : ink;
                    if (active)
                        mp_ui_fill(&surface, (struct mp_ui_rect){50, y - 12, 500, 56}, ink);
                    mp_font_draw_px(&surface, 64, y, 21, labels[i], foreground);
                    mp_font_draw_px(&surface, 389, y, 21, values[i] ? "On" : "Off", foreground);
                    mp_ui_fill(&surface, (struct mp_ui_rect){462, y + 1, 66, 28}, theme->colors.panel);
                    mp_ui_fill(&surface, (struct mp_ui_rect){values[i] ? 500 : 466, y + 5, 24, 20},
                               values[i] ? mint : muted);
                }
                if (network->ssh && !network->ssh_running)
                    mp_font_draw_px(&surface, 64, 351, 18, "SSH waiting for Wi-Fi", muted);
                mp_font_draw_px(&surface, 64, 421, 21, "IP address", muted);
                const char *address = network->address[0] ? network->address :
                    network->wifi ? "Waiting for address" : "Wi-Fi off";
                mp_font_draw_px(&surface, 64, 464, 27, address, ink);
            } else {
                mp_font_draw_px(&surface, 60, 205, 21, "Network controls unavailable", muted);
            }
            mp_button_footer(&surface, network->available ? legends : &legends[1],
                             network->available ? 2 : 1, muted);
        } else {
            mp_font_draw_px(&surface,60,205,21,"This feature is not available yet.",theme->colors.muted);
            mp_button_footer(&surface, &back, 1, muted);
        }
        return;
    }
    if (page == HOME || page == LIBRARY || page == GAME) {
        if(page==HOME){mp_home_view_draw(&home_view,theme,&mp_home_layout_default,&surface,NULL,NULL);}
        else if(page==GAME&&game_parent==HOME){
            const struct mp_home_card *card=&home_view.rows[home_view.row].cards[home_view.index[home_view.row]];
            mp_home_game_draw(&surface,theme,card->title,card->metadata,card->description,card->art);
        } else mp_home_draw(&surface,theme,page==LIBRARY?MP_HOME_LIBRARY:MP_HOME_GAME,selected);
        if (page != HOME)
            mp_button_footer(&surface, &back, 1, muted);
        if (show_screen_edges) {
            fill(d, 0, 0, MP1_WIDTH, 1, theme->colors.boundary);
            fill(d, 0, MP1_HEIGHT - 1, MP1_WIDTH, 1, theme->colors.boundary);
            fill(d, 0, 0, 1, MP1_HEIGHT, theme->colors.boundary);
            fill(d, MP1_WIDTH - 1, 0, 1, MP1_HEIGHT, theme->colors.boundary);
        }
        return;
    }
    fill(d, 0, 0, MP1_WIDTH, MP1_HEIGHT, theme->colors.surface);
    if (show_screen_edges) {
        /* Diagnostic only: the exact outermost pixel, with no inset or crop. */
        const uint32_t edge = theme->colors.boundary;
        fill(d, 0, 0, MP1_WIDTH, 1, edge);
        fill(d, 0, MP1_HEIGHT - 1, MP1_WIDTH, 1, edge);
        fill(d, 0, 1, 1, MP1_HEIGHT - 2, edge);
        fill(d, MP1_WIDTH - 1, 1, 1, MP1_HEIGHT - 2, edge);
    }
    fill(d, 60, 62, 42, 8, mint);
    text(d, 60, 95, theme->font_scale.title, "MINPOCKET", ink);
    text(d, 62, 184, theme->font_scale.hint, "POCKET ONE", muted);

    text(d, 62, 271, theme->font_scale.page, "DISPLAY", ink);
    int max = read_level(max_brightness_path);
    int level = read_level(brightness_path);
    text(d, 62, 377, theme->font_scale.body, "BRIGHTNESS", muted);
    fill(d, 62, 436, 720, 22, theme->colors.panel);
    if (max > 0 && level > 0 && level <= max)
        fill(d, 62, 436, 720 * (unsigned)level / (unsigned)max, 22, mint);
    text(d, 62, 545, theme->font_scale.body, display->mode.clock == 99000 ? "120 HZ" : "60 HZ", ink);
    struct mp_button_legend legends[3] = {
        {mp_icon_font_mp1_button_left_outline, "Brightness", mp_icon_font_mp1_button_right_outline}
    };
    unsigned count = 1;
    if (display->mode_120.clock)
        legends[count++] = (struct mp_button_legend){
            mp_ui_controls_confirm_glyph(), confirming ? "Keep 120 Hz" : "Refresh rate", NULL
        };
    legends[count++] = confirming
        ? (struct mp_button_legend){mp_ui_controls_back_glyph(), "Cancel", NULL}
        : back;
    if(mp_ui_button_hints())mp_button_footer(&surface, legends, count, muted);
}

static time_t seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec;
}

static int settings_cancel_preview(void)
{
 if(!confirm_until)return 0;
 if(mp1_display_set_refresh(settings_display,(unsigned)preview_previous))return -1;
 confirm_until=0;settings_view.modal=MP_SV_NO_MODAL;return 0;
}
#include "settings-network-controller.inc"

static int settings_snapshot_update(const struct mp1_dev_network *network,const struct mp_battery_indicator *battery)
{
 struct mp_sv_snapshot next=settings_snapshot;
 next.ready=!mp_settings_get(settings,MP_SETTING_VOLUME,&next.volume);
 if(next.ready){
  (void)mp_settings_get(settings,MP_SETTING_THEME,&next.theme);
  (void)mp_settings_get(settings,MP_SETTING_TYPEFACE,&next.typeface);
  (void)mp_settings_get(settings,MP_SETTING_ICONS,&next.icons);
  (void)mp_settings_get(settings,MP_SETTING_ANIMATIONS,&next.animations);
  (void)mp_settings_get(settings,MP_SETTING_MOTION,&next.motion);
  (void)mp_settings_get(settings,MP_SETTING_BUTTON_HINTS,&next.button_hints);
  (void)mp_settings_get(settings,MP_SETTING_BATTERY_PERCENT,&next.battery_percent);
  (void)mp_settings_get(settings,MP_SETTING_WIFI_INDICATOR,&next.wifi_indicator);
  (void)mp_settings_get(settings,MP_SETTING_TASK_INDICATORS,&next.task_indicators);
  (void)mp_settings_get(settings,MP_SETTING_ART_TRANSITIONS,&next.art_transitions);
  (void)mp_settings_get(settings,MP_SETTING_CLOCK_MODE,&next.clock_mode);
  (void)mp_settings_get(settings,MP_SETTING_PREVIEW_DELAY,&next.preview_delay);
  (void)mp_settings_get(settings,MP_SETTING_BRIGHTNESS,&next.brightness);
  (void)mp_settings_get(settings,MP_SETTING_REFRESH,&next.refresh);
  (void)mp_settings_get(settings,MP_SETTING_AUDIO_POLICY,&next.audio_policy);
  (void)mp_settings_get(settings,MP_SETTING_SCREEN_OFF,&next.screen_off);
  (void)mp_settings_get(settings,MP_SETTING_DIM_BEFORE_OFF,&next.dim_before_off);
  (void)mp_settings_get(settings,MP_SETTING_BATTERY_CRITICAL,&next.battery_critical);
  (void)mp_settings_get(settings,MP_SETTING_SOUND_OUTPUT,&next.sound_output);
  (void)mp_settings_get(settings,MP_SETTING_NAV_SOUND,&next.nav_sound);
  (void)mp_settings_get(settings,MP_SETTING_NAV_TONE,&next.nav_tone);
  (void)mp_settings_get(settings,MP_SETTING_NAV_VOLUME,&next.nav_volume);
  (void)mp_settings_get(settings,MP_SETTING_NOTIFICATION_SOUND,&next.notification_sound);
  (void)mp_settings_get(settings,MP_SETTING_NOTIFICATION_TONE,&next.notification_tone);
  (void)mp_settings_get(settings,MP_SETTING_NOTIFICATION_VOLUME,&next.notification_volume);
  (void)mp_settings_get(settings,MP_SETTING_KEYBOARD_BINDINGS,&next.keyboard_bindings);
  (void)mp_settings_get(settings,MP_SETTING_CONFIRM_B,&next.confirm_b);
  (void)mp_settings_get(settings,MP_SETTING_REPEAT_DELAY,&next.repeat_delay);
  (void)mp_settings_get(settings,MP_SETTING_REPEAT_INTERVAL,&next.repeat_interval);
 }
 {
  /* eMMC todo 8.3: health and last trim for Settings -> Storage; at most every 5 s while Settings is open. */
  static uint64_t next_storage_ms;uint64_t storage_ms=mp1_boot_ns()/1000000;
  if(storage_ms>=next_storage_ms){
   next_storage_ms=storage_ms+5000;struct mp_storage_health health;time_t trimmed;unsigned long long trimmed_bytes;int trim_result;
   (void)mp_storage_health_read(MP_EMMC_SYSFS,&health);next.storage_present=health.present;next.storage_level=mp_storage_health_level(&health);
   mp_storage_health_text(&health,next.storage_wear,sizeof next.storage_wear,next.storage_state,sizeof next.storage_state);
   struct tm day;
   if(mp_storage_trim_state_read(MP_TRIM_STATE,&trimmed,&trimmed_bytes,&trim_result)||!localtime_r(&trimmed,&day))snprintf(next.storage_trim,sizeof next.storage_trim,"Not yet");
   else if(trim_result)snprintf(next.storage_trim,sizeof next.storage_trim,"Not needed (SD card)");
   else strftime(next.storage_trim,sizeof next.storage_trim,"%Y-%m-%d",&day);
  }
 }
 next.network=network_data();next.network_revision=next.network?next.network->revision:0;next.network_page=network_editor.page;next.network_offset=network_editor.offset;next.network_profile=network_editor.profile;next.network_security=network_editor.security;snprintf(next.network_ssid,sizeof next.network_ssid,"%s",network_editor.ssid);next.network_ip=network_editor.ip;
 next.sound_page=settings_sound_page;next.audio_ready=!mp_session_audio_state(session,&next.audio);
 next.controls_page=settings_controls_page;
 mp_controller_service_snapshot(controller_service,next.controllers,&next.controller_count,next.controller_error);
 next.network_available=network->available;next.wifi=network->wifi;next.ssh=network->ssh;next.ssh_running=network->ssh_running;
 next.wifi_sleep_available=network->wifi_sleep_available;next.wifi_sleep=network->wifi_sleep;next.wifi_sleep_applied=network->wifi_sleep_applied;
 next.ssh_failed=network->wifi&&network->ssh&&!network->ssh_running&&network->ssh_error[0];
 snprintf(next.network_error,sizeof next.network_error,"%s%s%s",next.ssh_failed?network->ssh_error:"",next.ssh_failed&&network->wifi_sleep_error[0]?" ":"",network->wifi_sleep_error);
 if(network_editor.message[0])snprintf(next.network_error,sizeof next.network_error,"%s",network_editor.message);
 snprintf(next.address,sizeof next.address,"%s",network->address);
 next.battery_level=battery->ready?battery->sample.level:-1;next.battery_state=battery->sample.state;
 next.installed_apps=mp_session_installed_count(session);
 next.files_app=mp_session_installed(session,"org.minpocket.file-manager");
 next.keys_app=mp_session_installed(session,"org.minpocket.input-plus");next.scraper_app=mp_session_installed(session,MP_SCRAPER_APP_ID)||mp_session_installed(session,MP_SCRAPER_LEGACY_APP_ID);
 int changed=memcmp(&next,&settings_snapshot,sizeof next)!=0;settings_snapshot=next;return changed;
}
static void settings_change(struct mp_sv_event event)
{
 if(network_action(event))return;
 enum mp_setting_key key=MP_SETTING_COUNT;
 if(event.action>=MP_SV_KEYBOARD_BINDING0&&event.action<MP_SV_KEYBOARD_BINDING0+MP_KS_COUNT){int packed=MP_KEYBOARD_BINDINGS_DEFAULT;(void)mp_settings_get(settings,MP_SETTING_KEYBOARD_BINDINGS,&packed);event.value=(int)mp_keyboard_settings_swap((unsigned)packed,event.action-MP_SV_KEYBOARD_BINDING0,(unsigned)event.value);event.action=MP_SV_RESET_KEYBOARD;}
 if(event.action>=MP_SV_CONTROLLER0&&event.action<MP_SV_CONTROLLER0+MP_CONTROLLERS_MAX){unsigned i=event.action-MP_SV_CONTROLLER0;if(i<settings_snapshot.controller_count)mp_controller_service_move(controller_service,settings_snapshot.controllers[i].id,(unsigned)event.value);return;}
 switch(event.action){
 case MP_SV_STATUS_BAR:case MP_SV_OPEN_CLOCK:{unsigned category=event.action==MP_SV_STATUS_BAR?MP_SV_APPEARANCE:MP_SV_SYSTEM;settings_view.advanced=1;settings_view.selected[category][1]=settings_view.scroll[category][1]=0;return;}
 case MP_SV_PREVIEW_THEME:if(!mp_theme_configure((unsigned)event.value)){theme_preview=event.value;theme_preview_until=mp1_boot_ns()/1000000+8000;}return;
 case MP_SV_THEME:theme_preview=-1;if(mp_theme_configure((unsigned)event.value)){snprintf(settings_snapshot.appearance_error,sizeof settings_snapshot.appearance_error,"Could not load this theme. Check its installed files.");return;}settings_snapshot.appearance_error[0]=0;key=MP_SETTING_THEME;break;
 case MP_SV_THEME_DEFAULTS:{const mp_theme_profile *p=mp_theme_get();if(!mp_style_configure(p->recommended_font,p->recommended_icons)){mp_settings_set(settings,MP_SETTING_TYPEFACE,(int)p->recommended_font);mp_settings_set(settings,MP_SETTING_ICONS,(int)p->recommended_icons);mp_settings_request_flush(settings);}return;}
 case MP_SV_TYPEFACE:case MP_SV_ICONS:{
  if(mp_sv_style_page(&settings_view,event.action,event.value))return;
  mp_style_selection selected=mp_style_get();unsigned font=event.action==MP_SV_TYPEFACE?(unsigned)event.value:selected.font,icons=event.action==MP_SV_ICONS?(unsigned)event.value:selected.icons;
  if(mp_style_configure(font,icons)){snprintf(settings_snapshot.appearance_error,sizeof settings_snapshot.appearance_error,"Could not load the selected style. Check the installed system files.");return;}
  settings_snapshot.appearance_error[0]=0;key=event.action==MP_SV_TYPEFACE?MP_SETTING_TYPEFACE:MP_SETTING_ICONS;break;}
 case MP_SV_ANIMATIONS:key=MP_SETTING_ANIMATIONS;break;
 case MP_SV_MOTION:key=MP_SETTING_MOTION;break;
 case MP_SV_BUTTON_HINTS:key=MP_SETTING_BUTTON_HINTS;break;
 case MP_SV_BATTERY_PERCENT:key=MP_SETTING_BATTERY_PERCENT;break;
 case MP_SV_WIFI_INDICATOR:key=MP_SETTING_WIFI_INDICATOR;break;
 case MP_SV_TASK_INDICATORS:key=MP_SETTING_TASK_INDICATORS;break;
 case MP_SV_ART_TRANSITIONS:key=MP_SETTING_ART_TRANSITIONS;break;
 case MP_SV_CLOCK_MODE:key=MP_SETTING_CLOCK_MODE;break;
 case MP_SV_PREVIEW_DELAY:key=MP_SETTING_PREVIEW_DELAY;break;
 case MP_SV_RESET_CLOCK:key=MP_SETTING_CLOCK_MODE;event.value=2;break;
 case MP_SV_RESET_APPEARANCE:
  theme_preview=-1;mp_settings_set(settings,MP_SETTING_THEME,0);
  mp_settings_set(settings,MP_SETTING_TYPEFACE,0);mp_settings_set(settings,MP_SETTING_ICONS,0);
  for(int i=MP_SETTING_ANIMATIONS;i<=MP_SETTING_ART_TRANSITIONS;i++)mp_settings_set(settings,(enum mp_setting_key)i,i==MP_SETTING_MOTION||i==MP_SETTING_ART_TRANSITIONS?0:1);
  mp_settings_set(settings,MP_SETTING_PREVIEW_DELAY,3);
  mp_settings_request_flush(settings);return;
 case MP_SV_OPEN_KEYBOARD:case MP_SV_OPEN_CONTROLLERS:
  settings_controls_page=event.action==MP_SV_OPEN_KEYBOARD?1:2;settings_snapshot.controls_page=settings_controls_page;settings_view.advanced=1;settings_view.selected[MP_SV_CONTROLS][1]=settings_view.scroll[MP_SV_CONTROLS][1]=0;return;
 case MP_SV_PREVIEW_NAV:mp_session_sound_preview(session,MP_SOUND_NAV,event.value);return;
 case MP_SV_PREVIEW_NOTIFICATION:mp_session_sound_preview(session,MP_SOUND_NOTICE,event.value);return;
 case MP_SV_SOUND_OUTPUT:key=MP_SETTING_SOUND_OUTPUT;break;
 case MP_SV_NAV_SOUND:key=MP_SETTING_NAV_SOUND;break;
 case MP_SV_NAV_TONE:key=MP_SETTING_NAV_TONE;break;
 case MP_SV_NAV_VOLUME:key=MP_SETTING_NAV_VOLUME;break;
 case MP_SV_NOTIFICATION_TONE:key=MP_SETTING_NOTIFICATION_TONE;break;
 case MP_SV_NOTIFICATION_VOLUME:key=MP_SETTING_NOTIFICATION_VOLUME;break;
 case MP_SV_NOTIFICATION_SOUND:key=MP_SETTING_NOTIFICATION_SOUND;break;
 case MP_SV_AUDIO_DIAGNOSTICS:settings_sound_parent_row=settings_view.selected[MP_SV_SOUND][1];settings_sound_page=settings_snapshot.sound_page=1;settings_view.selected[MP_SV_SOUND][1]=settings_view.scroll[MP_SV_SOUND][1]=0;return;
 case MP_SV_AUDIO_DIAGNOSTICS_BACK:settings_sound_page=settings_snapshot.sound_page=0;settings_view.selected[MP_SV_SOUND][1]=settings_sound_parent_row;return;
 case MP_SV_RESET_AUDIO:
  mp_settings_set(settings,MP_SETTING_VOLUME,5);mp_settings_set(settings,MP_SETTING_SOUND_OUTPUT,MP_SOUND_AUTO);mp_settings_set(settings,MP_SETTING_NAV_SOUND,0);mp_settings_set(settings,MP_SETTING_NAV_TONE,MP_NAV_SOUND_DEFAULT);mp_settings_set(settings,MP_SETTING_NAV_VOLUME,100);mp_settings_set(settings,MP_SETTING_NOTIFICATION_SOUND,0);mp_settings_set(settings,MP_SETTING_NOTIFICATION_TONE,MP_NOTIFICATION_SOUND_DEFAULT);mp_settings_set(settings,MP_SETTING_NOTIFICATION_VOLUME,100);mp_settings_set(settings,MP_SETTING_AUDIO_POLICY,0);mp_settings_request_flush(settings);return;
 case MP_SV_RESET_KEYBOARD:key=MP_SETTING_KEYBOARD_BINDINGS;if(!event.value)event.value=MP_KEYBOARD_BINDINGS_DEFAULT;break;
 case MP_SV_BRIGHTNESS:key=MP_SETTING_BRIGHTNESS;break;
 case MP_SV_SCREEN_OFF:key=MP_SETTING_SCREEN_OFF;break;
 case MP_SV_DIM_BEFORE_OFF:key=MP_SETTING_DIM_BEFORE_OFF;break;
 case MP_SV_BATTERY_CRITICAL:key=MP_SETTING_BATTERY_CRITICAL;break;
 case MP_SV_CONFIRM_B:key=MP_SETTING_CONFIRM_B;break;
 case MP_SV_REPEAT_DELAY:key=MP_SETTING_REPEAT_DELAY;break;
 case MP_SV_REPEAT_INTERVAL:key=MP_SETTING_REPEAT_INTERVAL;break;
 case MP_SV_RESET_DISPLAY:{
  int maximum=read_level(max_brightness_path);
  if(settings_cancel_preview()||maximum<1||mp1_display_set_refresh(settings_display,60)){mp_session_notify(session,MP_NOTIFICATION_WARNING,"Could not reset display settings.");break;}
  mp_settings_set(settings,MP_SETTING_BRIGHTNESS,(maximum+1)/2);mp_settings_set(settings,MP_SETTING_REFRESH,60);
  mp_settings_set(settings,MP_SETTING_SCREEN_OFF,0);mp_settings_set(settings,MP_SETTING_DIM_BEFORE_OFF,1);break;
 }
 case MP_SV_VOLUME:key=MP_SETTING_VOLUME;break;
 case MP_SV_AUDIO_POLICY:key=MP_SETTING_AUDIO_POLICY;break;
 case MP_SV_REFRESH:
  if(confirm_until){if(settings_cancel_preview())mp_session_notify(session,MP_NOTIFICATION_WARNING,"Could not restore the previous display mode.");}
  else if(event.value!=(settings_display->mode.clock==99000?120:60)){
   int previous=settings_display->mode.clock==99000?120:60;
   if(mp1_display_set_refresh(settings_display,(unsigned)event.value))mp_session_notify(session,MP_NOTIFICATION_WARNING,"Could not change the display mode.");
   else{preview_previous=previous;confirm_until=seconds()+8;mp_sv_refresh_preview(&settings_view,previous,event.value,mp1_boot_ns()/1000000);}
  }break;
 case MP_SV_REFRESH_KEEP:
  confirm_until=0;mp_settings_set(settings,MP_SETTING_REFRESH,event.value);break;
 case MP_SV_WIFI:case MP_SV_SSH:
  if(mp1_dev_network_set(event.action==MP_SV_SSH,event.value))mp_session_notify(session,MP_NOTIFICATION_WARNING,"Network controls unavailable.");
  break;
 case MP_SV_WIFI_SLEEP:
  if(mp1_dev_network_sleep_set(event.value))mp_session_notify(session,MP_NOTIFICATION_WARNING,"Wi-Fi sleep control unavailable.");
  break;
 case MP_SV_OPEN_FILES:case MP_SV_OPEN_KEYS:case MP_SV_OPEN_SCRAPER:{
  const char *id=event.action==MP_SV_OPEN_FILES?"org.minpocket.file-manager":event.action==MP_SV_OPEN_KEYS?"org.minpocket.input-plus":mp_session_installed(session,MP_SCRAPER_APP_ID)?MP_SCRAPER_APP_ID:MP_SCRAPER_LEGACY_APP_ID;
  if(mp_session_open(session,id))mp_session_notify(session,MP_NOTIFICATION_WARNING,"Could not open the application.");
  break;
 }
 default:break;
 }
 if(key!=MP_SETTING_COUNT){mp_settings_set(settings,key,event.value);if(key==MP_SETTING_CONFIRM_B||key==MP_SETTING_REPEAT_DELAY||key==MP_SETTING_REPEAT_INTERVAL||key==MP_SETTING_KEYBOARD_BINDINGS||key==MP_SETTING_SOUND_OUTPUT||key==MP_SETTING_NAV_SOUND||key==MP_SETTING_NOTIFICATION_SOUND||key==MP_SETTING_NAV_TONE||key==MP_SETTING_NOTIFICATION_TONE||key==MP_SETTING_PREVIEW_DELAY)mp_settings_request_flush(settings);}
}

static void update_clock(struct mp_clock_indicator *indicator, uint64_t now_ms)
{
    struct timespec wall;
    struct tm local;
    if (clock_gettime(CLOCK_REALTIME, &wall) || wall.tv_sec < 1577836800 || !localtime_r(&wall.tv_sec, &local)) {
        mp_clock_indicator_update(indicator, -1, -1, 0, now_ms);
        return;
    }
    unsigned next = 60000 - (unsigned)(wall.tv_sec % 60) * 1000 - (unsigned)(wall.tv_nsec / 1000000);
    mp_clock_indicator_update(indicator, local.tm_hour, local.tm_min, next, now_ms);
}

static int open_input(const char *wanted)
{
#if MP_INPUT_SYSFS_DISCOVERY
    return mp_input_open_sysfs(wanted);
#else
    for (unsigned i = 0; i < 32; ++i) {
        char path[32], name[64] = {0};
        snprintf(path, sizeof path, "/dev/input/event%u", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 &&
            (wanted ? strcmp(name, wanted) == 0 : strstr(name, "pwrkey") != NULL))
        {
            if (!ioctl(fd, EVIOCGRAB, 1)) return fd;
        }
        close(fd);
    }
    return -1;
#endif
}

static int direction_code(unsigned code)
{return code==KEY_UP||code==KEY_DOWN||code==KEY_LEFT||code==KEY_RIGHT;}

/* Initial presses and timed repeats use the same launcher navigation path. */
static int launcher_direction(enum page page,struct mp_home_state *home,unsigned code,uint64_t now,int development)
{
    (void)development;
    animation_input++;animation_input_ns=mp1_boot_ns();
    if(!mp_session_presenting(session))mp_ui_performance_hint();
    if(page==HOME){
        enum mp_home_key key=code==KEY_UP?MP_HOME_UP:code==KEY_DOWN?MP_HOME_DOWN:
            code==KEY_LEFT?MP_HOME_LEFT:MP_HOME_RIGHT;
        struct mp_home_layout layout=mp_home_layout_default;layout.animation_ms=mp_ui_appearance_duration(layout.animation_ms,1);
        (void)mp_home_view_key(home,&layout,key,now);
    }else if(page==APPS){
        mp_session_apps_key(session,&apps_selected,code==KEY_LEFT?-1:code==KEY_RIGHT?1:0,
                            code==KEY_UP?-1:code==KEY_DOWN?1:0,0);
    }else if(page==SETTINGS){
        enum mp_sv_key key=code==KEY_UP?MP_SV_UP:code==KEY_DOWN?MP_SV_DOWN:code==KEY_LEFT?MP_SV_LEFT:MP_SV_RIGHT;
        settings_change(mp_sv_key(&settings_view,&settings_snapshot,key,now));
    }else if(page==NETWORK&&(code==KEY_UP||code==KEY_DOWN)){
        network_selected=code==KEY_DOWN;
    }else if(page==DISPLAY&&(code==KEY_LEFT||code==KEY_RIGHT)){
        adjust_brightness(code==KEY_RIGHT?1:-1);
    }else return 0;
    return 1;
}

static unsigned joystick_focus(void *context, int active, int32_t *axes)
{
    struct pollfd *joystick = context;

    if (!active) {
        if (joystick->fd >= 0) close(joystick->fd);
        joystick->fd = -1;
        joystick->revents = 0;
        return 0;
    }
    if (joystick->fd < 0)
        joystick->fd = open_input("adc-joystick");
    unsigned valid = 0;
    if (joystick->fd >= 0) {
        /* The input core samples both axes when the first reader opens. */
        for (unsigned axis = ABS_X; axis <= ABS_Y; ++axis) {
            struct input_absinfo value;
            if (!ioctl(joystick->fd, EVIOCGABS(axis), &value)) {
                axes[axis] = value.value;
                valid |= 1u << axis;
            }
        }
    }
    return valid;
}

static volatile sig_atomic_t restart_requested;

static void request_restart(int signal_number)
{
    (void)signal_number;
    restart_requested = 1;
}

struct display_boot {
    struct mp1_display *display;
    unsigned attempts;
    uint64_t started, finished;
};

static void *open_boot_display(void *context)
{
    struct display_boot *boot = context;
    boot->started = mp1_boot_ns();
    do {
        ++boot->attempts;
        if (!mp1_display_open(boot->display))
            break;
        usleep(20000);
    } while (1);
    boot->finished = mp1_boot_ns();
    return NULL;
}

int main(int argc, char **argv)
{
    if(argc==2&&!strcmp(argv[1],"--ui-cpu-worker"))return mp_ui_performance_worker();
    if(argc==2&&!strcmp(argv[1],"--graphics-driver-worker"))return mp_graphics_driver_worker();
    if(argc==2&&!strcmp(argv[1],"--shutdown-storage-worker"))return mp_shutdown_storage_worker();
    struct mp1_boot_profile profile = { .entry = mp1_boot_ns() };
    mp_home_preview_init(&home_preview);
    mp_style_configure(MP_STYLE_MONOGRAM,MP_STYLE_PIXELARTICONS);
    mp_theme_configure(0);
    mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
    int restart = argc == 3 && !strcmp(argv[1], "--restart");
    int supervisor = -1;
    if (argc == 3) {
        char *end;
        long fd = strtol(argv[2], &end, 10);
        if (*end || fd < 3 || fd > INT_MAX || fcntl((int)fd, F_SETFD, FD_CLOEXEC))
            return 1;
        supervisor = (int)fd;
        struct sigaction action = {.sa_handler = request_restart};
        if (sigaction(SIGUSR1, &action, NULL))
            return 1;
    }
    if (!restart)
        mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, NULL);
    /* T131: the RK817 driver binds before /init (~0.12 s) and the SD card depends on it. If it did not bind, the
     * first frame is the charging screen, never a Home that only looks working. A normal boot pays one sysfs mount
     * and one lookup; a missing bind gets 200 ms to finish before it counts. */
    int sysfs_mounted=0,power_hold=0;
    if (!restart) {
        sysfs_mounted=!mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL);
        for(unsigned tries=0;sysfs_mounted&&(power_hold=mp_power_hold_needed())&&tries<20;++tries)usleep(10000);
    }
    profile.devtmpfs = mp1_boot_ns();

    /* The saved Home comes from RAM. DRM can allocate the first buffer
     * while the launching thread validates and decodes that model. */
    struct mp1_display display;
    struct display_boot boot = {.display = &display};
    pthread_t display_thread;
    int display_parallel = !pthread_create(&display_thread, NULL, open_boot_display, &boot);
    profile.home_start = mp1_boot_ns();
    mp_home_view_init(&home_view);
    struct mp_runtime *runtime = mp_runtime_boot(&home_view);
    startup_resume_pending=mp_runtime_boot_resume_hint(runtime);
    profile.home_ready = mp1_boot_ns();
    if (display_parallel)
        pthread_join(display_thread, NULL);
    else
        open_boot_display(&boot);
    profile.drm_attempts = boot.attempts;
    profile.drm_start = boot.started;
    profile.drm_ready = boot.finished;
    profile.draw_start = mp1_boot_ns();
    struct pollfd inputs[] = {
        {.fd = -1}, {.fd = -1}, {.fd = display.fd, .events = POLLIN},
        {.fd = -1, .events = POLLIN}, {.fd = -1, .events = POLLIN}, {.fd = -1, .events = POLLIN},
        {.fd = -1, .events = POLLIN}, {.fd = -1, .events = POLLIN}, [39] = {.fd = -1}
    };
    /* Developer access only: raw struct input_event records written to this FIFO (production/dev/press.py)
     * are handled exactly like the built-in controls, for remote UI testing. */
    int dev_input = -1;
    enum page page = HOME;
    unsigned selected = 0;
    settings_display=&display;
    if(power_hold)mp_power_hold_paint(&display.front,0,MP_POWER_HOLD_CHECK_MS/1000);
    else draw(&display.front, &display, page, selected, 0, NULL);
    profile.drawn = mp1_boot_ns();
    for (;;) {
        profile.modeset_attempts++;
        if (!mp1_display_show(&display))
            break;
        usleep(20000);
    }
    profile.modeset = mp1_boot_ns();

    while (mp1_display_confirm_first(&display))
        usleep(20000);
    profile.refresh = mp1_boot_ns();
    profile.first_sequence = display.last_sequence;
    mp1_counter_sample(&profile.first_counter, &profile.frequency);
    /* Ordinary Home releases the boot boost at its first refresh. Resume
     * preparation retains it; all deferred services still wait for the second
     * refresh. The kernel's independent timeout remains enabled. */
    if (!restart) {
        mount("proc", "/proc", "proc", MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL);
        int boost = startup_resume_pending?-1:open("/proc/minpocket_boot_boost", O_WRONLY | O_CLOEXEC);
        if (boost >= 0) {
            if (write(boost, "0", 1) != 1) perror("release boot CPU boost");
            close(boost);
        }
    }
    profile.boost_released = mp1_boot_ns();
    while (mp1_display_wait_refresh(&display))
        usleep(20000);
    profile.second_refresh = mp1_boot_ns();
    profile.second_sequence = display.last_sequence;
    mp1_counter_sample(&profile.second_counter, &profile.frequency);

    if (!restart) {
        if(!sysfs_mounted)mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, NULL);
        if(power_hold)mp_power_hold_run(&display); /* restarts the device; never reports ready */
        char hostname[64]={0};if(gethostname(hostname,sizeof hostname)||!hostname[0]||!strcmp(hostname,"(none)")||!strcmp(hostname,"localhost")){if(sethostname("minpocket",sizeof "minpocket"-1))perror("set host name");}
    }

    /* Developer access (native/developer.h): set by minpocket-services after Home, so a boot starts without it and
     * the loop below refreshes it every second; a restarted launcher sees it at once. */
    int development = mp_developer_access();
    /* Both refreshes display this same front buffer. Save evidence only after
     * confirmation, with developer access; no capture work delays boot. */
    if(development&&home_view.startup_hold){
        int evidence=open("/run/minpocket-first-frame.bgra",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
        if(evidence>=0){size_t at=0;while(at<display.front.size){ssize_t n=write(evidence,(char *)display.front.pixels+at,display.front.size-at);if(n<=0)break;at+=(size_t)n;}close(evidence);}
    }
    int ui_debug = development && MP_UI_DEBUG;
    profile.interfaces = mp1_boot_ns();
    if(startup_resume_pending){
        /* Both preparation refreshes are complete. Keep this lease ahead of
         * Data/package work, never on the ordinary Home first-frame path. */
        mp_ui_performance_prepare();
        mp_ui_performance_startup_hint();
    }
    /* Observe the shared UI only after both confirmed refreshes. */
    mp_ui_layout_metrics ui_boot=mp_ui_layout_get_metrics();
    int ui_profile=open("/run/minpocket-ui-profile",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
    if(ui_profile>=0){dprintf(ui_profile,"first_refresh_us=%llu\nsecond_refresh_us=%llu\nclay_arena_at_second=%zu\nclay_layouts_at_second=%llu\n",
        (unsigned long long)((profile.refresh-profile.entry)/1000),(unsigned long long)((profile.second_refresh-profile.entry)/1000),
        ui_boot.arena_bytes,(unsigned long long)ui_boot.layouts);close(ui_profile);}

    mp_runtime_report(runtime);
    if(!startup_resume_pending)
        mp1_dev_usb_visible("home",profile.second_refresh,profile.second_refresh);
    uint64_t usb_fallback_after=0;
    /* The SD card, Data, Wi-Fi, SSH and USB start in minpocket-services, which PID 1 runs once per boot when this
     * launcher reports ready below; a restarted launcher finds them running (T095). */
    if (!restart)
        mp1_boot_reports(&profile, &display.profile);
    struct mp1_dev_network network = {0};
    int last_network_ready = -1;
    /* Do not read power-supply state, build the cache, fork its monitor, or
     * allocate the second buffer until both boot frames are confirmed. */
    /* Asset workers start below, after the initial monitor forks. */
    static struct mp_status_bar status_bar;
    /* Status layout, artwork caches and animation scheduling are all deferred. */
    struct mp_home_layout active_home_layout=mp_home_layout_default;
    /* Keep the cached native scene while a fresh installation publishes its SDK. */
    home_view.sdk_layout=0;
    /* T109: only the theme's named indicators (battery, Wi-Fi, clock) reserve width. App, job,
     * activity and inspector indicators are bag items (see status-bar.h); never name them here. */
    struct mp_theme status_theme=mp_theme_default;
    if (mp_status_bar_init(&status_bar, &status_theme, MP1_WIDTH, MP1_HEIGHT))
        return 1;
    static struct mp_battery_indicator battery_indicator;
    static struct mp_wifi_indicator wifi_indicator;
    static struct mp_clock_indicator clock_indicator;
    static struct mp_inspector_indicator inspector_indicator;
    mp_battery_indicator_init(&battery_indicator);
    mp_wifi_indicator_init(&wifi_indicator);
    mp_clock_indicator_init(&clock_indicator);
    mp_battery_indicator_set_text_height(&battery_indicator,home_view.font_height[MP_HOME_FONT_BATTERY]);
    mp_clock_indicator_set_text_height(&clock_indicator,home_view.font_height[MP_HOME_FONT_CLOCK]);
    tzset(); /* Private timezone file, first opened only after both boot frames. */
    struct mp_status_indicator indicators[] = {
        {"clock", &mp_clock_indicator_ops, &clock_indicator},
        {"battery", &mp_battery_indicator_ops, &battery_indicator},
        {"wifi", &mp_wifi_indicator_ops, &wifi_indicator},
        {"inspector", &mp_inspector_indicator_ops, &inspector_indicator}
    };
    uint64_t registered_ms = mp1_boot_ns() / 1000000;
    for (unsigned i = 0; i < (ui_debug?4u:3u); ++i)
        if (mp_status_bar_register(&status_bar, &indicators[i], i, registered_ms)) return 1;
    inputs[3].fd = mp_battery_monitor_start(display.fd);
    inputs[4].fd = mp_wifi_monitor_start(display.fd, inputs[3].fd);
    session=mp_session_start(profile.second_refresh,joystick_focus,&inputs[6]);
    if (!session)
        return 1;
    int initial_brightness=read_level(brightness_path);
    const int setting_defaults[MP_SETTING_NATIVE_COUNT]={5,initial_brightness>0?initial_brightness:8,60,0};
    settings=mp_settings_open(MP_DATA_ROOT MP_DATA_SETTINGS,MP_DATA_LAYOUT_READY,setting_defaults);
    if(!settings)perror("MinPocket system settings");
    mp_session_settings(session,settings);
    settings_snapshot.max_brightness=read_level(max_brightness_path);
    settings_snapshot.battery_level=-1;
    struct utsname system_info;if(!uname(&system_info))snprintf(settings_snapshot.kernel,sizeof settings_snapshot.kernel,"%.79s",system_info.release);
    time_t settings_wall=time(NULL);struct tm settings_local;
    if(localtime_r(&settings_wall,&settings_local))strftime(settings_snapshot.timezone,sizeof settings_snapshot.timezone,"%Z",&settings_local);

    const struct mp_session_direct_av direct_av = {
        &display, open_game_display, focus_game_display, close_game_display
    };
    mp_session_enable_direct_av(session, &direct_av);
    mp_session_expect_boot_resume(session,startup_resume_pending);
    mp_session_status_bar(session,&status_bar,mp1_boot_ns()/1000000);
    int home_assets_started=!startup_resume_pending;
    if(home_assets_started)(void)mp_home_assets_start(&home_view,MP_DATA_ROOT MP_DATA_CACHE "/Assets/v1",mp_asset_data_ready,NULL);
    inputs[5].fd=mp_asset_cache_fd(home_view.assets);inputs[7].fd=mp_runtime_source_fd(runtime);
    struct rendered_frame {
        char nav_source[96],nav_screen[64];unsigned nav_selected,nav_count;
        uint32_t fb;
        unsigned scene,moving,input,selected,count,row;uint64_t input_ns;
        struct mp_status_bar_cache status;
        /* SDK 1.14.0 damage-aware presents: the app frame this buffer holds, and the other_scene it was painted at. */
        unsigned app_slot, app_frames, other_scene;
    } rendered[2] = {{.fb = display.front.fb, .scene = 1}, {.fb = 0}};
    unsigned scene = 1, submitted_scene = 1;
    /* other_scene counts changes other than a new frame of the foreground app; app_frame: one arrived. While only
     * app frames changed, a buffer can be brought up to date with the app's damage (mp_session_paint_since). */
    unsigned other_scene = 1;
    int app_frame = 0;
    /* T110: nonlive_scene is the last scene with a change other than a new preview video frame; home_layout_scene
     * is the scene of the last Home draw. While home_layout_scene >= nonlive_scene only the video changed. */
    unsigned nonlive_scene = 1, home_layout_scene = 0;
    uint64_t submitted_status = UINT64_MAX, next_network_status = 0, next_edge_check = 0;
    uint64_t next_wifi_monitor = 0;
    uint64_t next_clock_sample = 0;
    home_view.font_debug=ui_debug;
    int redraw = ui_debug,font_reported=0;unsigned reported_font_mask=0;
    struct mp_direction_repeat navigation_repeat={0};
    /* Held volume keys keep stepping like a phone's (owner, 2026-12-06): one step on press, then the repeat timer. */
    struct mp_direction_repeat volume_repeat={0};
    int volume_keys_brightness=0; /* the held volume key was pressed with M: it steps the brightness */
    unsigned brightness_serial=0,overlay_brightness_serial=0;int brightness_level=0,brightness_maximum=0;
    int render_profile_fd = -1;unsigned render_profile_samples=0,gpu_settle=0;
    /* Animation presentation only. Boot milestones and direct emulators keep
     * their existing refresh paths. The panel remains at its saved rate. */
    display.pacing_fps = 30;
    mp1_display_pacing_prepare(&display);
    mp_ui_performance_prepare();
    uint64_t power_down = 0, ignore_power_until = 0;
    int suspend_pending = 0, joystick_dropped = 0, power_dialog = 0, power_back_release = 0;
    enum mp_ui_dialog_action shutdown_pending = MP_UI_DIALOG_NONE;
    struct mp_battery_policy battery_policy = {0};
    uint64_t battery_poweroff_at = 0, shutdown_quit_at = 0;
    struct mp_shutdown_storage shutdown_storage={.fd=-1};
    int battery_quit = 0;
    const char *power_message = NULL;
    /* System modals (power dialog, task switcher) draw over a blurred copy of the screen below them. */
    struct mp_power_backdrop *modal_backdrop = NULL;
    int modal_presented = 0, modal_backdrop_attempted = 0, modal_kind_seen = 0;
    unsigned modal_frame_serial = 0;
    uint64_t modal_blur_start = 0, modal_blur_next = 0;
    uint64_t modal_due = 0; /* T124 M5: when the UI 2 power dialog or switcher needs its next step */
    /* T124: the display crossfades the screen below the UI 2 modal from sharp to blurred: the overlay plane shows the
     * modal over the sharp screen (shown at once), the launcher's frame the modal over the blurred one, and the plane's
     * alpha falls to 0. The modal is the same in both, so only the screen below it fades; nothing is repainted per
     * fade frame. modal_fade_begun: the plane went up; modal_fade_start: the blurred frame went below it. */
    int modal_fade = 0, modal_settled = 0; /* settled: the last modal frame needs no further step (blur done) */
    unsigned modal_fade_steps = 0, modal_fade_busy = 0;
    uint64_t modal_fade_start = 0, modal_fade_begun = 0;
    const uint64_t modal_fade_ms = 500; /* as the Backdrop's sharp-to-blurred crossfade */

    struct mp_ui_motion volume_slide = {
        .from = -MP1_VOLUME_HEIGHT, .target = -MP1_VOLUME_HEIGHT, .easing = MP_EASE_OUT_CUBIC
    };
    int volume_y = -MP1_VOLUME_HEIGHT, previous_volume = -1, last_game_active = 0;
    /* Over Home and apps the volume indicator sits on its overlay plane, so the frame below is not repainted;
     * volume_in_frame draws it into the launcher's frame instead while no plane takes it (another system surface
     * may hold the one usable plane); it tries the plane again the next time the indicator appears. */
    int volume_in_frame = 0, volume_plane_failures = 0;
    /* System toasts and the volume Hud drawn by UI 2 on the system overlay plane (T124 phase 4). The library loads the
     * first time either is needed, which is after the second refresh; without it the launcher keeps drawing both. */
    struct mp_system_overlay *system_overlay = NULL;
    int system_overlay_tried = 0, overlay_volume = -1;
    uint64_t overlay_volume_at = 0;

    const char ready = MP_LAUNCHER_READY;
    if (supervisor >= 0 && write(supervisor, &ready, 1) != 1)
        return 1;
    unsigned prepared_scene=0;
    for (;;) {
        uint64_t loop_started=mp1_boot_ns();
        int video_frame=0; /* T110: a new preview video frame is the only change so far */
        if(mp1_display_service_flip(&display))redraw=1;
        /* Finish the in-flight refresh before discretionary scene/policy work.
         * The bounded wait keeps such work out of the next render deadline.
         * Input and safety services resume at least every50ms if KMS stalls. */
        if(display.flip_pending&&loop_started<display.flip_started_ns+50000000){
            if(home_view.theme_scene&&page==HOME&&!mp_session_presenting(session)&&!display.deferred_flip_ns&&prepared_scene!=submitted_scene&&loop_started<display.presented_ns+20000000){prepared_scene=submitted_scene;mp_home_view_prepare_scene(&home_view,2);}
            unsigned wait=mp1_display_flip_wait(&display);if(wait>17)wait=17;
            struct pollfd refresh={display.fd,POLLIN,0};
            if(poll(&refresh,1,(int)wait)>0&&(refresh.revents&POLLIN)){
                mp1_display_dispatch(&display);
                if(render_profile_fd>=0&&render_profile_samples<=4096){struct rendered_frame *visible=rendered[0].fb==display.front.fb?&rendered[0]:&rendered[1];dprintf(render_profile_fd,"present_ns=%llu sequence=%u scene=%u moving=%u input=%u input_ns=%llu selected=%u count=%u row=%u nav_source=%s nav_screen=%s nav_selected=%u nav_count=%u\n",(unsigned long long)display.presented_ns,display.last_sequence,visible->scene,visible->moving,visible->input,(unsigned long long)visible->input_ns,visible->selected,visible->count,visible->row,visible->nav_source[0]?visible->nav_source:"none",visible->nav_screen[0]?visible->nav_screen:"none",visible->nav_selected,visible->nav_count);}
            }
            continue;
        }
        if (restart_requested) {
            restart_requested = 0;
            if (development && supervisor >= 0) {
                if (mp_session_can_restart(session))
                    return MP_LAUNCHER_RESTART;
                const char busy = MP_LAUNCHER_BUSY;
                if (write(supervisor, &busy, 1) != 1)
                    return 1;
            }
        }
        uint64_t now_ms = mp1_boot_ns() / 1000000;
        uint64_t session_ms = mp_session_now_ms();
        if (power_down && session_ms >= power_down + power_hold_ms) {
            power_down = 0;
            power_message = NULL;
            if(!shutdown_pending&&!battery_poweroff_at)
                open_power_dialog_over_game(&display,&power_dialog,&redraw);
        }
        if (shutdown_pending && !shutdown_quit_at && !battery_poweroff_at && mp_session_power_error(session,session_ms)) {
            mp_session_power_end(session,0);
            shutdown_pending=MP_UI_DIALOG_NONE;
            mp_session_notify(session,MP_NOTIFICATION_ERROR,"Could not save the running game. Shutdown cancelled.");
            redraw=1;
        }
        if (shutdown_pending && !shutdown_quit_at && mp_session_power_ready(session,session_ms)) {
            if(mp_session_checkpoint_armed(session)&&mp_runtime_prepare_boot_cache(runtime,&home_view,4000)){
                mp_session_power_end(session,0);shutdown_pending=MP_UI_DIALOG_NONE;
                mp_session_notify(session,MP_NOTIFICATION_ERROR,"Could not prepare resume startup. Shutdown cancelled.");redraw=1;
            }else{mp_shutdown_trace("durable_power_ready",mp_session_checkpoint_armed(session),0);mp_session_prepare_poweroff(session);shutdown_quit_at=mp_session_now_ms()+750;}
        }
#if MP_SHUTDOWN_DIAGNOSTICS
        if(shutdown_quit_at && session_ms>=shutdown_quit_at && !shutdown_storage.started && !shutdown_storage.ready)
            mp_shutdown_trace("coordinator_storage_gate",battery_poweroff_at!=0,mp_session_storage_idle(session));
#endif
        if (shutdown_quit_at && session_ms>=shutdown_quit_at &&
            mp_shutdown_storage_ready(&shutdown_storage,session_ms,battery_poweroff_at!=0||!mp_session_storage_idle(session))) {
            if(!battery_poweroff_at){
                (void)mp_settings_flush(settings);
                if(!mp_session_checkpoint_armed(session))(void)mp_runtime_prepare_boot_cache(runtime,&home_view,4000);
            }
            if(shutdown_pending==MP_UI_DIALOG_ALTERNATE&&!battery_poweroff_at){
                mp_shutdown_trace("reboot_sync_begin",0,0);
                sync();
                mp_shutdown_trace("reboot_sync_end",0,0);
                unsigned sealed=mp_shutdown_storage_seal();
                mp_shutdown_trace("reboot_call",0,0);
                reboot(RB_AUTOBOOT);
                mp_shutdown_storage_unseal(sealed);
                power_message="Could not restart.";
            }else{
                mp_shutdown_trace("poweroff_call",battery_poweroff_at!=0,0);
                power_off();
                power_message="Could not power off.";
            }
            mp_shutdown_storage_restore(&shutdown_storage);
            shutdown_pending=MP_UI_DIALOG_NONE;
            shutdown_quit_at=0;
            mp_session_power_end(session,0);
            redraw=1;
        }
        if (battery_poweroff_at && !battery_quit && mp_session_power_ready(session,session_ms)) {
            mp_session_prepare_poweroff(session);
            battery_quit=1;
        }
        if (suspend_pending && !display.flip_pending && mp_session_power_ready(session,session_ms)) {
            suspend_pending = 0;
            int network_paused = !mp1_dev_network_suspend();
            int slept = network_paused && !suspend_to_ram();
            {
                struct mp_wifi_reading stale;
                while (read(inputs[4].fd, &stale, sizeof stale) == sizeof stale) {}
                last_network_ready = -1;
                mp1_dev_network_wake();
            }
            mp_session_power_end(session,slept);
            if (!slept) {
                perror("MinPocket deep sleep");
                power_message = network_paused ? "Deep sleep is unavailable." : "Could not pause SSH for sleep.";
                open_power_dialog_over_game(&display,&power_dialog,&redraw);
            }
            mp_display_idle_lost(&display_idle,mp1_boot_ns()/1000000);
            ignore_power_until = mp_session_now_ms() + 500;
            redraw = 1;
            continue;
        }
        if(startup_resume_pending){
            mp_ui_performance_startup_hint();
            /* Resume needs Data, not Home's library, artwork or theme. The
             * same shared session still owns input, settings and safety. */
            (void)mp_asset_data_ready(NULL);
        }else if(mp_runtime_poll(runtime,&home_view,now_ms))redraw=1;
        if(!startup_resume_pending&&!controller_service&&settings)controller_service=mp_controller_service_open(MP_DATA_ROOT MP_DATA_SETTINGS,MP_DATA_LAYOUT_READY);
        int confirm_b=0,repeat_delay=400,repeat_interval=80;
        (void)mp_settings_get(settings,MP_SETTING_CONFIRM_B,&confirm_b);
        (void)mp_settings_get(settings,MP_SETTING_REPEAT_DELAY,&repeat_delay);
        (void)mp_settings_get(settings,MP_SETTING_REPEAT_INTERVAL,&repeat_interval);
        mp_ui_controls_configure((mp_ui_control_policy){confirm_b,(unsigned)repeat_delay,(unsigned)repeat_interval});
        int animations=1,motion=0,hints=1,percentage=1,wifi_icon=1,artwork_instant=0,clock_mode=2,preview_delay=0;
        if(!startup_resume_pending){
        (void)mp_settings_get(settings,MP_SETTING_PREVIEW_DELAY,&preview_delay);
        (void)mp_settings_get(settings,MP_SETTING_ANIMATIONS,&animations);(void)mp_settings_get(settings,MP_SETTING_MOTION,&motion);
        (void)mp_settings_get(settings,MP_SETTING_BUTTON_HINTS,&hints);(void)mp_settings_get(settings,MP_SETTING_BATTERY_PERCENT,&percentage);
        (void)mp_settings_get(settings,MP_SETTING_WIFI_INDICATOR,&wifi_icon);(void)mp_settings_get(settings,MP_SETTING_ART_TRANSITIONS,&artwork_instant);
        (void)mp_settings_get(settings,MP_SETTING_CLOCK_MODE,&clock_mode);
        static uint64_t applied_theme=1,next_theme_retry;int requested_theme=0;
        int theme_ready=!mp_settings_get(settings,MP_SETTING_THEME,&requested_theme);
        if(theme_preview>=0&&(settings_view.modal!=MP_SV_CHOICE_MODAL||page!=SETTINGS||now_ms>=theme_preview_until))theme_preview=-1;
        unsigned wanted=(unsigned)(theme_preview>=0?theme_preview:requested_theme);
        if(theme_ready&&mp_theme_get()->id!=wanted&&now_ms>=next_theme_retry){next_theme_retry=now_ms+250;if(mp_theme_configure(wanted))snprintf(settings_snapshot.appearance_error,sizeof settings_snapshot.appearance_error,"Could not load the saved theme. Using the previous theme.");}
        if(applied_theme!=mp_theme_generation()){
            applied_theme=mp_theme_generation();mp_home_view_style_changed(&home_view);
            const struct mp_theme *theme=mp_theme_active();(void)mp_status_bar_set_theme(&status_bar,theme);
            active_home_layout.rail_width=mp_theme_metric(MP_TM_WORKSPACE_RAIL);active_home_layout.menu_width=mp_theme_metric(MP_TM_WORKSPACE_MENU);redraw=1;
        }
        static uint64_t applied_style=1;static uint64_t next_style_retry;
        int typeface=0,icon_family=0;int style_ready=!mp_settings_get(settings,MP_SETTING_TYPEFACE,&typeface);(void)mp_settings_get(settings,MP_SETTING_ICONS,&icon_family);
        mp_style_selection selection=mp_style_get();
        if(style_ready&&(selection.font!=(unsigned)typeface||selection.icons!=(unsigned)icon_family)&&now_ms>=next_style_retry){
            next_style_retry=now_ms+250;
            if(mp_style_configure((unsigned)typeface,(unsigned)icon_family))snprintf(settings_snapshot.appearance_error,sizeof settings_snapshot.appearance_error,"Could not load the saved style. Check the installed system files.");else settings_snapshot.appearance_error[0]=0;
            selection=mp_style_get();
        }
        if(applied_style!=selection.generation){applied_style=selection.generation;mp_home_view_style_changed(&home_view);(void)mp_status_bar_set_theme(&status_bar,&status_bar.theme);redraw=1;}
        home_view.startup_live=theme_ready&&style_ready&&mp_theme_get()->id==(unsigned)requested_theme&&selection.font==(unsigned)typeface&&selection.icons==(unsigned)icon_family;
        mp_ui_appearance_configure((mp_ui_appearance_policy){animations,motion,hints});
        active_home_layout.animation_ms=animations&&!motion?mp_home_layout_default.animation_ms:0;
        if(home_view.artwork_instant!=artwork_instant){home_view.artwork_instant=artwork_instant;redraw=1;}
        if(status_bar.theme.status.animations!=animations||status_bar.theme.status.transition_ms!=(motion?0:mp_theme_default.status.transition_ms)){struct mp_theme theme=status_bar.theme;theme.status.animations=animations;theme.status.transition_ms=motion?0:mp_theme_default.status.transition_ms;if(!mp_status_bar_set_theme(&status_bar,&theme))redraw=1;}
        if(battery_indicator.hide_percentage==percentage){mp_battery_indicator_show_percentage(&battery_indicator,percentage);redraw=1;}
        if(clock_indicator.mode!=clock_mode){mp_clock_indicator_set_mode(&clock_indicator,clock_mode);redraw=1;}
        (void)mp_status_bar_set_enabled(&status_bar,"clock",clock_mode!=0,now_ms);
        (void)mp_status_bar_set_enabled(&status_bar,"wifi",wifi_icon,now_ms);
        }
        int idle_seconds=0,idle_dim=1,critical_percent=5;
        (void)mp_settings_get(settings,MP_SETTING_BATTERY_CRITICAL,&critical_percent);
        mp_battery_indicator_set_critical_percent(&battery_indicator,critical_percent,now_ms);
        (void)mp_settings_get(settings,MP_SETTING_SCREEN_OFF,&idle_seconds);
        (void)mp_settings_get(settings,MP_SETTING_DIM_BEFORE_OFF,&idle_dim);
        if(mp_display_idle_tick(&display_idle,now_ms,(unsigned)idle_seconds,idle_dim,
            display.game_active||mp_session_presenting(session)||power_dialog||suspend_pending||shutdown_pending||battery_poweroff_at||confirm_until||mp_session_text_active(session)||network_editor.confirm_deadline))redraw=1;
        if(!startup_resume_pending&&mp_graphics_tick(now_ms)){redraw=1;gpu_settle=2;}
        if(!startup_resume_pending&&!home_view.sdk_layout&&mp_scene_runtime_ready()){home_view.sdk_layout=1;redraw=1;}
        if(apply_display_settings(&display))redraw=1;
        if(network_editor_tick(page==SETTINGS&&settings_view.category==MP_SV_NETWORK&&!mp_session_presenting(session),now_ms))redraw=1;
        if(page==SETTINGS&&!mp_session_presenting(session)){
            if(settings_snapshot_update(&network,&battery_indicator))redraw=1;
            if(mp_sv_tick(&settings_view,now_ms,1))redraw=1;
        }
        mp_session_render_health(session,!display.flip_pending||now_ms<display.flip_started_ns/1000000+5000);
        {int changed=mp_session_tick(session,session_ms);if(changed==1)redraw=1;else if(changed==2)app_frame=1;}
        /* RetroArch reports the resume when its first restored frame is on screen (the boot-to-game point).
         * Home stays parked until the game's second frame has been presented too (one frame is 16.7 ms at
         * 59.98 Hz), so nothing competes with the end of RetroArch's startup. */
        if(startup_resume_pending&&!mp_session_boot_resuming(session)&&!resume_settle_until)resume_settle_until=now_ms+20;
        if(startup_resume_pending&&resume_settle_until&&now_ms>=resume_settle_until){
            startup_resume_pending=0;
            if(mp_session_presenting(session))
                mp1_dev_usb_visible("game",profile.second_refresh,mp1_boot_ns());
            else usb_fallback_after=mp1_boot_ns();
            /* Preparation scanout never releases the kernel's initial boost.
             * Its own timeout remains a safeguard; the renewed session lease
             * carries startup until real scanout or fallback. */
            int boost=open("/proc/minpocket_boot_boost",O_WRONLY|O_CLOEXEC);
            if(boost>=0){(void)write(boost,"0",1);close(boost);}
            mp_ui_performance_idle();redraw=1;
        }
        if(startup_resume_pending)mp_ui_performance_startup_hint();
        if(!startup_resume_pending&&!home_assets_started){home_assets_started=1;(void)mp_home_assets_start(&home_view,MP_DATA_ROOT MP_DATA_CACHE "/Assets/v1",mp_asset_data_ready,NULL);}
        unsigned nav_wait = nav_hints_tick(session_ms, &redraw);
        mp_session_update_indicators(session,now_ms);
        inputs[5].fd=mp_asset_cache_fd(home_view.assets);inputs[7].fd=mp_runtime_source_fd(runtime);
        int home_visible=page==HOME&&!startup_resume_pending&&!mp_session_presenting(session)&&!display.game_active;
        const struct mp_home_card *prepare_card=home_visible&&home_view.catalog_ready&&home_view.startup_live&&display_idle.phase==MP_DISPLAY_AWAKE&&!power_dialog&&!suspend_pending&&!shutdown_pending?mp_home_view_selected_game(&home_view):NULL;
        mp_session_prepare_game(session,prepare_card?mp_runtime_rom(prepare_card->id):NULL);
        {   /* T099: Home preview video for the selected game (stops for games, apps, modals, the switcher and dimming). */
            int preview_active=home_visible&&home_view.catalog_ready&&home_view.startup_live&&display_idle.phase==MP_DISPLAY_AWAKE&&
                !power_dialog&&!suspend_pending&&!shutdown_pending&&!mp_session_switcher(session);
            int preview=mp_home_preview_tick(&home_preview,preview_active,prepare_card?prepare_card->id:NULL,(unsigned)preview_delay,
                now_ms,session,&home_view.video);
            if(preview==1)redraw=1;
            else if(preview==2)video_frame=1;
        }
        if(home_visible && mp_home_view_tick(&home_view,&active_home_layout,MP1_WIDTH,MP1_HEIGHT,now_ms,animations&&!motion))redraw=1;
        if(home_visible&&mp_home_view_wait(&home_view,now_ms)!=UINT_MAX)redraw=1;
        if(home_visible && redraw)(void)mp_home_view_prepare_cache(&home_view,mp_theme_active(),&active_home_layout);
        if(ui_debug){
            unsigned visible=font_mask(&home_view,&battery_indicator,&clock_indicator);
            enum mp_home_item_role role=home_view.debug_target;
            unsigned structural=(1u<<MP_HOME_FONT_NAV)|(1u<<MP_HOME_FONT_BRAND)|(1u<<MP_HOME_FONT_BADGE)|(1u<<MP_HOME_FONT_BATTERY)|(1u<<MP_HOME_FONT_CLOCK);
            if(page==HOME&&(structural&(1u<<role))&&!(visible&(1u<<role))){mp_home_debug_cycle(&home_view,1,visible);font_reported=0;redraw=1;}
            mp_battery_indicator_set_text_selected(&battery_indicator,page==HOME&&home_view.debug_target==MP_HOME_FONT_BATTERY);
            mp_clock_indicator_set_text_selected(&clock_indicator,page==HOME&&home_view.debug_target==MP_HOME_FONT_CLOCK);
            mp_battery_indicator_set_text_height(&battery_indicator,home_view.font_height[MP_HOME_FONT_BATTERY]);
            mp_clock_indicator_set_text_height(&clock_indicator,home_view.font_height[MP_HOME_FONT_CLOCK]);
            (void)mp_status_bar_set_item_margins(&status_bar,"battery",home_view.margin_top[MP_HOME_FONT_BATTERY],home_view.margin_bottom[MP_HOME_FONT_BATTERY]);
            (void)mp_status_bar_set_item_margins(&status_bar,"clock",home_view.margin_top[MP_HOME_FONT_CLOCK],home_view.margin_bottom[MP_HOME_FONT_CLOCK]);
            mp_inspector_update(&inspector_indicator,mp_home_item_key(home_view.debug_target),mp_home_item_has_font(home_view.debug_target),home_view.font_height[home_view.debug_target],home_view.margin_top[home_view.debug_target],home_view.margin_bottom[home_view.debug_target],home_view.debug_modifiers,page==HOME&&battery_indicator.ready,now_ms);
            if(!font_reported||visible!=reported_font_mask){report_fonts(&home_view,visible);font_reported=1;reported_font_mask=visible;}
        }
        if (now_ms >= next_clock_sample) {
            next_clock_sample = now_ms + 1000;
            development = mp_developer_access();
            if(development){
                struct mp_asset_stats stats;mp_asset_cache_stats(home_view.assets,&stats);
                FILE *report=fopen("/run/minpocket-asset-cache.json.tmp","w");
                if(report){fprintf(report,"{\"bytes\":%zu,\"budget\":%zu,\"ready\":%u,\"pending\":%u,\"hits\":%u,\"misses\":%u,\"disk_hits\":%u,\"generated\":%u,\"rejected\":%u,\"evictions\":%u}\n",stats.bytes,stats.budget,stats.ready,stats.pending,stats.hits,stats.misses,stats.disk_hits,stats.generated,stats.rejected,stats.evictions);fclose(report);rename("/run/minpocket-asset-cache.json.tmp","/run/minpocket-asset-cache.json");}
            }
            update_clock(&clock_indicator, now_ms);
        }
        int child_status;pid_t exited;
        {char label[64];if(mp_session_screenshot_request(session,label,sizeof label))take_screenshot(&display,label);}
        while ((exited=waitpid(-1,&child_status,WNOHANG))>0)
            if(mp_media_job_reaped(&screenshot_job,exited,child_status))screenshot_done();
            else if(mp_home_preview_reaped(&home_preview,exited,child_status)){}
            else if(!mp_storage_trim_child(&storage_trim,exited,child_status)&&!mp_storage_trim_child(&rom_cache_job,exited,child_status))
                (void)mp_session_child(session,exited,child_status);
        /* eMMC todo 8.2: weekly FITRIM of /media/Data, only after MP_TRIM_IDLE_MS without input on Home. */
        (void)mp_storage_trim_tick(&storage_trim,now_ms,page==HOME&&!startup_resume_pending&&!mp_session_presenting(session)&&
            !display.game_active&&mp_session_storage_idle(session)&&!power_dialog&&!suspend_pending&&!shutdown_pending&&
            !battery_poweroff_at&&now_ms>=display_idle.last_ms+MP_TRIM_IDLE_MS);
        {   /* eMMC todo 7.1/8.4: ROM cache copies and the daily save backup while Home is up and idle. */
            int home_quiet=page==HOME&&!startup_resume_pending&&!mp_session_presenting(session)&&!display.game_active&&
                mp_session_storage_idle(session)&&!power_dialog&&!suspend_pending&&!shutdown_pending&&!battery_poweroff_at;
            int start=home_quiet&&!rom_cache_job.pid&&now_ms>=display_idle.last_ms+MP_ROM_CACHE_IDLE_MS&&
                now_ms>=rom_cache_job.next_check_ms;
            (void)mp_storage_cache_tick(&rom_cache_job,now_ms,start,home_quiet,
                start&&mp_save_backup_due(MP_DATA_ROOT,(long long)time(NULL)),MP_SYSTEM_LIBRARY_TOOL);
        }
        if (development && now_ms >= next_edge_check) {
            next_edge_check = now_ms + 250;
            int profile_enabled = !access("/run/minpocket-render-profile-enable", F_OK);
            if(profile_enabled && render_profile_fd<0){
                render_profile_fd=open("/run/minpocket-render-profile",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
                render_profile_samples=0;
            } else if(!profile_enabled && render_profile_fd>=0){close(render_profile_fd);render_profile_fd=-1;}
            int enabled = !access("/run/minpocket-screen-edges", F_OK);
            if (enabled != show_screen_edges) {
                show_screen_edges = enabled;
                redraw = 1;
            }
            enabled = !access("/run/minpocket-status-edges", F_OK);
            if (enabled != show_status_edges) {
                show_status_edges = enabled;
                redraw = 1;
            }
            /* Development-only orientation override, after both boot frames.
             * Missing/invalid input restores the compiled theme setting. */
            int orientation = read_level("/run/minpocket-status-orientation");
            if (orientation != MP_HORIZONTAL && orientation != MP_VERTICAL)
                orientation = mp_theme_default.status.layout.orientation;
            int scale = read_level("/run/minpocket-status-scale");
            if (scale != 1 && scale != 2) scale = mp_theme_default.status.pixel_scale;
            if ((int)status_bar.theme.status.layout.orientation != orientation ||
                (int)status_bar.theme.status.pixel_scale != scale) {
                struct mp_theme theme = status_bar.theme;
                theme.status.layout.orientation = (enum mp_orientation)orientation;
                theme.status.pixel_scale = (unsigned)scale;
                if (!mp_status_bar_set_theme(&status_bar, &theme)) redraw = 1;
            }
        }
        if (inputs[4].fd < 0 && now_ms >= next_wifi_monitor) {
            inputs[4].fd = mp_wifi_monitor_start(display.fd, inputs[3].fd);
            next_wifi_monitor = now_ms + 2000;
        }
        if (confirm_until && seconds() >= confirm_until && !settings_cancel_preview()) {
            redraw = 1;
        }
        if ((page == NETWORK || (page == SETTINGS&&!mp_session_presenting(session))) && now_ms >= next_network_status) {
            next_network_status = now_ms + 250;
            struct mp1_dev_network current;
            mp1_dev_network_read(&current);
            if (memcmp(&current, &network, sizeof network)) {
                network = current;
                redraw = 1;
            }
        }
        int switcher_open = mp_session_switcher(session) && !power_dialog;
        int modal = power_dialog || switcher_open, modal_kind = power_dialog ? 2 : switcher_open;
        if (!modal)
            mp1_display_drop_game_frame(&display);
        if (!modal != !modal_kind_seen && display.game_fd >= 0)
            mp_ui_performance_handoff_hint(); /* a modal opens over the game or gives it back (T136) */
        if (modal_kind != modal_kind_seen || display.game_frame_serial != modal_frame_serial) {
            /* A modal opened, closed or changed, or the screen below it changed: blur it again. */
            modal_kind_seen = modal_kind;
            modal_frame_serial = display.game_frame_serial;
            modal_presented = modal_backdrop_attempted = 0;
            modal_blur_start = modal_blur_next = 0;
            if (modal_fade) {
                mp1_display_fade_end(&display);
                mp_system_overlay_modal_motion(system_overlay, 0);
                modal_fade = 0, modal_fade_start = 0;
            }
            mp_power_backdrop_release(modal_backdrop);
            modal_backdrop = NULL;
            redraw = 1;
            mp_system_overlay_modal_recapture(system_overlay);
        }
        /* T124 M5: UI 2 draws the power dialog and the switcher (over a Backdrop) when its library loads; the input
         * and state stay here and in the session. Without it the v1 drawing below stays. */
        int ui2_modal = 0;
        if (modal && !system_overlay_tried) {
            system_overlay_tried = 1;
            system_overlay = mp_system_overlay_load(mp1_boot_ns() / 1000000);
        }
        if (system_overlay) {
            uint64_t ui_ms = mp1_boot_ns() / 1000000;
            int changed;
            if (power_dialog) {
                const char *message = shutdown_pending == MP_UI_DIALOG_ALTERNATE ? "Restarting..." :
                                      shutdown_pending != MP_UI_DIALOG_NONE ? "Powering off..." : power_message;
                changed = mp_system_overlay_power(system_overlay, message, shutdown_pending != MP_UI_DIALOG_NONE, ui_ms);
            } else if (switcher_open) {
                struct mp_task_view tasks[MP_SESSION_MAX];
                unsigned selected = 0, count = mp_session_switcher_tasks(session, tasks, MP_SESSION_MAX, &selected);
                changed = count ? mp_system_overlay_switcher(system_overlay, tasks, count, selected, ui_ms) : -1;
            } else if ((changed = mp_system_overlay_modal_close(system_overlay)) > 0)
                modal_due = ui_ms; /* let it finish and free its copies */
            ui2_modal = modal && changed >= 0;
            if (changed > 0)
                redraw = 1;
            if (changed > 0 && modal_fade && modal_fade_begun && modal_kind == modal_kind_seen) {
                /* The modal itself changed (a selection, "Powering off..."): the plane's picture is stale; show the
                 * blurred frame at once. A repaint with the same content leaves the fade running. */
                fade_log("cut by a change after %llu ms, %u steps",
                         (unsigned long long)(mp1_boot_ns() - modal_fade_begun) / 1000000, modal_fade_steps);
                mp1_display_fade_end(&display);
                mp_system_overlay_modal_motion(system_overlay, 0);
                modal_fade = 0, modal_fade_start = 0;
            }
            if (modal_due && ui_ms >= modal_due) {
                if (ui2_modal)
                    redraw = 1;
                else {
                    unsigned wait = mp_system_overlay_modal_idle(system_overlay, ui_ms);
                    modal_due = wait == UINT_MAX ? 0 : ui_ms + wait;
                }
            }
        }
        if (!ui2_modal && modal && modal_presented && !modal_backdrop_attempted && !display.flip_pending)
            redraw = 1;
        if (!modal_blur_start && mp_power_backdrop_ready(modal_backdrop)) {
            modal_blur_start = session_ms;
            modal_blur_next = session_ms;
        }
        if (modal_blur_next && session_ms >= modal_blur_next)
            redraw = 1;
        struct mp_ui_clock volume_clock;
        mp_ui_clock_begin(&volume_clock, session_ms, 1);
        int volume = 0;
        uint64_t volume_at = mp_session_volume_change(session, &volume);
        int panel_open = volume_at && session_ms < volume_at + 2000;
        int volume_fresh = panel_open && (volume_at != overlay_volume_at || volume != overlay_volume);
        int brightness_fresh = brightness_serial != overlay_brightness_serial;
        if (!system_overlay_tried && (volume_fresh || brightness_fresh || mp_session_notifications_visible(session))) {
            system_overlay_tried = 1;
            system_overlay = mp_system_overlay_load(mp1_boot_ns() / 1000000);
        }
        if (system_overlay) {
            /* The overlay shows the session's toasts and the Hud; the v1 panel (and RetroArch's copy) stays hidden. */
            mp_system_overlay_game(system_overlay, display.game_active);
            mp_session_take_notifications(session, take_toast, system_overlay);
            if (volume_fresh) {
                overlay_volume_at = volume_at;
                overlay_volume = volume;
                mp_system_overlay_volume(system_overlay, volume);
            }
            if (brightness_fresh)
                mp_system_overlay_brightness(system_overlay, brightness_level, brightness_maximum);
            panel_open = 0;
        }
        overlay_brightness_serial = brightness_serial; /* shown, or no overlay to show it */
        if (panel_open)
            mp_ui_clock_request(&volume_clock, (unsigned)(volume_at + 2000 - session_ms));
        int target = panel_open ? 0 : -MP1_VOLUME_HEIGHT;
        if(volume_slide.target != target)
            mp_ui_motion_to(&volume_slide, target, panel_open ? 180 : 155, &volume_clock);
        mp_ui_motion_schedule(&volume_slide, &volume_clock);
        int panel_y = mp_ui_motion_value(&volume_slide, &volume_clock);
        if (panel_y != volume_y || (panel_y > -MP1_VOLUME_HEIGHT && volume != previous_volume) ||
            last_game_active != display.game_active ||
            (display.game_active && mp1_display_overlay_visible(&display, MP1_OVERLAY_VOLUME) &&
             display.game_volume &&
             __atomic_load_n(&display.game_volume->consumer_version, __ATOMIC_ACQUIRE) == MP_VOLUME_PANEL_VERSION)) {
            int result;
            if (display.game_active || !volume_in_frame) {
                result = mp1_display_volume(&display, panel_y, volume, paint_volume_panel);
                if (!display.game_active && result && panel_y > -MP1_VOLUME_HEIGHT &&
                    !display.flip_pending && !mp1_display_overlay_visible(&display, MP1_OVERLAY_VOLUME) &&
                    ++volume_plane_failures >= 30) {
                    volume_in_frame = 1; /* no plane takes it over Home: draw it in the frame until it hides */
                    result = 0;
                }
                if (!result)
                    volume_plane_failures = 0;
            } else
                result = 0;
            if (!display.game_active && volume_in_frame)
                redraw = 1;
            if (result)
                mp_ui_clock_request(&volume_clock, 8);
            else {
                volume_y = panel_y;
                previous_volume = volume;
                last_game_active = display.game_active;
                if (panel_y <= -MP1_VOLUME_HEIGHT)
                    volume_in_frame = 0;
            }
        }
        if (redraw) {
            ++scene;
            nonlive_scene = scene;
            ++other_scene;
            redraw = 0;
        } else if (video_frame) {
            ++scene;
            ++other_scene;
        } else if (app_frame)
            ++scene;
        app_frame = 0;
        /* Keep every tray repaint out of the pending checkpoint handoff. */
        int tray_visible = !startup_resume_pending && !mp_session_presenting_emulator(session);
        if (tray_visible) mp_status_bar_tick(&status_bar, now_ms, 1);
        if (display_idle.phase!=MP_DISPLAY_OFF && !display.game_active &&
            (scene != submitted_scene || (tray_visible && status_bar.generation != submitted_status))) {
            struct mp1_frame *back = mp1_display_back_buffer(&display);
            if (back) {
                struct rendered_frame *mark = rendered[0].fb == back->fb ? &rendered[0] : &rendered[1];
                struct mp_ui_rect status_bounds = tray_visible ? mp_status_bar_screen_bounds(&status_bar) : (struct mp_ui_rect){0};
                int moved_outline = tray_visible && show_status_edges && mark->status.valid &&
                    (mark->status.bounds.x != status_bounds.x || mark->status.bounds.y != status_bounds.y ||
                     mark->status.bounds.width != status_bounds.width || mark->status.bounds.height != status_bounds.height);
                struct mp_font_surface surface = {
                    .pixels = (uint32_t *)((char *)back->pixels + (MP1_WIDTH - 1) * back->pitch),
                    .width = MP1_WIDTH, .height = MP1_HEIGHT,
                    .x_stride = -(ptrdiff_t)(back->pitch / sizeof(uint32_t)), .y_stride = 1
                };
                uint64_t paint_started=render_profile_fd>=0?mp1_boot_ns():0;
                int full=mark->fb!=back->fb || mark->scene!=scene || moved_outline ||
                    mp_session_notifications_visible(session) || mp_session_text_active(session) || modal;
                /* Only the foreground app's frames changed since this buffer was painted: copy their damage. */
                unsigned frame_slot=0,frame_count=mp_session_frame_mark(session,&frame_slot);
                if(full&&mark->fb==back->fb&&mark->other_scene==other_scene&&!moved_outline&&!show_status_edges&&
                   !modal&&panel_y<=-MP1_VOLUME_HEIGHT&&mp_session_presenting(session)&&
                   !mp_session_notifications_visible(session)&&!mp_session_text_active(session)){
                    struct mp_ui_rect changed;
                    if(mp_session_paint_since(session,&surface,mark->app_slot,mark->app_frames,&changed)){
                        full=0;
                        mark->scene=scene;
                        if(changed.width&&tray_visible&&changed.x<status_bounds.x+(int)status_bounds.width&&
                           status_bounds.x<changed.x+(int)changed.width&&changed.y<status_bounds.y+(int)status_bounds.height&&
                           status_bounds.y<changed.y+(int)changed.height)
                            mark->status.valid=0; /* the app's pixels covered part of the bar: draw it again */
                    }
                }
                mark->app_slot=frame_slot;mark->app_frames=frame_count;mark->other_scene=other_scene;
                mark->input=animation_input;mark->input_ns=animation_input_ns;mark->row=home_view.row;mark->selected=home_view.index[home_view.row];mark->count=home_view.rows[home_view.row].count;
                mark->moving=home_visible&&mp_home_view_wait(&home_view,mp1_boot_ns()/1000000)!=UINT_MAX;
                if(render_profile_fd>=0)mp_home_view_navigation_snapshot(&home_view,mark->nav_source,sizeof mark->nav_source,mark->nav_screen,sizeof mark->nav_screen,&mark->nav_selected,&mark->nav_count);
                int painted=0;
                int gpu_dma=-1;
                if(page==HOME&&!mp_session_presenting(session)&&!modal){
                    gpu_dma=mp1_display_frame_dma(&display,back);
                }
                mp_scene_runtime_dma_target(gpu_dma,back->fb,back->pitch);

                unsigned blur_alpha = 0;
                if (ui2_modal) {
                    /* UI 2 repaints the whole frame from its copy of the screen below: what is on screen now (the
                     * front buffer), or a paused game's last frame; nothing below is painted again. */
                    if (mp_system_overlay_modal_needs_below(system_overlay)) {
                        const uint32_t *below = display.game_frame_valid ? display.game_frame : display.front.pixels;
                        if (below && mp_system_overlay_modal_capture(system_overlay, below, back->pitch))
                            painted = -1;
                        else if (below && !modal_fade && !mp_system_overlay_modal_motion(system_overlay, 1)) {
                            /* The modal over the sharp screen goes on the overlay plane now; this frame (below it)
                             * gets the modal over the blurred screen; then the plane fades out. Without a free plane
                             * the modal fades by itself. */
                            unsigned fade_pitch = 0;
                            uint32_t *fade_pixels = mp1_display_fade_buffer(&display, &fade_pitch);
                            if (fade_pixels) {
                                (void)mp_system_overlay_modal_paint_first(system_overlay, fade_pixels, fade_pitch,
                                                                          mp1_boot_ns() / 1000000);
                                if (!mp1_display_fade_show(&display))
                                    modal_fade = 1, modal_fade_start = 0, modal_fade_begun = mp1_boot_ns(),
                                    modal_fade_steps = modal_fade_busy = 0;
                            }
                            if (!modal_fade) {
                                mp1_display_fade_end(&display);
                                mp_system_overlay_modal_motion(system_overlay, 0);
                            }
                        }
                    }
                    mark->scene = scene;
                    mark->status.valid = 0;
                } else if (modal && modal_blur_start) {
                    uint64_t elapsed = session_ms - modal_blur_start;
                    blur_alpha = elapsed >= power_blur_ms ? 255 : (unsigned)(elapsed * 255 / power_blur_ms);
                    mp_power_backdrop_paint(modal_backdrop, &surface, blur_alpha);
                    mark->scene = scene;
                    mark->status.valid = 0;
                } else {
                    if(full){
                        mark->fb=back->fb;mark->scene=scene;mark->status.valid=0;
                        if(modal&&display.game_frame_valid){
                            memcpy(back->pixels,display.game_frame,(size_t)back->pitch*MP1_WIDTH);
                        }else if(mp_session_presenting(session)){
                            mp_session_paint(session,&surface);
                            if(tray_visible)painted=mp_status_bar_paint(&status_bar,&surface,&mark->status);
                        }else if(page==HOME&&!startup_resume_pending){
                            struct home_overlay overlay={&status_bar,&mark->status,0};
                            if(gpu_dma<0||home_layout_scene<nonlive_scene||
                               mp_home_view_draw_live(&home_view,mp_theme_active(),&active_home_layout,&surface,paint_home_status,&overlay))
                                mp_home_view_draw(&home_view,mp_theme_active(),&active_home_layout,&surface,paint_home_status,&overlay);
                            home_layout_scene=scene;
                            painted=overlay.painted;
                        } else {
                            draw(back,&display,page,selected,confirm_until!=0,&network);
                            if(!startup_resume_pending)mp_home_view_draw_shortcuts(&home_view,mp_theme_active(),&active_home_layout,&surface);
                        }
                    }
                    if(!modal)mp_session_paint_text(session,&surface);
                    if(tray_visible && (!full || (page!=HOME&&!mp_session_presenting(session))))painted=mp_status_bar_paint(&status_bar,&surface,&mark->status);
                    if (tray_visible && painted >= 0 && show_status_edges) status_outline(&surface, status_bounds);
                    mp_session_paint_notifications(session,&surface,status_bounds);
                    if (painted >= 0 && !ui2_modal && modal && modal_presented && !modal_backdrop_attempted) {
                        modal_backdrop_attempted = 1;
                        modal_backdrop = mp_power_backdrop_start(&surface);
                    }
                }
                mp_session_painted(session);
                if (ui2_modal) {
                    if (painted >= 0) {
                        uint64_t ui_ms = mp1_boot_ns() / 1000000;
                        unsigned wait = mp_system_overlay_modal_paint(system_overlay, back->pixels, back->pitch, ui_ms);
                        modal_due = wait == UINT_MAX ? 0 : ui_ms + wait;
                        modal_settled = wait == UINT_MAX;
                    }
                } else if(power_dialog)paint_power_dialog(&surface,power_message,shutdown_pending);
                else if(switcher_open)mp_session_paint_switcher(session,&surface);
                if (volume_in_frame && panel_y > -MP1_VOLUME_HEIGHT)
                    paint_volume_panel(&surface, MP1_VOLUME_X, panel_y, volume);
                uint64_t before_flip=mp1_boot_ns();
                if (painted >= 0 && !mp1_display_flip(&display)) {
                    if (!power_dialog) mp_session_frame_submitted(session);
                    if(gpu_settle&&--gpu_settle)redraw=1;
                    if(render_profile_fd>=0 && render_profile_samples++<4096)
                        dprintf(render_profile_fd,"render_us=%llu full=%d scene=%u begin_ns=%llu prepaint_us=%llu before_flip_us=%llu\n",
                            (unsigned long long)((mp1_boot_ns()-paint_started)/1000),full,scene,(unsigned long long)paint_started,(unsigned long long)((paint_started-loop_started)/1000),(unsigned long long)((before_flip-paint_started)/1000));
                    submitted_scene = scene;
                    submitted_status = status_bar.generation;
                    if (modal) {
                        modal_presented = 1;
                        if (modal_fade && !modal_fade_start && modal_settled)
                            modal_fade_start = mp1_boot_ns(); /* the finished picture (blur included) is below */

                        if (modal_blur_start)
                            modal_blur_next = blur_alpha == 255 ? 0 : session_ms + 16;
                    }
                }
            }
        }
        if (modal_fade) {
            if (!modal || display.game_active) {
                mp1_display_fade_end(&display);
                mp_system_overlay_modal_motion(system_overlay, 0);
                modal_fade = 0, modal_fade_start = 0;
            } else if (!modal_fade_start && mp1_boot_ns() - modal_fade_begun > 300000000ull) {
                modal_fade_start = mp1_boot_ns(); /* the blurred frame is late: fade to whatever is below */
            } else if (modal_fade_start) {
                uint64_t now = mp1_boot_ns(), elapsed = (now - modal_fade_start) / 1000000;
                if (elapsed >= modal_fade_ms) {
                    fade_log("blurred frame below %llu ms after the plane, fade done at %llu ms, %u steps, %u busy",
                             (unsigned long long)(modal_fade_start - modal_fade_begun) / 1000000,
                             (unsigned long long)(now - modal_fade_begun) / 1000000, modal_fade_steps, modal_fade_busy);
                    mp1_display_fade_end(&display);
                    mp_system_overlay_modal_motion(system_overlay, 0); /* later changes animate as usual */
                    modal_fade = 0, modal_fade_start = 0;
                } else if (!mp1_display_fade_alpha(&display, (unsigned)(MP1_ALPHA_OPAQUE -
                                                                        elapsed * MP1_ALPHA_OPAQUE / modal_fade_ms)))
                    ++modal_fade_steps;
                else
                    ++modal_fade_busy;
            }
        }
        unsigned overlay_wait = UINT_MAX;
        if (mp_system_overlay_visible(system_overlay)) {
            struct mp_ui_rect tray = tray_visible ? mp_status_bar_screen_bounds(&status_bar) : (struct mp_ui_rect){0};
            mp_system_overlay_top(system_overlay, tray.height ? tray.y + (int)tray.height + 8 : 0);
            overlay_wait = mp_system_overlay_update(system_overlay, &display, mp1_boot_ns() / 1000000);
        }
        if(home_visible&&!navigation_repeat.code&&!redraw&&!display.flip_pending&&mp_home_view_wait(&home_view,mp1_boot_ns()/1000000)==UINT_MAX)
            mp_ui_performance_idle();

        /* A missing input device is retried at most every 500 ms, not on every
         * loop iteration (each retry opens up to 32 evdev nodes). */
        static uint64_t next_input_retry_ms;
        if ((inputs[0].fd < 0 || inputs[1].fd < 0) && now_ms >= next_input_retry_ms) {
            next_input_retry_ms = now_ms + 500;
            if (inputs[0].fd < 0) {
                inputs[0].fd = open_input("MP1 controls");
                if(inputs[0].fd>=0)mp_session_primary_input(session,inputs[0].fd);
            }
            if (inputs[1].fd < 0)
                inputs[1].fd = open_input(NULL);
        }
        if (inputs[6].fd < 0 && mp_session_presenting(session)) {
            mp_session_sync_joystick(session);
            joystick_dropped = 0;
        }
        /* Keep navigation events in the kernel queue until the visible-only model
         * expands after second refresh. A bounded fallback leaves recovery
         * controls available if Data cannot mount. This never delays boot frames. */
        int pending_home = page == HOME && !mp_session_presenting(session) && home_view.startup_geometry &&
            now_ms < profile.second_refresh / 1000000 + 2000;
        inputs[0].events = inputs[1].events = inputs[6].events = pending_home ? 0 : POLLIN;
        if(pending_home||mp_session_presenting(session)||mp_session_switcher(session)||mp_session_text_active(session)||
           power_dialog||suspend_pending||shutdown_pending||display.game_active)
            mp_direction_repeat_cancel(&navigation_repeat);
        int session_fds=mp_session_pollfds(session,&inputs[8],25);
        unsigned timeout = tray_visible ? mp_status_bar_wait_ms(&status_bar, mp1_boot_ns() / 1000000) : UINT_MAX;
        if (startup_resume_pending && resume_settle_until) {
            uint64_t now = mp1_boot_ns() / 1000000;
            unsigned settle = now >= resume_settle_until ? 0 : (unsigned)(resume_settle_until - now);
            if (settle < timeout) timeout = settle;
        }
        if (nav_wait < timeout) timeout = nav_wait;
        if(page==SETTINGS&&!mp_session_presenting(session)){unsigned settings_wait=mp_sv_wait(&settings_view,mp1_boot_ns()/1000000);if(settings_wait<timeout)timeout=settings_wait;}
        unsigned direction_wait=mp_direction_repeat_wait(&navigation_repeat,mp1_boot_ns()/1000000);
        if(direction_wait<timeout)timeout=direction_wait;
        if(suspend_pending||shutdown_pending)mp_direction_repeat_cancel(&volume_repeat);
        direction_wait=mp_direction_repeat_wait(&volume_repeat,mp1_boot_ns()/1000000);
        if(direction_wait<timeout)timeout=direction_wait;
        unsigned volume_wait = mp_ui_clock_wait(&volume_clock, session_ms);
        if (volume_wait < timeout) timeout = volume_wait;
        if (overlay_wait < timeout) timeout = overlay_wait;
        if(home_visible){unsigned home_wait=mp_home_view_wait(&home_view,mp1_boot_ns()/1000000);if(home_wait<timeout)timeout=home_wait;}
        {unsigned preview_wait=mp_home_preview_wait(&home_preview,(unsigned)preview_delay,mp1_boot_ns()/1000000);if(preview_wait<timeout)timeout=preview_wait;}
        if (mp_session_notifications_visible(session)) {
            unsigned notice_wait=mp_session_notifications_wait(session,mp_session_now_ms());
            if (notice_wait<timeout) timeout=notice_wait;
        }
        unsigned text_wait=mp_session_text_wait(session,session_ms);if(text_wait<timeout)timeout=text_wait;
        if (timeout > 250) timeout = 250;
        if(startup_resume_pending&&timeout>20)timeout=20;
        if ((inputs[0].fd < 0 || (inputs[6].fd < 0 && mp_session_presenting(session))) &&
            now_ms < profile.second_refresh / 1000000 + 1000 && timeout > 10)
            timeout = 10;
        if (modal_due) {
            uint64_t now = mp1_boot_ns() / 1000000;
            uint64_t wait = modal_due > now ? modal_due - now : 0;
            if (wait < timeout) timeout = (unsigned)wait;
        }
        if (modal_backdrop && !modal_blur_start && timeout > 16)
            timeout = 16;
        if (modal_fade && timeout > 4) /* one alpha step per refresh; a step while a commit is pending waits */
            timeout = 4;
        if (modal_blur_next && !display.flip_pending) {
            uint64_t now = mp_session_now_ms();
            uint64_t wait = modal_blur_next > now ? modal_blur_next - now : 0;
            if (wait < timeout) timeout = (unsigned)wait;
        }
        if (power_down) {
            uint64_t now = mp_session_now_ms();
            uint64_t wait = power_down + power_hold_ms > now ? power_down + power_hold_ms - now : 0;
            if (wait < timeout) timeout = (unsigned)wait;
        }
        if (mp1_display_service_flip(&display)) redraw=1;
        if(home_visible&&display.flip_pending&&!display.deferred_flip_ns&&prepared_scene!=submitted_scene&&mp1_boot_ns()<display.presented_ns+20000000){prepared_scene=submitted_scene;uint64_t prep_at=mp1_boot_ns();mp_home_view_prepare_scene(&home_view,2);if(render_profile_fd>=0)dprintf(render_profile_fd,"prepare_at=%llu prepare_us=%llu selected=%u\n",(unsigned long long)prep_at,(unsigned long long)((mp1_boot_ns()-prep_at)/1000),home_view.index[0]);}
        if(home_visible&&!display.flip_pending&&mp_home_view_wait(&home_view,mp1_boot_ns()/1000000)==UINT_MAX)mp_home_view_prepare_scene(&home_view,8);
        unsigned flip_wait=mp1_display_flip_wait(&display);
        if(flip_wait<timeout)timeout=flip_wait;
        unsigned dev_slot = 8 + (unsigned)session_fds;
        nfds_t poll_count = (nfds_t)(8 + session_fds);
        if (dev_input < 0 && development) {
            if (mkfifo("/run/minpocket-input", 0600) && errno != EEXIST) dev_input = -2;
            else dev_input = open("/run/minpocket-input", O_RDWR | O_NONBLOCK | O_CLOEXEC);
        }
        int dev_polled = dev_input >= 0;
        if (dev_polled) { inputs[dev_slot] = (struct pollfd){.fd = dev_input, .events = POLLIN}; poll_count++; }
        poll_count += mp_home_preview_pollfds(&home_preview, &inputs[poll_count], (unsigned)(sizeof inputs / sizeof *inputs - poll_count));
        if (poll(inputs, poll_count, (int)timeout) < 0)
            continue;

        /* A deferred KMS submission has priority over policy/asset/input work. */
        if(mp1_display_service_flip(&display))redraw=1;
        if(inputs[7].revents & POLLIN){char events[64];while(read(inputs[7].fd,events,sizeof events)>0){}redraw=1;}
        if(inputs[5].revents & POLLIN){char events[64];while(read(inputs[5].fd,events,sizeof events)>0){}redraw=1;}
        if (inputs[2].revents & POLLIN) {
            mp1_display_dispatch(&display);
            if(usb_fallback_after&&home_visible&&display.presented_ns>usb_fallback_after){
                mp1_dev_usb_visible("fallback",profile.second_refresh,display.presented_ns);
                usb_fallback_after=0;
            }
            if(render_profile_fd>=0&&render_profile_samples<=4096)
                {struct rendered_frame *visible=rendered[0].fb==display.front.fb?&rendered[0]:&rendered[1];
                dprintf(render_profile_fd,"present_ns=%llu sequence=%u scene=%u moving=%u input=%u input_ns=%llu selected=%u count=%u row=%u nav_source=%s nav_screen=%s nav_selected=%u nav_count=%u\n",
                    (unsigned long long)display.presented_ns,display.last_sequence,visible->scene,visible->moving,visible->input,(unsigned long long)visible->input_ns,visible->selected,visible->count,visible->row,visible->nav_source[0]?visible->nav_source:"none",visible->nav_screen[0]?visible->nav_screen:"none",visible->nav_selected,visible->nav_count);}
        }
        if (inputs[3].revents & POLLIN) {
            struct mp_battery_sample sample;
            while (read(inputs[3].fd, &sample, sizeof sample) == sizeof sample){
                struct timespec stamp;
                if (clock_gettime(CLOCK_BOOTTIME,&stamp)) continue;
                uint64_t now=(uint64_t)stamp.tv_sec*1000+stamp.tv_nsec/1000000;
                /* T131: power-bus errors during boot leave a Home that only looks working (no clock, codec or
                 * gauge): replace it with the hold screen at once and restart once the bus is quiet. Only a boot's
                 * own launcher acts on it, within the boot window. */
                if(!restart&&sample.boot_bus_error&&now<MP_BATTERY_BUS_BOOT_MS+10000){
                    if(display.game_active)mp1_display_close_game(&display);
                    mp_power_hold_bus(&display,inputs[3].fd,power_hold_finish);
                }
                unsigned battery_action=mp_battery_policy_update(&battery_policy,&sample,now,critical_percent);
                struct mp_battery_reading reading=sample.reading;
                if (battery_action & (MP_BATTERY_WARN|MP_BATTERY_SHUTDOWN))mp_display_idle_activity(&display_idle,now);
                if (battery_action & MP_BATTERY_WARN) {
                    mp_session_notify(session,MP_NOTIFICATION_WARNING,"Battery low. Connect the charger.");
                    mp_session_emit(session,"system.power.low",reading.level);
                }
                if (battery_action & MP_BATTERY_SHUTDOWN) {
                    reading.level=0;
                    if (!battery_poweroff_at) {
                        battery_poweroff_at=now+4000;
                        suspend_pending=0;
                        mp_session_notify(session,MP_NOTIFICATION_ALERT,"Battery empty. Shutting down.");
                        mp_session_emit(session,"system.power.shutdown",0);
                        mp_session_power_critical(session,mp_session_now_ms());
                    } else if (now>=battery_poweroff_at) {
                        mp_session_prepare_poweroff(session);
                        power_off();
                        battery_poweroff_at=now+4000;
                    }
                } else {
                    if(battery_poweroff_at&&!shutdown_pending)mp_session_power_end(session,0);
                    battery_poweroff_at=0;
                    battery_quit=0;
                    if (sample.online==0 && reading.state==MP_BATTERY_DISCHARGING && reading.level==0)
                        reading.level=1;
                }
                if(reading.level>=0&&(!battery_indicator.ready||reading.level!=battery_indicator.sample.level))mp_session_emit(session,"system.power.battery",reading.level);
                if(!battery_indicator.ready||reading.state!=battery_indicator.sample.state)mp_session_emit(session,"system.power.charging",reading.state==MP_BATTERY_CHARGING);
                mp_battery_indicator_update(&battery_indicator, reading, mp1_boot_ns() / 1000000);
            }
        }
        if (inputs[3].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            close(inputs[3].fd);
            inputs[3].fd = -1;
            mp_battery_indicator_update(&battery_indicator, (struct mp_battery_reading){-1, MP_BATTERY_UNKNOWN},
                              mp1_boot_ns() / 1000000);
        }
        if (inputs[4].revents & POLLIN) {
            struct mp_wifi_reading reading;
            while (read(inputs[4].fd, &reading, sizeof reading) == sizeof reading){
                if(reading.state!=wifi_indicator.wifi.reading.state){mp_session_emit(session,"system.wifi.state",reading.state);mp_session_emit(session,"system.wifi.connected",reading.state==MP_WIFI_CONNECTED);}
                mp_wifi_indicator_update(&wifi_indicator, reading, mp1_boot_ns() / 1000000);
                {
                    int ready = reading.state == MP_WIFI_CONNECTED && mp1_dev_network_ready();
                    if (ready != last_network_ready && !mp1_dev_network_link(ready))
                        last_network_ready = ready;
                }
            }
        }
        if (inputs[4].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            close(inputs[4].fd);
            inputs[4].fd = -1;
            mp_session_emit(session,"system.wifi.state",MP_WIFI_UNKNOWN);mp_session_emit(session,"system.wifi.connected",0);
            mp_wifi_indicator_update(&wifi_indicator, (struct mp_wifi_reading){.signal_dbm = MP_WIFI_NO_SIGNAL},
                           mp1_boot_ns() / 1000000);
            next_wifi_monitor = mp1_boot_ns() / 1000000 + 2000;
        }
        for (unsigned input_index = 0; input_index < 4; ++input_index) {
            if (input_index == 3 && !dev_polled) break;
            unsigned i=input_index==2?6:input_index==3?dev_slot:input_index;
            if (inputs[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                mp_direction_repeat_cancel(&navigation_repeat);mp_direction_repeat_cancel(&volume_repeat);
                if (i == 0) {
                    mp_session_primary_input(session,-1);
                    const struct input_event release = {.type=EV_KEY,.code=BTN_MODE};
                    (void)mp_session_input(session,&release);
                }
                close(inputs[i].fd);
                inputs[i].fd = -1;
                continue;
            }
            if (!(inputs[i].revents & POLLIN))
                continue;

            struct input_event event;
            while (read(inputs[i].fd, &event, sizeof event) == sizeof event) {
                if(event.type==EV_SYN&&event.code==SYN_DROPPED){
                    mp_direction_repeat_cancel(&navigation_repeat);mp_direction_repeat_cancel(&volume_repeat);mp_display_idle_lost(&display_idle,mp1_boot_ns()/1000000);
                }
                if (i == 6) {
                    if (event.type == EV_SYN && event.code == SYN_DROPPED) {
                        joystick_dropped = 1;
                        continue;
                    }
                    if (joystick_dropped) {
                        if (event.type == EV_SYN && event.code == SYN_REPORT) {
                            joystick_dropped = 0;
                            mp_session_sync_joystick(session);
                        }
                        continue;
                    }
                }
                if(event.type==EV_KEY&&mp_display_idle_input(&display_idle,event.code,event.value,mp1_boot_ns()/1000000)){
                    mp_direction_repeat_cancel(&navigation_repeat);mp_direction_repeat_cancel(&volume_repeat);redraw=1;continue;
                }
                if(event.type==EV_KEY && event.code==KEY_POWER) {
                    mp_direction_repeat_cancel(&navigation_repeat);
                    uint64_t now = mp_session_now_ms();
                    if (now < ignore_power_until || power_dialog || suspend_pending || shutdown_pending)
                        continue;
                    if (event.value == 1 && !power_down)
                        power_down = now;
                    else if (!event.value && power_down) {
                        if (now < power_down + power_hold_ms) {
                            if(!shutdown_pending&&!battery_poweroff_at){
                                suspend_pending=1;
                                mp_session_power_begin(session,MP_POWER_SLEEP,now);
                            }
                            power_down = 0;
                        }
                    }
                    continue;
                }
                if(event.type==EV_KEY&&mp_ui_controls_code(event.code)==BTN_SOUTH&&power_back_release){
                    if(!event.value)power_back_release=0;
                    continue;
                }
                if(event.type==EV_KEY&&(event.code==KEY_VOLUMEDOWN||event.code==KEY_VOLUMEUP)){
                    /* Over Home, apps, games and the power dialog alike; the session steps the volume. */
                    if(event.value==1)volume_keys_brightness=!power_dialog&&mp_session_mode_combo(session);
                    if(suspend_pending||shutdown_pending)mp_direction_repeat_cancel(&volume_repeat);
                    else (void)mp_direction_repeat_input(&volume_repeat,event.code,event.value,mp1_boot_ns()/1000000);
                    if(event.value==1&&!power_dialog){
                        mp_direction_repeat_cancel(&navigation_repeat);
                        if(!display.game_active&&!mp_session_presenting(session))mp_ui_performance_hint();
                    }
                    if(!volume_keys_brightness)(void)mp_session_input(session,&event);
                    else if(event.value==1){
                        int level=step_brightness(event.code==KEY_VOLUMEUP?1:-1,&brightness_maximum);
                        if(level>0){brightness_level=level;++brightness_serial;(void)apply_display_settings(&display);}
                    }
                    redraw=1;continue;
                }
                if(power_dialog){
                    if(!shutdown_pending&&event.type==EV_KEY&&event.value==1){
                        enum mp_ui_input_key key=mp_ui_controls_code(event.code)==BTN_EAST?MP_UI_KEY_ACCEPT:
                            event.code==BTN_NORTH?MP_UI_KEY_TOGGLE:
                            mp_ui_controls_code(event.code)==BTN_SOUTH?MP_UI_KEY_BACK:MP_UI_KEY_NONE;
                        enum mp_ui_dialog_action action=mp_ui_action_dialog_key(&power_options,key);
                        if(action==MP_UI_DIALOG_BACK){
                            power_dialog=0;
                            power_back_release=1;
                            power_message=NULL;
                            mp_session_capture_input(session,0);
                            (void)mp_session_system_modal(session,0);
                            redraw=1;
                        }else if(action!=MP_UI_DIALOG_NONE&&!battery_poweroff_at){
                            shutdown_pending=action;
                            mp_session_power_begin(session,MP_POWER_SHUTDOWN,mp_session_now_ms());
                            redraw=1;
                        }
                    }
                    continue;
                }
                if(event.type==EV_KEY&&event.value==1&&!display.game_active&&!mp_session_presenting(session)){mp_ui_performance_hint();}
                int preview_key=page==SETTINGS&&!mp_session_presenting(session)&&event.type==EV_KEY&&event.code==BTN_WEST&&mp_sv_choice_preview_action(&settings_view)!=MP_SV_NONE;
                if(mp_session_input_with_feedback(session,&event,!preview_key)){
                    mp_direction_repeat_cancel(&navigation_repeat);
                    redraw=1;continue;
                }
                if(event.type!=EV_KEY)continue;
                if (event.value==1 && launcher_shortcut(event.code, &page, mp1_boot_ns()/1000000)) {
                    mp_direction_repeat_cancel(&navigation_repeat);
                    if(confirm_until)(void)settings_cancel_preview();
                    redraw = 1;
                    continue;
                }
                if(ui_debug&&(event.code==BTN_TL2||event.code==BTN_TR2)){
                    mp_home_debug_modifier(&home_view,event.code==BTN_TL2?MP_HOME_MOD_TOP:MP_HOME_MOD_BOTTOM,event.value!=0);
                    report_fonts(&home_view,font_mask(&home_view,&battery_indicator,&clock_indicator));continue;
                }
                if(direction_code(event.code)){
                    uint64_t now=mp1_boot_ns()/1000000;
                    if(mp_direction_repeat_input(&navigation_repeat,event.code,event.value,now)){
                        if(launcher_direction(page,&home_view,event.code,now,development))redraw=1;
                        else mp_direction_repeat_cancel(&navigation_repeat);
                    }
                    continue;
                }
                if(event.value!=1)continue;
                event.code=(unsigned short)mp_ui_controls_code(event.code);
                mp_direction_repeat_cancel(&navigation_repeat);
                if(ui_debug&&page==HOME&&(event.code==BTN_NORTH||event.code==BTN_WEST||event.code==BTN_TL||event.code==BTN_TR)){
                    unsigned visible=font_mask(&home_view,&battery_indicator,&clock_indicator);
                    if(event.code==BTN_TL||event.code==BTN_TR){if(mp_home_debug_cycle(&home_view,event.code==BTN_TL?-1:1,visible))redraw=1;}
                    else if(mp_home_debug_adjust(&home_view,event.code==BTN_NORTH?1:-1))redraw=1;
                    report_fonts(&home_view,font_mask(&home_view,&battery_indicator,&clock_indicator));
                    continue;
                }
                if(page==HOME&&event.code==BTN_TR2&&mp_home_preview_offered(&home_preview)){
                    /* T127: R2 starts the offered preview video, or stops and frees the playing one. */
                    (void)mp_home_preview_toggle(&home_preview,session);
                    redraw=1;continue;
                }
                if(page==HOME){
                    int handled=1;enum mp_home_key key=MP_HOME_BACK;
                    if(event.code==KEY_LEFT)key=MP_HOME_LEFT;
                    else if(event.code==KEY_RIGHT)key=MP_HOME_RIGHT;
                    else if(event.code==KEY_UP)key=MP_HOME_UP;
                    else if(event.code==KEY_DOWN)key=MP_HOME_DOWN;
                    else if(event.code==BTN_SOUTH)key=MP_HOME_BACK;
                    else if(event.code==BTN_EAST)key=MP_HOME_SELECT;
                    else handled=0;
                    if(handled){
                        enum mp_home_action action=mp_home_view_key(&home_view,&active_home_layout,key,mp1_boot_ns()/1000000);
                        if(action==MP_HOME_OPEN_POWER){
                            power_message=NULL;
                            open_power_dialog(&power_dialog,&redraw);
                        }else if(!launch_library_game(action)){
                            page=destination(action);
                        }
                        redraw=1;continue;
                    }
                }
                if(page==SETTINGS){
                    enum mp_sv_key key;
                    if(event.code==BTN_SOUTH)key=MP_SV_BACK;
                    else if(event.code==BTN_EAST)key=MP_SV_ACCEPT;
                    else if(event.code==BTN_WEST)key=MP_SV_INFO;
                    else continue;
                    struct mp_sv_event action=mp_sv_key(&settings_view,&settings_snapshot,key,mp1_boot_ns()/1000000);
                    if(action.action==MP_SV_EXIT)page=HOME;
                    else if(action.action==MP_SV_POWER_MENU){power_message=NULL;open_power_dialog(&power_dialog,&redraw);}
                    else if(action.action==MP_SV_OPEN_APPS){apps_parent=SETTINGS;page=APPS;}
                    else settings_change(action);
                    next_network_status=0;
                    redraw=1;continue;
                }
                if (event.code == BTN_SOUTH) {
                    if(page==APPS&&!mp_session_apps_key(session,&apps_selected,0,0,-1)){redraw=1;continue;}
                    if(confirm_until)(void)settings_cancel_preview();
                    page = page == GAME ? game_parent : page==APPS?apps_parent:(page==DISPLAY || page==NETWORK)?SETTINGS:HOME;
                } else if (event.code == BTN_EAST) {
                    if (page == APPS) {
                        if(mp_session_apps_key(session,&apps_selected,0,0,1))page=apps_parent;
                    } else if (page == NETWORK && network.available) {
                        int status = network_selected ? network.ssh : network.wifi;
                        if (mp1_dev_network_set(network_selected != 0, !status))
                            mp_session_notify(session, MP_NOTIFICATION_WARNING, "Network controls unavailable.");
                        next_network_status = 0;
                        last_network_ready = -1;
                    } else if (page == LIBRARY) {
                        game_parent = LIBRARY; page = GAME;
                    } else if (page == DISPLAY) {
                        if (confirm_until){
                            confirm_until = 0;
                            mp_settings_set(settings,MP_SETTING_REFRESH,120);
                        }else if (display.mode.clock == 99000){
                            if(!mp1_display_set_refresh(&display,60))mp_settings_set(settings,MP_SETTING_REFRESH,60);
                        }
                        else if (!mp1_display_set_refresh(&display, 120)){
                            preview_previous=60;confirm_until = seconds() + 8;}

                    }
                } else {
                    continue;
                }
                redraw = 1;
            }
        }
        /* Drain physical releases before taking a due repeat at the same time. */
        if(power_dialog||suspend_pending||shutdown_pending||mp_session_presenting(session)||mp_session_switcher(session))
            mp_direction_repeat_cancel(&navigation_repeat);
        if(suspend_pending||shutdown_pending)mp_direction_repeat_cancel(&volume_repeat);
        unsigned volume_step=mp_direction_repeat_take(&volume_repeat,mp1_boot_ns()/1000000);
        if(volume_step&&volume_keys_brightness){
            int level=step_brightness(volume_step==KEY_VOLUMEUP?1:-1,&brightness_maximum);
            if(level>0){brightness_level=level;++brightness_serial;(void)apply_display_settings(&display);}
            redraw=1;
        }else if(volume_step){
            const struct input_event step={.type=EV_KEY,.code=(unsigned short)volume_step,.value=1};
            (void)mp_session_input(session,&step);
            redraw=1;
        }
        unsigned repeated=mp_direction_repeat_take(&navigation_repeat,mp1_boot_ns()/1000000);
        if(repeated){
            int handled=launcher_direction(page,&home_view,repeated,mp1_boot_ns()/1000000,development);
            if(handled)mp_session_navigation_repeat(session);

            redraw|=handled;
        }
    }
}
