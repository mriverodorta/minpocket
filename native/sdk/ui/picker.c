#include "../include/minpocket-controls.h"
#include "../include/minpocket-appearance.h"
/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include "directory.h"
#include "../include/minpocket-picker.h"
#include "../../library-paths.h"
#include "../../button-prompts.h"
#include "../../button-prompts-extended.h"
#include <errno.h>
#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

struct mp_ui_picker {
    struct mp_directory directory;
    mp_ui_list *rows;
    size_t row_count;
    enum mp_ui_picker_kind kind;
    enum mp_ui_picker_access access;
    enum mp_ui_picker_result result;
    int selected_fd;
    unsigned places,place;
    char title[80],path[4096],message[128];
};

static const char *const roots[]={MP_DATA_ROOT,MP_SD2_ROOT};
static const char *const places[]={"Primary Data","Second SD card"};

static int picker_row(void *context,size_t index,mp_ui_row *row)
{
    const struct mp_ui_picker *picker=context;
    const struct mp_dir_entry *entry=&picker->directory.entries[index];
    row->cells[0]=(mp_ui_cell){.kind=MP_UI_TEXT,.text=entry->name};
    row->cells[1]=(mp_ui_cell){.kind=MP_UI_TEXT,.text=entry->kind==MP_DIR_FOLDER?"Folder":"File"};
    return 0;
}

static void refresh_list(mp_ui_picker *picker)
{
    size_t count=0;
    for(;count<picker->directory.count;count++){
        enum mp_dir_kind kind=picker->directory.entries[count].kind;
        if(kind==MP_DIR_OTHER||(picker->kind==MP_UI_PICK_FOLDER&&kind!=MP_DIR_FOLDER))
            break;
    }
    picker->row_count=count;
    mp_ui_list_count(picker->rows,count);
    if(count)mp_ui_list_focus(picker->rows,picker->directory.cursor<count?picker->directory.cursor:0);
}

static int make_path(const mp_ui_picker *picker,const char *name,char *path,size_t capacity)
{
    const struct mp_directory *directory=&picker->directory;
    size_t used=0;
    for(unsigned i=0;i<directory->depth;i++){
        int written=snprintf(path+used,capacity-used,"%s%s",i?"/":"",
            i?directory->names[i]:roots[directory->volume]);
        if(written<0||(size_t)written>=capacity-used){errno=ENAMETOOLONG;return -1;}
        used+=(size_t)written;
    }
    if(name){
        int written=snprintf(path+used,capacity-used,"/%s",name);
        if(written<0||(size_t)written>=capacity-used){errno=ENAMETOOLONG;return -1;}
    }
    return 0;
}

static void error_message(mp_ui_picker *picker,int error)
{
    const char *message=(error==EACCES||error==EROFS||error==EPERM)?"Write access is unavailable here.":
                        error==ENAMETOOLONG?"This path is too long.":
                        error==ENODEV||error==ENOENT?"The folder or card is no longer available.":
                        "Could not open the selection.";
    snprintf(picker->message,sizeof picker->message,"%s",message);
}

mp_ui_picker *mp_ui_picker_open(const mp_ui_picker_config *config)
{
    if(!config||(unsigned)config->kind>MP_UI_PICK_FOLDER||(unsigned)config->access>MP_UI_PICK_WRITE){
        errno=EINVAL;
        return NULL;
    }
    mp_ui_picker *picker=calloc(1,sizeof *picker);
    if(!picker)return NULL;
    picker->selected_fd=-1;
    picker->kind=config->kind;
    picker->access=config->access;
    snprintf(picker->title,sizeof picker->title,"%s",config->title?config->title:
             config->kind==MP_UI_PICK_FILE?"Choose file":"Choose folder");
    static const mp_ui_column columns[]={
        {.weight=4,.align=MP_UI_LEFT},{.weight=1,.align=MP_UI_RIGHT}
    };
    const mp_ui_list_config list={.columns=columns,.column_count=2,.row_height=38,
        .row=picker_row,.data=picker,.empty_text="No matching entries."};
    picker->rows=mp_ui_list_open(&list);
    if(!picker->rows){
        mp_ui_picker_close(picker);
        return NULL;
    }
    if(mp_ui_directory_open(&picker->directory,roots[0],0))
        error_message(picker,errno);
    refresh_list(picker);
    return picker;
}

void mp_ui_picker_close(mp_ui_picker *picker)
{
    if(!picker)return;
    if(picker->selected_fd>=0)close(picker->selected_fd);
    mp_ui_directory_close(&picker->directory);
    mp_ui_list_close(picker->rows);
    free(picker);
}

static void choose(mp_ui_picker *picker,const char *file)
{
    const struct mp_directory *directory=&picker->directory;
    bool write=picker->access==MP_UI_PICK_WRITE;
    if(!directory->depth||(directory->volume&&directory->depth==1)){
        snprintf(picker->message,sizeof picker->message,"Open a storage volume first.");
        return;
    }
    if(write&&!file&&!mp_ui_directory_writable(directory)){
        error_message(picker,EACCES);
        return;
    }
    if(make_path(picker,file,picker->path,sizeof picker->path)){
        error_message(picker,errno);
        return;
    }
    int flags=file?(write?O_WRONLY:O_RDONLY):O_RDONLY|O_DIRECTORY;
    int fd=openat(mp_ui_directory_fd(directory),file?file:".",
                  flags|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0){error_message(picker,errno);return;}
    struct stat st,path;
    if(fstat(fd,&st)||stat(picker->path,&path)||
       (file&&!S_ISREG(st.st_mode))||st.st_dev!=path.st_dev||st.st_ino!=path.st_ino){
        close(fd);
        error_message(picker,ENOENT);
        return;
    }
    picker->selected_fd=fd;
    picker->result=MP_UI_PICK_SELECTED;
}

enum mp_ui_picker_result mp_ui_picker_key(mp_ui_picker *picker,enum mp_ui_input_key key)
{
    if(!picker)return MP_UI_PICK_CANCELLED;
    if(picker->result!=MP_UI_PICK_PENDING||key==MP_UI_KEY_NONE)return picker->result;
    if(key==MP_UI_KEY_MENU){
        picker->places^=1;
        picker->place=picker->directory.volume;
        return picker->result;
    }
    if(picker->places){
        if(key==MP_UI_KEY_UP||key==MP_UI_KEY_DOWN)picker->place^=1;
        else if(key==MP_UI_KEY_BACK)picker->places=0;
        else if(key==MP_UI_KEY_ACCEPT){
            if(mp_ui_directory_open(&picker->directory,roots[picker->place],picker->place))
                error_message(picker,errno);
            else{
                picker->message[0]=0;
                picker->places=0;
                refresh_list(picker);
            }
        }
        return picker->result;
    }
    if(key==MP_UI_KEY_BACK){
        if(picker->directory.depth<2)picker->result=MP_UI_PICK_CANCELLED;
        else if(mp_ui_directory_parent(&picker->directory))error_message(picker,errno);
        else{picker->message[0]=0;refresh_list(picker);}
    }else if(key==MP_UI_KEY_TOGGLE&&picker->kind==MP_UI_PICK_FOLDER){
        choose(picker,NULL);
    }else if(key==MP_UI_KEY_ACCEPT){
        size_t row=mp_ui_list_focused(picker->rows);
        if(row<picker->directory.count){
            struct mp_dir_entry *entry=&picker->directory.entries[row];
            mp_ui_directory_select(&picker->directory,row);
            if(entry->kind==MP_DIR_FOLDER){
                if(mp_ui_directory_enter(&picker->directory))error_message(picker,errno);
                else{picker->message[0]=0;refresh_list(picker);}
            }else if(entry->kind==MP_DIR_FILE&&picker->kind==MP_UI_PICK_FILE)choose(picker,entry->name);
        }
    }else{
        if(key==MP_UI_KEY_LEFT||key==MP_UI_KEY_RIGHT){
            size_t row=mp_ui_list_focused(picker->rows);
            if(row!=SIZE_MAX){
                size_t target=key==MP_UI_KEY_LEFT?(row>11?row-11:0):row+11;
                size_t count=picker->row_count;
                if(count)mp_ui_list_focus(picker->rows,target<count?target:count-1);
            }
        }else (void)mp_ui_list_key(picker->rows,key);
        size_t row=mp_ui_list_focused(picker->rows);
        if(row!=SIZE_MAX)mp_ui_directory_select(&picker->directory,row);
    }
    return picker->result;
}

enum mp_ui_picker_result mp_ui_picker_input(mp_ui_picker *picker,const mp_event *event)
{
    enum mp_ui_input_key key=mp_ui_input(event);
    if(event&&event->type==MP_EVENT_INPUT&&event->a==EV_KEY&&event->c==1){
        if(event->b==BTN_SELECT)key=MP_UI_KEY_MENU;
        else if(event->b==BTN_START)key=MP_UI_KEY_TOGGLE;
        else if(event->b==BTN_NORTH||event->b==BTN_WEST)key=MP_UI_KEY_NONE;
    }
    return mp_ui_picker_key(picker,key);
}

const char *mp_ui_picker_path(const mp_ui_picker *picker)
{
    return picker&&picker->result==MP_UI_PICK_SELECTED?picker->path:NULL;
}

int mp_ui_picker_take_fd(mp_ui_picker *picker)
{
    if(!picker)return -1;
    int fd=picker->selected_fd;
    picker->selected_fd=-1;
    return fd;
}

static int legend(const mp_ui_surface *surface,mp_ui_bounds box,int right,
                  const uint8_t *mask,const char *text,uint32_t color)
{
    int width=(int)mp_font_width_px(text,UI_SMALL);
    int left=right-width-38;
    mp_ui_cell icon={.kind=MP_UI_ICON,.mask=mask,.width=32,.height=32,.stride=32};
    mp_ui_bounds area={left,box.y,32,box.height};
    ui_mask(surface,area,box,&icon,MP_UI_CENTER,color);
    ui_text(surface,(mp_ui_bounds){left+38,box.y,width,box.height},box,UI_SMALL,text,MP_UI_LEFT,color);
    return left-16;
}

void mp_ui_picker_draw(mp_ui_picker *picker,const mp_ui_surface *surface,const mp_ui_theme *configured)
{
    if(!picker||picker->result!=MP_UI_PICK_PENDING||!ui_surface_valid(surface))return;
    mp_ui_theme defaults=mp_ui_default_theme();
    const mp_ui_theme *theme=configured?configured:&defaults;
    int w=ui_min((int)surface->width-24,800),h=ui_min((int)surface->height-40,608);
    if(w<320||h<220)return;
    mp_ui_layout_item item={(unsigned)h,0,(unsigned)w};mp_ui_bounds panel;
    if(mp_ui_layout_arrange(ui_viewport(surface),MP_UI_LAYOUT_COLUMN,0,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_MIDDLE,MP_UI_LAYOUT_FLOOR,&item,1,&panel))return;
    ui_dim(surface);
    ui_fill(surface,panel,theme->background);
    ui_outline(surface,panel,theme->divider);
    ui_fill(surface,(mp_ui_bounds){panel.x,panel.y,w,2},theme->focus);
    int x=panel.x+20,y=panel.y+18,inner=w-40;
    ui_text(surface,(mp_ui_bounds){x,y,inner,36},panel,UI_TITLE,
            picker->places?"Places":picker->title,MP_UI_LEFT,theme->focus);
    char path[4096]="";
    if(picker->directory.depth&&make_path(picker,NULL,path,sizeof path))path[0]=0;
    if(!picker->places){
        unsigned volume=picker->directory.volume;
        const char *suffix=*path?path+strlen(roots[volume]):"";
        char breadcrumb[sizeof path+24];
        snprintf(breadcrumb,sizeof breadcrumb,"%s%s",places[volume],suffix);
        ui_text(surface,(mp_ui_bounds){x,y+40,inner,28},panel,UI_SMALL,
                breadcrumb,MP_UI_LEFT,theme->muted);
    }
    mp_ui_bounds body={x,y+78,inner,h-170};
    if(!picker->places)mp_ui_list_draw(picker->rows,surface,body,theme,1);
    else for(unsigned i=0;i<2;i++){
        mp_ui_bounds row={body.x,body.y+44*(int)i,body.width,42};
        ui_fill(surface,row,i==picker->place?theme->focused_row:theme->panel);
        row.x+=12;row.width-=24;
        ui_text(surface,row,body,UI_BODY,places[i],MP_UI_LEFT,theme->text);
    }
    if(*picker->message||(!picker->places&&picker->directory.limited))
        ui_text(surface,(mp_ui_bounds){x,panel.y+h-81,inner,34},panel,UI_SMALL,
                *picker->message?picker->message:"Showing up to 65,536 entries.",
                MP_UI_LEFT,*picker->message?theme->danger:theme->muted);
    if(!mp_ui_button_hints())return;
    mp_ui_bounds footer={x,panel.y+h-48,inner,34};
    int right=footer.x+footer.width;
    right=legend(surface,footer,right,mp_ui_controls_back_glyph(),
                 picker->places?"Back":picker->directory.depth>1?"Up":"Cancel",theme->text);
    size_t focused=mp_ui_list_focused(picker->rows);
    if(picker->places||focused<picker->row_count)
        right=legend(surface,footer,right,mp_ui_controls_confirm_glyph(),
                    picker->places||picker->directory.entries[focused].kind==MP_DIR_FOLDER?
                    "Open":"Select file",theme->text);
    if(!picker->places){
        if(picker->kind==MP_UI_PICK_FOLDER)
            right=legend(surface,footer,right,mp_icon_font_mp1_button_start_outline,"Select folder",theme->text);
        (void)legend(surface,footer,right,mp_icon_font_mp1_button_select_outline,"Places",theme->text);
    }
}
