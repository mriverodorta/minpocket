/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_NOTIFICATION_SOUNDS_H
#define MP_NOTIFICATION_SOUNDS_H
#define MP_NOTIFICATION_SOUNDS(X) \
 X(FIREFLY_NOTICE,"Firefly notice") X(POCKET_CHIME,"Pocket chime") X(DEWDROP,"Dewdrop") \
 X(BYTE_MAIL,"Byte mail") X(HALO,"Halo") X(RIPPLE,"Ripple") X(STARLIGHT,"Starlight") \
 X(KNOCK,"Knock") X(SATELLITE,"Satellite") X(ARRIVAL,"Arrival")
#define MP_NOTICE_ENUM(id,label) MP_NOTIFICATION_SOUND_##id,
enum mp_notification_sound {MP_NOTIFICATION_SOUNDS(MP_NOTICE_ENUM) MP_NOTIFICATION_SOUND_COUNT};
#undef MP_NOTICE_ENUM
#define MP_NOTIFICATION_SOUND_DEFAULT MP_NOTIFICATION_SOUND_ARRIVAL
static inline int mp_notification_sound_valid(int value){return value>=0&&value<MP_NOTIFICATION_SOUND_COUNT;}
static inline int mp_notification_sound_id(int value){return mp_notification_sound_valid(value)?value:MP_NOTIFICATION_SOUND_DEFAULT;}
static inline const char *mp_notification_sound_name(int value)
{
#define MP_NOTICE_NAME(id,label) label,
 static const char *const names[]={MP_NOTIFICATION_SOUNDS(MP_NOTICE_NAME)};
#undef MP_NOTICE_NAME
 return names[mp_notification_sound_id(value)];
}
#endif
