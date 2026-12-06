/* SPDX-License-Identifier: GPL-2.0-only */
/* Charging screen example (UI 1.29): draws the screen into a 960x720 buffer once per change for three seconds and
 * writes the last frame as a PPM. On the device the OS draws the same component on its own display surface. */
#include "minpocket-ui.h"
#include <stdio.h>
static uint32_t pixels[960 * 720];
int main(int argc, char **argv)
{
    mp_ui_surface surface = {pixels, 960, 720, 960};
    mp_ui_charging_screen screen = {.title = "Charging", .detail = "Power chip: responding", .level = 20,
                                    .charging = 1};
    char status[96];
    unsigned frames = 0;
    for (uint64_t now = 0; now < 3000;) {
        snprintf(status, sizeof status, "3.41 V \xc2\xb7 charging \xc2\xb7 next check in %u s",
                 (unsigned)(30 - now / 1000));
        screen.status = status;
        unsigned due = mp_ui_charging_screen_draw(&screen, &surface, NULL, now);
        if (!due)
            return 1;
        ++frames;
        now += due < 1000 - now % 1000 ? due : 1000 - now % 1000; /* also when the countdown text changes */
    }
    printf("%u frames in 3 s\n", frames);
    FILE *f = fopen(argc > 1 ? argv[1] : "charging-screen.ppm", "wb");
    if (!f)
        return 1;
    fprintf(f, "P6\n960 720\n255\n");
    for (unsigned i = 0; i < 960 * 720; ++i)
        fputc(pixels[i] >> 16 & 255, f), fputc(pixels[i] >> 8 & 255, f), fputc(pixels[i] & 255, f);
    return fclose(f) ? 1 : 0;
}
