/* SPDX-License-Identifier: GPL-2.0-only */
/* Charging screen (UI 1.29, T131): layout, animation timing, palette and argument checks. */
#include "minpocket-ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t pixels[960 * 720];
static unsigned count(uint32_t color, int x0, int y0, int x1, int y1)
{
    unsigned n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            n += pixels[y * 960 + x] == color;
    return n;
}
static int write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    fprintf(f, "P6\n960 720\n255\n");
    for (unsigned i = 0; i < 960 * 720; ++i)
        fputc(pixels[i] >> 16 & 255, f), fputc(pixels[i] >> 8 & 255, f), fputc(pixels[i] & 255, f);
    return fclose(f);
}
int main(int argc, char **argv)
{
    mp_ui_surface surface = {pixels, 960, 720, 960};
    mp_ui_theme theme = mp_ui_default_theme();
    mp_ui_charging_screen screen = {"Charging", "3.45 V \xc2\xb7 charging \xc2\xb7 next check in 23 s",
                                    "Power chip: responding", 40, 1};
    /* Invalid arguments draw nothing. */
    assert(mp_ui_charging_screen_draw(NULL, &surface, &theme, 0) == 0);
    assert(mp_ui_charging_screen_draw(&(mp_ui_charging_screen){0}, &surface, &theme, 0) == 0);
    assert(mp_ui_charging_screen_draw(&screen, &(mp_ui_surface){pixels, 960, 720, 100}, &theme, 0) == 0);
    /* Charging: the next change is at the next 450 ms step; the whole screen is drawn. */
    unsigned due = mp_ui_charging_screen_draw(&screen, &surface, &theme, 1000);
    assert(due == 350);
    assert(pixels[0] == theme.background && pixels[960 * 720 - 1] == theme.background);
    /* The battery is centred horizontally (body 216 + nub 14) and lit segments use the accent. */
    unsigned accent0 = count(theme.focus, 0, 0, 960, 720);
    assert(accent0 > 0);
    unsigned left = 960, right = 0;
    for (int y = 0; y < 720; ++y)
        for (int x = 0; x < 960; ++x)
            if (pixels[y * 960 + x] == theme.text && y < 400)
                left = x < (int)left ? (unsigned)x : left, right = x > (int)right ? (unsigned)x : right;
    assert(left == (960 - 230) / 2 && right == left + 229);
    /* Level 40 = 2 segments; animation cycles 2..5 lit: more accent at the next steps, back at the start. */
    mp_ui_charging_screen_draw(&screen, &surface, &theme, 1450);
    unsigned accent1 = count(theme.focus, 0, 0, 960, 720);
    assert(accent1 > accent0);
    mp_ui_charging_screen_draw(&screen, &surface, &theme, 1000 + 4 * 450);
    assert(count(theme.focus, 0, 0, 960, 720) == accent0);
    if (argc > 1)
        write_ppm(argv[1]);
    /* Not charging, unknown level: blinks in danger every 600 ms, no accent. */
    mp_ui_charging_screen low = {"Battery too low to start", NULL, "Power chip: not responding", -1, 0};
    due = mp_ui_charging_screen_draw(&low, &surface, &theme, 0);
    assert(due == 600 && count(theme.focus, 0, 0, 960, 720) == 0 && count(theme.danger, 0, 0, 960, 720) > 0);
    unsigned danger_on = count(theme.danger, 0, 0, 960, 720);
    mp_ui_charging_screen_draw(&low, &surface, &theme, 600);
    assert(count(theme.danger, 0, 0, 960, 720) < danger_on);
    if (argc > 2)
        write_ppm(argv[2]);
    puts("charging screen: ok");
    return 0;
}
