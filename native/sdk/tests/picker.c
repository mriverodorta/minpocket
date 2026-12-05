/* SPDX-License-Identifier: GPL-2.0-only */
/* Run in a disposable container with the synthetic fixture from UI.md. */
#define _POSIX_C_SOURCE 200809L
#include "../include/minpocket-picker.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static uint32_t pixels[MP_WIDTH*MP_HEIGHT];
static void key(mp_ui_picker *picker,enum mp_ui_input_key value,enum mp_ui_picker_result result)
{
    assert(mp_ui_picker_key(picker,value)==result);
}

static void second_card(mp_ui_picker *picker)
{
    key(picker,MP_UI_KEY_MENU,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_DOWN,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_PENDING);
}

static void selected(mp_ui_picker *picker,const char *path,int access)
{
    assert(mp_ui_picker_path(picker)&&!strcmp(mp_ui_picker_path(picker),path));
    int fd=mp_ui_picker_take_fd(picker);
    assert(fd>=0&&(fcntl(fd,F_GETFL)&O_ACCMODE)==access);
    assert(mp_ui_picker_take_fd(picker)<0);
    close(fd);
    mp_ui_picker_close(picker);
}

static void capture(mp_ui_picker *picker,const char *path)
{
    mp_ui_surface surface={pixels,MP_WIDTH,MP_HEIGHT,MP_WIDTH};
    for(unsigned i=0;i<MP_WIDTH*MP_HEIGHT;i++)pixels[i]=0x24283b;
    mp_ui_picker_draw(picker,&surface,NULL);
    assert(pixels[0]==0x12141d&&pixels[56*MP_WIDTH+80]==0x7dcfff);
    if(!path)return;
    FILE *file=fopen(path,"wb");
    assert(file);
    fprintf(file,"P6\n%u %u\n255\n",MP_WIDTH,MP_HEIGHT);
    for(unsigned i=0;i<MP_WIDTH*MP_HEIGHT;i++){
        fputc((int)(pixels[i]>>16)&255,file);
        fputc((int)(pixels[i]>>8)&255,file);
        fputc((int)pixels[i]&255,file);
    }
    assert(!fclose(file));
}

int main(int argc,char **argv)
{
    if(getuid()==0)assert(!setgid(2000)&&!setuid(2000));
    mp_ui_picker_config cfg={.kind=MP_UI_PICK_FILE,.access=MP_UI_PICK_READ};
    mp_ui_picker *picker=mp_ui_picker_open(&cfg);
    assert(picker);
    capture(picker,argc>1?argv[1]:NULL);
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_PENDING); /* Alpha */
    key(picker,MP_UI_KEY_BACK,MP_UI_PICK_PENDING); /* Focus returns to Alpha. */
    key(picker,MP_UI_KEY_DOWN,MP_UI_PICK_PENDING); /* Denied */
    key(picker,MP_UI_KEY_DOWN,MP_UI_PICK_PENDING); /* sample.txt */
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_SELECTED);
    selected(picker,"/media/Data/sample.txt",O_RDONLY);

    cfg.kind=MP_UI_PICK_FOLDER;
    cfg.access=MP_UI_PICK_WRITE;
    picker=mp_ui_picker_open(&cfg);
    assert(picker);
    key(picker,MP_UI_KEY_DOWN,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_TOGGLE,MP_UI_PICK_PENDING); /* Denied is not writable. */
    assert(!mp_ui_picker_path(picker)&&mp_ui_picker_take_fd(picker)<0);
    key(picker,MP_UI_KEY_BACK,MP_UI_PICK_PENDING);
    key(picker,MP_UI_KEY_TOGGLE,MP_UI_PICK_SELECTED);
    selected(picker,"/media/Data",O_RDONLY);

    picker=mp_ui_picker_open(&cfg);
    assert(picker);
    second_card(picker);
    key(picker,MP_UI_KEY_TOGGLE,MP_UI_PICK_SELECTED);
    selected(picker,"/media/SD2/Volume",O_RDONLY);

    cfg.kind=MP_UI_PICK_FILE;
    picker=mp_ui_picker_open(&cfg);
    assert(picker);
    second_card(picker);
    key(picker,MP_UI_KEY_ACCEPT,MP_UI_PICK_SELECTED);
    selected(picker,"/media/SD2/Volume/output.txt",O_WRONLY);
    char content[8]={0};
    int file=open("/media/SD2/Volume/output.txt",O_RDONLY);
    assert(file>=0&&read(file,content,4)==4&&!strcmp(content,"data"));
    close(file);

    picker=mp_ui_picker_open(&cfg);
    assert(picker);
    key(picker,MP_UI_KEY_BACK,MP_UI_PICK_CANCELLED);
    assert(!mp_ui_picker_path(picker));
    mp_ui_picker_close(picker);
}
