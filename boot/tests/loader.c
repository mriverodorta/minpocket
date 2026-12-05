// SPDX-License-Identifier: GPL-2.0-or-later
#include "../loader.c"

enum { MEMORY = 16 * 1024 * 1024 };
unsigned char *test_memory;
static unsigned char *card_data;
static struct mmc card;
static struct blk_desc disk;
static struct disk_partition part;
static unsigned calls, handoffs, fail_read, bad_partition, env_failure, command_failure;
static lbaint_t read_blocks[2], read_lbas[2];
static char bootargs[512];
static ulong address;

struct mmc *find_mmc_device(int number) { assert(number == 0); return &card; }
int mmc_init(struct mmc *which) { assert(which == &card); return 0; }
struct blk_desc *mmc_get_blk_desc(struct mmc *which) { assert(which == &card); return &disk; }
ulong dev_read_addr(void *device) { assert(device == &card); return address; }
ulong get_timer(ulong base) { return 1 - base; }
const char *env_get(const char *key) { assert(!strcmp(key,"bootargs")); return "console=ttyS2"; }
int env_set(const char *key, const char *value) {
    assert(!strcmp(key,"bootargs"));
    snprintf(bootargs,sizeof bootargs,"%s",value);
    return env_failure;
}
int run_command(const char *command, int flags) {
    assert(!strcmp(command,"bootm 0x18000000#conf") && flags == 0);
    handoffs++;
    return command_failure;
}
int part_get_info(struct blk_desc *which, int number, struct disk_partition *result) {
    assert(which == &disk && number == 2);
    *result = part;
    return bad_partition;
}
ulong blk_dread(struct blk_desc *which, lbaint_t lba, lbaint_t blocks, void *destination) {
    assert(which == &disk && calls < 2 && blocks > 0);
    assert(lba >= PAYLOAD_LBA && lba + blocks <= part.start + part.size);
    assert((uintptr_t)destination % 64 == 0);
    assert((lba - PAYLOAD_LBA + blocks) * 512 <= MEMORY);
    read_blocks[calls] = blocks;
    read_lbas[calls] = lba;
    calls++;
    if (calls == fail_read)
        return blocks - 1;
    memcpy(destination,card_data + (lba - PAYLOAD_LBA) * 512,blocks * 512);
    return blocks;
}

static void reset(void)
{
    memset(card_data,0,MEMORY);
    memset(test_memory,0xa5,MEMORY);
    card = (struct mmc){.dev=&card,.sd=true};
    disk = (struct blk_desc){.blksz=512,.lba=PAYLOAD_LBA+PAYLOAD_LIMIT_BLOCKS};
    part = (struct disk_partition){.start=PAYLOAD_LBA,.size=PAYLOAD_LIMIT_BLOCKS,.blksz=512,.name="minpocket"};
    calls = handoffs = fail_read = bad_partition = env_failure = command_failure = 0;
    address = 0xfe2b0000;
    bootargs[0] = 0;
}

static void fixture(unsigned data_bytes)
{
    assert(!fdt_create_empty_tree(card_data,MEMORY));
    int images = fdt_add_subnode(card_data,0,"images");
    assert(images >= 0);
    int image = fdt_add_subnode(card_data,images,"kernel");
    assert(image >= 0);
    unsigned char *data = calloc(1,data_bytes);
    assert(data);
    assert(!fdt_setprop(card_data,image,"data",data,data_bytes));
    free(data);
    assert(!fdt_pack(card_data));
}

static void success(void)
{
    unsigned size = fdt_totalsize(card_data);
    lbaint_t blocks = (size+511)/512;
    assert(minpocket_boot(NULL,0,0,NULL) == CMD_RET_SUCCESS);
    assert(handoffs == 1 && calls == (blocks > 1 ? 2 : 1));
    assert(read_lbas[0] == PAYLOAD_LBA && read_blocks[0] == 1);
    if(blocks > 1)assert(read_lbas[1] == PAYLOAD_LBA+1 && read_blocks[1] == blocks-1);
    assert(!memcmp(test_memory,card_data,size));
    assert(strstr(bootargs,"minpocket.fit_reader=1"));
}

static void rejected(unsigned expected_reads)
{
    assert(minpocket_boot(NULL,0,0,NULL) == CMD_RET_FAILURE);
    assert(calls == expected_reads && handoffs == 0);
}

int main(int argc, char **argv)
{
    assert(!posix_memalign((void **)&test_memory,64,MEMORY));
    assert(!posix_memalign((void **)&card_data,64,MEMORY));
    if(argc > 1) {
        for(int i=1;i<argc;i++) {
            reset();
            FILE *file=fopen(argv[i],"rb");assert(file);
            size_t bytes=fread(card_data,1,MEMORY,file);
            assert(bytes>0 && bytes<MEMORY && !ferror(file));assert(!fclose(file));
            assert(fdt_totalsize(card_data)==bytes);
            success();
            printf("Unchanged reader loaded %s: %zu bytes in %llu sectors.\n",argv[i],bytes,
                   (unsigned long long)((bytes+511)/512));
        }
        free(test_memory);free(card_data);return 0;
    }
    for(unsigned n=1;n<2100;n+=97) {reset();fixture(n);success();}
    /* A payload exactly at its partition boundary is valid, including a last
     * sector that has no padding. The next byte must be rejected. */
    reset();fixture(1024);unsigned total=fdt_totalsize(card_data);
    unsigned aligned=(total+511)/512*512;
    fdt_set_totalsize(card_data,aligned);
    part.size=aligned/512;success();
    reset();fixture(1500);part.size=1;rejected(1);
    reset();fixture(32);fdt_set_magic(card_data,0);rejected(1);
    reset();fixture(32);fdt_set_totalsize(card_data,0);rejected(1);
    reset();fixture(32);fdt_set_totalsize(card_data,UINT32_MAX);rejected(1);
    reset();fixture(32);fdt_set_version(card_data,1);rejected(1);
    reset();fixture(1500);fail_read=1;rejected(1);
    reset();fixture(1500);fail_read=2;rejected(2);
    reset();fixture(1500);card_data[fdt_off_dt_struct(card_data)]=0xff;rejected(2);
    reset();fixture(32);int image=fdt_path_offset(card_data,"/images/kernel");assert(image>=0);
    assert(!fdt_delprop(card_data,image,"data"));rejected(1);
    reset();fixture(32);assert(!fdt_open_into(card_data,card_data,MEMORY));
    image=fdt_path_offset(card_data,"/images/kernel");assert(!fdt_setprop_u32(card_data,image,"data-position",1024));
    assert(!fdt_pack(card_data));rejected(1);
    reset();fixture(32);part.start++;rejected(0);
    reset();fixture(32);part.size=0;rejected(0);
    reset();fixture(32);part.size=PAYLOAD_LIMIT_BLOCKS+1;rejected(0);
    reset();fixture(32);disk.lba=PAYLOAD_LBA+1;rejected(0);
    reset();fixture(32);disk.lba=0;rejected(0);
    reset();fixture(32);part.blksz=1024;rejected(0);
    reset();fixture(32);disk.blksz=1024;rejected(0);
    reset();fixture(32);strcpy((char *)part.name,"other");rejected(0);
    reset();fixture(32);bad_partition=1;rejected(0);
    reset();fixture(32);card.sd=false;rejected(0);
    reset();fixture(32);address=0xfe310000;rejected(0);
    reset();fixture(32);env_failure=1;rejected(1);
    reset();fixture(32);command_failure=1;
    assert(minpocket_boot(NULL,0,0,NULL)==CMD_RET_FAILURE && handoffs==1);
    puts("FIT reader: growth, exact bounds, malformed FDT, short reads, SD identity and bootm failure tests passed.");
    free(test_memory);free(card_data);
    return 0;
}
