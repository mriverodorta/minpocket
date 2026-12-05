/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_GAME_PREPARE_H
#define MP_GAME_PREPARE_H
#include <stdint.h>
struct mp_game_prepare;
struct mp_game_prepare_stats {
 uint64_t core_bytes,rom_bytes,jobs,canceled,cache_hits;
 int active;
};
/* No worker exists until the caller selects an actual game after boot. */
struct mp_game_prepare *mp_game_prepare_create(const char *data,const char *sd2);
/* NULL cancels immediately. An empty core path prepares content only. */
void mp_game_prepare_select(struct mp_game_prepare *,const char *rom,const char *core);
void mp_game_prepare_stats(struct mp_game_prepare *,struct mp_game_prepare_stats *);
void mp_game_prepare_destroy(struct mp_game_prepare *);
#endif
