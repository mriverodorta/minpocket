/* SPDX-License-Identifier: GPL-2.0-only */
#include "home-view.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static const unsigned char index_pixel[1]={0};
static const uint32_t palette[256]={0xabcdef};
static const struct mp_game_art art={1,1,index_pixel,palette};
static uint32_t reference[960*720],visible[960*720];
int main(void)
{
 struct mp_home_card cards[8];
 for(unsigned i=0;i<8;i++)cards[i]=(struct mp_home_card){"arbitrary","Visible title","2000 / TEST","Description for the selected item.",&art,MP_HOME_OPEN_GAME,0};
 /* A missing off-screen image must not change the next shelf's vertical position. */
 cards[7].art=NULL;cards[7].title="An off-screen title with enough words for multiple lines";
 struct mp_home_card console={"console","Console","","",NULL,MP_HOME_OPEN_LIBRARY,0};
 struct mp_home_row rows[]={{"games","Games",cards,8},{"consoles","Consoles",&console,1}};
 for(unsigned test=0;test<3;test++){
  struct mp_home_state *full=calloc(1,sizeof *full),*trimmed=calloc(1,sizeof *trimmed);assert(full&&trimmed);
  mp_home_view_init(full);assert(!mp_home_view_set_rows(full,rows,2));
  unsigned selection=test==0?0:test==1?3:6;int scroll=test==0?0:test==1?248:992;
  full->index[0]=full->previous[0]=selection;full->captions[0].index=selection;full->horizontal_px[0]=scroll;
  struct mp_home_startup_plan plan;assert(!mp_home_view_startup_plan(full,&mp_home_layout_default,960,720,&plan));
  if(!test){assert(plan.first==0&&plan.last==4&&plan.visible_mask==15);}
  assert(plan.first<=selection&&plan.last>selection&&plan.last<=8);
  struct mp_home_card subset[8];unsigned count=plan.last-plan.first;
  for(unsigned i=0;i<count;i++){subset[i]=cards[plan.first+i];if(plan.first+i!=selection){subset[i].metadata="";subset[i].description="";}}
  struct mp_home_row compact[]={{"games","Games",subset,count},rows[1]};
  mp_home_view_init(trimmed);assert(!mp_home_view_set_rows(trimmed,compact,2));
  trimmed->index[0]=trimmed->previous[0]=selection-plan.first;trimmed->captions[0].index=selection-plan.first;
  trimmed->horizontal_px[0]=scroll-(int)plan.first*248;
  trimmed->startup_geometry=1;trimmed->startup_heading=plan.row_heading;trimmed->startup_row_height=plan.row_height;
  struct mp_font_surface a={reference,960,720,720,1},b={visible,960,720,720,1};
  mp_home_view_draw(full,&mp_theme_default,&mp_home_layout_default,&a,NULL,NULL);
  mp_home_view_draw(trimmed,&mp_theme_default,&mp_home_layout_default,&b,NULL,NULL);
  assert(!memcmp(reference,visible,sizeof reference));
  assert(!mp_home_view_set_rows(trimmed,rows,2)&&!trimmed->startup_geometry);
  free(full);free(trimmed);
 }
 puts("Visible-only planning: exact pixels, partial cards, saved scroll and missing off-screen art passed.");return 0;
}
