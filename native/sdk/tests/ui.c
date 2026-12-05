/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-ui.h"
#include <assert.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <string.h>

struct fixture { unsigned calls, all_disabled; };
static int row(void *data, size_t index, mp_ui_row *result)
{
    static const uint8_t icon[36] = {
        255,255,255,0,0,0, 255,0,0,255,0,0, 255,0,0,0,255,0,
        255,0,0,0,255,0, 255,0,0,0,255,0, 255,255,255,255,255,0,
    };
    struct fixture *f = data;
    ++f->calls;
    result->flags = f->all_disabled || index == 1 ? MP_UI_ROW_DISABLED : index == 3 ? MP_UI_ROW_MARKED : 0;
    result->cells[0] = (mp_ui_cell){.kind=MP_UI_ICON,.mask=icon,.width=6,.height=6,.stride=6};
    result->cells[1] = (mp_ui_cell){.text=index % 2 ? "Golden Sun — The Lost Age" : "Metroid Fusion.gba"};
    result->cells[2] = (mp_ui_cell){.text="16 MiB"};
    return 0;
}

static void screenshot(const mp_ui_surface *surface, const char *path)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6\n%u %u\n255\n", surface->width, surface->height);
    for (unsigned y = 0; y < surface->height; ++y)
        for (unsigned x = 0; x < surface->width; ++x) {
            uint32_t color = surface->pixels[(size_t)y * surface->stride + x];
            fputc(color >> 16 & 255, file);
            fputc(color >> 8 & 255, file);
            fputc(color & 255, file);
        }
    assert(!fclose(file));
}

int main(int argc, char **argv)
{
 mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
    assert(mp_ui_abi() == MP_UI_ABI);
    assert(mp_ui_input(&(mp_event){.type=MP_EVENT_INPUT,.a=EV_KEY,.b=BTN_EAST,.c=1}) == MP_UI_KEY_ACCEPT);
    mp_ui_controls_configure((mp_ui_control_policy){1,400,80});
    assert(mp_ui_input(&(mp_event){.type=MP_EVENT_INPUT,.a=EV_KEY,.b=BTN_SOUTH,.c=1}) == MP_UI_KEY_ACCEPT);
    assert(mp_ui_input(&(mp_event){.type=MP_EVENT_INPUT,.a=EV_KEY,.b=BTN_EAST,.c=1}) == MP_UI_KEY_BACK);
    mp_ui_controls_configure((mp_ui_control_policy){0,400,80});
    assert(mp_ui_input(&(mp_event){.type=MP_EVENT_INPUT,.a=EV_KEY,.b=BTN_EAST,.c=2}) == MP_UI_KEY_NONE);
    const mp_ui_column columns[] = {
        {.width=40,.align=MP_UI_CENTER}, {.title="Name",.weight=1},
        {.title="Size",.width=136,.align=MP_UI_RIGHT},
    };
    struct fixture f = {0};
    mp_ui_list *list = mp_ui_list_open(&(mp_ui_list_config){columns,3,44,row,&f,"No items"});
    mp_ui_list *drawer = mp_ui_list_open(&(mp_ui_list_config){columns,3,44,row,&f,NULL});
    assert(list && drawer);
    mp_ui_list_count(list, 200000);
    mp_ui_list_count(drawer, 6);
    assert(mp_ui_list_key(list, MP_UI_KEY_DOWN).row == 2);
    assert(mp_ui_list_key(list, MP_UI_KEY_TOGGLE).kind == MP_UI_TOGGLED);
    assert(!mp_ui_list_focus(list, 199999));
    static uint32_t pixels[964 * 720];
    const mp_ui_surface surface = {pixels,960,720,964};
    mp_ui_theme theme = mp_ui_default_theme();
    mp_ui_bounds viewport = {40,100,540,500}, anchor;
    f.calls = 0;
    mp_ui_list_draw(list,&surface,viewport,NULL,1);
    assert(f.calls == 10);
    assert(mp_ui_list_row_bounds(list,199999,&anchor));
    assert(pixels[(size_t)anchor.y * surface.stride + anchor.x] == theme.focus);
    assert(!mp_ui_list_row_bounds(list,0,&anchor));
    assert(pixels[200 * surface.stride + 960] == 0);
    f.all_disabled = 1;
    mp_ui_list_count(list, 2);
    mp_ui_list_draw(list,&surface,viewport,NULL,1);
    assert(mp_ui_list_focused(list) == SIZE_MAX);
    f.all_disabled = 0;
    mp_ui_list_count(list,8);
    assert(!mp_ui_list_focus(list,3));
    mp_ui_list_draw(list,&surface,viewport,NULL,1);
    assert(mp_ui_list_row_bounds(list,3,&anchor));

    mp_ui_overlays *overlays = mp_ui_overlays_open();
    assert(overlays);
    assert(!mp_ui_drawer_open(overlays,"Places",414,MP_UI_RIGHT,drawer));
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_DOWN).row == 2);
    const mp_ui_menu_item items[] = {{1,"Open",0},{2,"Rename",1},{3,"Remove",0}};
    assert(!mp_ui_menu_open(overlays,anchor,items,3));
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_DOWN).kind == MP_UI_HANDLED);
    mp_ui_overlay_draw(overlays,&surface,NULL);
    if (argc == 3)
        screenshot(&surface,argv[1]);
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_ACCEPT).action == 3);
    mp_ui_confirmation config = {
        "Remove selected items?", "The selected items will be permanently removed.",
        "Remove", NULL, 42, 1
    };
    assert(!mp_ui_confirmation_open(overlays,&config));
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_ACCEPT).kind == MP_UI_CANCEL);
    assert(mp_ui_list_focused(drawer) == 2 && mp_ui_list_focused(list) == 3);
    assert(!mp_ui_confirmation_open(overlays,&config));
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_RIGHT).kind == MP_UI_HANDLED);
    memset(pixels, 0, sizeof pixels);
    mp_ui_list_draw(list,&surface,viewport,NULL,0);
    mp_ui_overlay_draw(overlays,&surface,NULL);
    if (argc == 3)
        screenshot(&surface,argv[2]);
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_ACCEPT).action == 42);
    assert(mp_ui_overlay_key(overlays,MP_UI_KEY_BACK).kind == MP_UI_CANCEL);
    assert(!mp_ui_overlays_active(overlays));
    const mp_ui_action_dialog action_dialog = {"Power", "Choose a power action.",
                                               "Power off", "Restart", "Cancel"};
    assert(mp_ui_action_dialog_key(&action_dialog, MP_UI_KEY_ACCEPT) == MP_UI_DIALOG_ACCEPT);
    assert(mp_ui_action_dialog_key(&action_dialog, MP_UI_KEY_TOGGLE) == MP_UI_DIALOG_ALTERNATE);
    assert(mp_ui_action_dialog_key(&action_dialog, MP_UI_KEY_BACK) == MP_UI_DIALOG_BACK);
    assert(mp_ui_action_dialog_key(&action_dialog, MP_UI_KEY_MENU) == MP_UI_DIALOG_NONE);
    memset(pixels, 0, sizeof pixels);
    mp_ui_action_dialog_draw(&action_dialog, &surface, NULL);
    assert(pixels[360 * surface.stride + 480] != 0);
    assert(pixels[360 * surface.stride + 179] == 0);
    assert(pixels[360 * surface.stride + 780] == 0);
    assert(pixels[80 * surface.stride + 480] == 0);
    memset(pixels, 0, sizeof pixels);
    for (unsigned y = 0; y < surface.height; ++y) {
        pixels[y * surface.stride + 20] = 0xffffff;
        pixels[y * surface.stride + surface.width] = 0x123456;
    }
    mp_ui_action_dialog_draw_backdrop(&action_dialog, &surface, NULL, 2);
    assert(pixels[80 * surface.stride + 18] == 0x333333);
    assert(pixels[80 * surface.stride + 20] == 0x333333);
    assert(pixels[80 * surface.stride + 22] == 0x333333);
    assert(pixels[80 * surface.stride + 23] == 0);
    assert(pixels[80 * surface.stride + surface.width] == 0x123456);
    assert(pixels[360 * surface.stride + 760] == theme.panel);

    /* Task switcher modal: wraps left/right, closes only closable tasks, draws a centered 600 px panel. */
    uint32_t green[4] = {0x00ff00, 0x00ff00, 0x00ff00, 0x00ff00};
    const mp_ui_task tasks[] = {
        {.title = "Home"},
        {.title = "Metroid Fusion", .icon = green, .icon_width = 2, .icon_height = 2,
         .icon_format = MP_UI_ICON_XRGB, .closable = 1},
        {.title = "Files", .closable = 1},
    };
    mp_ui_task_switcher switcher = {"Open applications", tasks, 3, 0, "Switch", "Back", "Close app"};
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_TOGGLE) == MP_UI_TASK_NONE);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_LEFT) == MP_UI_TASK_MOVED && switcher.selected == 2);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_RIGHT) == MP_UI_TASK_MOVED && switcher.selected == 0);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_DOWN) == MP_UI_TASK_MOVED && switcher.selected == 1);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_TOGGLE) == MP_UI_TASK_CLOSE);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_ACCEPT) == MP_UI_TASK_SWITCH);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_BACK) == MP_UI_TASK_BACK);
    assert(mp_ui_task_switcher_key(&switcher, MP_UI_KEY_MENU) == MP_UI_TASK_NONE);
    mp_ui_task_switcher empty = {.title = "Open applications"};
    assert(mp_ui_task_switcher_key(&empty, MP_UI_KEY_ACCEPT) == MP_UI_TASK_NONE);
    memset(pixels, 0, sizeof pixels);
    mp_ui_task_switcher_draw(&switcher, &surface, NULL);
    assert(pixels[360 * surface.stride + 480] != 0);
    assert(pixels[360 * surface.stride + 179] == 0 && pixels[360 * surface.stride + 780] == 0);
    assert(pixels[80 * surface.stride + 480] == 0);
    unsigned icon_pixels = 0;
    for (unsigned y = 0; y < surface.height; ++y)
        for (unsigned x = 0; x < surface.width; ++x)
            if (pixels[y * surface.stride + x] == 0x00ff00) {
                assert(x >= 440 && x < 520); /* the middle of three centered 80 px cells */
                ++icon_pixels;
            }
    assert(icon_pixels == 56 * 56); /* 2x2 enlarged by a whole factor of 28 */
    mp_ui_task_switcher_draw(&empty, &surface, NULL); /* draws nothing, no crash */
    /* Task manager (UI 1.25): per-task accept override, Y stop, SELECT+X force only, status in the title. */
    const mp_ui_task_detail details[] = {{0}, {.status = "Closing...", .accept = "", .can_force = 1},
                                         {.status = "42%", .accept = "Open", .can_stop = 1}};
    mp_ui_task_manager manager = {.switcher = switcher, .details = details, .stop = "Stop job", .force = "Force close"};
    manager.switcher.selected = 1;
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_ACCEPT, 0) == MP_UI_TASK_NONE);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_MENU, 0) == MP_UI_TASK_NONE);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_TOGGLE, 1) == MP_UI_TASK_FORCE);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_TOGGLE, 0) == MP_UI_TASK_CLOSE);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_RIGHT, 0) == MP_UI_TASK_MOVED && manager.switcher.selected == 2);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_ACCEPT, 0) == MP_UI_TASK_SWITCH);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_MENU, 0) == MP_UI_TASK_STOP);
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_TOGGLE, 1) == MP_UI_TASK_NONE);
    manager.stop = NULL;
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_MENU, 0) == MP_UI_TASK_NONE);
    manager.details = NULL;
    assert(mp_ui_task_manager_key(&manager, MP_UI_KEY_ACCEPT, 0) == MP_UI_TASK_SWITCH);
    manager.details = details; manager.stop = "Stop job";
    memset(pixels, 0, sizeof pixels);
    mp_ui_task_manager_draw(&manager, &surface, NULL);
    assert(pixels[360 * surface.stride + 480] != 0 && pixels[360 * surface.stride + 99] == 0);
    /* UI 1.27.0-r2: the status joins the title ("Name (42%)"): a wider header, and the panel keeps the switcher's
     * height (no status line under the icons). */
    {
        static uint32_t plain[964 * 720];
        mp_ui_task_detail none[3] = {{0}, {0}, {0}};
        mp_ui_task_manager bare = manager;
        bare.details = none;
        memset(plain, 0, sizeof plain);
        mp_ui_surface plain_surface = surface;
        plain_surface.pixels = plain;
        mp_ui_task_manager_draw(&bare, &plain_surface, NULL);
        unsigned top_plain = 720, top_status = 720, left_plain = 960, left_status = 960;
        for (unsigned y = 0; y < 720; ++y)
            for (unsigned x = 0; x < 960; ++x) {
                if (plain[y * 964 + x] && y < top_plain) top_plain = y;
                if (pixels[y * surface.stride + x] && y < top_status) top_status = y;
            }
        assert(top_plain == top_status); /* same panel height */
        unsigned header_y = top_plain + 24, row = (top_plain + 1) * 964, edge_left = 0, edge_right = 0;
        uint32_t frame = plain[row + 480];
        while (edge_left < 960 && !plain[row + edge_left]) ++edge_left;
        edge_right = edge_left;
        while (edge_right + 1 < 960 && plain[row + edge_right + 1]) ++edge_right;
        for (unsigned y = header_y; y < header_y + 24; ++y)
            for (unsigned x = edge_left + 1; x < edge_right; ++x) {
                if (plain[y * 964 + x] != frame && x < left_plain) left_plain = x;
                if (pixels[y * surface.stride + x] != frame && x < left_status) left_status = x;
            }
        assert(left_status < left_plain); /* "Downloads (42%)" is wider than "Downloads" */
    }
    mp_ui_task_manager_draw(NULL, &surface, NULL);
    /* ARGB: a transparent pixel leaves the cell background, an opaque one draws its color. */
    uint32_t argb[2] = {0x00ff0000u, 0xff0000ffu};
    const mp_ui_task alpha_tasks[] = {{.title = "Alpha", .icon = argb, .icon_width = 2, .icon_height = 1,
                                       .icon_format = MP_UI_ICON_ARGB}};
    mp_ui_task_switcher alpha = {"Open applications", alpha_tasks, 1, 0, "Switch", "Back", NULL};
    memset(pixels, 0, sizeof pixels);
    mp_ui_task_switcher_draw(&alpha, &surface, NULL);
    unsigned red = 0, blue = 0;
    for (unsigned y = 0; y < surface.height; ++y)
        for (unsigned x = 0; x < surface.width; ++x) {
            red += pixels[y * surface.stride + x] == 0xff0000;
            blue += pixels[y * surface.stride + x] == 0x0000ff;
        }
    assert(!red && blue == 56 * 56); /* the transparent pixel is trimmed: the visible 1x1 fills the cell */


    mp_ui_overlays_close(overlays);
    mp_ui_list_close(drawer);
    mp_ui_list_close(list);
    return 0;
}
