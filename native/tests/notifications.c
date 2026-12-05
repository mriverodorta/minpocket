/* SPDX-License-Identifier: GPL-2.0-only */
#include "../session/notifications.h"
#include "../theme.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    struct mp_notifications queue={0};
    char long_message[MP_NOTIFICATION_TEXT_MAX+1];
    memset(long_message,'a',sizeof long_message-1);
    long_message[sizeof long_message-1]=0;
    uint8_t icon[MP_NOTIFICATION_ICON_SIZE*MP_NOTIFICATION_ICON_SIZE];
    memset(icon,255,sizeof icon);

    assert(mp_notifications_wait(&queue,100)==UINT_MAX);
    assert(!mp_notifications_post(&queue,1,MP_NOTIFICATION_INFO,"  ",NULL,100));
    assert(!mp_notifications_post(&queue,1,(enum mp_notification_type)99,"Invalid",NULL,100));
    assert(mp_notifications_post(&queue,1,MP_NOTIFICATION_INFO,"Copied",NULL,100));
    assert(!mp_notifications_post(&queue,1,MP_NOTIFICATION_INFO,"Copied",NULL,200));
    assert(mp_notifications_post(&queue,2,MP_NOTIFICATION_ERROR,long_message,icon,100));
    assert(mp_notifications_post(&queue,1,MP_NOTIFICATION_WARNING,"Third",NULL,200));
    assert(!mp_notifications_post(&queue,2,MP_NOTIFICATION_NEUTRAL,"Queued",NULL,200));
    assert(queue.count==4 && queue.entries[3].expires==0);
    assert(queue.entries[0].expires==2100 && queue.entries[1].expires==5100);
    assert(mp_notifications_wait(&queue,100)==2000);
    assert(!mp_notifications_tick(&queue,2099));
    assert(mp_notifications_tick(&queue,2100));
    assert(queue.count==3 && !strcmp(queue.entries[2].message,"Queued"));
    assert(queue.entries[2].expires==4100);
    assert(mp_notifications_wait(&queue,2100)==100);

    enum {width=960,height=720};
    uint32_t *pixels=calloc((size_t)width*height,sizeof *pixels);
    assert(pixels);
    struct mp_font_surface surface={pixels,width,height,1,width};
    mp_notifications_draw(&queue,&surface,(struct mp_ui_rect){620,6,324,40});
    assert(!pixels[53*width+width-17]);
    assert(pixels[54*width+width-17]==mp_theme_default.colors.boundary);
    assert(!pixels[54*width+width-16]);
    for (unsigned y=0;y<height;++y)
        for (unsigned x=0;x<width-16-width*3/5;++x)
            assert(!pixels[y*width+x]);
    unsigned surface_rows=0,runs=0;
    for (unsigned y=54;y<height;++y) {
        if (pixels[y*width+width-17]) {
            if (!surface_rows) ++runs;
            ++surface_rows;
        } else surface_rows=0;
    }
    assert(runs==3);
    memset(pixels,0,(size_t)width*height*sizeof *pixels);
    /* MP1 is a rotated surface with a negative horizontal stride. */
    struct mp_font_surface rotated={pixels+(width-1)*height,width,height,-height,1};
    mp_notifications_draw(&queue,&rotated,(struct mp_ui_rect){0,0,0,0});
    assert(!rotated.pixels[(width-17)*rotated.x_stride+15]);
    assert(rotated.pixels[(width-17)*rotated.x_stride+16]==mp_theme_default.colors.boundary);
    assert(mp_notifications_tick(&queue,5100));
    assert(!queue.count);
    assert(mp_notifications_wait(&queue,5100)==UINT_MAX);
    free(pixels);
    puts("Notifications: bounded stacking, deduplication, deadlines, text width, tray placement, and rotated scanout passed.");
    return 0;
}
