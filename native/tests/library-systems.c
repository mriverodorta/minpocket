/* SPDX-License-Identifier: GPL-2.0-only */
#include "../runtime-home.c"
#include <assert.h>
int main(void){
 assert(mp_library_system_for_path("Roms/Nintendo - Game Boy Advance/game.zip")==2);
 assert(mp_library_system_for_path("Roms/Nintendo (GBA)/nested/game.zip")==2);
 assert(mp_library_system_for_path("Roms/psx/game.chd")==6);
 assert(mp_library_system_for_path("Roms/ps2/game.iso")==7);
 assert(mp_library_system_for_path("Roms/unknown/game.gbc")==1);
 struct mp_runtime r={.initialized=1,.count=5};r.games=calloc(r.count,sizeof *r.games);
 const char *paths[]={"Roms/gba/a.gba","Roms/psx/a.chd","Roms/gba/b.zip","Roms/ps2/placeholder.iso",""};
 for(unsigned i=0;i<5;i++){snprintf(r.games[i].disk.rom,512,"%s",paths[i]);r.games[i].disk.flags=i==3?2:1;}
 assert(library_system_count(&r)==2);struct mp_home_system sys;
 assert(library_system(&r,0,&sys)&&!strcmp(sys.key,"gba")&&sys.count==2);
 assert(library_system(&r,1,&sys)&&!strcmp(sys.key,"psx")&&sys.count==1);
 assert(!library_system(&r,2,&sys));assert(library_game_index(&r,0,0)==0);
 assert(library_game_index(&r,0,1)==2);assert(library_game_index(&r,1,0)==1);
 assert(library_game_index(&r,0,2)==~0u);clear_catalog(&r);
 r.initialized=0;assert(library_system_count(&r)==0);
 puts("Console grouping: aliases, archive/disc folders, placeholders, filtered launch indices and deferred startup passed");
}
