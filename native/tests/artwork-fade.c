// SPDX-License-Identifier: GPL-2.0-only
#include "artwork-fade.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
 for(unsigned horizontal=0;horizontal<256;horizontal++)for(unsigned vertical=0;vertical<256;vertical++){
  unsigned expected=horizontal*vertical*31/(255*255);
  assert(mp_art_fade_steps[horizontal][vertical]==expected);
  assert(mp_art_fade_steps[horizontal][vertical]==mp_art_fade_steps[vertical][horizontal]);
 }
 assert(mp_art_fade_steps[0][255]==0&&mp_art_fade_steps[255][255]==31);
 puts("All 65,536 fade products preserve exact integer rounding.");
}
