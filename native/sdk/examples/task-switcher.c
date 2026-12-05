/* SPDX-License-Identifier: GPL-2.0-only */
/* Task switcher modal: an application that manages its own documents or views can offer the same switcher the OS
 * uses for open applications. The caller owns the frame below the modal (draw it first, optionally blurred) and the
 * task list; the SDK owns layout, focus, icons, caption and legends. Writes the result as PPM when given a path. */
#include "minpocket-ui.h"
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 960, HEIGHT = 720 };

int main(int argc, char **argv)
{
    /* Synthetic 8x8 icons: a checkerboard (opaque XRGB) and a dot (RGBA with transparent corners). */
    static uint32_t board[64], dot[64];
    for (unsigned i = 0; i < 64; ++i) {
        board[i] = ((i / 8 + i % 8) & 1) ? 0x4fa3ff : 0x1b2a44;
        int dx = (int)(i % 8) * 2 - 7, dy = (int)(i / 8) * 2 - 7;
        dot[i] = dx * dx + dy * dy <= 49 ? 0xf2c94cffu : 0;
    }
    const mp_ui_task tasks[] = {
        {.title = "Overview", .icon = dot, .icon_width = 8, .icon_height = 8, .icon_format = MP_UI_ICON_RGBA},
        {.title = "Level editor", .icon = board, .icon_width = 8, .icon_height = 8, .icon_format = MP_UI_ICON_XRGB,
         .closable = 1},
        {.title = "Notes", .closable = 1}, /* No icon: the SDK draws the title's initial. */
    };
    mp_ui_task_switcher switcher = {
        .title = "Open views", .tasks = tasks, .count = 3, .selected = 0,
        .accept = "Switch", .back = "Back", .close = "Close",
    };
    /* Route controller keys through the component while it is open. */
    enum mp_ui_task_action action = mp_ui_task_switcher_key(&switcher, MP_UI_KEY_RIGHT);
    if (action != MP_UI_TASK_MOVED || switcher.selected != 1)
        return 1;

    uint32_t *pixels = calloc((size_t)WIDTH * HEIGHT, sizeof *pixels);
    if (!pixels)
        return 1;
    for (unsigned i = 0; i < (unsigned)WIDTH * HEIGHT; ++i)
        pixels[i] = 0x202830; /* the application's own frame */
    const mp_ui_surface surface = {.pixels = pixels, .width = WIDTH, .height = HEIGHT, .stride = WIDTH};
    mp_ui_task_switcher_draw(&switcher, &surface, NULL);
    if (argc > 1) {
        FILE *file = fopen(argv[1], "wb");
        if (!file) {
            free(pixels);
            return 1;
        }
        fprintf(file, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
        for (unsigned i = 0; i < (unsigned)WIDTH * HEIGHT; ++i) {
            unsigned char rgb[3] = {pixels[i] >> 16, pixels[i] >> 8, pixels[i]};
            fwrite(rgb, 1, 3, file);
        }
        fclose(file);
    }
    free(pixels);
    return 0;
}
