/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_SCRAPER_PROTOCOL_H
#define MP_SCRAPER_PROTOCOL_H
#include <stdint.h>
#define MP_SCRAPER_MAGIC UINT32_C(0x4d505343)
#define MP_SCRAPER_VERSION 2u
#define MP_SCRAPER_SYSTEMS 24u
enum mp_scrape_command {MP_SCRAPE_STATUS=1,MP_SCRAPE_START,MP_SCRAPE_PAUSE,MP_SCRAPE_RESUME,MP_SCRAPE_CANCEL,MP_SCRAPE_QUIT,MP_SCRAPE_CONFIGURE,MP_SCRAPE_TEST_ACCOUNT};
enum mp_scrape_state {MP_SCRAPE_READY=1,MP_SCRAPE_RUNNING,MP_SCRAPE_PAUSED,MP_SCRAPE_FINISHED,MP_SCRAPE_CANCELLED,MP_SCRAPE_ERROR,MP_SCRAPE_TESTING};
enum mp_scrape_account {MP_SS_ACCOUNT_NONE,MP_SS_ACCOUNT_SAVED,MP_SS_ACCOUNT_CONNECTED,MP_SS_ACCOUNT_TESTING,MP_SS_ACCOUNT_ERROR};
enum mp_scrape_filter {MP_SS_ALL,MP_SS_FAVORITES,MP_SS_NO_METADATA,MP_SS_NO_IMAGE,MP_SS_NO_VIDEO,MP_SS_FOLDERS};
enum mp_scrape_content {MP_SS_NAMES=1,MP_SS_RATINGS=2,MP_SS_DETAILS=4,MP_SS_VIDEOS=8,MP_SS_SCREENSHOTS=16,MP_SS_TITLE_IMAGES=32,MP_SS_COVERS=64,MP_SS_BACK_COVERS=128,MP_SS_FANART=256};
#define MP_SS_CONTENT_COUNT 9u
#define MP_SS_CONTENT_MASK (MP_SS_NAMES|MP_SS_RATINGS|MP_SS_DETAILS|MP_SS_VIDEOS|MP_SS_SCREENSHOTS|MP_SS_TITLE_IMAGES|MP_SS_COVERS|MP_SS_BACK_COVERS|MP_SS_FANART)
#define MP_SS_DEFAULT_CONTENT (MP_SS_NAMES|MP_SS_DETAILS|MP_SS_SCREENSHOTS|MP_SS_TITLE_IMAGES|MP_SS_COVERS|MP_SS_FANART)
#define MP_SS_ART_CONTENT (MP_SS_SCREENSHOTS|MP_SS_TITLE_IMAGES|MP_SS_COVERS|MP_SS_FANART)
struct mp_scrape_options {
 uint32_t filter,content,systems_count,systems[MP_SCRAPER_SYSTEMS],all_systems;
 uint32_t region,language,retries,retry_seconds,hash_max_mib,replace,hash_search,metadata_names,fallback_regions;
};
struct mp_scrape_system {uint32_t id,count;char name[40];};
struct mp_scrape_request {uint32_t magic,version,command,reserved;struct mp_scrape_options options;char user[256],password[256];};
struct mp_scrape_status {
 uint32_t magic,version,state,total,done,failed,cached,percent;
 char title[256],stage[80],message[192];
 struct mp_scrape_options options;uint32_t account,system_count,matching,library_available;
 char user[256];struct mp_scrape_system systems[MP_SCRAPER_SYSTEMS];
};
#endif
