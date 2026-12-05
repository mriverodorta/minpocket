// SPDX-License-Identifier: GPL-2.0-only
#include "direction-repeat.h"
#include "home-view.h"
#include <assert.h>
#include <stdio.h>

const struct mp_game_art *mp_game_background(const struct mp_game_art *a){return a;}
const char *mp_game_art_identity(const struct mp_game_art *a){(void)a;return NULL;}
const struct mp_game_assets *mp_game_asset_catalog(size_t *n){*n=0;return NULL;}
enum { UP=1,DOWN,LEFT,RIGHT };
static void navigate(struct mp_home_state *home,unsigned code,uint64_t now)
{
 enum mp_home_key key=code==UP?MP_HOME_UP:code==DOWN?MP_HOME_DOWN:code==LEFT?MP_HOME_LEFT:MP_HOME_RIGHT;
 mp_home_view_key(home,&mp_home_layout_default,key,now);
}
int main(void)
{
 struct mp_direction_repeat jitter={.code=RIGHT,.next_ms=400};
 assert(mp_direction_repeat_take(&jitter,410)==RIGHT);assert(jitter.next_ms==480);
 assert(!mp_direction_repeat_take(&jitter,410));
 struct mp_direction_repeat repeat={0};
 assert(mp_direction_repeat_wait(&repeat,0)==UINT_MAX);
 assert(mp_direction_repeat_input(&repeat,RIGHT,1,1000));
 assert(mp_direction_repeat_wait(&repeat,1000)==400);
 assert(!mp_direction_repeat_input(&repeat,RIGHT,1,1100));
 assert(!mp_direction_repeat_input(&repeat,RIGHT,2,1200));
 assert(!mp_direction_repeat_take(&repeat,1399));
 assert(mp_direction_repeat_take(&repeat,1400)==RIGHT);
 assert(!mp_direction_repeat_take(&repeat,1479));
 assert(mp_direction_repeat_take(&repeat,1480)==RIGHT);
 assert(mp_direction_repeat_take(&repeat,5000)==RIGHT);
 assert(!mp_direction_repeat_take(&repeat,5000));
 assert(mp_direction_repeat_wait(&repeat,5000)==80); /* No overdue burst. */
 assert(!mp_direction_repeat_input(&repeat,UP,0,5010));
 assert(repeat.code==RIGHT); /* An unrelated release does not stop the hold. */
 assert(mp_direction_repeat_input(&repeat,DOWN,1,5020));
 assert(!mp_direction_repeat_input(&repeat,RIGHT,0,5030));
 assert(repeat.code==DOWN&&mp_direction_repeat_wait(&repeat,5030)==390);
 assert(!mp_direction_repeat_input(&repeat,DOWN,0,5420));
 assert(!mp_direction_repeat_take(&repeat,5420)); /* Release wins at deadline. */
 assert(mp_direction_repeat_input(&repeat,LEFT,1,5500));
 mp_direction_repeat_cancel(&repeat);assert(!mp_direction_repeat_take(&repeat,9000));

 struct mp_home_card cards[16];
 for(unsigned i=0;i<16;i++)cards[i]=(struct mp_home_card){"fixture","Fixture title","","",NULL,MP_HOME_OPEN_GAME,0};
 const struct mp_home_row row={"games","Games",cards,16};
 struct mp_home_state home;mp_home_view_init(&home);
 assert(!mp_home_view_set_rows(&home,&row,1));
 assert(mp_direction_repeat_input(&repeat,RIGHT,1,10000));navigate(&home,RIGHT,10000);
 for(unsigned i=0;i<5;i++){
  unsigned code=mp_direction_repeat_take(&repeat,10400+i*80);assert(code==RIGHT);
  navigate(&home,code,10400+i*80);
 }
 assert(home.index[0]==6);mp_direction_repeat_cancel(&repeat);
 assert(!mp_direction_repeat_take(&repeat,12000)&&home.index[0]==6);
 mp_home_view_dispose(&home);mp_home_view_init(&home);
 assert(!mp_home_view_set_rows(&home,&row,1));
 navigate(&home,LEFT,13000);assert(home.menu_open);
 unsigned start=home.menu;
 assert(mp_direction_repeat_input(&repeat,DOWN,1,13100));navigate(&home,DOWN,13100);
 navigate(&home,mp_direction_repeat_take(&repeat,13500),13500);
 navigate(&home,mp_direction_repeat_take(&repeat,13580),13580);
 assert(home.menu==start+3);
 assert(mp_direction_repeat_input(&repeat,UP,1,13600));navigate(&home,UP,13600);
 navigate(&home,mp_direction_repeat_take(&repeat,14000),14000);
 assert(home.menu==start+1);
 mp_direction_repeat_input(&repeat,UP,0,14080);
 assert(!mp_direction_repeat_take(&repeat,14080));
 mp_home_view_dispose(&home);
 puts("Direction repeat: immediate press, 400/80ms timing, release priority, retargets, cancellation, no catch-up burst, carousel and sidebar passed.");
 return 0;
}
