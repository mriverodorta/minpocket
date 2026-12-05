// SPDX-License-Identifier: GPL-2.0-only
#include "asset-cache.h"
#include "home-layout.h"
#include "theme.h"
#include <stdio.h>
static int emit(const char *root,const char *game,const char *role,struct mp_asset_spec spec,int *first)
{
 char key[160];if(mp_asset_key(&spec,key,sizeof key)||mp_asset_prepare_file(root,&spec))return -1;
 printf("%s{\"game\":\"%s\",\"role\":\"%s\",\"key\":\"%s\",\"width\":%u,\"height\":%u,\"source_identity\":\"%s\"}",*first?"":",\n",game,role,key,spec.width,spec.height,spec.identity);*first=0;return 0;
}
int main(int argc,char **argv)
{
 if(argc!=2)return 2;size_t count;const struct mp_game_assets *games=mp_game_asset_catalog(&count);const struct mp_home_layout *l=&mp_home_layout_default;int first=1;
 puts("[");
 for(size_t i=0;i<count;i++){
  struct mp_asset_spec bg={games[i].background,games[i].background_identity,MP_ASSET_CURVED_BACKGROUND,mp_home_artwork_width(l,960),720*l->artwork_height_percent/100,mp_theme_default.status.box.background,l->mask_clear_left_percent,l->mask_vertical_inset_percent,l->mask_text_shade_percent};
  if(emit(argv[1],games[i].id,"background",bg,&first))return 1;
  for(unsigned focus=0;focus<2;focus++){
   unsigned w=l->card_width,h=l->card_height;if(focus){w+=w*(l->focus_percent-100)/100;h+=h*(l->focus_percent-100)/100;}
   unsigned fitw=w,fith=(unsigned)((unsigned long long)w*games[i].card->height/games[i].card->width);if(fith>h){fith=h;fitw=(unsigned)((unsigned long long)h*games[i].card->width/games[i].card->height);}
   struct mp_asset_spec card={games[i].card,games[i].card_identity,MP_ASSET_CARD,fitw,fith,0,0,0,0};
   if(emit(argv[1],games[i].id,focus?"card-selected":"card-normal",card,&first))return 1;
  }
 }
 puts("\n]");return 0;
}
