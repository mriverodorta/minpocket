/* SPDX-License-Identifier: GPL-2.0-only */
#include "settings-view.h"
#include "session/navigation-sounds.h"
#include "session/notification-sounds.h"
#include <stdio.h>
static struct mp_sv_row *row(struct mp_sv_row *rows,unsigned *n,const char *label,const char *text,const char *info,enum mp_ui_setting_kind kind,enum mp_sv_action action)
{
 struct mp_sv_row *r=&rows[(*n)++];*r=(struct mp_sv_row){.label=label,.info=info,.kind=kind,.action=action};snprintf(r->text,sizeof r->text,"%s",text?text:"");return r;
}
unsigned mp_sv_sound_rows(int advanced,const struct mp_sv_snapshot *s,struct mp_sv_row r[MP_SV_ROWS])
{
 unsigned n=0;struct mp_sv_row *v;char text[128];
#define READ(label,value,info) row(r,&n,label,value,info,MP_SV_READ,MP_SV_NONE)
 if(!advanced){
  v=row(r,&n,"Volume",s->ready?"":"Loading","Changes the master volume in five-percent steps.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_VOLUME);v->value=s->volume;v->minimum=0;v->maximum=100;v->step=5;if(s->ready)snprintf(v->text,sizeof v->text,"%d%%",s->volume);
  static const char *const outputs[]={"Automatic","Speakers","Headphones"};int output=s->sound_output>=0&&s->sound_output<3?s->sound_output:0;
  v=row(r,&n,"Output",outputs[output],"Automatic follows headphone insertion. Forced speakers can also play through connected headphones because the analog path is shared.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_SOUND_OUTPUT);v->value=output;
  v=row(r,&n,"Navigation sounds","","Play short feedback for menu button presses. Game controls stay silent.",s->ready?MP_SV_SWITCH:MP_SV_READ,MP_SV_NAV_SOUND);v->value=s->nav_sound;
  if(s->nav_sound){
   v=row(r,&n,"Navigation volume",s->ready?"":"Loading","Adjust menu sound volume in five-percent steps. Device volume still controls the final output.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_NAV_VOLUME);v->value=s->nav_volume;v->minimum=0;v->maximum=100;v->step=5;if(s->ready)snprintf(v->text,sizeof v->text,"%d%%",s->nav_volume);
  v=row(r,&n,"Navigation sound",mp_navigation_sound_name(s->nav_tone),"Choose the sound for menu navigation. Firefly is the default. Enable Navigation sounds to hear it.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_NAV_TONE);v->value=mp_navigation_sound_id(s->nav_tone);
  }
  v=row(r,&n,"Notification sounds","","Play notification cues through the system mixer. Direct game playback stays uninterrupted.",s->ready?MP_SV_SWITCH:MP_SV_READ,MP_SV_NOTIFICATION_SOUND);v->value=s->notification_sound;
  if(s->notification_sound){
   v=row(r,&n,"Notification volume",s->ready?"":"Loading","Adjust notification sound volume in five-percent steps. Device volume still controls the final output.",s->ready?MP_SV_SLIDER:MP_SV_READ,MP_SV_NOTIFICATION_VOLUME);v->value=s->notification_volume;v->minimum=0;v->maximum=100;v->step=5;if(s->ready)snprintf(v->text,sizeof v->text,"%d%%",s->notification_volume);
   v=row(r,&n,"Notification sound",mp_notification_sound_name(s->notification_tone),"Choose the sound for notifications. Arrival is the default. Games keep exclusive audio ownership.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_NOTIFICATION_TONE);v->value=mp_notification_sound_id(s->notification_tone);
  }
  v=row(r,&n,"Preview audio","","Play the sound of Home preview videos, fading in and out. R2 toggles it while a preview is showing.",s->ready?MP_SV_SWITCH:MP_SV_READ,MP_SV_PREVIEW_AUDIO);v->value=s->preview_audio;
  row(r,&n,"Background music","","Launcher music playback is not available yet.",MP_UI_SETTING_DISABLED_SWITCH,MP_SV_NONE);
  row(r,&n,"Advanced","",NULL,MP_SV_ADVANCED,MP_SV_NONE);return n;
 }
 if(s->sound_page==1){
  if(!s->audio_ready){READ("Audio service","Waiting for status","The audio service has not supplied a current report.");return n;}
  READ("Current output",mp_sound_route_name(mp_sound_route(s->audio.headphones,s->audio.speaker)),"Shows the actual speaker and headphone route, including when both are active.");
  READ("Route status",s->audio.route_error?"Error":"Ready",NULL);
  READ("Headphones",s->audio.headphones<0?"Unavailable":s->audio.headphones?"Connected":"Not connected",NULL);
  READ("Playback",s->audio.direct?"Direct game audio":s->audio.pcm_open?"System mixer active":"Idle",NULL);
  snprintf(text,sizeof text,"%d%%",s->audio.volume);READ("Master volume",text,NULL);
  snprintf(text,sizeof text,"%d",s->audio.codec_level);READ("Codec level",text,"The codec level is an internal hardware value, not a percentage.");
  snprintf(text,sizeof text,"%u",s->audio.errors);READ("Output errors",text,"Counts audio device open and write errors since the audio service started.");
  snprintf(text,sizeof text,"%u",s->audio.underruns);READ("Underruns",text,"Counts reported playback underruns since the audio service started.");
  snprintf(text,sizeof text,"%u",s->audio.frames);READ("Frames written",text,NULL);
  snprintf(text,sizeof text,"%u",s->audio.effects);READ("Interface sounds",text,"Counts accepted interface sound cues. Direct game audio keeps exclusive device ownership.");return n;
 }
 v=row(r,&n,"Music volume","Unavailable","Background music playback is not available yet.",MP_UI_SETTING_DISABLED_SLIDER,MP_SV_NONE);v->minimum=0;v->maximum=100;v->step=5;
 row(r,&n,"Lower music during previews","","Requires background music, which is not available yet.",MP_UI_SETTING_DISABLED_SWITCH,MP_SV_NONE);
 static const char *const policies[]={"Foreground only","Mix audio","Mute all"};int policy=s->audio_policy>=0&&s->audio_policy<3?s->audio_policy:0;
 v=row(r,&n,"Application audio",policies[policy],"Choose whether only the foreground app plays audio, all apps mix, or all apps stay muted.",s->ready?MP_SV_CHOICE:MP_SV_READ,MP_SV_AUDIO_POLICY);v->value=policy;
 row(r,&n,"Audio diagnostics","","View actual routing, playback state and errors. Opening diagnostics does not play a sound.",MP_SV_OPEN,MP_SV_AUDIO_DIAGNOSTICS);
 v=row(r,&n,"Reset audio settings","","Restore 5% device volume, Automatic output, Firefly, Arrival, cue volumes 100%, interface sounds off, preview audio off and foreground-only app audio.",s->ready?MP_UI_SETTING_CONFIRM:MP_SV_READ,MP_SV_RESET_AUDIO);v->confirm_title="Reset audio settings?";v->confirm_message="5% device volume, Automatic output, Firefly and Arrival, cue volumes 100%, interface sounds off, preview audio off, foreground-only app audio.";v->confirm_accept="Reset";return n;
#undef READ
}
