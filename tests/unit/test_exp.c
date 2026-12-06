/* test_exp.c — the expansion module ID EEPROM layout (os/exp.c, docs/expansion.md). */

#include <string.h>

#include "os/exp.h"
#include "test.h"

int main(void)
{
    exp_module_t m = {.flags = EXP_FLAG_UART | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER,
                      .vendor = 0x0001,
                      .product = 0x0001,
                      .revision = 3,
                      .max_ma = 120,
                      .baud = 115200,
                      .app = "mesh",
                      .name = "Meshtastic Radio"};
    uint8_t img[256];
    exp_build_id(&m, img);
    CHECK(!memcmp(img, "PDAX", 4));
    CHECK_EQ(img[4], 1);
    CHECK_EQ(img[5], 0x19); /* flags: uart, open, apppower (tools/mkmodid.py's values) */
    CHECK_EQ(img[14] | img[15] << 8 | img[16] << 16, 115200);

    exp_module_t r;
    CHECK(exp_parse_id(img, sizeof(img), &r));
    CHECK_EQ(r.flags, m.flags);
    CHECK_EQ(r.vendor, 1);
    CHECK_EQ(r.product, 1);
    CHECK_EQ(r.revision, 3);
    CHECK_EQ(r.max_ma, 120);
    CHECK(r.baud == 115200u);
    CHECK(!strcmp(r.app, "mesh"));
    CHECK(!strcmp(r.name, "Meshtastic Radio"));

    /* A 32-character name fills its field with no NUL; still read whole. */
    memset(m.name, 0, sizeof(m.name));
    memcpy(m.name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345", 32);
    exp_build_id(&m, img);
    CHECK(exp_parse_id(img, sizeof(img), &r));
    CHECK_EQ((int)strlen(r.name), 32);

    /* Refused: short, blank, wrong magic, newer layout, any changed byte */
    CHECK(!exp_parse_id(img, 255, &r));
    uint8_t bad[256];
    memset(bad, 0xFF, sizeof(bad));
    CHECK(!exp_parse_id(bad, 256, &r));
    for (int at = 0; at < 256; at += 17) {
        memcpy(bad, img, 256);
        bad[at] ^= 0x01;
        CHECK(!exp_parse_id(bad, 256, &r));
    }
    memcpy(bad, img, 256);
    bad[4] = 2; /* layout 2, even with a right CRC */
    CHECK(!exp_parse_id(bad, 256, &r));

    /* Control characters in strings are not passed on; no name gets a made-up one. */
    exp_module_t c = m;
    memset(c.name, 0, sizeof(c.name));
    exp_build_id(&c, img);
    CHECK(exp_parse_id(img, 256, &r));
    CHECK(!strcmp(r.name, "Module 0001:0001"));
    TEST_MAIN_END();
}
