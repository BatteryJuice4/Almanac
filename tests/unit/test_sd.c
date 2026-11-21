/* test_sd.c — the SD card driver against a simulated card, and FAT/exFAT on top. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drivers/fat_vol.h"

#define SD FAT_VOL_SD
#include "drivers/sd_spi.h"
#include "sd_fake.h"
#include "test.h"

#define SDHC_SECTORS 131072u /* 64 MB */
#define SDSC_SECTORS 65536u  /* 32 MB */

static uint8_t s_buf[8 * 512], s_buf2[8 * 512];

static void pattern(uint8_t *p, size_t n, unsigned seed)
{
    for (size_t i = 0; i < n; i++) {
        seed = seed * 1103515245u + 12345u;
        p[i] = (uint8_t)(seed >> 16);
    }
}

/* ---- Block device adapters ------------------------------------------------------------- */

static bool sd_blk_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    return sd_read(ctx, lba, buf, n) == SD_OK;
}

static bool sd_blk_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    return sd_write(ctx, lba, buf, n) == SD_OK;
}

static bool sd_blk_sync(void *ctx)
{
    return sd_sync(ctx) == SD_OK;
}

typedef struct {
    uint8_t *data;
    uint32_t sectors;
} ram_t;

static bool ram_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    ram_t *r = ctx;
    if (lba + n > r->sectors) {
        return false;
    }
    memcpy(buf, r->data + (size_t)lba * 512, (size_t)n * 512);
    return true;
}

static bool ram_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    ram_t *r = ctx;
    if (lba + n > r->sectors) {
        return false;
    }
    memcpy(r->data + (size_t)lba * 512, buf, (size_t)n * 512);
    return true;
}

static bool ram_sync(void *ctx)
{
    return true;
}

/* ---- Protocol -------------------------------------------------------------------------- */

static void test_crc(void)
{
    uint8_t cmd0[5] = {0x40, 0, 0, 0, 0};
    CHECK_EQ((sd_crc7(cmd0, 5) << 1) | 1, 0x95); /* the well-known CMD0 CRC byte */
    uint8_t cmd8[5] = {0x48, 0, 0, 0x01, 0xAA};
    CHECK_EQ((sd_crc7(cmd8, 5) << 1) | 1, 0x87);
    memset(s_buf, 0xFF, 512);
    CHECK_EQ(sd_crc16(s_buf, 512), 0x7FA1); /* SD spec example: 512 bytes of 0xFF */
}

static void test_init_kinds(void)
{
    const struct {
        fake_kind_t kind;
        uint32_t sectors;
        int rc, type;
    } cases[] = {
        {FAKE_SDHC, SDHC_SECTORS, SD_OK, SD_TYPE_SDHC},
        {FAKE_SDSC_V2, SDSC_SECTORS, SD_OK, SD_TYPE_SDSC_V2},
        {FAKE_SDSC_V1, SDSC_SECTORS, SD_OK, SD_TYPE_SDSC_V1},
        {FAKE_MMC, SDSC_SECTORS, SD_E_UNUSABLE, SD_TYPE_NONE},
        {FAKE_LOW_VOLTAGE, SDHC_SECTORS, SD_E_UNUSABLE, SD_TYPE_NONE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        sd_fake_t f;
        sd_fake_init(&f, cases[i].kind, cases[i].sectors);
        sd_bus_t bus = sd_fake_bus(&f);
        sd_card_t c;
        int rc = sd_init(&c, &bus);
        CHECK_EQ(rc, cases[i].rc);
        CHECK_EQ(c.type, cases[i].type);
        if (rc == SD_OK) {
            CHECK_EQ(c.sectors, cases[i].sectors);
            CHECK(c.crc);
            CHECK(f.fast);
            CHECK(!f.selected); /* released after init */
        } else {
            CHECK(!f.fast);
            CHECK_EQ(sd_read(&c, 0, s_buf, 1), SD_E_PARAM);
        }
        sd_fake_free(&f);
    }

    /* No card: nothing answers. */
    sd_fake_t f;
    sd_fake_init(&f, FAKE_SDHC, SDHC_SECTORS);
    f.present = false;
    sd_bus_t bus = sd_fake_bus(&f);
    sd_card_t c;
    CHECK_EQ(sd_init(&c, &bus), SD_E_NOCARD);
    CHECK(f.now_us < 200000); /* gives up quickly */
    sd_fake_free(&f);

    /* A card that never finishes initialising: gives up after ~1 s, sleeping meanwhile. */
    sd_fake_init(&f, FAKE_SDHC, SDHC_SECTORS);
    f.init_polls = 1000000;
    bus = sd_fake_bus(&f);
    CHECK_EQ(sd_init(&c, &bus), SD_E_UNUSABLE);
    CHECK(f.now_us >= 1000000 && f.now_us < 1500000);
    CHECK(f.delays > 500);
    sd_fake_free(&f);
}

static void test_rw(fake_kind_t kind, uint32_t sectors)
{
    sd_fake_t f;
    sd_fake_init(&f, kind, sectors);
    sd_bus_t bus = sd_fake_bus(&f);
    sd_card_t c;
    CHECK_EQ(sd_init(&c, &bus), SD_OK);

    pattern(s_buf, 512, 1);
    CHECK_EQ(sd_write(&c, 5, s_buf, 1), SD_OK);
    CHECK(memcmp(f.data + 5 * 512, s_buf, 512) == 0);
    memset(s_buf2, 0, 512);
    CHECK_EQ(sd_read(&c, 5, s_buf2, 1), SD_OK);
    CHECK(memcmp(s_buf, s_buf2, 512) == 0);

    pattern(s_buf, sizeof(s_buf), 2);
    CHECK_EQ(sd_write(&c, sectors - 8, s_buf, 8), SD_OK); /* multi-block, up to the end */
    CHECK(memcmp(f.data + (size_t)(sectors - 8) * 512, s_buf, sizeof(s_buf)) == 0);
    memset(s_buf2, 0, sizeof(s_buf2));
    CHECK_EQ(sd_read(&c, sectors - 8, s_buf2, 8), SD_OK);
    CHECK(memcmp(s_buf, s_buf2, sizeof(s_buf)) == 0);
    CHECK_EQ(sd_sync(&c), SD_OK);

    CHECK_EQ(sd_read(&c, sectors - 1, s_buf2, 2), SD_E_PARAM);
    CHECK_EQ(sd_write(&c, sectors, s_buf, 1), SD_E_PARAM);
    CHECK_EQ(sd_read(&c, 0, s_buf2, 0), SD_E_PARAM);

    /* A corrupted block is read again; two in a row fail. */
    f.corrupt_reads = 1;
    CHECK_EQ(sd_read(&c, 5, s_buf2, 1), SD_OK);
    CHECK_EQ(c.crc_errors, 1);
    f.corrupt_reads = 2;
    CHECK_EQ(sd_read(&c, 5, s_buf2, 1), SD_E_CRC);
    f.corrupt_reads = 1;
    CHECK_EQ(sd_read(&c, sectors - 8, s_buf2, 8), SD_OK); /* error inside a multi read */
    CHECK(memcmp(s_buf, s_buf2, sizeof(s_buf)) == 0);
    f.corrupt_reads = 0;

    /* A block the card received damaged is sent again. */
    f.corrupt_writes = 1;
    pattern(s_buf, sizeof(s_buf), 3);
    CHECK_EQ(sd_write(&c, 100, s_buf, 4), SD_OK);
    CHECK(memcmp(f.data + 100 * 512, s_buf, 4 * 512) == 0);
    f.corrupt_writes = 1;
    CHECK_EQ(sd_write(&c, 200, s_buf, 1), SD_OK);
    f.corrupt_writes = 2;
    CHECK_EQ(sd_write(&c, 200, s_buf, 1), SD_E_CRC);
    f.corrupt_writes = 0;

    /* Slow programming: the driver sleeps instead of spinning. */
    f.write_busy_us = 30000;
    uint32_t d0 = f.delays;
    CHECK_EQ(sd_write(&c, 300, s_buf, 2), SD_OK);
    CHECK_EQ(sd_sync(&c), SD_OK);
    CHECK(f.delays - d0 >= 40);
    f.write_busy_us = 600000; /* longer than the spec allows */
    sd_write(&c, 300, s_buf, 1);
    CHECK_EQ(sd_sync(&c), SD_E_TIMEOUT);
    f.write_busy_us = 0;
    f.busy_until = 0;

    /* Card pulled out. */
    f.present = false;
    CHECK(sd_read(&c, 5, s_buf2, 1) != SD_OK);
    sd_fake_free(&f);
}

/* ---- FAT on top ------------------------------------------------------------------------ */

static int write_file(const char *path, const void *data, int len)
{
    int fd = fat_vol_open(SD, path, HAL_FS_WRITE);
    if (fd < 0) {
        return fd;
    }
    int n = fat_vol_write(fd, data, len);
    int rc = fat_vol_close(fd);
    return n < 0 ? n : rc < 0 ? rc : n;
}

static int read_file(const char *path, void *out, int cap)
{
    int fd = fat_vol_open(SD, path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    int n = fat_vol_read(fd, out, cap);
    fat_vol_close(fd);
    return n;
}

static bool listed(const char *dir, const char *name, bool is_dir)
{
    int dh = fat_vol_dir_open(SD, dir);
    if (dh < 0) {
        return false;
    }
    hal_fs_entry_t e;
    bool found = false;
    while (fat_vol_dir_read(dh, &e) == 1) {
        if (strcmp(e.name, name) == 0 && e.is_dir == is_dir) {
            found = true;
        }
    }
    fat_vol_dir_close(dh);
    return found;
}

static void test_fat_on_sd(void)
{
    static uint8_t big[200 * 1024], back[200 * 1024];
    sd_fake_t f;
    sd_fake_init(&f, FAKE_SDHC, SDHC_SECTORS);
    sd_bus_t bus = sd_fake_bus(&f);
    sd_card_t c;
    CHECK_EQ(sd_init(&c, &bus), SD_OK);
    fat_blk_t blk = {&c, sd_blk_read, sd_blk_write, sd_blk_sync, c.sectors};

    CHECK_EQ(fat_vol_mount(SD, &blk), HAL_FS_ENOVOL); /* blank card */
    CHECK(!fat_vol_mounted(SD));
    CHECK_EQ(fat_vol_open(SD, "/a.txt", HAL_FS_READ), HAL_FS_ENOVOL);
    CHECK_EQ(fat_vol_format(SD, &blk, false, 0, NULL), 0);
    CHECK_EQ(fat_vol_mount(SD, &blk), 0);
    CHECK(fat_vol_mounted(SD));
    int64_t free0 = fat_vol_free_kb(SD);
    CHECK(free0 > 60 * 1024 && free0 < 64 * 1024);

    hal_fs_entry_t e;
    CHECK_EQ(fat_vol_stat(SD, "", &e), 0);
    CHECK(e.is_dir);
    CHECK_EQ(fat_vol_mkdir(SD, "/memos"), 0);
    CHECK_EQ(fat_vol_mkdir(SD, "/memos"), HAL_FS_EEXIST);
    CHECK_EQ(write_file("/memos/Shopping list for the weekend.md", "milk\neggs\n", 10), 10);
    CHECK_EQ(write_file("/memos/caf\xc3\xa9.md", "x", 1), 1); /* UTF-8 name */
    CHECK(listed("/memos", "Shopping list for the weekend.md", false));
    CHECK(listed("/memos", "caf\xc3\xa9.md", false));
    CHECK(listed("/", "memos", true));
    char tmp[32] = {0};
    CHECK_EQ(read_file("/memos/shopping LIST for the weekend.md", tmp, sizeof(tmp)), 10);
    CHECK(strcmp(tmp, "milk\neggs\n") == 0); /* FAT names ignore case */
    CHECK_EQ(fat_vol_stat(SD, "/memos/caf\xc3\xa9.md", &e), 0);
    CHECK_EQ(e.size, 1);
    CHECK(!e.is_dir);
    CHECK_EQ(fat_vol_stat(SD, "/nope", &e), HAL_FS_ENOENT);
    CHECK_EQ(read_file("/memos/nope.md", tmp, 4), HAL_FS_ENOENT);

    /* A big file: multi-block transfers through the driver. */
    pattern(big, sizeof(big), 7);
    CHECK_EQ(write_file("/big.bin", big, (int)sizeof(big)), (int)sizeof(big));
    CHECK_EQ(read_file("/big.bin", back, (int)sizeof(back)), (int)sizeof(back));
    CHECK(memcmp(big, back, sizeof(big)) == 0);
    CHECK(fat_vol_free_kb(SD) <= free0 - 200);

    /* Rename replaces a file (the OS's safe-save pattern), but never a directory. */
    CHECK_EQ(write_file("/memos/new.tmp", "v2", 2), 2);
    CHECK_EQ(fat_vol_rename(SD, "/memos/new.tmp", "/memos/caf\xc3\xa9.md"), 0);
    CHECK_EQ(read_file("/memos/caf\xc3\xa9.md", tmp, sizeof(tmp)), 2);
    CHECK_EQ(fat_vol_stat(SD, "/memos/new.tmp", &e), HAL_FS_ENOENT);
    CHECK_EQ(fat_vol_rename(SD, "/big.bin", "/memos"), HAL_FS_EEXIST);
    CHECK_EQ(fat_vol_rename(SD, "/nope", "/x"), HAL_FS_ENOENT);

    /* Remove: files, then the directory once it is empty. */
    CHECK_EQ(fat_vol_remove(SD, "/memos"), HAL_FS_EEXIST);
    CHECK_EQ(fat_vol_remove(SD, "/memos/caf\xc3\xa9.md"), 0);
    CHECK_EQ(fat_vol_remove(SD, "/memos/Shopping list for the weekend.md"), 0);
    CHECK_EQ(fat_vol_remove(SD, "/memos"), 0);
    CHECK_EQ(fat_vol_remove(SD, "/memos"), HAL_FS_ENOENT);
    CHECK_EQ(fat_vol_remove(SD, "/"), HAL_FS_EINVAL);

    /* Handle pools. */
    int fds[FAT_VOL_FILES];
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        char p[16];
        snprintf(p, sizeof(p), "/f%d", i);
        fds[i] = fat_vol_open(SD, p, HAL_FS_WRITE);
        CHECK(fds[i] >= 0);
    }
    CHECK_EQ(fat_vol_open(SD, "/one-too-many", HAL_FS_WRITE), HAL_FS_EMFILE);
    CHECK_EQ(fat_vol_open_count(SD), FAT_VOL_FILES);
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        CHECK_EQ(fat_vol_close(fds[i]), 0);
    }
    CHECK_EQ(fat_vol_open_count(SD), 0);

    /* Unmount flushes open files; data survives a remount. */
    int fd = fat_vol_open(SD, "/kept.txt", HAL_FS_WRITE);
    CHECK_EQ(fat_vol_write(fd, "hello", 5), 5);
    fat_vol_unmount(SD);
    CHECK_EQ(fat_vol_write(fd, "x", 1), HAL_FS_ENOVOL);
    CHECK_EQ(fat_vol_close(fd), HAL_FS_ENOVOL);
    CHECK_EQ(fat_vol_mount(SD, &blk), 0);
    CHECK_EQ(read_file("/kept.txt", tmp, sizeof(tmp)), 5);
    CHECK_EQ(read_file("/big.bin", back, (int)sizeof(back)), (int)sizeof(back));
    CHECK(memcmp(big, back, sizeof(big)) == 0);

    /* Card pulled with a file open: the handle fails, nothing touches the card. */
    fd = fat_vol_open(SD, "/kept.txt", HAL_FS_READ);
    uint32_t cmds = f.cmds;
    fat_vol_eject(SD);
    CHECK(!fat_vol_mounted(SD));
    CHECK_EQ(fat_vol_read(fd, tmp, 4), HAL_FS_ENOVOL);
    CHECK_EQ(fat_vol_close(fd), HAL_FS_ENOVOL);
    CHECK_EQ(f.cmds, cmds);
    CHECK_EQ(fat_vol_open_count(SD), 0);
    CHECK_EQ(fat_vol_stat(SD, "/kept.txt", &e), HAL_FS_ENOVOL);

    /* Reinserted (and re-initialised): everything is still there. */
    CHECK_EQ(sd_init(&c, &bus), SD_OK);
    CHECK_EQ(fat_vol_mount(SD, &blk), 0);
    CHECK_EQ(read_file("/kept.txt", tmp, sizeof(tmp)), 5);
    fat_vol_unmount(SD);
    printf("FAT on SD: %u commands, %u blocks read, %u written, %.1f ms of bus time\n",
           f.cmds, f.reads, f.writes, (double)f.now_us / 1000.0);
    sd_fake_free(&f);
}

static void test_fat_full_and_exfat(void)
{
    static uint8_t chunk[4096];
    ram_t ram = {calloc(2048, 512), 2048}; /* 1 MB */
    fat_blk_t blk = {&ram, ram_read, ram_write, ram_sync, ram.sectors};
    CHECK_EQ(fat_vol_format(SD, &blk, false, 0, NULL), 0);
    CHECK_EQ(fat_vol_mount(SD, &blk), 0);
    int fd = fat_vol_open(SD, "/fill", HAL_FS_WRITE);
    int rc, total = 0;
    while ((rc = fat_vol_write(fd, chunk, sizeof(chunk))) > 0) {
        total += rc;
    }
    CHECK_EQ(rc, HAL_FS_ENOSPC);
    CHECK(total > 900 * 1024);
    CHECK_EQ(fat_vol_close(fd), 0);
    CHECK_EQ(fat_vol_mkdir(SD, "/d"), HAL_FS_ENOSPC); /* a directory needs a cluster too */
    CHECK_EQ(write_file("/more", chunk, 1024), HAL_FS_ENOSPC);
    CHECK_EQ(fat_vol_remove(SD, "/fill"), 0);
    CHECK_EQ(fat_vol_mkdir(SD, "/d"), 0);
    CHECK_EQ(write_file("/d/more", chunk, 1024), 1024);
    fat_vol_unmount(SD);
    free(ram.data);

    /* exFAT, as on 64 GB+ cards. */
    ram = (ram_t){calloc(16384, 512), 16384}; /* 8 MB */
    blk = (fat_blk_t){&ram, ram_read, ram_write, ram_sync, ram.sectors};
    CHECK_EQ(fat_vol_format(SD, &blk, true, 0, NULL), 0);
    CHECK_EQ(fat_vol_mount(SD, &blk), 0);
    CHECK_EQ(fat_vol_mkdir(SD, "/Pictures"), 0);
    CHECK_EQ(write_file("/Pictures/a long file name.txt", "exfat", 5), 5);
    char tmp[8] = {0};
    CHECK_EQ(read_file("/Pictures/a long file name.txt", tmp, sizeof(tmp)), 5);
    CHECK(strcmp(tmp, "exfat") == 0);
    CHECK(listed("/Pictures", "a long file name.txt", false));
    fat_vol_unmount(SD);
    free(ram.data);
}

int main(void)
{
    test_crc();
    test_init_kinds();
    test_rw(FAKE_SDHC, SDHC_SECTORS);
    test_rw(FAKE_SDSC_V2, SDSC_SECTORS);
    test_rw(FAKE_SDSC_V1, SDSC_SECTORS);
    test_fat_on_sd();
    test_fat_full_and_exfat();
    TEST_MAIN_END();
}
