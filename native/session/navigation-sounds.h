/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_NAVIGATION_SOUNDS_H
#define MP_NAVIGATION_SOUNDS_H
#define MP_NAVIGATION_SOUNDS(X) \
 X(SOFT_PIXEL,"Soft pixel") X(WOODEN_TAP,"Wooden tap") X(GLASS_TICK,"Glass tick") \
 X(ROUND_POP,"Round pop") X(SPARK,"Spark") X(EMBER,"Ember") X(PIXEL_LIFT,"Pixel lift") \
 X(BUBBLE_RISE,"Bubble rise") X(SILVER_FLICK,"Silver flick") X(FIREFLY,"Firefly")
#define MP_NAV_ENUM(id,label) MP_NAV_SOUND_##id,
enum mp_navigation_sound {MP_NAVIGATION_SOUNDS(MP_NAV_ENUM) MP_NAV_SOUND_COUNT};
#undef MP_NAV_ENUM
#define MP_NAV_SOUND_DEFAULT MP_NAV_SOUND_FIREFLY
static inline int mp_navigation_sound_valid(int value){return value>=0&&value<MP_NAV_SOUND_COUNT;}
static inline int mp_navigation_sound_id(int value){return mp_navigation_sound_valid(value)?value:MP_NAV_SOUND_DEFAULT;}
static inline const char *mp_navigation_sound_name(int value)
{
#define MP_NAV_NAME(id,label) label,
 static const char *const names[]={MP_NAVIGATION_SOUNDS(MP_NAV_NAME)};
#undef MP_NAV_NAME
 return names[mp_navigation_sound_id(value)];
}
#endif
