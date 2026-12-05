/* SPDX-License-Identifier: GPL-2.0-only */
/* Gallery components (UI 1.28.0) with synthetic images: the grid, the full-screen viewer, the shared delete
 * confirmation and the empty state. With a JPEG path as the argument, the first image is decoded with
 * mp_media_decode_start() (SDK 1.13.0; run it inside an app that requires the gstreamer runtime). Deleting only
 * removes the in-memory item. */
#include "minpocket-gallery.h"
#include "minpocket-media.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 960, H = 720, ITEMS = 9 };
struct item {
    uint32_t *pixels;
    unsigned width, height, stride;
    char caption[32];
};
static struct item items[ITEMS];
static unsigned count;

static int source(void *data, unsigned index, mp_ui_gallery_item *out)
{
    (void)data;
    if (index >= count)
        return -1;
    out->caption = items[index].caption;
    out->image = (mp_ui_image){items[index].pixels, items[index].width, items[index].height, items[index].stride,
                               items[index].pixels ? MP_UI_IMAGE_READY : MP_UI_IMAGE_LOADING};
    return 0;
}

/* Diagonal stripes in a different hue per item; 192 x 144 like a thumbnail. */
static void synthesize(struct item *item, unsigned n)
{
    item->width = item->stride = 192;
    item->height = 144;
    item->pixels = malloc(sizeof *item->pixels * 192 * 144);
    for (unsigned y = 0; item->pixels && y < 144; ++y)
        for (unsigned x = 0; x < 192; ++x)
            item->pixels[y * 192 + x] = ((x + y) / 12 % 2 ? 0x24283bu : 0x7aa2f7u) ^ (n * 0x1f0700u & 0xffffff);
    snprintf(item->caption, sizeof item->caption, "Example %u", n + 1);
}

int main(int argc, char **argv)
{
    mp_client *client = mp_client_open(0);
    if (!client)
        return 1;
    for (count = 0; count < ITEMS; ++count)
        synthesize(&items[count], count);
    mp_media_decode *decode = NULL;
    mp_media_image decoded = {0};
    int decoding = 0;
    if (argc > 1 && !(decode = mp_media_decode_start(argv[1], &(mp_media_decode_options){192, 144}))) {
        perror("mp_media_decode_start");
    } else if (decode) {
        free(items[0].pixels);
        items[0].pixels = NULL; /* drawn as loading until the job finishes */
        decoding = 1;
    }
    mp_ui_gallery gallery = {.item = source, .heading = "Examples", .empty_title = "Nothing left",
                             .empty_message = "Every example was deleted.", .open = "Open", .remove = "Delete",
                             .back = "Exit"};
    mp_ui_image_viewer viewer = {.remove = "Delete", .back = "Back"};
    int viewing = 0, asking = 0, dirty = 1;
    char detail[32];
    for (;;) {
        if (decoding && mp_media_decode_wait(decode, 0) != MP_MEDIA_RUNNING) {
            decoding = 0;
            if (!mp_media_decode_image(decode, &decoded)) {
                items[0] = (struct item){(uint32_t *)decoded.pixels, decoded.width, decoded.height, decoded.stride,
                                         "Decoded"};
            } else {
                fputs("decode failed\n", stderr);
                mp_media_decode_close(decode);
                decode = NULL;
                synthesize(&items[0], 0);
            }
            dirty = 1;
        }
        gallery.count = count;
        snprintf(detail, sizeof detail, "%u of %u", count ? gallery.selected + 1 : 0, count);
        gallery.detail = detail;
        uint32_t *pixels = dirty ? mp_client_begin_frame(client) : NULL;
        if (pixels) {
            mp_ui_surface surface = {pixels, W, H, W};
            if (viewing) {
                mp_ui_gallery_item item = {0};
                source(NULL, viewer.index, &item);
                viewer.image = item.image;
                viewer.caption = item.caption;
                viewer.count = count;
                mp_ui_image_viewer_draw(&viewer, &surface, NULL);
            } else {
                mp_ui_gallery_draw(&gallery, &surface, NULL);
            }
            if (asking)
                mp_ui_action_dialog_draw(&(mp_ui_action_dialog){"Delete example?", "Only this example changes.",
                                                                "Delete", NULL, "Cancel"}, &surface, NULL);
            if (mp_client_present(client))
                break;
            dirty = 0;
        }
        if (mp_client_wait(client, -1, decoding ? 30 : 1000) < 0)
            break;
        mp_event event;
        int ready = mp_client_poll(client, &event, 0);
        if (ready < 0 || (ready && event.type == MP_EVENT_QUIT))
            break;
        if (!ready)
            continue;
        if (event.type == MP_EVENT_FOCUS || event.type == MP_EVENT_THEME || event.type == MP_EVENT_STYLE)
            dirty = 1;
        enum mp_ui_input_key key = mp_ui_input(&event);
        if (key == MP_UI_KEY_NONE || (event.c != 1))
            continue;
        dirty = 1;
        unsigned target = viewing ? viewer.index : gallery.selected;
        if (asking) {
            const mp_ui_action_dialog dialog = {"Delete example?", "", "Delete", NULL, "Cancel"};
            enum mp_ui_dialog_action choice = mp_ui_action_dialog_key(&dialog, key);
            if (choice == MP_UI_DIALOG_ACCEPT && target < count) {
                if (items[target].pixels != decoded.pixels)
                    free(items[target].pixels); /* the decoded pixels stay with their job */
                memmove(&items[target], &items[target + 1], sizeof *items * (count - target - 1));
                --count;
                gallery.selected = viewer.index = count && target >= count ? count - 1 : target;
                viewing = viewing && count;
            }
            if (choice != MP_UI_DIALOG_NONE)
                asking = 0;
            continue;
        }
        enum mp_ui_gallery_action action =
            viewing ? mp_ui_image_viewer_key(&viewer, key) : mp_ui_gallery_key(&gallery, key);
        if (action == MP_UI_GALLERY_OPEN) {
            viewing = 1;
            viewer.index = gallery.selected;
        } else if (action == MP_UI_GALLERY_DELETE) {
            asking = 1;
        } else if (action == MP_UI_GALLERY_BACK) {
            if (!viewing)
                break;
            viewing = 0;
            gallery.selected = viewer.index;
        }
    }
    mp_media_decode_close(decode);
    mp_client_close(client);
    return 0;
}
