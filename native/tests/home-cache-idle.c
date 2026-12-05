// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include "home-view.h"
#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { GAMES=32 };
static uint32_t pixels[]={0x6b3d5d,0x34665b,0x43315d,0x4d6e7a};
static struct mp_game_art art[GAMES];
static char identities[GAMES][65];
const struct mp_game_art *mp_game_background(const struct mp_game_art *a){return a;}
const char *mp_game_art_identity(const struct mp_game_art *a)
{for(unsigned i=0;i<GAMES;i++)if(a==&art[i])return identities[i];return NULL;}
const struct mp_game_assets *mp_game_asset_catalog(size_t *n){*n=0;return NULL;}

static void settle(struct mp_home_state *v)
{
 for(unsigned i=0;i<120;i++){
  assert(!mp_home_view_prepare_cache(v,&mp_theme_default,&mp_home_layout_default));
  struct pollfd p={mp_asset_cache_fd(v->assets),POLLIN,0};
  int notified=poll(&p,1,50);assert(notified>=0);
  char events[64];while(read(p.fd,events,sizeof events)>0){}
  struct mp_asset_stats stats;mp_asset_cache_stats(v->assets,&stats);
  if(!notified&&!stats.pending)return;
 }
 assert(!"A stationary Home view must stop loading and evicting artwork");
}
int main(void)
{
 struct mp_home_card cards[GAMES];
 for(unsigned i=0;i<GAMES;i++){
  art[i]=(struct mp_game_art){2,2,(const uint8_t *)pixels,NULL};
  snprintf(identities[i],sizeof identities[i],"%064x",i+1);
  cards[i]=(struct mp_home_card){identities[i],"Synthetic game","System","Description",&art[i],MP_HOME_OPEN_GAME,0};
 }
 const struct mp_home_row row={"games","Games",cards,GAMES};
 struct mp_home_state v;mp_home_view_init(&v);assert(!mp_home_view_set_rows(&v,&row,1));
 char root[]="/tmp/minpocket-home-cache-XXXXXX";assert(mkdtemp(root));
 assert(!mp_home_assets_start(&v,root,NULL,NULL));
 for(unsigned selected=0;selected<GAMES;selected+=5){
  v.index[0]=selected;
  mp_home_view_tick(&v,&mp_home_layout_default,960,720,selected*1000,0);
  settle(&v);
  struct mp_asset_stats before,after;mp_asset_cache_stats(v.assets,&before);
  assert(before.ready>0&&!before.pending&&before.bytes<=before.budget);
  for(unsigned repaint=0;repaint<24;repaint++)
   assert(!mp_home_view_prepare_cache(&v,&mp_theme_default,&mp_home_layout_default));
  settle(&v);mp_asset_cache_stats(v.assets,&after);
  assert(after.disk_hits==before.disk_hits&&after.generated==before.generated&&after.evictions==before.evictions);
 }
 mp_home_view_dispose(&v);
 puts("Home cache: a 32-game library settles after navigation; stationary repaint requests do not reload or evict assets.");
 return 0;
}
