// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "browser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint32_t pixels[FM_WIDTH * FM_HEIGHT];

static double now(clockid_t clock)
{
    struct timespec stamp;
    assert(!clock_gettime(clock, &stamp));
    return stamp.tv_sec * 1000.0 + stamp.tv_nsec / 1000000.0;
}

static uint32_t draw(struct fm_browser *browser)
{
    assert(!fm_render(browser, pixels));
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < FM_WIDTH * FM_HEIGHT; i++)
        hash = (hash ^ pixels[i]) * 16777619u;
    return hash;
}

static void screenshot(const char *path)
{
    FILE *out = fopen(path, "wb");
    assert(out);
    fprintf(out, "P6\n%d %d\n255\n", FM_WIDTH, FM_HEIGHT);
    for (unsigned i = 0; i < FM_WIDTH * FM_HEIGHT; i++) {
        fputc((pixels[i] >> 16) & 255, out);
        fputc((pixels[i] >> 8) & 255, out);
        fputc(pixels[i] & 255, out);
    }
    assert(!fclose(out));
}

int main(int argc, char **argv)
{
    assert(argc > 2);
    double start = now(CLOCK_MONOTONIC);
    struct fm_browser *browser = fm_open(argv[1], argv[2], NULL);
    assert(browser);
    assert(!fm_render(browser, pixels));
    double first = now(CLOCK_MONOTONIC) - start;
    uint32_t home = draw(browser);
    if (argc > 3)
        screenshot(argv[3]);
    assert(!fm_key(browser, FM_OPEN));
    uint32_t left_folder = draw(browser);
    assert(left_folder != home);
    assert(!fm_key(browser, FM_RIGHT_PANE));
    assert(draw(browser) != left_folder);
    assert(!fm_key(browser, FM_LEFT_PANE));
    assert(draw(browser) == left_folder);
    assert(!fm_key(browser, FM_BACK));
    assert(draw(browser) == home);
    assert(!fm_key(browser, FM_STORAGE));
    assert(draw(browser) != home);
    if (argc > 4)
        screenshot(argv[4]);
    assert(!fm_key(browser, FM_DOWN));
    assert(!fm_key(browser, FM_OPEN));
    assert(draw(browser) != home);
    assert(!fm_key(browser, FM_STORAGE));
    assert(!fm_key(browser, FM_UP));
    assert(!fm_key(browser, FM_OPEN));
    assert(draw(browser) == home);
    assert(!fm_key(browser, FM_MARK));
    assert(draw(browser) != home);
    assert(!fm_key(browser, FM_NEXT));
    assert(!fm_key(browser, FM_ACTIONS));
    assert(!fm_key(browser, FM_OPEN));  /* Details. */
    assert(!fm_key(browser, FM_BACK));
    assert(!fm_key(browser, FM_EXIT));
    if (argc > 5) {
        draw(browser);
        screenshot(argv[5]);
    }
    assert(!fm_key(browser, FM_BACK));
    assert(!fm_key(browser, FM_EXIT));
    assert(fm_key(browser, FM_OPEN) == 1);
    if (argc > 4) {
        fm_close(browser);
        return 0;
    }
    start = now(CLOCK_PROCESS_CPUTIME_ID);
    enum { FRAMES = 480 };
    for (unsigned i = 0; i < FRAMES; i++) {
        assert(!fm_key(browser, i % 48 < 24 ? FM_DOWN : FM_UP));
        assert(!fm_render(browser, pixels));
    }
    double elapsed = now(CLOCK_PROCESS_CPUTIME_ID) - start;
    printf("first_ms=%.3f cpu_ms_per_frame=%.5f home=%08x final=%08x\n",
           first, elapsed / FRAMES, home, draw(browser));
    fm_close(browser);
    return 0;
}
