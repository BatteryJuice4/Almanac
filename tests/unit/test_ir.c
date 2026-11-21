/* test_ir.c — IR codes (NEC decode/encode, glitch cleanup) and remote files. */
#include <string.h>

#include "apps/ir/ir_code.h"
#include "apps/ir/ir_db.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);

    /* NEC: encode, decode, and the usual printed form (first bit = top bit). */
    hal_ir_code_t c, d;
    ir_nec_encode(0x20DF10EF, &c);
    CHECK_EQ(c.count, IR_NEC_LEN);
    CHECK_EQ(c.us[0], 9000);
    CHECK_EQ(c.us[3], 560); /* first bit of 0x2... is 0 */
    CHECK_EQ(c.us[5], 560);
    CHECK_EQ(c.us[7], 1690); /* third bit is 1 */
    uint32_t v = 0;
    CHECK(ir_nec_decode(&c, &v));
    CHECK_EQ(v, 0x20DF10EF);
    /* A real capture is never exact: +-20% still decodes, 40% off does not. */
    d = c;
    for (int i = 0; i < d.count; i++) {
        d.us[i] = (uint16_t)(d.us[i] * (i % 2 ? 118 : 84) / 100);
    }
    CHECK(ir_nec_decode(&d, &v) && v == 0x20DF10EF);
    d = c;
    d.us[10] = (uint16_t)(d.us[10] * 14 / 10);
    CHECK(!ir_nec_decode(&d, &v));
    d = c;
    d.count = 40;
    CHECK(!ir_nec_decode(&d, &v));

    /* Cleanup: a 30 us dropout inside a mark is joined; a trailing space is dropped. */
    hal_ir_code_t g = {.carrier = 38000, .count = 6, .us = {9000, 4500, 300, 30, 230, 700}};
    CHECK_EQ(ir_code_clean(&g), 3);
    CHECK_EQ(g.us[2], 560);

    /* Remotes: create, list, add, replace by label, load, read a code back, remove. */
    CHECK(ir_db_valid_name("TV") && ir_db_valid_name("Living room-2"));
    CHECK(!ir_db_valid_name("") && !ir_db_valid_name(" TV") && !ir_db_valid_name("a/b") &&
          !ir_db_valid_name("abcdefghijklmnop"));
    char names[4][IR_NAME_MAX + 1];
    CHECK_EQ(ir_db_list(names, 4), 0); /* no folder yet */
    CHECK_EQ(ir_db_create("TV"), 0);
    CHECK_EQ(ir_db_create("amp"), 0);
    CHECK_EQ(ir_db_create("TV"), HAL_FS_EEXIST);
    CHECK_EQ(ir_db_list(names, 4), 2);
    CHECK(!strcmp(names[0], "amp") && !strcmp(names[1], "TV"));

    CHECK_EQ(ir_db_put("TV", "Power", &c), 0);
    hal_ir_code_t raw = {.carrier = 40000, .count = 5, .us = {2400, 600, 1200, 600, 600}};
    CHECK_EQ(ir_db_put("TV", "Vol +", &raw), 0);
    ir_remote_t r;
    CHECK_EQ(ir_db_load("TV", &r), 0);
    CHECK(!strcmp(r.name, "TV"));
    CHECK_EQ(r.count, 2);
    CHECK(!strcmp(r.buttons[0].label, "Power") && r.buttons[0].has_nec &&
          r.buttons[0].nec == 0x20DF10EF && r.buttons[0].count == IR_NEC_LEN);
    CHECK(!strcmp(r.buttons[1].label, "Vol +") && !r.buttons[1].has_nec);
    CHECK_EQ(ir_db_code("TV", 1, &d), 0);
    CHECK(d.carrier == 40000 && d.count == 5 && d.us[0] == 2400 && d.us[4] == 600);
    CHECK_EQ(ir_db_code("TV", 2, &d), IR_E_BAD);

    static char text[4096];
    int n = fs_read_file(IR_DIR "/TV.json", text, sizeof(text) - 1);
    CHECK(n > 0);
    text[n > 0 ? n : 0] = '\0';
    CHECK(strstr(text, "\"nec\": \"0x20DF10EF\"") && strstr(text, "\"raw\": [9000, 4500, 560"));

    ir_nec_encode(0x20DF40BF, &d);
    CHECK_EQ(ir_db_put("TV", "Power", &d), 0); /* same label: replaced, moved last */
    CHECK_EQ(ir_db_load("TV", &r), 0);
    CHECK(r.count == 2 && !strcmp(r.buttons[1].label, "Power") && r.buttons[1].nec == 0x20DF40BF);
    CHECK_EQ(ir_db_remove_button("TV", 0), 0);
    CHECK_EQ(ir_db_load("TV", &r), 0);
    CHECK(r.count == 1 && !strcmp(r.buttons[0].label, "Power"));

    /* Full remote. */
    for (int i = 1; i < IR_BUTTONS_MAX; i++) {
        char l[8];
        snprintf(l, sizeof(l), "B%d", i);
        CHECK_EQ(ir_db_put("TV", l, &c), 0);
    }
    CHECK_EQ(ir_db_put("TV", "More", &c), IR_E_FULL);
    CHECK_EQ(ir_db_load("TV", &r), 0);
    CHECK_EQ(r.count, IR_BUTTONS_MAX);

    /* A damaged file is refused, not half-read into a rewrite. */
    fs_write_file(IR_DIR "/bad.json", "{\"name\":\"bad\",\"buttons\":[{\"label\":", 34);
    CHECK_EQ(ir_db_load("bad", &r), IR_E_BAD);
    CHECK_EQ(ir_db_put("bad", "X", &c), IR_E_BAD);
    CHECK_EQ(ir_db_delete("bad"), 0);
    CHECK_EQ(ir_db_list(names, 4), 2);

    TEST_MAIN_END();
}
