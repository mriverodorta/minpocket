/* SPDX-License-Identifier: GPL-2.0-only */
/* Task manager (UI 1.25; status in the title since 1.27.0-r2): the task switcher with per-task state and actions. "Editor" was asked to close
 * and did not answer, so it offers SELECT+X; "Downloads" was closed while its background job runs, so A reopens it
 * and Y stops the job. Writes the frame as PPM when given a path. */
#include "minpocket-ui.h"
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 960, HEIGHT = 720 };

int main(int argc, char **argv)
{
    const mp_ui_task tasks[] = {{.title = "Home"}, {.title = "Editor"}, {.title = "Downloads"}};
    const mp_ui_task_detail details[] = {
        {0},
        {.status = "Not responding", .accept = "", .can_force = 1},
        {.status = "42%", .accept = "Open", .can_stop = 1},
    };
    mp_ui_task_manager manager = {
        .switcher = {.title = "Open applications", .tasks = tasks, .count = 3, .selected = 2,
                     .accept = "Switch", .back = "Back", .close = "Close"},
        .details = details, .stop = "Stop job", .force = "Force close",
    };
    if (mp_ui_task_manager_key(&manager, MP_UI_KEY_MENU, 0) != MP_UI_TASK_STOP) return 1;
    if (mp_ui_task_manager_key(&manager, MP_UI_KEY_LEFT, 0) != MP_UI_TASK_MOVED) return 1;
    if (mp_ui_task_manager_key(&manager, MP_UI_KEY_TOGGLE, 1) != MP_UI_TASK_FORCE) return 1;
    uint32_t *pixels = calloc((size_t)WIDTH * HEIGHT, sizeof *pixels);
    if (!pixels) return 1;
    for (unsigned i = 0; i < (unsigned)WIDTH * HEIGHT; ++i) pixels[i] = 0x202830;
    const mp_ui_surface surface = {.pixels = pixels, .width = WIDTH, .height = HEIGHT, .stride = WIDTH};
    mp_ui_task_manager_draw(&manager, &surface, NULL);
    if (argc > 1) {
        FILE *file = fopen(argv[1], "wb");
        if (!file) { free(pixels); return 1; }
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
