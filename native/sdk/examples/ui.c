/* SPDX-License-Identifier: GPL-2.0-only */
#include "minpocket-ui.h"

enum { OPEN_DRAWER = 1, REMOVE, REMOVE_CONFIRMED };

struct sample {
    const char *name, *size;
    unsigned marked;
};

static int sample_row(void *data, size_t index, mp_ui_row *row)
{
    struct sample *entries = data;
    row->cells[0].text = entries[index].name;
    row->cells[1].text = entries[index].size;
    row->flags = entries[index].marked ? MP_UI_ROW_MARKED : 0;
    return 0;
}

int main(void)
{
    static const mp_ui_column columns[] = {
        {.title = "Name", .weight = 1},
        {.title = "Size", .width = 160, .align = MP_UI_RIGHT},
    };
    struct sample entries[] = {{"Notes", "12 KiB", 0}, {"Artwork", "8 MiB", 0}, {"Exports", "2 MiB", 0}};
    struct sample places[] = {{"Documents", "", 0}, {"Downloads", "", 0}};
    size_t count = sizeof entries / sizeof *entries, pending = SIZE_MAX;
    mp_ui_list *list = mp_ui_list_open(&(mp_ui_list_config){
        .columns = columns, .column_count = 2, .row = sample_row,
        .data = entries, .empty_text = "No items",
    });
    mp_ui_list *drawer = mp_ui_list_open(&(mp_ui_list_config){
        .columns = columns, .column_count = 1, .row = sample_row, .data = places,
    });
    mp_ui_overlays *overlays = mp_ui_overlays_open();
    mp_client *client = mp_client_open(0);
    int status = 1;
    if (!list || !drawer || !overlays || !client)
        goto done;
    mp_ui_list_count(list, count);
    mp_ui_list_count(drawer, sizeof places / sizeof *places);
    const mp_ui_theme theme = mp_ui_default_theme();
    const mp_ui_bounds list_bounds = {36, 122, 888, 506};
    const char *location = "Documents";
    int dirty = 1;
    for (;;) {
        if (dirty) {
            uint32_t *pixels = mp_client_begin_frame(client);
            if (pixels) {
                const mp_ui_surface surface = {pixels, MP_WIDTH, MP_HEIGHT, MP_WIDTH};
                mp_client_clear(client, theme.background);
                mp_client_text(client, 36, 74, 27, location, theme.text);
                mp_ui_list_draw(list, &surface, list_bounds, &theme, !mp_ui_overlays_active(overlays));
                mp_client_text(client, 36, 668, 16, "A Places     X Mark     Y Actions     B Home", theme.muted);
                mp_ui_overlay_draw(overlays, &surface, &theme);
                if (mp_client_present(client))
                    break;
                dirty = 0;
            }
        }
        mp_event event;
        int ready = mp_client_poll(client, &event, 1000);
        if (ready < 0)
            break;
        if (!ready)
            continue;
        if (event.type == MP_EVENT_QUIT) {
            status = 0;
            break;
        }
        if (event.type == MP_EVENT_FOCUS)
            dirty = 1;
        enum mp_ui_input_key key = mp_ui_input(&event);
        if (key == MP_UI_KEY_NONE)
            continue;
        dirty = 1;
        if (mp_ui_overlays_active(overlays)) {
            const mp_ui_result result = mp_ui_overlay_key(overlays, key);
            if (result.kind != MP_UI_ACTIVATE)
                continue;
            if (result.action == OPEN_DRAWER)
                mp_ui_drawer_open(overlays, "Places", 400, MP_UI_RIGHT, drawer);
            else if (result.action == REMOVE)
                mp_ui_confirmation_open(overlays, &(mp_ui_confirmation){
                    "Remove this sample?", "This removes the item from the example list.",
                    "Remove", "Cancel", REMOVE_CONFIRMED, 1,
                });
            else if (result.action == REMOVE_CONFIRMED && pending < count) {
                for (size_t i = pending + 1; i < count; ++i)
                    entries[i - 1] = entries[i];
                mp_ui_list_count(list, --count);
            } else if (!result.action && result.row < sizeof places / sizeof *places) {
                location = places[result.row].name;
                mp_ui_overlay_dismiss(overlays);
            }
            continue;
        }
        const mp_ui_result result = mp_ui_list_key(list, key);
        if (key == MP_UI_KEY_BACK)
            mp_client_home(client);
        else if (key == MP_UI_KEY_ACCEPT)
            mp_ui_drawer_open(overlays, "Places", 400, MP_UI_RIGHT, drawer);
        else if (result.kind == MP_UI_TOGGLED)
            entries[result.row].marked ^= 1;
        else if (result.kind == MP_UI_MENU) {
            mp_ui_bounds anchor;
            const mp_ui_menu_item menu[] = {{OPEN_DRAWER, "Places", 0}, {REMOVE, "Remove sample", 0}};
            if (mp_ui_list_row_bounds(list, result.row, &anchor)) {
                pending = result.row;
                mp_ui_menu_open(overlays, anchor, menu, sizeof menu / sizeof *menu);
            }
        }
    }
done:
    if (client)
        mp_client_close(client);
    mp_ui_overlays_close(overlays);
    mp_ui_list_close(drawer);
    mp_ui_list_close(list);
    return status;
}
