/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#include "scraper.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static const struct {unsigned id;const char *tag,*name;} systems[]={
 {3,"NES","Nintendo NES"},{9,"GB","Game Boy"},{10,"GBC","Game Boy Color"},
 {12,"GBA","Game Boy Advance"},{4,"SNES","Super Nintendo"},{57,"PS1","PlayStation"},
 {1,"MD","Mega Drive"},{14,"N64","Nintendo 64"},{15,"NDS","Nintendo DS"},
 {23,"Dreamcast","Dreamcast"},{58,"PS2","PlayStation 2"},{61,"PSP","PSP"}
};
void ss_options_default(struct mp_scrape_options *o){*o=(struct mp_scrape_options){.content=MP_SS_DEFAULT_CONTENT,.all_systems=1,.retries=3,.retry_seconds=3,.hash_max_mib=384,.hash_search=1,.metadata_names=1,.fallback_regions=1};}
int ss_options_valid(const struct mp_scrape_options *o){
 if(o->filter>MP_SS_FOLDERS||o->filter==MP_SS_FAVORITES||o->filter==MP_SS_FOLDERS||(o->content&~MP_SS_CONTENT_MASK)||o->systems_count>MP_SCRAPER_SYSTEMS||o->all_systems>1||o->region>3||o->language>4||o->retries>5||o->retry_seconds>30||o->hash_max_mib<1||o->hash_max_mib>1024||o->replace>1||o->hash_search>1||o->metadata_names>1||o->fallback_regions>1)return 0;
 for(unsigned i=0;i<o->systems_count;i++){if(!o->systems[i]||o->systems[i]>10000)return 0;for(unsigned j=0;j<i;j++)if(o->systems[i]==o->systems[j])return 0;}return 1;
}
const char *ss_system_name(unsigned id){for(unsigned i=0;i<sizeof systems/sizeof *systems;i++)if(systems[i].id==id)return systems[i].name;return "Other";}
unsigned ss_system_for(const struct mp_disk_game *g){
 const char *core=mp_library_default_core(g->rom);
 if(core){if(!strcmp(core,"mgba"))return 12;if(!strcmp(core,"fceumm"))return 3;if(!strcmp(core,"mednafen_supafaust"))return 4;if(!strcmp(core,"pcsx_rearmed"))return 57;}
 const char *ext=strrchr(g->rom,'.');if(ext&&!strcasecmp(ext,".gbc"))return 10;if(ext&&!strcasecmp(ext,".gb"))return 9;
 for(unsigned i=0;i<sizeof systems/sizeof *systems;i++){
  const char *hit=strstr(g->metadata,systems[i].tag);size_t n=strlen(systems[i].tag);
  if(hit&&(hit==g->metadata||hit[-1]==' '||hit[-1]=='/')&&(!hit[n]||hit[n]==' '||hit[n]=='/'))return systems[i].id;
 }
 return 0;
}
int ss_options_save(const struct mp_scrape_options *o){
 if(!ss_options_valid(o))return -1;json_object *j=json_object_new_object(),*array=json_object_new_array();json_object_object_add(j,"version",json_object_new_int(2));
#define SAVE(k) json_object_object_add(j,#k,json_object_new_int64(o->k))
 SAVE(filter);SAVE(content);SAVE(all_systems);SAVE(region);SAVE(language);SAVE(retries);SAVE(retry_seconds);SAVE(hash_max_mib);SAVE(replace);SAVE(hash_search);SAVE(metadata_names);SAVE(fallback_regions);
#undef SAVE
 for(unsigned i=0;i<o->systems_count;i++)json_object_array_add(array,json_object_new_int64(o->systems[i]));json_object_object_add(j,"systems",array);
 const char *text=json_object_to_json_string_ext(j,JSON_C_TO_STRING_PRETTY);int rc=ss_atomic(SS_ROOT MP_DATA_SETTINGS "/screenscraper-options.json",text,strlen(text));json_object_put(j);return rc;
}
int ss_options_load(struct mp_scrape_options *o){
 ss_options_default(o);json_object *j=ss_json_file(SS_ROOT MP_DATA_SETTINGS "/screenscraper-options.json",8192);if(!j)return -1;struct mp_scrape_options parsed=*o;
#define LOAD(k) do{json_object *v=ss_field(j,#k);if(v){if(json_object_get_type(v)!=json_type_int){json_object_put(j);return -1;}int64_t n=json_object_get_int64(v);if(n<0||n>UINT32_MAX){json_object_put(j);return -1;}parsed.k=(uint32_t)n;}}while(0)
 LOAD(filter);LOAD(content);LOAD(all_systems);LOAD(region);LOAD(language);LOAD(retries);LOAD(retry_seconds);LOAD(hash_max_mib);LOAD(replace);LOAD(hash_search);LOAD(metadata_names);LOAD(fallback_regions);
#undef LOAD
 json_object *a=ss_field(j,"systems");if(a){if(json_object_get_type(a)!=json_type_array||json_object_array_length(a)>MP_SCRAPER_SYSTEMS){json_object_put(j);return -1;}parsed.systems_count=(unsigned)json_object_array_length(a);for(unsigned i=0;i<parsed.systems_count;i++){json_object *v=json_object_array_get_idx(a,i);int64_t n=json_object_get_int64(v);if(json_object_get_type(v)!=json_type_int||n<1||n>10000){json_object_put(j);return -1;}parsed.systems[i]=(unsigned)n;}}
 /* A legacy file cannot express a Fanart choice. Preserve every existing bit. */
 if(ss_number(j,"version")<2)parsed.content|=MP_SS_FANART;
 json_object_put(j);if(!ss_options_valid(&parsed))return -1;*o=parsed;return 0;
}
const char *ss_region(const struct ss_context *c){static const char *names[]={"us","eu","jp","wor"};return names[c->options.region<4?c->options.region:0];}
const char *ss_language(const struct ss_context *c){static const char *names[]={"en","es","fr","de","it"};return names[c->options.language<5?c->options.language:0];}
static int real_game(const struct mp_disk_game *g){
 if((g->flags&2)||!g->rom[0])return 0;
 int fd=ss_safe_rom(g->rom);if(fd<0)return 0;close(fd);return 1;
}
static int selected(const struct mp_scrape_options *o,const struct mp_disk_game *g,unsigned system){
 if(!system)return 0;
 if(!o->all_systems){unsigned i;for(i=0;i<o->systems_count;i++)if(o->systems[i]==system)break;if(i==o->systems_count)return 0;}
 if(o->filter==MP_SS_ALL)return 1;if(o->filter==MP_SS_FAVORITES||o->filter==MP_SS_FOLDERS)return 0;
 char path[1024];snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Metadata/%s.json",g->id);json_object *record=ss_json_file(path,3*1024*1024);int result=0;
 if(o->filter==MP_SS_NO_METADATA)result=!record||!ss_field(record,"jeu");
 if(o->filter==MP_SS_NO_IMAGE){snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Assets/%s.card.mps",g->asset);result=!g->asset[0]||access(path,R_OK);}
 if(o->filter==MP_SS_NO_VIDEO){const char *video=ss_string(ss_field(record,"media_files"),"video");result=!*video||access(video,R_OK);}
 if(record)json_object_put(record);return !!result;
}
int ss_game_selected(const struct mp_scrape_options *o,const struct mp_disk_game *g){
 return real_game(g)&&selected(o,g,ss_system_for(g));
}
void ss_summary(struct ss_context *c){
 struct mp_disk_game *games=NULL;unsigned count=0;c->status.system_count=c->status.matching=0;c->status.library_available=!ss_catalog(&games,&count);
 for(unsigned i=0;i<count;i++)if(real_game(&games[i])){
  unsigned id=ss_system_for(&games[i]);if(!id)continue;unsigned j;for(j=0;j<c->status.system_count;j++)if(c->status.systems[j].id==id)break;
  if(j==c->status.system_count&&j<MP_SCRAPER_SYSTEMS){c->status.system_count++;c->status.systems[j]=(struct mp_scrape_system){.id=id};snprintf(c->status.systems[j].name,sizeof c->status.systems[j].name,"%s",ss_system_name(id));}
  if(j<MP_SCRAPER_SYSTEMS)c->status.systems[j].count++;
  if(selected(&c->options,&games[i],id))c->status.matching++;
 }
 free(games);c->status.options=c->options;
}
