/* test_native_bin.c — app.bin: header checks, CRC, relocation, zero-fill. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/crc32.h"
#include "os/native_bin.h"
#include "test.h"

/* A made-up image: 4 words, two of them addresses (offsets 4 and 12), entry at 9. */
static void make(pda_bin_header_t *h, uint8_t *mem)
{
    static const uint32_t img[4] = {0x11111111u, 0x00000008u, 0x22222222u, 0x0000000cu};
    static const uint32_t rel[2] = {4, 12};
    memset(h, 0, sizeof(*h));
    h->magic = PDA_BIN_MAGIC;
    h->format = PDA_BIN_FORMAT;
    h->header_size = sizeof(*h);
    h->api_version = PDA_API_VERSION;
    h->api_revision = PDA_API_REVISION;
    h->image_size = sizeof(img);
    h->bss_size = 20;
    h->entry = 9;
    h->reloc_count = 2;
    memcpy(mem, img, sizeof(img));
    memcpy(mem + sizeof(img), rel, sizeof(rel));
    h->crc32 = crc32_update(crc32_update(0, img, sizeof(img)), rel, sizeof(rel));
}

/* tools/pdabuild.sh --check: a real app.bin passes the loader's checks and places. */
static int check_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    if (!f) {
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    pda_bin_header_t h;
    char err[120] = "";
    CHECK_EQ(fread(&h, 1, sizeof(h), f), sizeof(h));
    bool ok = native_bin_check(&h, (uint32_t)len, err, sizeof(err));
    if (!ok) {
        fprintf(stderr, "%s: %s\n", path, err);
    }
    CHECK(ok);
    if (ok) {
        uint8_t *mem = calloc(1, native_bin_mem_size(&h));
        fseek(f, h.header_size, SEEK_SET);
        size_t body = h.image_size + 4u * h.reloc_count;
        CHECK_EQ(fread(mem, 1, body, f), body);
        ok = native_bin_place(&h, mem, 0x11200000u, err, sizeof(err));
        if (!ok) {
            fprintf(stderr, "%s: %s\n", path, err);
        }
        CHECK(ok);
        printf("%s: %u bytes, %u zero-filled, %u fixups, entry 0x%x: ok\n", path,
               (unsigned)h.image_size, (unsigned)h.bss_size, (unsigned)h.reloc_count,
               (unsigned)h.entry);
        free(mem);
    }
    fclose(f);

    TEST_MAIN_END();
}

int main(int argc, char **argv)
{
    if (argc > 1 && strstr(argv[1], ".bin")) {
        return check_file(argv[1]);
    }
    pda_bin_header_t h;
    uint8_t mem[64];
    char err[80];
    make(&h, mem);
    uint32_t len = sizeof(h) + 16 + 8;
    CHECK(native_bin_check(&h, len, err, sizeof(err)));
    CHECK_EQ(native_bin_mem_size(&h), 16 + 20);
    memset(mem + 24, 0x5A, 12); /* junk where the zero-fill goes */
    CHECK(native_bin_place(&h, mem, 0x11000000u, err, sizeof(err)));
    uint32_t w[4];
    memcpy(w, mem, 16);
    CHECK_EQ(w[0], 0x11111111u);
    CHECK_EQ(w[1], 0x11000008u);
    CHECK_EQ(w[2], 0x22222222u);
    CHECK_EQ(w[3], 0x1100000cu);
    for (int i = 16; i < 36; i++) {
        CHECK_EQ(mem[i], 0);
    }

    /* Header problems. */
    pda_bin_header_t b;
    make(&b, mem);
    CHECK(!native_bin_check(&b, len - 1, err, sizeof(err)));
    CHECK(strstr(err, "length") != NULL);
    b.magic = 0;
    CHECK(!native_bin_check(&b, len, err, sizeof(err)));
    make(&b, mem);
    b.api_version = PDA_API_VERSION + 1;
    CHECK(!native_bin_check(&b, len, err, sizeof(err)));
    make(&b, mem);
    b.entry = 8; /* not Thumb */
    CHECK(!native_bin_check(&b, len, err, sizeof(err)));
    make(&b, mem);
    b.bss_size = NATIVE_BIN_MAX;
    CHECK(!native_bin_check(&b, len, err, sizeof(err)));

    /* A damaged image or a bad offset: nothing is placed. */
    make(&b, mem);
    mem[0] ^= 1;
    CHECK(!native_bin_place(&b, mem, 0x1000, err, sizeof(err)));
    CHECK(strstr(err, "checksum") != NULL);
    make(&b, mem);
    uint32_t bad = 14;
    memcpy(mem + 16, &bad, 4);
    b.crc32 = crc32_update(crc32_update(0, mem, 16), mem + 16, 8);
    CHECK(!native_bin_place(&b, mem, 0x1000, err, sizeof(err)));
    /* MOVT fixups: "movt r3, #0x1234" plus base 0x11200000 -> #0x2354; needs 64 KB. */
    {
        /* MOVT T1: hw1 = 11110 i 101100 imm4, hw2 = 0 imm3 Rd imm8; imm 0x1234, Rd r3 */
        uint16_t imm = 0x1234;
        uint16_t hw1 = (uint16_t)(0xF2C0u | (imm >> 12) | ((imm >> 11) & 1u) << 10);
        uint16_t hw2 = (uint16_t)(((imm >> 8) & 7u) << 12 | 3u << 8 | (imm & 0xFFu));
        uint8_t img[8] = {
            (uint8_t)hw1, (uint8_t)(hw1 >> 8), (uint8_t)hw2, (uint8_t)(hw2 >> 8), 0x00, 0xBF, 0x00,
            0xBF};
        uint32_t rel = PDA_RELOC_MOVT | 0u;
        pda_bin_header_t m;
        uint8_t mm[16];
        make(&m, mm);
        m.image_size = 8;
        m.bss_size = 0;
        m.reloc_count = 1;
        m.entry = 5;
        m.flags = PDA_BIN_F_ALIGN_64K;
        memcpy(mm, img, 8);
        memcpy(mm + 8, &rel, 4);
        m.crc32 = crc32_update(crc32_update(0, img, 8), &rel, 4);
        CHECK(native_bin_check(&m, sizeof(m) + 12, err, sizeof(err)));
        CHECK_EQ(native_bin_align(&m), 0x10000u);
        CHECK_EQ(native_bin_mem_size(&m), 12u); /* the list is read in after the image */
        uint8_t keep[16];
        memcpy(keep, mm, sizeof(mm));
        CHECK(!native_bin_place(&m, mm, 0x11208000u, err, sizeof(err))); /* not aligned */
        memcpy(mm, keep, sizeof(mm));
        CHECK(native_bin_place(&m, mm, 0x11200000u, err, sizeof(err)));
        uint16_t p1 = (uint16_t)(mm[0] | mm[1] << 8), p2 = (uint16_t)(mm[2] | mm[3] << 8);
        uint32_t got = (uint32_t)(p1 & 0xFu) << 12 | (uint32_t)((p1 >> 10) & 1u) << 11 |
                       (uint32_t)((p2 >> 12) & 7u) << 8 | (p2 & 0xFFu);
        CHECK_EQ(got, 0x2354u);
        CHECK_EQ((p2 >> 8) & 0xFu, 3u); /* still r3 */
        CHECK_EQ(p1 & 0xFBF0u, 0xF2C0u);
        /* Not a MOVT there: refused. */
        memcpy(mm, keep, sizeof(mm));
        mm[1] = 0xBF;
        m.crc32 = crc32_update(crc32_update(0, mm, 8), &rel, 4);
        CHECK(!native_bin_place(&m, mm, 0x11200000u, err, sizeof(err)));
        /* A MOVT entry without the alignment flag: refused. */
        memcpy(mm, keep, sizeof(mm));
        m.flags = 0;
        m.crc32 = crc32_update(crc32_update(0, img, 8), &rel, 4);
        CHECK(!native_bin_place(&m, mm, 0x11200000u, err, sizeof(err)));
    }
    TEST_MAIN_END();
}
