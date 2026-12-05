// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MINPOCKET_UBOOT_TEST_H
#define MINPOCKET_UBOOT_TEST_H
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned long ulong;
typedef uint32_t u32;
typedef uint64_t lbaint_t;
struct cmd_tbl { int unused; };
struct blk_desc { ulong blksz; lbaint_t lba; };
struct mmc { void *dev; bool sd; };
struct disk_partition { lbaint_t start, size; ulong blksz; unsigned char name[32]; };
#define CMD_RET_SUCCESS 0
#define CMD_RET_FAILURE 1
#define U_BOOT_CMD(...)
#define IS_SD(card) ((card)->sd)
#define DIV_ROUND_UP(n,d) (((n)+(d)-1)/(d))
extern unsigned char *test_memory;
struct mmc *find_mmc_device(int number);
int mmc_init(struct mmc *card);
struct blk_desc *mmc_get_blk_desc(struct mmc *card);
ulong dev_read_addr(void *device);
ulong get_timer(ulong base);
const char *env_get(const char *key);
int env_set(const char *key, const char *value);
int run_command(const char *command, int flags);
int part_get_info(struct blk_desc *disk, int number, struct disk_partition *part);
ulong blk_dread(struct blk_desc *disk, lbaint_t lba, lbaint_t blocks, void *destination);
#endif
