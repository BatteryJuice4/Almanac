/*
 * test_nor.c — the journaled flash disk (drivers/nor_disk.c) under the FAT /data volume.
 *
 * A RAM model of NOR flash enforces its rules (program only clears bits; erase sets a
 * whole block to 0xFF) and can cut the power at any erase or program: that operation
 * then completes only half way and every later one fails, as if the battery were pulled.
 * After each cut the test "reboots" (remounts) and checks that the file system mounts and
 * that each file holds its old or its new contents, never anything else.
 */
#include <string.h>

#include "drivers/fat_vol.h"
#include "drivers/nor_disk.h"
#include "test.h"

#define DATA   FAT_VOL_DATA
#define BLOCKS (256u + NOR_RESERVED) /* 1 MB of data, as on the Pico 2 W */
#define SIZE   (BLOCKS * NOR_BLOCK)

static uint8_t s_flash[SIZE];
static uint8_t s_snap[SIZE];
static long s_ops;         /* erase/program calls so far */
static long s_cut_at = -1; /* op number that loses power, -1 = never */
static bool s_dead;
static int s_rule_breaks; /* programs that needed a 0 -> 1 change */

static bool f_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    if (off + len > SIZE) {
        return false;
    }
    memcpy(buf, s_flash + off, len);
    return true;
}

/* True if this operation may run; with `partial` set, it runs half way and dies. */
static bool power(bool *partial)
{
    *partial = false;
    if (s_dead) {
        return false;
    }
    if (++s_ops == s_cut_at) {
        s_dead = true;
        *partial = true;
    }
    return true;
}

static bool f_erase(void *ctx, uint32_t off)
{
    bool partial;
    if (off % NOR_BLOCK || off >= SIZE || !power(&partial)) {
        return false;
    }
    memset(s_flash + off, 0xFF, partial ? NOR_BLOCK / 2 : NOR_BLOCK);
    return !partial;
}

static bool f_program(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    bool partial;
    if (off % NOR_PAGE || len % NOR_PAGE || off + len > SIZE || !power(&partial)) {
        return false;
    }
    const uint8_t *src = buf;
    uint32_t n = partial ? len / 2 + 37 : len;
    for (uint32_t i = 0; i < n && i < len; i++) {
        if ((s_flash[off + i] & src[i]) != src[i]) {
            s_rule_breaks++;
        }
        s_flash[off + i] &= src[i];
    }
    return !partial;
}

static const nor_flash_t s_nor = {NULL, f_read, f_erase, f_program, BLOCKS};

static const fat_blk_t *boot(void)
{
    s_dead = false;
    s_cut_at = -1;
    const fat_blk_t *b = nor_disk_mount(&s_nor);
    CHECK(b != NULL);
    return b;
}

/* ---- File helpers on the data volume --------------------------------------------------- */

static int write_file(const char *path, const uint8_t *data, int len)
{
    int fd = fat_vol_open(DATA, path, HAL_FS_WRITE);
    if (fd < 0) {
        return fd;
    }
    int n = fat_vol_write(fd, data, len);
    int rc = fat_vol_close(fd);
    return n < 0 ? n : rc;
}

/* The OS's power-safe write (os/fs.c): "<path>~", then rename over <path>. */
static int replace_file(const char *path, const uint8_t *data, int len)
{
    char tmp[64];
    snprintf(tmp, sizeof(tmp), "%s~", path);
    int rc = write_file(tmp, data, len);
    return rc < 0 ? rc : fat_vol_rename(DATA, tmp, path);
}

static int read_file(const char *path, uint8_t *out, int cap)
{
    int fd = fat_vol_open(DATA, path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    int n = fat_vol_read(fd, out, cap);
    fat_vol_close(fd);
    return n;
}

/* Contents of version `v` of a file: `len` bytes of a pattern. */
static void version(uint8_t *out, int len, int v)
{
    for (int i = 0; i < len; i++) {
        out[i] = (uint8_t)(v * 31 + i * 7 + (i >> 8));
    }
}

/* ---- Tests ----------------------------------------------------------------------------- */

static void test_format_and_remount(void)
{
    memset(s_flash, 0xFF, sizeof(s_flash));
    const fat_blk_t *b = boot();
    CHECK_EQ(b->sectors, 256 * 8);
    CHECK_EQ(fat_vol_mount(DATA, b), HAL_FS_ENOVOL); /* blank flash */
    CHECK_EQ(fat_vol_format(DATA, b, false, 1024, "PICOPDA"), 0);
    CHECK_EQ(fat_vol_mount(DATA, b), 0);
    CHECK(fat_vol_free_kb(DATA) > 900);
    CHECK_EQ(fat_vol_mkdir(DATA, "/memos"), 0);
    static uint8_t big[20000], back[20000];
    version(big, sizeof(big), 1);
    CHECK_EQ(write_file("/memos/0001.md", big, sizeof(big)), 0);
    fat_vol_unmount(DATA);

    b = boot(); /* power cycle */
    CHECK_EQ(fat_vol_mount(DATA, b), 0);
    CHECK_EQ(read_file("/memos/0001.md", back, sizeof(back)), (int)sizeof(big));
    CHECK(memcmp(big, back, sizeof(big)) == 0);
    hal_fs_entry_t e;
    CHECK_EQ(fat_vol_stat(DATA, "/memos", &e), 0);
    CHECK(e.is_dir);
    fat_vol_unmount(DATA);
    CHECK_EQ(s_rule_breaks, 0);
}

/* Sector writes spread over several blocks, cut at every operation: each block must end
 * up all old or all new. */
static void test_block_atomicity(void)
{
    static uint8_t old_img[SIZE];
    static uint8_t sec[512];
    /* Each block is visited once, so it must flip from all old to all new. */
    const uint32_t lbas[] = {0, 1, 7, 8, 9, 400, 401, 2047};
    const int n_lbas = (int)(sizeof(lbas) / sizeof(lbas[0]));

    memset(s_flash, 0xFF, sizeof(s_flash));
    boot();
    for (uint32_t lba = 0; lba < 256 * 8; lba++) { /* known old contents everywhere */
        memset(sec, (int)(lba & 0x7F), sizeof(sec));
        nor_disk_write(lba, sec, 1);
    }
    CHECK(nor_disk_sync());
    memcpy(old_img, s_flash, SIZE);

    int checked = 0;
    for (long cut = 1;; cut++) {
        memcpy(s_flash, old_img, SIZE);
        boot();
        s_ops = 0;
        s_cut_at = cut;
        bool ok = true;
        for (int i = 0; i < n_lbas && ok; i++) {
            memset(sec, 0x80 | i, sizeof(sec));
            ok = nor_disk_write(lbas[i], sec, 1);
        }
        ok = ok && nor_disk_sync();
        bool finished = ok && !s_dead;

        boot();
        /* Every data block: all sectors old, or all sectors as written. */
        for (uint32_t blk = 0; blk < 256; blk++) {
            bool all_old = true, all_new = true;
            for (uint32_t s = 0; s < 8; s++) {
                uint32_t lba = blk * 8 + s;
                nor_disk_read(lba, sec, 1);
                uint8_t want_old = (uint8_t)(lba & 0x7F), want_new = want_old;
                for (int i = 0; i < n_lbas; i++) {
                    if (lbas[i] == lba) {
                        want_new = (uint8_t)(0x80 | i);
                    }
                }
                for (int k = 0; k < 512; k++) {
                    all_old &= sec[k] == want_old;
                    all_new &= sec[k] == want_new;
                }
            }
            if (!all_old && !all_new) {
                fprintf(stderr, "cut %ld: block %u is torn\n", cut, (unsigned)blk);
                g_test_failures++;
            }
        }
        checked++;
        if (finished) {
            break;
        }
    }
    CHECK(checked > 10);
    CHECK_EQ(s_rule_breaks, 0);
}

/* Replacing a file through FAT, cut at every operation. */
static void test_replace_survives_cuts(void)
{
    enum { LEN = 3000 };
    static uint8_t v0[LEN], v1[LEN], back[LEN + 16];
    static uint8_t keep[700], keep_back[700];
    version(v0, LEN, 10);
    version(v1, LEN, 11);
    version(keep, sizeof(keep), 99);

    memset(s_flash, 0xFF, sizeof(s_flash));
    const fat_blk_t *b = boot();
    CHECK_EQ(fat_vol_format(DATA, b, false, 1024, "PICOPDA"), 0);
    CHECK_EQ(fat_vol_mount(DATA, b), 0);
    CHECK_EQ(fat_vol_mkdir(DATA, "/memos"), 0);
    CHECK_EQ(replace_file("/memos/a.md", v0, LEN), 0);
    CHECK_EQ(write_file("/memos/keep.md", keep, sizeof(keep)), 0);
    fat_vol_unmount(DATA);
    memcpy(s_snap, s_flash, SIZE);

    int got_old = 0, got_new = 0;
    for (long cut = 1;; cut++) {
        memcpy(s_flash, s_snap, SIZE);
        b = boot();
        CHECK_EQ(fat_vol_mount(DATA, b), 0);
        s_ops = 0;
        s_cut_at = cut;
        int rc = replace_file("/memos/a.md", v1, LEN);
        bool finished = rc == 0 && !s_dead;
        if (finished) {
            fat_vol_unmount(DATA);
        } else {
            fat_vol_eject(DATA); /* power is gone: no more I/O */
        }

        b = boot();
        if (fat_vol_mount(DATA, b) != 0) {
            fprintf(stderr, "cut %ld: volume does not mount\n", cut);
            g_test_failures++;
            break;
        }
        int n = read_file("/memos/a.md", back, sizeof(back));
        if (n == LEN && memcmp(back, v0, LEN) == 0) {
            got_old++;
        } else if (n == LEN && memcmp(back, v1, LEN) == 0) {
            got_new++;
        } else {
            fprintf(stderr, "cut %ld: a.md is neither old nor new (%d bytes)\n", cut, n);
            g_test_failures++;
        }
        if (read_file("/memos/keep.md", keep_back, sizeof(keep_back)) != (int)sizeof(keep) ||
            memcmp(keep, keep_back, sizeof(keep)) != 0) {
            fprintf(stderr, "cut %ld: keep.md damaged\n", cut);
            g_test_failures++;
        }
        /* The listing shows each memo once, under its real name. */
        int dh = fat_vol_dir_open(DATA, "/memos");
        hal_fs_entry_t e;
        int a = 0, other = 0;
        while (fat_vol_dir_read(dh, &e) == 1) {
            if (strcmp(e.name, "a.md") == 0) {
                a++;
            } else if (strcmp(e.name, "keep.md") != 0 && strcmp(e.name, "a.md~") != 0) {
                other++;
                fprintf(stderr, "cut %ld: unexpected %s\n", cut, e.name);
            }
        }
        fat_vol_dir_close(dh);
        CHECK_EQ(a, 1);
        CHECK_EQ(other, 0);
        /* And the volume still takes writes. */
        CHECK_EQ(replace_file("/memos/a.md", v0, LEN), 0);
        fat_vol_unmount(DATA);
        if (finished) {
            break;
        }
    }
    printf("replace: %d cuts kept the old file, %d the new one\n", got_old, got_new);
    CHECK(got_old > 5);
    CHECK(got_new >= 1);
    CHECK_EQ(s_rule_breaks, 0);
}

/* fat_vol_rename's own recovery: a leftover "<name>#" is the complete new file. */
static void test_hash_recovery(void)
{
    memset(s_flash, 0xFF, sizeof(s_flash));
    const fat_blk_t *b = boot();
    CHECK_EQ(fat_vol_format(DATA, b, false, 1024, NULL), 0);
    CHECK_EQ(fat_vol_mount(DATA, b), 0);
    uint8_t buf[16];
    /* Cut after the new file got its "#" name but before the old one was removed. */
    CHECK_EQ(write_file("/todo.json", (const uint8_t *)"old", 3), 0);
    CHECK_EQ(write_file("/todo.json#", (const uint8_t *)"new", 3), 0);
    CHECK_EQ(read_file("/todo.json", buf, sizeof(buf)), 3);
    CHECK(memcmp(buf, "new", 3) == 0);
    hal_fs_entry_t e;
    CHECK_EQ(fat_vol_stat(DATA, "/todo.json#", &e), HAL_FS_ENOENT);
    /* Cut after the old file was removed: only "#" is left; stat finds it. */
    CHECK_EQ(write_file("/x.ics#", (const uint8_t *)"cal", 3), 0);
    CHECK_EQ(fat_vol_stat(DATA, "/x.ics", &e), 0);
    CHECK_EQ(e.size, 3);
    /* Removing a file also removes its pending replacement. */
    CHECK_EQ(write_file("/y#", (const uint8_t *)"y", 1), 0);
    CHECK_EQ(fat_vol_remove(DATA, "/y"), 0);
    CHECK_EQ(fat_vol_stat(DATA, "/y", &e), HAL_FS_ENOENT);
    fat_vol_unmount(DATA);
}

int main(void)
{
    test_format_and_remount();
    test_block_atomicity();
    test_replace_survives_cuts();
    test_hash_recovery();
    TEST_MAIN_END();
}
