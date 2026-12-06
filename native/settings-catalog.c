// SPDX-License-Identifier: GPL-2.0-only
#include "settings-view.h"
#include "library-paths.h"
#include "battery.h"
#include "sdk/include/minpocket-keyboard-settings.h"
#include <stdio.h>
#include <string.h>

static const char *const names[]={"Display","Sound","Power","Network","Controls","Appearance","Library","Games","Apps","Storage","Language","System"};
static const char *const descriptions[]={
 "Screen brightness and refresh rate.","Volume and application audio.","Battery readings and safe power actions.",
 "Wi-Fi connection and authenticated SSH access.","Built-in controls and shared keyboard input.",
 "Interface motion, button hints and status indicators.","Game locations and artwork tools.",
 "The tested emulator defaults used for each system.","Installed applications and their own settings.",
 "Data locations and file management.","The current interface language and local clock.","Device information and running software."
};
const char *mp_sv_category_name(unsigned c){return c<MP_SV_CATEGORIES?names[c]:"Settings";}
const char *mp_sv_category_info(unsigned c){return c<MP_SV_CATEGORIES?descriptions[c]:NULL;}
static struct mp_sv_row *add(struct mp_sv_row *r,unsigned *n,const char *label,const char *text,const char *info,enum mp_ui_setting_kind kind,enum mp_sv_action action)
{
 if(*n>=MP_SV_ROWS)return &r[MP_SV_ROWS-1];
 struct mp_sv_row *v=&r[(*n)++];
 *v=(struct mp_sv_row){.label=label,.info=info,.kind=kind,.action=action};
 snprintf(v->text,sizeof v->text,"%s",text?text:"");return v;
}
unsigned mp_sv_rows(unsigned category,int advanced,const struct mp_sv_snapshot *s,struct mp_sv_row r[MP_SV_ROWS])
{
 if(category==MP_SV_APPEARANCE)return mp_sv_appearance_rows(advanced,s,r);
 if(category==MP_SV_SYSTEM&&advanced)return mp_sv_clock_rows(s,r);
 if(category==MP_SV_SOUND)return mp_sv_sound_rows(advanced,s,r);
 if(category==MP_SV_NETWORK)return mp_sv_network_rows(advanced,s,r);
 unsigned n=0;struct mp_sv_row *v;char value[128];
#define READ(label,text,info) add(r,&n,label,text,info,MP_SV_READ,MP_SV_NONE)
#define OPEN(label,info,action) add(r,&n,label,"",info,MP_SV_OPEN,action)
#define ADV() add(r,&n,"Advanced","",NULL,MP_SV_ADVANCED,MP_SV_NONE)
 if(advanced){
  switch(category){
  case MP_SV_DISPLAY:break;
  case MP_SV_POWER:break;
  case MP_SV_NETWORK:break;
  case MP_SV_CONTROLS:
   if(s->controls_page==1){
    mp_keyboard_settings keys;if(mp_keyboard_settings_decode((unsigned)s->keyboard_bindings,&keys))mp_keyboard_settings_decode(MP_KEYBOARD_BINDINGS_DEFAULT,&keys);
    static const mp_ui_choice buttons[]={{"X",0},{"Y",1},{"L",2},{"R",3},{"L2",4},{"R2",5},{"Start",6}};
    for(unsigned i=0;i<MP_KS_COUNT;i++){v=add(r,&n,mp_keyboard_shortcut_name(i),mp_keyboard_shortcut_label(&keys,i),"Choose a keyboard shortcut button. An occupied button swaps assignments. Directions, confirm/back and SEL stay available.",s->ready?MP_SV_CHOICE:MP_SV_READ,(enum mp_sv_action)(MP_SV_KEYBOARD_BINDING0+i));v->value=(int)keys.button[i];v->choices=buttons;v->choice_count=MP_KS_COUNT;}
    READ("Help / reveal password","SEL","Tap SEL for help. Hold SEL to reveal a password until release.");
    v=add(r,&n,"Reset keyboard shortcuts","","Restore the original keyboard shortcut buttons.",s->ready?MP_UI_SETTING_CONFIRM:MP_SV_READ,MP_SV_RESET_KEYBOARD);v->confirm_title="Reset keyboard shortcuts?";v->confirm_message="Restore X, Y, L, R, L2, R2 and Start assignments.";v->confirm_accept="Reset";
   }else if(s->controls_page==2){
    /* Player choices are completed in the view using the snapshot's connected count. */
    if(!s->controller_count)READ("Controllers","None detected","Only supported, connected input devices appear here.");
    for(unsigned i=0;i<s->controller_count&&i<MP_CONTROLLERS_MAX;i++){snprintf(value,sizeof value,"Player %u",s->controllers[i].player);v=add(r,&n,s->controllers[i].name,value,"Assign the player number for this connected controller. Moving a controller swaps its position with the selected player.",MP_SV_CHOICE,(enum mp_sv_action)(MP_SV_CONTROLLER0+i));v->value=(int)s->controllers[i].player;}
   }
   break;
  case MP_SV_LIBRARY:
   READ("Primary games",MP_DATA_ROOT "/Roms","The library indexes actual supported game files from configured storage roots.");
   READ("Second card",MP_SD2_ROOT,"A second game card appears only when it is present and mounted.");break;
  case MP_SV_STORAGE:
   READ("Configuration",MP_DATA_ROOT MP_DATA_SETTINGS,"Existing system settings remain in their current location.");
   READ("Application data",MP_DATA_ROOT MP_DATA_APPDATA,"Each application retains its existing data and permissions.");break;
  default:break;
  }
  return n;
 }
 switch(category){
 case MP_SV_DISPLAY:
  v=add(r,&n,"Brightness",s->ready?"":"Loading","Changes the screen backlight.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_BRIGHTNESS);
  v->minimum=1;v->maximum=s->max_brightness>0?s->max_brightness:1;v->step=1;v->value=s->brightness;
  /* The lowest step is the dimmest visible level, so it reads 0%; step 0 (screen off) is never offered (T129). */
  if(s->ready){int span=v->maximum-v->minimum,step=s->brightness<v->minimum?0:s->brightness-v->minimum;
   snprintf(v->text,sizeof v->text,"%d%%",span>0?(step*100+span/2)/span:100);}
  v=add(r,&n,"Refresh rate",s->refresh==120?"120 Hz":"60 Hz","Keep a new refresh rate within eight seconds, or the previous mode returns.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_REFRESH);v->value=s->refresh;
  const char *timeout=s->screen_off==30?"30 seconds":s->screen_off==60?"1 minute":s->screen_off==120?"2 minutes":s->screen_off==300?"5 minutes":s->screen_off==600?"10 minutes":s->screen_off==1200?"20 minutes":s->screen_off==1800?"30 minutes":"Never";
  v=add(r,&n,"Screen off",timeout,"Turns off the launcher screen after inactivity. Games and apps stay awake. A button wakes the screen without taking an action.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_SCREEN_OFF);v->value=s->screen_off;
  v=add(r,&n,"Dim before screen off","","Dims the screen during the final ten seconds before screen off.",s->ready?MP_SV_SWITCH:MP_SV_READ,MP_SV_DIM_BEFORE_OFF);v->value=s->dim_before_off;
  add(r,&n,"Reset display settings","","Restore 50% brightness, 60 Hz, screen off Never and dimming enabled.",s->ready?MP_SV_OPEN:MP_SV_READ,MP_SV_RESET_DISPLAY);
  READ("Safe display fallback","Enabled","Restores the last confirmed refresh rate if a preview is not confirmed within eight seconds.");break;
 case MP_SV_POWER:
  if(s->battery_level<0)snprintf(value,sizeof value,"Unavailable");else snprintf(value,sizeof value,"%d%%",s->battery_level);
  READ("Battery",value,"Shows measured battery charge. No remaining-hours estimate is invented.");
  READ("Charging state",s->battery_state==MP_BATTERY_CHARGING?"Charging":s->battery_state==MP_BATTERY_FULL?"Full":s->battery_state==MP_BATTERY_DISCHARGING?"Discharging":"Unknown",NULL);
  OPEN("Power actions","Open the existing Sleep, Restart and Shut down dialog.",MP_SV_POWER_MENU);
  snprintf(value,sizeof value,"%d%% or less",mp_battery_critical_percent(s->battery_critical));
  v=add(r,&n,"Critical indication",value,"Warns at or below this charge. The percentage turns red and the empty battery icon blinks. Charging keeps its normal animation.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_BATTERY_CRITICAL);v->value=mp_battery_critical_percent(s->battery_critical);
  READ("Voltage protection","Always enabled","Sustained low voltage still triggers the existing safe shutdown policy.");break;
 case MP_SV_CONTROLS:
  OPEN("Controllers","Show supported connected controllers and assign player order.",MP_SV_OPEN_CONTROLLERS);
  OPEN("Keyboard","Configure shared keyboard shortcuts. Its legends and SEL help follow these settings.",MP_SV_OPEN_KEYBOARD);
  if(s->keys_app)OPEN("Input Plus","Open the installed controller settings and input test app.",MP_SV_OPEN_KEYS);
  v=add(r,&n,"Button layout",s->confirm_b?"B confirms":"A confirms","Choose the confirmation button for menus and typing. The other button goes back. Games keep their own button mapping.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_CONFIRM_B);v->value=s->confirm_b;
  v=add(r,&n,"Repeat delay","","A held direction starts repeating after this delay. Choose 400 to 1000 ms in 100 ms steps.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_REPEAT_DELAY);v->value=s->repeat_delay?s->repeat_delay:400;v->minimum=400;v->maximum=1000;v->step=100;snprintf(v->text,sizeof v->text,"%d ms",v->value);
  v=add(r,&n,"Repeat interval","","A held direction repeats at this interval after its initial delay. Choose 50 to 150 ms in 10 ms steps.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_REPEAT_INTERVAL);v->value=s->repeat_interval?s->repeat_interval:80;v->minimum=50;v->maximum=150;v->step=10;snprintf(v->text,sizeof v->text,"%d ms",v->value);break;
 case MP_SV_APPEARANCE:
  READ("Theme","MinPocket Default",NULL);READ("Typeface","Monogram",NULL);READ("Icons","Pixelarticons",NULL);
  READ("Sidebar transition","220 ms","The sidebar expands for categories and contracts while editing settings.");break;
 case MP_SV_LIBRARY:
  if(s->scraper_app)OPEN("ScreenScraper","Open the installed scraper to configure accounts, systems and media downloads.",MP_SV_OPEN_SCRAPER);
  if(s->files_app)OPEN("File Manager","Browse the actual files and folders using the installed File Manager.",MP_SV_OPEN_FILES);
  READ("Game folder",MP_DATA_ROOT "/Roms",NULL);ADV();break;
 case MP_SV_GAMES:
  READ("NES","FCEUmm","The existing tested NES emulator remains unchanged.");READ("Game Boy","Gambatte",NULL);READ("Game Boy Color","Gambatte",NULL);
  READ("GBA","mGBA",NULL);READ("SNES","Supafaust","The tested Supafaust build remains the SNES default.");READ("PlayStation","PCSX-ReARMed",NULL);
  READ("Save folder",MP_SAVE_ROOT,"Existing saves stay in their current location.");READ("State folder",MP_STATE_ROOT,"Existing emulator states stay in their current location.");
  READ("Frame alignment","Emulator profile","The existing frame, viewport and shader configurations remain unchanged.");
  READ("Fast-forward","Emulator setting","Configure fast-forward in the running emulator.");break;
 case MP_SV_APPS:
  snprintf(value,sizeof value,"%u",s->installed_apps);READ("Installed applications",value,"Counts the packages discovered by the existing application registry.");OPEN("Open apps",NULL,MP_SV_OPEN_APPS);
  if(s->files_app)OPEN("File Manager",NULL,MP_SV_OPEN_FILES);
  if(s->keys_app)OPEN("Input Plus",NULL,MP_SV_OPEN_KEYS);
  if(s->scraper_app)OPEN("ScreenScraper",NULL,MP_SV_OPEN_SCRAPER);
  break;
 case MP_SV_STORAGE:
  READ("Data",s->ready?"Ready":"Loading",NULL);if(s->files_app)OPEN("File Manager","Use File Manager for supported storage operations.",MP_SV_OPEN_FILES);
  if(s->storage_present){
   READ("Internal storage wear",s->storage_wear,s->storage_level==2?"The internal storage is near or past its rated write life. Copy saves and states to another card now.":
        s->storage_level==1?"The internal storage has used most of its rated write life. Plan a backup of saves and states.":
        "Estimated share of the internal storage's rated write cycles already used, as reported by the eMMC.");
   READ("Internal storage health",s->storage_state,"Reserve block status reported by the eMMC. A warning appears here before the storage wears out.");
   READ("Last trim",s->storage_trim,"Unused space is trimmed about once a week while MinPocket is idle on Home.");
  }
  READ("Games",MP_DATA_ROOT "/Roms",NULL);READ("Saves",MP_SAVE_ROOT,NULL);READ("States",MP_STATE_ROOT,NULL);READ("BIOS",MP_DATA_ROOT "/Bios",NULL);READ("Palettes",MP_DATA_ROOT "/Palettes",NULL);ADV();break;
 case MP_SV_LANGUAGE:
  READ("Interface language","English",NULL);READ("Local timezone",s->timezone[0]?s->timezone:"System local time","The clock uses the existing system timezone.");break;
 case MP_SV_SYSTEM:
  OPEN("Clock","Configure the status clock format and visibility.",MP_SV_OPEN_CLOCK);
  READ("Device","MiniLoong Pocket 1",NULL);READ("System","MinPocket",NULL);READ("Kernel",s->kernel[0]?s->kernel:"Unavailable",NULL);
  READ("Critical protection","Always enabled","Battery safety remains independent of this settings layout.");break;
 default:break;
 }
#undef READ
#undef OPEN
#undef ADV
 return n;
}
