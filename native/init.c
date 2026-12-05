// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <fcntl.h>
#if MINPOCKET_TEST_LINUX_SD_SPEED
#include <errno.h>
#include <glob.h>
#endif
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>

#include <xf86drm.h>
#include <xf86drmMode.h>

#include "display.h"
#include "preview-font.h"
#if MINPOCKET_REMOTE
#include "storage.h"
static FILE *report;
#endif

static struct fb_var_screeninfo mode;
static struct fb_fix_screeninfo layout;
static unsigned char *pixels;

static long microseconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_BOOTTIME, &now);
    return now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

static long milliseconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_BOOTTIME, &now);
    return now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static uint32_t shade_value(unsigned shade)
{
    return ((shade >> (8 - mode.red.length)) << mode.red.offset) |
           ((shade >> (8 - mode.green.length)) << mode.green.offset) |
           ((shade >> (8 - mode.blue.length)) << mode.blue.offset);
}

static void pixel(unsigned x, unsigned y, unsigned shade)
{
    unsigned bytes = mode.bits_per_pixel / 8;
    uint32_t value = shade_value(shade);
    /* The panel scans portrait rows in reverse logical X order. */
    size_t position = (mode.yres - 1 - x + mode.yoffset) * (size_t)layout.line_length +
                      (y + mode.xoffset) * bytes;
    memcpy(pixels + position, &value, bytes);
}

static void clear_framebuffer(unsigned shade)
{
#if MINPOCKET_TEST_PIXEL_CLEAR
    for (unsigned y = 0; y < 720; ++y)
        for (unsigned x = 0; x < 960; ++x)
            pixel(x, y, shade);
#else
    /* The validated MP1 mode has 720 visible pixels per memory row. */
    uint32_t row[720];
    unsigned bytes = mode.bits_per_pixel / 8;
    size_t row_bytes = mode.xres * bytes;
    uint32_t value = shade_value(shade);
    if (bytes == 2)
        value = (uint32_t)(uint16_t)value | ((uint32_t)(uint16_t)value << 16);
    for (size_t i = 0; i < row_bytes / sizeof(row[0]); ++i)
        row[i] = value;

    unsigned char *dest = pixels + mode.yoffset * (size_t)layout.line_length +
                          mode.xoffset * bytes;
    for (unsigned i = 0; i < mode.yres; ++i)
        memcpy(dest + i * (size_t)layout.line_length, row, row_bytes);
#endif
}

static void line(unsigned y, const char *text, unsigned shade)
{
#if MINPOCKET_REMOTE
    if (report)
        fprintf(report, "%s\n", text);
#endif
    unsigned left = (960 - strlen(text) * 16) / 2;
    for (unsigned i = 0; text[i]; ++i)
        for (unsigned row = 0; row < 16; ++row)
            for (unsigned col = 0; col < 8; ++col)
                for (unsigned dy = 0; dy < 2; ++dy)
                    for (unsigned dx = 0; dx < 2; ++dx)
                        pixel(left + i * 16 + col * 2 + dx, y + row * 2 + dy,
                              preview_font[(unsigned char)text[i] * 16 + row] &
                              (128 >> col) ? shade : 20);
}

#if MINPOCKET_TEST_LINUX_SD_SPEED
static void sd_uhs_test(void)
{
    const char *host_path = "/sys/bus/platform/devices/fe2b0000.mmc/mmc_host/";
    const size_t bytes = 3 * 1024 * 1024;
    const off_t offset = 16 * 1024 * 1024;
    glob_t matches = {0};
    char pattern[160], path[64], text[60];
    int found = 0;

    snprintf(pattern, sizeof pattern, "%smmc*/mmc*:*/block/mmcblk*", host_path);
    for (unsigned attempt = 0; attempt < 40; ++attempt) {
        if (glob(pattern, 0, NULL, &matches) == 0) {
            found = 1;
            break;
        }
        globfree(&matches);
        usleep(25000);
    }
    if (!found) {
        line(74, "Linux SD test: card unavailable", 255);
        return;
    }

    const char *match = matches.gl_pathv[0];
    unsigned host;
    if (matches.gl_pathc != 1 || sscanf(match + strlen(host_path), "mmc%u/", &host) != 1) {
        globfree(&matches);
        line(74, "Linux SD test: unexpected device", 255);
        return;
    }
    snprintf(path, sizeof path, "/dev/%.31s", strrchr(match, '/') + 1);
    globfree(&matches);

    /* The block device can appear in sysfs before devtmpfs creates its node. */
    int fd, open_error;
    for (unsigned attempt = 0; ; ++attempt) {
        fd = open(path, O_RDONLY | O_DIRECT | O_CLOEXEC);
        if (fd >= 0)
            break;
        open_error = errno;
        if (attempt == 40 || (open_error != ENOENT && open_error != ENODEV &&
                              open_error != ENXIO && open_error != EINTR)) {
            snprintf(text, sizeof text, "Linux SD test: open failed (errno %d)", open_error);
            line(74, text, 255);
            return;
        }
        usleep(25000);
    }

    void *buffer;
    if (posix_memalign(&buffer, 4096, bytes)) {
        close(fd);
        line(74, "Linux SD test: buffer allocation failed", 255);
        return;
    }
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    ssize_t count = pread(fd, buffer, bytes, offset);
    clock_gettime(CLOCK_MONOTONIC, &end);
    close(fd);
    int valid = count == (ssize_t)bytes && !memcmp(buffer, "\xd0\x0d\xfe\xed", 4);
    free(buffer);
    int64_t elapsed = (end.tv_sec - start.tv_sec) * 1000000000LL + end.tv_nsec - start.tv_nsec;
    if (!valid || elapsed <= 0) {
        line(74, "Linux SD test: payload read failed", 255);
        return;
    }

    mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);
    snprintf(path, sizeof path, "/sys/kernel/debug/mmc%u/ios", host);
    FILE *ios = fopen(path, "r");
    unsigned clock = 0, actual_clock = 0, width = 0;
    char mode[32] = "";
    if (ios) {
        char row[96];
        while (fgets(row, sizeof row, ios)) {
            if (sscanf(row, "clock: %u", &clock) == 1 ||
                sscanf(row, "actual clock: %u", &actual_clock) == 1 ||
                sscanf(row, "bus width: %*u (%u bits)", &width) == 1)
                continue;
            sscanf(row, "timing spec: %*u (%31[^)])", mode);
        }
        fclose(ios);
    }
    unsigned tenths = 30000000000ULL / (uint64_t)elapsed;
    unsigned mhz = (actual_clock ? actual_clock : clock) / 1000000;
    const char *label = !strncmp(mode, "sd uhs ", 7) ? mode + 7 : mode;
    if (mhz && width && mode[0])
        snprintf(text, sizeof text, "Linux %.10s %u MHz %u-bit %u.%u MiB/s",
                 label, mhz, width, tenths / 10, tenths % 10);
    else
        snprintf(text, sizeof text, "Linux SD %u.%u MiB/s / link info unavailable",
                 tenths / 10, tenths % 10);
    line(74, text, 255);
}
#endif

#if MINPOCKET_TEST_DIRECT_DRM
static struct mp1_display display;

static int display_open(void)
{
    if (mp1_display_open(&display))
        return -1;

    pixels = (unsigned char *)display.front.pixels;
    mode.xres = MP1_HEIGHT;
    mode.yres = MP1_WIDTH;
    mode.bits_per_pixel = 32;
    mode.red = (struct fb_bitfield){ .offset = 16, .length = 8 };
    mode.green = (struct fb_bitfield){ .offset = 8, .length = 8 };
    mode.blue.length = 8;
    layout.line_length = display.front.pitch;
    layout.smem_len = display.front.size;
    return 0;
}
#else
static int display_open(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &mode) ||
        ioctl(fd, FBIOGET_FSCREENINFO, &layout) ||
        mode.xres != 720 || mode.yres != 960 ||
        (mode.bits_per_pixel != 16 && mode.bits_per_pixel != 32) ||
        mode.red.length > 8 || mode.green.length > 8 || mode.blue.length > 8 ||
        (mode.xoffset + 720) * (mode.bits_per_pixel / 8) > layout.line_length ||
        (mode.yoffset + 960ULL) * layout.line_length > layout.smem_len) {
        close(fd);
        return -1;
    }
    pixels = mmap(NULL, layout.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return pixels == MAP_FAILED ? -1 : 0;
}

#endif

static void boot_timings(void)
{
    char command_line[512], text[60];
    FILE *file = fopen("/proc/cmdline", "r");
    if (!file)
        return;
    int have_command_line = fgets(command_line, sizeof command_line, file) != NULL;
    fclose(file);
    if (!have_command_line)
        return;

    const char *sd = strstr(command_line, "minpocket.sd_ms=");
    const char *ready = strstr(command_line, "minpocket.ready_ms=");
    unsigned long sd_ms, ready_ms;
    if (!sd || !ready || sscanf(sd, "minpocket.sd_ms=%lu", &sd_ms) != 1 ||
        sscanf(ready, "minpocket.ready_ms=%lu", &ready_ms) != 1)
        return;

    file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,handoff-ms", "rb");
    if (!file)
        return;
    uint32_t stamp;
    int have_stamp = fread(&stamp, sizeof stamp, 1, file) == 1;
    fclose(file);
    unsigned long handoff_ms = have_stamp ? ntohl(stamp) : 0;
    if (handoff_ms >= ready_ms && handoff_ms != 0)
        snprintf(text, sizeof text, "SD init/read %lu ms / ready to handoff %lu ms",
                 sd_ms, handoff_ms - ready_ms);
    else
        snprintf(text, sizeof text, "SD init/read %lu ms / handoff unavailable", sd_ms);
    line(154, text, 200);
}

static int wait_for_panel_refresh(void)
{
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return 0;
    drmModeRes *resources = drmModeGetResources(fd);
    int refreshed = 0;

    if (resources) {
        for (int i = 0; i < resources->count_connectors && !refreshed; ++i) {
            drmModeConnector *connector = drmModeGetConnectorCurrent(fd, resources->connectors[i]);
            if (!connector)
                continue;
            if (connector->connector_type == DRM_MODE_CONNECTOR_DSI &&
                connector->connection == DRM_MODE_CONNECTED && connector->encoder_id) {
                drmModeEncoder *encoder = drmModeGetEncoder(fd, connector->encoder_id);
                if (encoder) {
                    for (int index = 0; index < resources->count_crtcs; ++index) {
                        if (resources->crtcs[index] != encoder->crtc_id)
                            continue;
                        drmVBlank wait = {0};
                        wait.request.type = DRM_VBLANK_RELATIVE |
                            (index << DRM_VBLANK_HIGH_CRTC_SHIFT);
                        wait.request.sequence = 1;
                        refreshed = drmWaitVBlank(fd, &wait) == 0;
                        break;
                    }
                    drmModeFreeEncoder(encoder);
                }
            }
            drmModeFreeConnector(connector);
        }
        drmModeFreeResources(resources);
    }
    close(fd);
    return refreshed;
}

static int dmc_profile(void)
{
    uint32_t times[5];
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,dmc-profile", "rb");
    if (!file)
        return 0;
    int complete = fread(times, sizeof times, 1, file) == 1;
    fclose(file);
    if (!complete || !times[3])
        return 0;
    for (unsigned i = 0; i < 5; ++i)
        times[i] = ntohl(times[i]);

#if MINPOCKET_REMOTE
    if (report)
        fprintf(report, "U-Boot DMC us lookup=%u select=%u bind=%u probe=%u info=%u\n",
                times[0], times[1], times[2], times[3], times[4]);
#endif
#if MINPOCKET_TEST_FIRST_FRAME
    return 1;
#else
    char text[60];
    snprintf(text, sizeof text, "DMC DT lookup %u.%03u / driver select %u.%03u ms",
             times[0] / 1000, times[0] % 1000, times[1] / 1000, times[1] % 1000);
    line(468, text, 200);
    snprintf(text, sizeof text, "DMC device bind %u.%03u ms",
             times[2] / 1000, times[2] % 1000);
    line(502, text, 200);
    snprintf(text, sizeof text, "RAM probe %u.%03u / get info %u.%03u ms",
             times[3] / 1000, times[3] % 1000, times[4] / 1000, times[4] % 1000);
    line(570, text, 200);
    return 1;
#endif
}

#if MINPOCKET_REMOTE
struct boot_call_sample {
    uint32_t duration_us;
    char name[32];
};

static void report_boot_calls(const char *label, const struct boot_call_sample *calls, unsigned count)
{
    for (unsigned i = 0; i < count && calls[i].duration_us; ++i)
        fprintf(report, "%s %u us %.32s\n", label, ntohl(calls[i].duration_us), calls[i].name);
}

static void io_domain_profile(void)
{
    static const char *const names[] = {
        NULL, "pmuio2", "vccio1", NULL, "vccio3", "vccio4", "vccio5", "vccio6", "vccio7"
    };
    uint32_t rails[sizeof names / sizeof names[0]][5];
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,io-domains", "rb");
    if (!file)
        return;
    int complete = fread(rails, sizeof rails, 1, file) == 1;
    fclose(file);
    if (!complete)
        return;

    for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
        uint32_t *rail = rails[i];
        if (names[i] && (rail[0] || rail[1] || rail[2] || rail[3] || rail[4]))
            fprintf(report, "U-Boot IO rail %s us lookup=%u autoset=%u read=%u write=%u microvolts=%d\n",
                    names[i], ntohl(rail[0]), ntohl(rail[1]), ntohl(rail[2]), ntohl(rail[3]),
                    (int32_t)ntohl(rail[4]));
    }
}

static void relocated_dm_profile(void)
{
    struct {
        uint32_t times[6];
        struct boot_call_sample probes[8];
    } dm;
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,relocated-dm", "rb");
    if (!file)
        return;
    int complete = fread(&dm, sizeof dm, 1, file) == 1;
    fclose(file);
    if (!complete || !dm.times[0])
        return;
    for (unsigned i = 0; i < 6; ++i)
        dm.times[i] = ntohl(dm.times[i]);
    fprintf(report, "U-Boot relocated DM us bind_tree=%u root=%u bind_platform=%u bind_other=%u event=%u autoprobe=%u\n",
            dm.times[0], dm.times[1], dm.times[2], dm.times[3], dm.times[4], dm.times[5]);
    report_boot_calls("U-Boot relocated DM probe (inclusive)", dm.probes, 8);
    io_domain_profile();
}

static void relocated_profile(void)
{
    if (!report)
        return;

    uint32_t phases[7];
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,relocated-phases", "rb");
    if (!file)
        return;
    int complete = fread(phases, sizeof phases, 1, file) == 1;
    fclose(file);
    if (!complete || !phases[6])
        return;
    for (unsigned i = 0; i < 7; ++i)
        phases[i] = ntohl(phases[i]);
    fprintf(report, "U-Boot relocated us board_init=%u main_dispatch=%u preboot=%u bootdelay=%u autoboot=%u script_to_sd=%u timed_initcalls=%u\n",
            phases[0], phases[1], phases[2], phases[3], phases[4], phases[5], phases[6]);

    struct boot_call_sample calls[8];
    file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,relocated-calls", "rb");
    if (!file)
        return;
    complete = fread(calls, sizeof calls, 1, file) == 1;
    fclose(file);
    if (complete)
        report_boot_calls("U-Boot relocated call", calls, 8);
    relocated_dm_profile();
}
#endif

static int sd_link_profile(uint32_t read_us, int compact)
{
    struct {
        uint32_t clock_hz;
        uint32_t width;
        uint32_t bytes;
        char mode[32];
    } link;
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,sd-link", "rb");
    if (!file)
        return 0;
    int complete = fread(&link, sizeof link, 1, file) == 1;
    fclose(file);
    if (!complete || !link.clock_hz || !link.width || !link.bytes || !read_us)
        return 0;

    uint32_t clock = ntohl(link.clock_hz) / 100000;
    unsigned long long speed = ntohl(link.bytes) * 10000000ULL / (read_us * 1048576ULL);
#if MINPOCKET_REMOTE
    if (report)
        fprintf(report, "U-Boot SD payload bytes %u\n", ntohl(link.bytes));
#endif
    char text[60];
    if (!compact) {
        snprintf(text, sizeof text, "SD mode %.31s / %u-bit", link.mode, ntohl(link.width));
        line(514, text, 200);
    }
    snprintf(text, sizeof text, "SD clock %u.%u MHz / read %llu.%llu MiB/s",
             clock / 10, clock % 10, speed / 10, speed % 10);
    line(compact ? 414 : 674, text, 200);
    return 1;
}

static int handoff_profile(int compact)
{
    uint32_t times[7];
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,handoff-profile", "rb");
    if (!file)
        return 0;
    int complete = fread(times, sizeof times, 1, file) == 1;
    fclose(file);
    if (!complete || !times[2])
        return 0;
    for (unsigned i = 0; i < 7; ++i)
        times[i] = ntohl(times[i]);

#if MINPOCKET_REMOTE
    if (report) {
        uint64_t measured = (uint64_t)times[3] + times[5] + times[6];
        fprintf(report, "U-Boot SD us init=%u payload_read=%u\n", times[0], times[1]);
        fprintf(report, "U-Boot handoff us fit_lookup=%u verify=%u decompress=%u linux_prep=%u other=%u total=%u\n",
                times[3] >= times[4] ? times[3] - times[4] : 0,
                times[4], times[5], times[6],
                measured <= times[2] ? times[2] - (uint32_t)measured : 0, times[2]);
    }
#endif

    if (compact) {
#if MINPOCKET_TEST_SHA256_CE && !MINPOCKET_PROFILE_DRIVERS
        char text[60];
        snprintf(text, sizeof text, "FIT lookup %u ms / SHA-256 %u ms",
                 (times[3] >= times[4] ? times[3] - times[4] : 0) / 1000, times[4] / 1000);
        line(594, text, 200);
        snprintf(text, sizeof text, "LZ4 unpack %u ms / Linux prep %u ms",
                 times[5] / 1000, times[6] / 1000);
        line(630, text, 200);
        snprintf(text, sizeof text, "SD init %u ms / payload read %u ms",
                 times[0] / 1000, times[1] / 1000);
        line(666, text, 200);
#endif
        return sd_link_profile(times[1], 1);
    }

    uint32_t init = times[0], read = times[1], total = times[2];
    uint32_t fit = times[3], verify = times[4], decompress = times[5], prep = times[6];
    uint64_t measured = (uint64_t)fit + decompress + prep;
    char text[60];

    snprintf(text, sizeof text, "SD init %u ms / payload read %u ms", init / 1000, read / 1000);
    line(474, text, 200);
    if (!sd_link_profile(read, 0)) {
        snprintf(text, sizeof text, "Ready to handoff %u ms", total / 1000);
        line(514, text, 200);
    }
    snprintf(text, sizeof text, "FIT find+verify %u ms (verify %u ms)", fit / 1000, verify / 1000);
    line(554, text, 200);
    snprintf(text, sizeof text, "Kernel decompress %u ms / Linux prep %u ms",
             decompress / 1000, prep / 1000);
    line(594, text, 200);
    if (measured <= total) {
        snprintf(text, sizeof text, "Other handoff work %u ms", (unsigned)(total - measured) / 1000);
        line(634, text, 200);
    }
    return 1;
}

#if MINPOCKET_PROFILE_LINUX
#if MINPOCKET_PROFILE_DRIVERS
static void driver_profile(void)
{
    unsigned long long usecs[5];
    char names[5][48];
    FILE *file = fopen("/proc/minpocket_driver_profile", "r");
    unsigned count = 0;
    if (file) {
        while (count < 5 &&
               fscanf(file, "%llu %47s", &usecs[count], names[count]) == 2)
            ++count;
        fclose(file);
    }
    if (count != 5) {
        line(558, "Linux driver profile unavailable", 255);
        return;
    }

    char text[60];
    snprintf(text, sizeof text, "DRM bind %u ms / fb client %u ms",
             (unsigned)(usecs[0] / 1000), (unsigned)(usecs[1] / 1000));
    line(558, text, 200);
    snprintf(text, sizeof text, "DSI pre-enable %u ms", (unsigned)(usecs[2] / 1000));
    line(594, text, 200);
    snprintf(text, sizeof text, "I2C adapter %.30s %u ms", names[3], (unsigned)(usecs[3] / 1000));
    line(630, text, 200);
    snprintf(text, sizeof text, "I2C client %.32s %u ms", names[4], (unsigned)(usecs[4] / 1000));
    line(666, text, 200);
}
#endif

static int kernel_profile(long init_ms)
{
    unsigned long long core, setup, calls, rootfs, panel_start, panel_end;
    FILE *file = fopen("/proc/minpocket_boot_profile", "r");
    if (!file) {
        line(74, "Linux profile file unavailable", 255);
        return 0;
    }
    if (fscanf(file, "%llu %llu %llu %llu %llu %llu",
               &core, &setup, &calls, &rootfs, &panel_start, &panel_end) != 6) {
        fclose(file);
        line(74, "Linux profile could not be read", 255);
        return 0;
    }

    char text[60];
    if (core <= setup && setup <= calls && calls <= rootfs &&
        rootfs && rootfs / 1000000 <= (unsigned long)init_ms) {
        snprintf(text, sizeof text, "Linux core %llu ms / pre-driver %llu ms",
                 core / 1000000, (setup - core) / 1000000);
        line(450, text, 200);
        snprintf(text, sizeof text, "Setup %u / to rootfs %u / tail %u ms",
                 (unsigned)((calls - setup) / 1000000), (unsigned)((rootfs - calls) / 1000000),
                 (unsigned)(init_ms - rootfs / 1000000));
        line(486, text, 200);
    } else {
        line(450, "Linux phase timestamps unavailable", 255);
    }
    if (panel_end && panel_end >= panel_start) {
        snprintf(text, sizeof text, "Panel prep %llu ms / start %llu ms",
                 (panel_end - panel_start) / 1000000, panel_start / 1000000);
        line(522, text, 200);
    }
#if MINPOCKET_PROFILE_DRIVERS
    driver_profile();
#else
    char name[128];
    unsigned long long usecs;
    unsigned rows = MINPOCKET_TEST_SHA256_CE ? 1 : 4;
    for (unsigned i = 0; i < rows && fscanf(file, "%127s %llu", name, &usecs) == 2; ++i) {
        snprintf(text, sizeof text, "%.36s %llu ms", name, usecs / 1000);
        line(558 + 36 * i, text, 200);
    }
#endif
    fclose(file);
    return 1;
}
#endif

static void board_profile(int compact)
{
    struct {
        uint32_t duration_us;
        char name[32];
    } profile[6];
    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,board-profile", "rb");
    if (!file)
        return;
    int complete = fread(profile, sizeof profile, 1, file) == 1;
    fclose(file);
    if (!complete || !profile[0].duration_us) {
        line(434, "Board call timing unavailable", 200);
        return;
    }
    int have_dmc = !compact && dmc_profile();
    unsigned rows = compact ? 1 : 6;
    for (unsigned i = 0; i < rows; ++i) {
        if (!profile[i].duration_us || (have_dmc && (i == 1 || i == 2 || i == 4)))
            continue;
        uint32_t us = ntohl(profile[i].duration_us);
        char text[60];
        snprintf(text, sizeof text, "%s %.31s %u.%03u ms",
                 i < 3 ? "DM" : profile[i].name[0] == '/' ? "Bind" : "Serial",
                 profile[i].name, us / 1000, us % 1000);
        line(434 + i * 34, text, 200);
    }
    if (compact)
        return;

    file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,extended-scan", "rb");
    if (!file)
        return;
    uint32_t scan[4];
    complete = fread(scan, sizeof scan, 1, file) == 1;
    fclose(file);
    if (complete && scan[1]) {
        uint32_t us = ntohl(scan[1]);
        char text[60];
        snprintf(text, sizeof text, "%s / post-reloc scan %u.%03u ms",
                 ntohl(scan[0]) == 2 ? "Late pinctrl" : ntohl(scan[0]) ? "Deferred" : "Control",
                 us / 1000, us % 1000);
        line(642, text, 200);
        us = ntohl(scan[3]);
        snprintf(text, sizeof text, "%s serial / post-reloc %u.%03u ms",
                 ntohl(scan[2]) ? "Late" : "Early", us / 1000, us % 1000);
        line(676, text, 200);
    }
}

static void display_timing(long init_ms, long frame_ms, long clear_us, long commit_us)
{
    int refreshed = wait_for_panel_refresh();
    uint64_t now, rate;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r" (now));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r" (rate));
    long linux_ms = milliseconds();

#if MINPOCKET_REMOTE
    report = fopen("/trial-report", "w+");
    if (report) {
        fprintf(report, "Init %ld ms / frame written %ld ms\n", init_ms, frame_ms);
        fprintf(report, "Framebuffer clear (%s) %ld us\n",
                MINPOCKET_TEST_PIXEL_CLEAR ? "pixels" : "rows", clear_us);
        if (commit_us)
            fprintf(report, "Direct DRM first modeset %ld us\n", commit_us);
        boot_timings();
        relocated_profile();
    }
#if MINPOCKET_TEST_FIRST_FRAME
    if (refreshed) {
        int fd = open("/proc/minpocket_first_refresh", O_WRONLY | O_CLOEXEC);
        int started = fd >= 0 && write(fd, "1", 1) == 1;
        if (fd >= 0)
            close(fd);
        if (report)
            fprintf(report, "Post-refresh device trigger %s\n", started ? "sent" : "failed");
    }
    dmc_profile();
#endif
#else
    (void)init_ms;
    (void)frame_ms;
    (void)clear_us;
    (void)commit_us;
#endif
    char text[60];
    if (refreshed)
        snprintf(text, sizeof text, "Linux to display refresh %ld ms", linux_ms);
    else
        snprintf(text, sizeof text, "Display refresh timing unavailable");
    line(214, text, 200);

    FILE *file = fopen("/sys/firmware/devicetree/base/chosen/minpocket,boot-counter", "rb");
    if (!file)
        return;
    uint32_t samples[12];
    int complete = fread(samples, sizeof samples, 1, file) == 1;
    fclose(file);
    if (!complete)
        return;
    uint64_t entry = ((uint64_t)ntohl(samples[0]) << 32) | ntohl(samples[1]);
    uint64_t handoff = ((uint64_t)ntohl(samples[2]) << 32) | ntohl(samples[3]);
    uint64_t boot_rate = ((uint64_t)ntohl(samples[4]) << 32) | ntohl(samples[5]);

    uint64_t reloc_start = ((uint64_t)ntohl(samples[6]) << 32) | ntohl(samples[7]);
    uint64_t reloc_done = ((uint64_t)ntohl(samples[8]) << 32) | ntohl(samples[9]);
    uint64_t sd_start = ((uint64_t)ntohl(samples[10]) << 32) | ntohl(samples[11]);
    if (rate && rate == boot_rate && entry && entry <= reloc_start &&
        reloc_start <= reloc_done && reloc_done <= sd_start &&
        sd_start <= handoff && handoff - entry <= rate * 60) {
        snprintf(text, sizeof text, "Board init %lu ms / relocation %lu ms",
                 (unsigned long)((reloc_start - entry) * 1000 / rate),
                 (unsigned long)((reloc_done - reloc_start) * 1000 / rate));
        line(334, text, 200);
        snprintf(text, sizeof text, "Relocated startup to SD %lu ms",
                 (unsigned long)((sd_start - reloc_done) * 1000 / rate));
        line(374, text, 200);
    } else {
        line(334, "U-Boot phase timing unavailable", 200);
    }

    if (refreshed && rate && rate == boot_rate && entry && entry <= handoff &&
        handoff <= now && now - entry <= rate * 60) {
#if MINPOCKET_REMOTE
        if (report)
            fprintf(report, "U-Boot handoff counter ticks handoff=%llu refresh=%llu rate=%llu linux_refresh_ms=%ld\n",
                    (unsigned long long)handoff, (unsigned long long)now,
                    (unsigned long long)rate, linux_ms);
#endif
        long after_handoff = (now - handoff) * 1000 / rate;
        if (labs(after_handoff - linux_ms) <= 250) {
            unsigned long early_ms = (handoff - entry) * 1000 / rate;
            unsigned long total_ms = (now - entry) * 1000 / rate;
            snprintf(text, sizeof text, "U-Boot entry to handoff %lu ms", early_ms);
            line(254, text, 200);
            snprintf(text, sizeof text, "U-Boot entry to refresh %lu ms", total_ms);
            line(294, text, 255);
            return;
        }
    }
    line(254, "Cross-stage timing unavailable", 200);
}

#if MINPOCKET_REMOTE
static void finish_trial(void)
{
    if (report) {
        FILE *args = fopen("/proc/cmdline", "r");
        char text[1024];
        if (args) {
            if (fgets(text, sizeof text, args))
                fprintf(report, "\nKernel command line\n%s", text);
            fclose(args);
        }

        FILE *profile = fopen("/proc/minpocket_boot_profile", "r");
        if (profile) {
            fputs("\nLinux startup profile (phase timestamps in ns, durations in us)\n", report);
            while (fgets(text, sizeof text, profile))
                fputs(text, report);
            fclose(profile);
        }

        fputs("\nKernel log\n", report);
        int kmsg = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (kmsg >= 0) {
            char record[8192];
            ssize_t bytes;
            while (ftell(report) < 512 * 1024 &&
                   (bytes = read(kmsg, record, sizeof record)) > 0)
                fwrite(record, 1, bytes, report);
            close(kmsg);
        }

    }
    int saved = minpocket_save_report(report) == 0;
    if (report) {
        fclose(report);
        report = NULL;
    }
    if (pixels && pixels != MAP_FAILED)
        line(706 - 32, saved ? "Report saved / returning to maintenance"
                             : "Report save failed / returning to maintenance", 255);
    sleep(1);
    reboot(RB_AUTOBOOT);
}
#endif

int main(void)
{
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    long init_ms = milliseconds();
    struct pollfd inputs[32];
    nfds_t count = 0;
    long scan_again = 0, power_down = 0;
    int displayed = 0;

    for (;;) {
        long now = milliseconds();
        if (now >= scan_again) {
            for (nfds_t i = 0; i < count; ++i)
                close(inputs[i].fd);
            count = 0;
            for (unsigned i = 0; i < 32; ++i) {
                char path[32];
                snprintf(path, sizeof path, "/dev/input/event%u", i);
                int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                if (fd >= 0)
                    inputs[count++] = (struct pollfd){.fd = fd, .events = POLLIN};
            }
            scan_again = now + 1000;
        }
        if (!displayed && display_open() == 0) {
            long clear_start = microseconds();
            clear_framebuffer(20);
            long clear_us = microseconds() - clear_start;
            boot_timings();
            char timing[60];
            long frame_ms = milliseconds();
            snprintf(timing, sizeof timing, "Init %ld ms / frame written %ld ms",
                     init_ms, frame_ms);
            line(114, timing, 200);
            long commit_us = 0;
#if MINPOCKET_TEST_DIRECT_DRM
            long commit_start = microseconds();
            if (mp1_display_show(&display)) {
#if MINPOCKET_REMOTE
                report = fopen("/trial-report", "w+");
                if (report)
                    fputs("Direct DRM first modeset failed\n", report);
                finish_trial();
#endif
                displayed = 1;
                continue;
            }
            commit_us = microseconds() - commit_start;
#endif
            display_timing(init_ms, frame_ms, clear_us, commit_us);
#if MINPOCKET_PROFILE_LINUX
            if (kernel_profile(init_ms)) {
                if (!handoff_profile(1))
                    line(414, "SD clock or read timing unavailable", 200);
            } else {
                board_profile(handoff_profile(0));
            }
#else
            board_profile(handoff_profile(0));
#endif
#if MINPOCKET_TEST_LINUX_SD_SPEED
            sd_uhs_test();
#endif
            displayed = 1;
#if MINPOCKET_REMOTE
            finish_trial();
#endif
        }
#if MINPOCKET_REMOTE
        if (!displayed && now >= init_ms + 10000) {
            report = fopen("/trial-report", "w+");
            if (report)
                fputs("Display unavailable after 10 seconds\n", report);
            finish_trial();
            displayed = 1;
        }
#endif
        if (power_down && now - power_down >= 2000) {
            sync();
            reboot(RB_POWER_OFF);
            power_down = 0;
        }
        if (poll(inputs, count, displayed ? 50 : 20) <= 0)
            continue;
        for (nfds_t i = 0; i < count; ++i) {
            struct input_event event;
            while (read(inputs[i].fd, &event, sizeof event) == sizeof event) {
                if (event.type != EV_KEY)
                    continue;
                if (event.code == KEY_POWER && event.value <= 1)
                    power_down = event.value ? milliseconds() : 0;
            }
        }
    }
}
