/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCRAPER_UI_H
#define MP_SCRAPER_UI_H
#include "protocol.h"
#include "../sdk/include/minpocket.h"
enum ss_page {SS_ACCOUNT,SS_HOME,SS_FILTER,SS_SYSTEMS,SS_CONTENT,SS_OTHER,SS_JOB};
enum ss_action {SS_NOTHING,SS_REQUEST,SS_KEYBOARD_USER,SS_KEYBOARD_PASSWORD,SS_LAUNCHER};
struct ss_ui {
 enum ss_page page;unsigned selected,ready;
 struct mp_scrape_status status;
 struct mp_scrape_options options;
 struct mp_scrape_request request;
 char user[256],password[256],notice[192];
};
extern const char *const ss_filters[6];
extern const char *const ss_content_names[MP_SS_CONTENT_COUNT];
extern const uint32_t ss_content_bits[MP_SS_CONTENT_COUNT];
extern const char *const ss_other_names[9];
void ss_ui_init(struct ss_ui *);
void ss_ui_status(struct ss_ui *,const struct mp_scrape_status *);
enum ss_action ss_ui_key(struct ss_ui *,int code);
void ss_ui_clear(void *,unsigned long);
struct ss_view;
struct ss_view *ss_view_open(void);
void ss_view_close(struct ss_view *);
int ss_view_draw(struct ss_view *,const struct ss_ui *,mp_client *,uint32_t *);
#endif
