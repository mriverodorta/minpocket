/* Layout v2 table and matching rules (host test, no hardware). */
#include "../storage-layout.h"
#include <assert.h>
#include <stdio.h>

#define EMMC_SECTORS 15269888ULL /* 8GTF4R user area */

static struct mp_storage_part table[MP_STORAGE_V3_FIXED + 1];

static size_t copy(int with_games, int with_types)
{
    for (size_t i = 0; i < MP_STORAGE_V3_FIXED; ++i) {
        table[i] = mp_storage_v3[i];
        if (!with_types) table[i].type = NULL;
    }
    if (!with_games) return MP_STORAGE_V3_FIXED;
    table[MP_STORAGE_V3_FIXED] = (struct mp_storage_part){"games", with_types ? MP_STORAGE_DATA_TYPE : NULL,
                                                          MP_STORAGE_V3_GAMES_START, 106000000};
    return MP_STORAGE_V3_FIXED + 1;
}

int main(void)
{
    /* Geometry: contiguous from uboot, 4 MiB aligned, fits the eMMC before its backup GPT. */
    uint64_t end = 16384;
    for (size_t i = 0; i < MP_STORAGE_V3_FIXED; ++i) {
        const struct mp_storage_part *p = &mp_storage_v3[i];
        assert(p->start % 8192 == 0 && p->size % 8192 == 0);
        if (i > 0 && i != 1) assert(p->start == end); /* uboot→minpocket keeps the 4 MiB gap */
        end = p->start + p->size;
    }
    assert(mp_storage_v3[0].start == 16384 && mp_storage_v3[1].start == 32768);
    assert(end == MP_STORAGE_V3_GAMES_START && end <= EMMC_SECTORS - 34);
    assert(EMMC_SECTORS - 34 - end < MP_STORAGE_V3_GAMES_MIN); /* no games partition fits on the eMMC */
    /* Stock loader region (sectors 64–16383) is outside every partition. */
    assert(mp_storage_v3[0].start >= 16384);

    int games = -1;
    assert(mp_storage_v3_match(table, copy(0, 1), &games) && games == 0);
    assert(mp_storage_v3_match(table, copy(1, 1), &games) && games == 1);
    assert(mp_storage_v3_match(table, copy(1, 0), &games) && games == 1);

    size_t n = copy(0, 1); table[7].size -= 8192; assert(!mp_storage_v3_match(table, n, NULL));
    n = copy(0, 1); table[8].name = "Data"; assert(!mp_storage_v3_match(table, n, NULL));
    n = copy(0, 1); table[0].type = MP_STORAGE_LINUX_TYPE; assert(!mp_storage_v3_match(table, n, NULL));
    n = copy(1, 1); table[9].start += 8192; assert(!mp_storage_v3_match(table, n, NULL));
    n = copy(1, 1); table[9].name = "Games2"; assert(!mp_storage_v3_match(table, n, NULL));
    n = copy(1, 1); table[9].type = MP_STORAGE_LINUX_TYPE; assert(!mp_storage_v3_match(table, n, NULL));
    assert(!mp_storage_v3_match(table, 3, NULL)); /* v1-sized tables never match */
    assert(mp_storage_v3_find("apps")->start == 3571712 && !mp_storage_v3_find("Data"));
    puts("storage-layout: ok");
    return 0;
}
