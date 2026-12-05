/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define main ss_worker_main
#include "../scraper/worker.c"
#undef main
#include "../asset-cache.h"
#include "../asset-codec.h"
#include "../theme.h"
#include <assert.h>
#include <sys/wait.h>
#include <signal.h>
#include <dirent.h>
#include <png.h>
static int missing_fanart,title_mode,title_us_requests,title_wor_requests;
int __real_ss_fetch(struct ss_context *,const char *,const char *,const char *,unsigned,struct ss_buffer *);
static void *green_png(size_t *size){
 const unsigned char rgba[]={0,255,0,255,0,255,0,255,0,255,0,255,0,255,0,255};png_image image={.version=PNG_IMAGE_VERSION,.width=2,.height=2,.format=PNG_FORMAT_RGBA};png_alloc_size_t bytes=0;assert(png_image_write_to_memory(&image,NULL,&bytes,0,rgba,0,NULL));void *png=malloc(bytes);assert(png&&png_image_write_to_memory(&image,png,&bytes,0,rgba,0,NULL));*size=bytes;return png;
}
int __wrap_ss_fetch(struct ss_context *c,const char *endpoint,const char *query,const char *unused,unsigned limit,struct ss_buffer *out){
 if(missing_fanart&&!strcmp(endpoint,"mediaJeu.php")&&query&&strstr(query,"fanart")){memset(out,0,sizeof *out);return 404;}
 /* ScreenScraper lists Mega Man X2 sstitle(us) but answers it with a 200 text body; sstitle(wor) is served. */
 if(title_mode&&!strcmp(endpoint,"mediaJeu.php")&&query&&strstr(query,"media=sstitle%28")){memset(out,0,sizeof *out);c->failure[0]=0;
  if(strstr(query,"%28us%29")){title_us_requests++;out->data=(unsigned char *)strdup("NOMEDIA");out->size=7;return 200;}
  title_wor_requests++;if(title_mode==2){snprintf(c->failure,sizeof c->failure,"HTTP 500");return 500;}
  out->data=green_png(&out->size);return 200;}
 return __real_ss_fetch(c,endpoint,query,unused,limit,out);
}
static void directory(const char *suffix){char path[1024];snprintf(path,sizeof path,"%s%s",SS_ROOT,suffix);assert(!ss_mkdir(path));}
static void solid_original(const char *name,uint32_t color){
 unsigned char rgba[16];for(unsigned i=0;i<4;i++){rgba[i*4]=color>>16&255;rgba[i*4+1]=color>>8&255;rgba[i*4+2]=color&255;rgba[i*4+3]=255;}
 png_image image={.version=PNG_IMAGE_VERSION,.width=2,.height=2,.format=PNG_FORMAT_RGBA};png_alloc_size_t bytes=0;assert(png_image_write_to_memory(&image,NULL,&bytes,0,rgba,0,NULL));void *png=malloc(bytes);assert(png&&png_image_write_to_memory(&image,png,&bytes,0,rgba,0,NULL));char path[1024];snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Media/test-game/%s-us.png",name);assert(!ss_atomic(path,png,bytes));free(png);
}
static void write_artwork_record(unsigned available){
 json_object *record=json_object_new_object(),*game=json_object_new_object(),*system=json_object_new_object(),*media=json_object_new_array();
 json_object_object_add(record,"fingerprint",json_object_new_string("provider-id"));json_object_object_add(record,"gameid",json_object_new_int(7));json_object_object_add(record,"systemid",json_object_new_int(12));json_object_object_add(record,"complete",json_object_new_int(1));json_object_object_add(record,"content",json_object_new_int(MP_SS_ART_CONTENT));json_object_object_add(record,"asset_version",json_object_new_int(3));
 json_object_object_add(game,"id",json_object_new_int(7));json_object_object_add(system,"id",json_object_new_int(12));json_object_object_add(game,"systeme",system);
 const char *types[]={"fanart","sstitle","box-2D","ss"};for(unsigned i=0;i<4;i++)if(available&(1u<<i)){json_object *m=json_object_new_object();json_object_object_add(m,"type",json_object_new_string(types[i]));json_object_object_add(m,"region",json_object_new_string("us"));json_object_object_add(m,"format",json_object_new_string("png"));json_object_array_add(media,m);}
 json_object_object_add(game,"medias",media);json_object_object_add(record,"jeu",game);const char *text=json_object_to_json_string(record);assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",text,strlen(text)));json_object_put(record);
}
static uint32_t prepared_color(const struct mp_disk_game *game,const char *role,char identity[65]){
 char path[1024];snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Assets/%s.%s.mps",game->asset,role);assert(!prepared_identity(path,identity));FILE *f=fopen(path,"rb");assert(f);struct mp_art_header h;uint32_t pixel;assert(fread(&h,sizeof h,1,f)==1&&!memcmp(h.magic,"MPART2\0",8)&&fread(&pixel,4,1,f)==1);fclose(f);return pixel;
}
static void artwork_fallbacks(struct mp_disk_game games[2]){
 directory(MP_DATA_LIBRARY "/Media/test-game");solid_original("fanart",0xff0000);solid_original("sstitle",0x00ff00);solid_original("box-2D",0x0000ff);solid_original("ss",0xffff00);
 struct ss_context c={.mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER,.offline_only=1};ss_options_default(&c.options);c.options.content=MP_SS_ART_CONTENT;
 unsigned available=15;const char *expected[]={"fanart","sstitle","box-2D","none"};uint32_t colors[]={0xff0000,0x00ff00,0x0000ff,mp_theme_default.status.box.background};char first_card[65]={0};
 for(unsigned scenario=0;scenario<4;scenario++){
  write_artwork_record(available);struct mp_catalog_header h={.magic="MPLIB1",.version=1,.count=2,.bytes=sizeof(struct mp_disk_game)*2,.crc=ss_crc32(games,sizeof(struct mp_disk_game)*2)};unsigned char catalog[sizeof h+sizeof(struct mp_disk_game)*2];memcpy(catalog,&h,sizeof h);memcpy(catalog+sizeof h,games,sizeof(struct mp_disk_game)*2);assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",catalog,sizeof catalog));
  assert(!current_cached(&c,&games[0])&&can_work_offline(&c,&games[0]));assert(!process_game(&c,&games[0]));char card[65],background[65];assert(prepared_color(&games[0],"card",card)==0xffff00);assert(prepared_color(&games[0],"background",background)==colors[scenario]);if(!scenario)snprintf(first_card,sizeof first_card,"%s",card);else assert(!strcmp(first_card,card));
  json_object *record=ss_json_file(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",1024*1024);assert(record&&!strcmp(ss_string(record,"background_type"),expected[scenario])&&ss_number(record,"artwork_policy")==2);const char *source=ss_string(ss_field(record,"media_files"),"background");assert(!strstr(source,"/ss-us.png"));json_object_put(record);assert(current_cached(&c,&games[0]));
  if(scenario<3){char path[1024];snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Media/test-game/%s-us.png",expected[scenario]);assert(!unlink(path));
   if(!scenario){write_artwork_record(15);missing_fanart=1;c.offline_only=0;assert(!process_game(&c,&games[0]));assert(prepared_color(&games[0],"background",background)==0x00ff00);assert(prepared_color(&games[0],"card",card)==0xffff00);missing_fanart=0;c.offline_only=1;}
   available&=~(1u<<scenario);}
 }
 /* Fanart-only updates retain a prepared screenshot when its original is absent. */
 solid_original("fanart",0xff0000);assert(!unlink(SS_ROOT MP_DATA_LIBRARY "/Media/test-game/ss-us.png"));write_artwork_record(9);c.options.content=MP_SS_FANART;assert(can_work_offline(&c,&games[0]));assert(!process_game(&c,&games[0]));char card[65],background[65];assert(prepared_color(&games[0],"card",card)==0xffff00&&!strcmp(card,first_card));assert(prepared_color(&games[0],"background",background)==0xff0000);
}
/* One unservable region must neither fail the game nor hide its artwork and description (Mega Man X2 on the MP1). */
static void unavailable_region(struct mp_disk_game games[2]){
 const char *media_dir=SS_ROOT MP_DATA_LIBRARY "/Media/test-game";char path[1024];
 const char *names[]={"fanart","sstitle","box-2D","ss"};for(unsigned i=0;i<4;i++){snprintf(path,sizeof path,"%s/%s-us.png",media_dir,names[i]);unlink(path);snprintf(path,sizeof path,"%s/%s-wor.png",media_dir,names[i]);unlink(path);}
 solid_original("ss",0xffff00);
 const char *record="{\"fingerprint\":\"provider-id\",\"gameid\":7,\"systemid\":12,\"jeu\":{\"id\":7,\"systeme\":{\"id\":12},\"noms\":[{\"region\":\"us\",\"text\":\"Provider title\"}],\"synopsis\":[{\"langue\":\"en\",\"text\":\"Provider description\"}],\"medias\":[{\"type\":\"ss\",\"region\":\"us\",\"format\":\"png\"},{\"type\":\"sstitle\",\"region\":\"wor\",\"format\":\"png\"},{\"type\":\"sstitle\",\"region\":\"us\",\"format\":\"png\"}]}}";
 struct ss_context c={.mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER};ss_options_default(&c.options);c.options.content=MP_SS_SCREENSHOTS|MP_SS_TITLE_IMAGES|MP_SS_DETAILS;c.options.retries=0;c.request_delay_ms=1;
 /* Transient failure of the only served region: artwork and description are still published, the game retries. */
 games[0].description[0]=0;games[0].asset[0]=0;assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",record,strlen(record)));
 title_mode=2;title_us_requests=title_wor_requests=0;assert(process_game(&c,&games[0])==-1);assert(title_us_requests==1&&title_wor_requests==1);
 assert(!strcmp(games[0].description,"Provider description")&&games[0].asset[0]);char id[65];assert(prepared_color(&games[0],"card",id)==0xffff00);
 json_object *saved=ss_json_file(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",1024*1024);assert(saved&&!ss_number(saved,"complete")&&!strcmp(ss_string(ss_field(saved,"fields"),"description"),"Provider description"));json_object_put(saved);
 assert(!current_cached(&c,&games[0]));
 /* The listed us file is not served (200 NOMEDIA): fall back to wor, complete the game, then reuse wor offline. */
 games[0].description[0]=0;assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",record,strlen(record)));
 title_mode=1;title_us_requests=title_wor_requests=0;assert(!process_game(&c,&games[0]));assert(title_us_requests==1&&title_wor_requests==1);
 snprintf(path,sizeof path,"%s/sstitle-wor.png",media_dir);assert(!access(path,R_OK));snprintf(path,sizeof path,"%s/sstitle-us.png",media_dir);assert(access(path,F_OK));
 assert(!strcmp(games[0].description,"Provider description"));assert(prepared_color(&games[0],"background",id)==0x00ff00);
 saved=ss_json_file(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",1024*1024);assert(saved&&ss_number(saved,"complete")&&!strcmp(ss_string(saved,"background_type"),"sstitle")&&strstr(ss_string(ss_field(saved,"media_files"),"title_image"),"/sstitle-wor.png"));json_object_put(saved);
 assert(current_cached(&c,&games[0])&&can_work_offline(&c,&games[0]));
 c.options.replace=0;title_us_requests=title_wor_requests=0;assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",record,strlen(record)));assert(can_work_offline(&c,&games[0]));c.offline_only=1;assert(!process_game(&c,&games[0]));assert(!title_us_requests&&!title_wor_requests);
 /* T111: the listed us entry is an alias whose url asks for sstitle(wor): request exactly that (no NOMEDIA round
  * trip), keep the media parameter in the record and never the url's credentials. */
 const char *alias="{\"fingerprint\":\"provider-id\",\"gameid\":7,\"systemid\":12,\"jeu\":{\"id\":7,\"systeme\":{\"id\":12},\"noms\":[{\"region\":\"us\",\"text\":\"Provider title\"}],\"synopsis\":[{\"langue\":\"en\",\"text\":\"Provider description\"}],\"medias\":[{\"type\":\"ss\",\"region\":\"us\",\"format\":\"png\"},{\"type\":\"sstitle\",\"region\":\"us\",\"format\":\"png\",\"url\":\"https://neoclone.screenscraper.fr/api2/mediaJeu.php?devid=d&devpassword=p&softname=s&ssid=u&sspassword=q&systemeid=12&jeuid=7&media=sstitle%28wor%29\"}]}}";
 snprintf(path,sizeof path,"%s/sstitle-wor.png",media_dir);unlink(path);
 c.offline_only=0;c.options.replace=0;title_mode=1;title_us_requests=title_wor_requests=0;assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",alias,strlen(alias)));
 assert(!process_game(&c,&games[0]));assert(!title_us_requests&&title_wor_requests==1);
 snprintf(path,sizeof path,"%s/sstitle-us.png",media_dir);assert(!access(path,R_OK));
 saved=ss_json_file(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",1024*1024);assert(saved);
 const char *stored=json_object_to_json_string(saved);assert(strstr(stored,"\"media\": \"sstitle(wor)\"")||strstr(stored,"\"media\":\"sstitle(wor)\""));
 assert(!strstr(stored,"devpassword")&&!strstr(stored,"sspassword"));json_object_put(saved);
 c.options.replace=0;
 title_mode=0;
}
static void palette_image(unsigned colors){
 const unsigned w=256,h=4;unsigned char rgba[w*h*4];uint32_t expected[w*h];
 for(unsigned i=0;i<w*h;i++){unsigned c=i%colors;expected[i]=(c*65537u)&0xffffff;rgba[i*4]=(unsigned char)(expected[i]>>16);rgba[i*4+1]=(unsigned char)(expected[i]>>8);rgba[i*4+2]=(unsigned char)expected[i];rgba[i*4+3]=255;}
 png_image image={.version=PNG_IMAGE_VERSION,.width=w,.height=h,.format=PNG_FORMAT_RGBA};png_alloc_size_t size=0;assert(png_image_write_to_memory(&image,NULL,&size,0,rgba,0,NULL));void *png=malloc(size);assert(png&&png_image_write_to_memory(&image,png,&size,0,rgba,0,NULL));
 char identity[65],path[1024];snprintf(path,sizeof path,SS_ROOT MP_DATA_LIBRARY "/Media/palette-%u.mps",colors);assert(!ss_image(png,size,path,identity));free(png);
 int fd=open(path,O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));void *file=malloc((size_t)st.st_size);assert(file&&read(fd,file,(size_t)st.st_size)==st.st_size);close(fd);struct mp_art_header header;memcpy(&header,file,sizeof header);const uint32_t *body=(const uint32_t *)((const char *)file+sizeof header);
 int indexed=1;assert(!memcmp(header.magic,"MPART1\0",8));assert(header.bytes==1024+w*h);assert((size_t)st.st_size==sizeof header+header.bytes);assert(header.crc==ss_crc32(body,header.bytes));
 const uint8_t *indices=(const uint8_t *)body+1024;uint64_t error=0;for(unsigned i=0;i<w*h;i++){uint32_t actual=body[indices[i]];if(colors<=256)assert(actual==expected[i]);for(unsigned shift=0;shift<24;shift+=8){int d=(int)((actual>>shift)&255)-(int)((expected[i]>>shift)&255);error+=(unsigned)(d*d);}}assert(error<=40u*3*w*h);
 assert(!ss_prepare(path,identity,0));assert(!ss_prepare(path,identity,1));
 /* Replacing the storage representation must not alter cached render keys. */
 if(indexed&&colors<=256){struct mp_art_header rgb=header;memcpy(rgb.magic,"MPART2\0",8);rgb.bytes=sizeof expected;rgb.crc=ss_crc32(expected,sizeof expected);unsigned char raw[sizeof rgb+sizeof expected];memcpy(raw,&rgb,sizeof rgb);memcpy(raw+sizeof rgb,expected,sizeof expected);assert(!ss_atomic(path,raw,sizeof raw));assert(!ss_prepare(path,identity,0));}
 free(file);
}
int main(void){
 assert(!ss_mkdir(SS_ROOT));directory("/Games");directory(MP_DATA_SYSTEM);directory(MP_DATA_SETTINGS);directory(MP_DATA_LIBRARY);directory(MP_DATA_LIBRARY "/Assets");directory(MP_DATA_LIBRARY "/Media");directory(MP_DATA_LIBRARY "/Metadata");directory(MP_DATA_CACHE);directory(MP_DATA_CACHE "/Assets");directory(MP_DATA_CACHE "/Assets/v1");
 struct mp_scrape_options options,loaded;ss_options_default(&options);assert(ss_options_valid(&options));assert(!ss_options_save(&options));assert(!ss_options_load(&loaded)&&!memcmp(&options,&loaded,sizeof options));
 options.all_systems=0;options.systems_count=2;options.systems[0]=12;options.systems[1]=9;options.filter=MP_SS_NO_METADATA;options.content=MP_SS_NAMES;options.region=2;options.language=1;assert(!ss_options_save(&options));assert(!ss_options_load(&loaded)&&!memcmp(&options,&loaded,sizeof options));
 options.systems[1]=12;assert(!ss_options_valid(&options)&&ss_options_save(&options));assert(!ss_options_load(&loaded)&&loaded.systems[1]==9);options.systems[1]=9;
 options.filter=MP_SS_FAVORITES;assert(!ss_options_valid(&options));options.filter=MP_SS_FOLDERS;assert(!ss_options_valid(&options));options.filter=MP_SS_ALL;
 const char *malformed="{\"filter\":-1}";assert(!ss_atomic(SS_ROOT MP_DATA_SETTINGS "/screenscraper-options.json",malformed,strlen(malformed)));assert(ss_options_load(&loaded)&&loaded.all_systems==1&&loaded.filter==MP_SS_ALL);
 malformed="{\"systems\":[12,12]}";assert(!ss_atomic(SS_ROOT MP_DATA_SETTINGS "/screenscraper-options.json",malformed,strlen(malformed)));assert(ss_options_load(&loaded));
 const char *legacy="{\"content\":16}";assert(!ss_atomic(SS_ROOT MP_DATA_SETTINGS "/screenscraper-options.json",legacy,strlen(legacy)));assert(!ss_options_load(&loaded)&&loaded.content==(MP_SS_SCREENSHOTS|MP_SS_FANART));loaded.content=MP_SS_SCREENSHOTS;assert(!ss_options_save(&loaded));assert(!ss_options_load(&loaded)&&loaded.content==MP_SS_SCREENSHOTS);loaded.content=MP_SS_FANART;assert(!ss_options_save(&loaded));assert(!ss_options_load(&loaded)&&loaded.content==MP_SS_FANART);loaded.content=512;assert(!ss_options_valid(&loaded));
 /* T112: a worker killed while ss_atomic writes leaves no partial file (unnamed O_TMPFILE until it is complete). */
 {size_t big=64u<<20;char *bulk=malloc(big);assert(bulk);memset(bulk,7,big);const char *target=SS_ROOT MP_DATA_LIBRARY "/Media/killed.bin";
  for(int round=0;round<3;round++){pid_t child=fork();assert(child>=0);if(!child){_exit(ss_atomic(target,bulk,big)?1:0);}
   usleep(2000+round*3000);kill(child,SIGKILL);int status;assert(waitpid(child,&status,0)==child);}
  DIR *dir=opendir(SS_ROOT MP_DATA_LIBRARY "/Media");assert(dir);struct dirent *e;
  while((e=readdir(dir)))assert(!strstr(e->d_name,".part-"));closedir(dir);unlink(target);free(bulk);}
 directory("/Roms");directory("/Roms/gba");assert(!ss_atomic(SS_ROOT "/Roms/gba/fixture.gba","fixture",7));
 struct mp_disk_game candidate={0};snprintf(candidate.rom,sizeof candidate.rom,"Roms/gba/fixture.gba");assert(ss_system_for(&candidate)==12);assert(ss_game_selected(&options,&candidate));options.systems[0]=3;options.systems_count=1;assert(!ss_game_selected(&options,&candidate));options.all_systems=1;options.filter=MP_SS_NO_IMAGE;assert(ss_game_selected(&options,&candidate));candidate.flags=2;assert(!ss_game_selected(&options,&candidate));
 candidate.flags=1;snprintf(candidate.rom,sizeof candidate.rom,"Roms/gba/missing.gba");assert(!ss_game_selected(&options,&candidate));candidate.rom[0]=0;snprintf(candidate.metadata,sizeof candidate.metadata,"2006 / PS2 / JRPG");assert(ss_system_for(&candidate)==58&&!ss_game_selected(&options,&candidate));
 assert(ss_token("rom-123_AB"));assert(!ss_token("../escape"));assert(!ss_token("a/b"));assert(!ss_token(""));
 assert(ss_url_allowed("https://api.screenscraper.fr/api2/jeuInfos.php"));assert(ss_url_allowed("https://www.screenscraper.fr/image.php"));assert(!ss_url_allowed("http://api.screenscraper.fr/"));assert(!ss_url_allowed("https://api.screenscraper.fr.evil.example/"));assert(!ss_url_allowed("https://user@api.screenscraper.fr/"));assert(!ss_url_allowed("https://api.screenscraper.fr:444/"));
 directory("/Roms");
 assert(!ss_atomic(SS_ROOT "/Roms/new.gba","test",4));
 int rom=ss_safe_rom("Roms/new.gba");assert(rom>=0);close(rom);
 assert(ss_safe_rom("Roms//new.gba")<0);
 assert(!ss_atomic(SS_ROOT "/Games/test.gba","test",4));int fd=ss_safe_rom("Games/test.gba");assert(fd>=0);close(fd);assert(ss_safe_rom("Games/../outside.gba")<0);assert(!symlink("/etc/passwd",SS_ROOT "/Games/alias.gba"));assert(ss_safe_rom("Games/alias.gba")<0);assert(!symlink("/etc",SS_ROOT "/Games/linked"));assert(ss_safe_rom("Games/linked/passwd")<0);
 struct mp_disk_game probe={0};snprintf(probe.metadata,sizeof probe.metadata,"2001 / GBC / RPG");assert(system_for(&probe)==10);snprintf(probe.metadata,sizeof probe.metadata,"1998 / SNES / RPG");assert(system_for(&probe)==4);
 struct mp_disk_game games[2]={0};snprintf(games[0].id,sizeof games[0].id,"test-game");snprintf(games[0].title,sizeof games[0].title,"Original title");snprintf(games[0].rom,sizeof games[0].rom,"Games/test.gba");games[0].flags=1;snprintf(games[1].id,sizeof games[1].id,"other-game");
 struct mp_catalog_header h={.magic="MPLIB1",.version=1,.count=2,.bytes=sizeof games,.crc=ss_crc32(games,sizeof games)};unsigned char catalog[sizeof h+sizeof games];memcpy(catalog,&h,sizeof h);memcpy(catalog+sizeof h,games,sizeof games);assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",catalog,sizeof catalog));
 struct mp_disk_game *readback=NULL;unsigned count=0;assert(!ss_catalog(&readback,&count)&&count==2);free(readback);snprintf(games[0].title,sizeof games[0].title,"New title");assert(!ss_update_game(&games[0]));assert(!ss_catalog(&readback,&count)&&!strcmp(readback[0].title,"New title")&&!strcmp(readback[1].id,"other-game"));free(readback);
 /* T122: a job end removes scraper artwork (ss3-*) that no catalog record references; referenced and imported
  * assets stay. */
 {snprintf(games[0].asset,sizeof games[0].asset,"ss3-keep");assert(!ss_update_game(&games[0]));
  const char *files[]={"ss3-keep.card.mps","ss3-keep.background.mps","ss3-old.card.mps","ss3-old.background.mps","imported.card.mps","ss3-old.txt"};
  char p[1024];for(unsigned i=0;i<6;i++){snprintf(p,sizeof p,SS_ROOT MP_DATA_LIBRARY "/Assets/%s",files[i]);assert(!ss_atomic(p,"x",1));}
  assert(ss_sweep_assets()==2);assert(ss_sweep_assets()==0);
  for(unsigned i=0;i<6;i++){snprintf(p,sizeof p,SS_ROOT MP_DATA_LIBRARY "/Assets/%s",files[i]);assert(!access(p,F_OK)==!(i==2||i==3));unlink(p);}
  games[0].asset[0]=0;assert(!ss_update_game(&games[0]));}
 /* Artwork-only demos, missing files, directories and escaping links are not
  * installed games and must affect neither the system list nor job selection. */
 struct ss_context summary={0};ss_options_default(&summary.options);
 snprintf(games[1].metadata,sizeof games[1].metadata,"2006 / PS2 / JRPG");
 const char *invalid_roms[]={"","Roms/ps2/missing.iso","Games/alias.gba","Roms/gba"};
 for(unsigned i=0;i<sizeof invalid_roms/sizeof *invalid_roms;i++){
  snprintf(games[1].rom,sizeof games[1].rom,"%s",invalid_roms[i]);h.crc=ss_crc32(games,sizeof games);memcpy(catalog,&h,sizeof h);memcpy(catalog+sizeof h,games,sizeof games);assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",catalog,sizeof catalog));
  ss_summary(&summary);assert(summary.status.library_available&&summary.status.system_count==1&&summary.status.systems[0].id==12&&summary.status.systems[0].count==1&&summary.status.matching==1);assert(!ss_game_selected(&summary.options,&games[1]));
 }
 games[1].rom[0]=0;
 catalog[sizeof h]^=1;assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",catalog,sizeof catalog));assert(ss_catalog(&readback,&count)<0);
 json_object *raw=json_tokener_parse("{\"devpassword\":\"secret\",\"medias\":[{\"url\":\"https://screenscraper.fr/image.php?ssid=private&sspassword=secret\"}],\"title\":\"Example\"}");json_object *safe=clean(raw,0);const char *serialized=json_object_to_json_string(safe);assert(!strstr(serialized,"secret")&&!strstr(serialized,"private")&&strstr(serialized,"Example"));json_object_put(safe);json_object_put(raw);
 raw=json_tokener_parse("[{\"langue\":\"fr\",\"text\":\"French\"},{\"langue\":\"en\",\"text\":\"English\"}]");assert(!strcmp(localized(raw,"langue","en"),"English"));json_object_put(raw);
 struct ss_context context={.mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER};assert(!ss_checkpoint(&context));atomic_store(&context.cancel,1);assert(ss_checkpoint(&context)<0);
 const unsigned char rgba[]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};png_image image={.version=PNG_IMAGE_VERSION,.width=2,.height=2,.format=PNG_FORMAT_RGBA};png_alloc_size_t bytes=0;assert(png_image_write_to_memory(&image,NULL,&bytes,0,rgba,0,NULL));void *png=malloc(bytes);assert(png);assert(png_image_write_to_memory(&image,png,&bytes,0,rgba,0,NULL));
 char identity[65];assert(!ss_image(png,bytes,SS_ROOT MP_DATA_LIBRARY "/Media/test.mps",identity));assert(strlen(identity)==64);assert(!ss_prepare(SS_ROOT MP_DATA_LIBRARY "/Media/test.mps",identity,0));assert(ss_image(png,12,SS_ROOT "/bad.mps",identity)<0);
 directory(MP_DATA_LIBRARY "/Media/local-game");assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Media/local-game/ss-us.png",png,bytes));free(png);
 struct mp_disk_game local={0};snprintf(local.id,sizeof local.id,"local-game");const char *record="{\"complete\":1,\"asset_version\":2,\"fingerprint\":\"provider-id\",\"jeu\":{\"medias\":[{\"type\":\"ss\",\"region\":\"us\",\"format\":\"png\"}]}}";
 assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/local-game.json",record,strlen(record)));assert(local_game(&local));assert(!unlink(SS_ROOT MP_DATA_LIBRARY "/Media/local-game/ss-us.png"));assert(!local_game(&local));
 struct ss_context offline={.offline_only=1};struct ss_buffer blocked={0};assert(ss_fetch(&offline,"ssuserInfos.php",NULL,NULL,1024,&blocked)==-4&&!blocked.data&&!blocked.size);assert(request_retry(&offline,"mediaJeu.php",NULL,&blocked,1024)==-4);
 fd=open(SS_ROOT MP_DATA_LIBRARY "/Media/test.mps",O_RDONLY);assert(fd>=0);struct mp_art_header art;uint32_t pixels[4];assert(read(fd,&art,sizeof art)==sizeof art);assert(read(fd,pixels,sizeof pixels)==sizeof pixels);close(fd);assert(!memcmp(art.magic,"MPART2",6)&&art.width==2&&art.height==2);assert(pixels[0]==0xff0000&&pixels[1]==0x00ff00&&pixels[2]==0x0000ff&&pixels[3]==0xffffff);
 uint32_t palette[256]={0xff0000,0x00ff00,0x0000ff,0xffffff};const unsigned char indices[]={0,1,2,3};struct mp_game_art indexed={2,2,indices,palette},rgb={2,2,(const uint8_t *)pixels,NULL};struct mp_asset_spec spec={&indexed,identity,MP_ASSET_CURVED_BACKGROUND,48,32,0x24283b,10,10,0};uint32_t a[48*32],b[48*32];assert(!mp_asset_render(&spec,a));spec.source=&rgb;assert(!mp_asset_render(&spec,b));assert(!memcmp(a,b,sizeof a));
 palette_image(1);palette_image(256);palette_image(257);
 uint32_t colors[512],lookup[256];uint8_t mapped[512];for(unsigned i=0;i<512;i++)colors[i]=(i%256)<<9;assert(mp_asset_index(colors,512,lookup,mapped)==256);for(unsigned i=0;i<512;i++)assert(lookup[mapped[i]]==colors[i]);colors[511]=0xffffff;assert(!mp_asset_index(colors,512,lookup,mapped));assert(!mp_asset_index(NULL,512,lookup,mapped));
 /* A metadata-only job must not require artwork or replace existing authored text. */
 memset(games[0].rom,0,sizeof games[0].rom);snprintf(games[0].metadata,sizeof games[0].metadata,"GBA");snprintf(games[0].description,sizeof games[0].description,"Keep description");games[0].asset[0]=0;
 h.crc=ss_crc32(games,sizeof games);memcpy(catalog,&h,sizeof h);memcpy(catalog+sizeof h,games,sizeof games);assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/catalog.mpl",catalog,sizeof catalog));
 const char *metadata="{\"fingerprint\":\"provider-id\",\"gameid\":7,\"systemid\":12,\"jeu\":{\"id\":7,\"systeme\":{\"id\":12},\"noms\":[{\"region\":\"us\",\"text\":\"Provider title\"}],\"note\":\"18\",\"synopsis\":[{\"langue\":\"en\",\"text\":\"Provider description\"}]}}";
 assert(!ss_atomic(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",metadata,strlen(metadata)));
 struct ss_context meta={.mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER,.offline_only=1};ss_options_default(&meta.options);meta.options.content=MP_SS_NAMES|MP_SS_RATINGS|MP_SS_DETAILS;
 assert(can_work_offline(&meta,&games[0]));assert(!process_game(&meta,&games[0]));assert(!strcmp(games[0].title,"New title")&&!strcmp(games[0].description,"Keep description")&&!games[0].asset[0]);
 json_object *published=ss_json_file(SS_ROOT MP_DATA_LIBRARY "/Metadata/test-game.json",1024*1024);assert(published&&ss_number(published,"complete"));assert(!strcmp(ss_string(ss_field(published,"fields"),"name"),"Provider title"));assert(!strcmp(ss_string(ss_field(published,"fields"),"rating"),"18"));json_object_put(published);
 artwork_fallbacks(games);
 unavailable_region(games);
 puts("Scraper: Unserved media regions, Fanart/title/cover background priority, separate screenshots, retained carousel assets, settings migration, filters, metadata jobs, security and cache preparation passed.");return 0;
}
