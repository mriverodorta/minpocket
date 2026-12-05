/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_LIBRARY_SYSTEMS_H
#define MP_LIBRARY_SYSTEMS_H
#include <ctype.h>
#include <string.h>
#include <strings.h>
struct mp_library_system_identity { const char *key, *title; };
static const struct mp_library_system_identity mp_library_systems[] = {
 {"gb","Game Boy"}, {"gbc","Game Boy Color"}, {"gba","Game Boy Advance"},
 {"nes","Nintendo Entertainment System"}, {"snes","Super Nintendo"},
 {"genesis","Sega Genesis"}, {"psx","PlayStation"}, {"ps2","PlayStation 2"},
 {"psp","PlayStation Portable"}, {"nds","Nintendo DS"}, {"n64","Nintendo 64"},
 {"dreamcast","Dreamcast"}, {"arcade","Arcade"}, {"default","Other games"}
};
#define MP_LIBRARY_SYSTEM_COUNT (sizeof mp_library_systems / sizeof mp_library_systems[0])
static unsigned mp_library_system_for_path(const char *path) {
 static const struct { const char *name; unsigned system; } aliases[] = {
  {"gb",0},{"gameboy",0},{"nintendogameboy",0},
  {"gbc",1},{"gameboycolor",1},{"nintendogameboycolor",1},
  {"gba",2},{"gameboyadvance",2},{"nintendogameboyadvance",2},
  {"nes",3},{"fc",3},{"famicom",3},{"nintendoentertainmentsystem",3},
  {"snes",4},{"sfc",4},{"supernintendo",4},{"superfamicom",4},
  {"md",5},{"gen",5},{"genesis",5},{"megadrive",5},
  {"ps",6},{"ps1",6},{"psx",6},{"playstation",6},{"sonyplaystation",6},
  {"ps2",7},{"playstation2",7},{"sonyplaystation2",7},
  {"psp",8},{"sonypsp",8},{"nds",9},{"nintendods",9},
  {"n64",10},{"nintendo64",10},{"dc",11},{"dreamcast",11},{"segadreamcast",11},
  {"arcade",12},{"fbneo",12},{"mame",12}
 };
 for (const char *p=path; p && *p;) {
  const char *end=strchr(p,'/'); if(!end)break;
  char name[256];unsigned n=0;
  /* A trailing platform tag takes priority over the descriptive folder name. */
  const char *start=p;for(const char *q=p;q<end;q++)if(*q=='(')start=q+1;
  for(const char *q=start;q<end&&n<sizeof name-1;q++)
   if(isalnum((unsigned char)*q))name[n++]=(char)tolower((unsigned char)*q);
  name[n]=0;
  for(unsigned i=0;i<sizeof aliases/sizeof aliases[0];i++)
   if(!strcmp(name,aliases[i].name))return aliases[i].system;
  p=end+1;
 }
 const char *ext=path?strrchr(path,'.'):NULL;
 if(ext){
  static const char *const extensions[]={".gb",".gbc",".gba",".nes",".sfc",".smc",".md",".gen",".nds",".n64",".z64",".v64"};
  static const unsigned systems[]={0,1,2,3,4,4,5,5,9,10,10,10};
  for(unsigned i=0;i<sizeof systems/sizeof systems[0];i++)if(!strcasecmp(ext,extensions[i]))return systems[i];
 }
 return MP_LIBRARY_SYSTEM_COUNT-1;
}
#endif
