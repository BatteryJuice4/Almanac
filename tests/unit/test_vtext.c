/* test_vtext.c — content lines: unfolding, offsets, parameters, escaping, folding. */
#include <string.h>

#include "os/fs.h"
#include "os/strpool.h"
#include "os/vtext.h"
#include "test.h"
#include "test_data.h"

#define PATH "/flash/t.ics"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);

    const char *src = "BEGIN:VCARD\r\n"
                      "n;charset=utf-8:Smith;Ann\\, Jr.;;Dr.\r\n"
                      "NOTE:line one\\nline\r\n"
                      " two\r\n"
                      "\r\n"
                      "TEL;TYPE=\"work,voice\":555\n"
                      "TEL;HOME;VOICE:556\r\n"
                      "X-LONG:0123456789abcdef\r\n"
                      "broken line\r\n"
                      "END:VCARD"; /* no final line break */
    CHECK_EQ(fs_write_file(PATH, src, (int)strlen(src)), 0);

    char line[16];
    vt_reader_t r;
    CHECK_EQ(vt_open(&r, PATH, line, sizeof(line)), 0);
    CHECK(vt_next(&r) && vt_is_begin(&r, "vcard"));
    CHECK_EQ(r.start, 0);
    CHECK_EQ(r.end, 13);
    vt_close(&r);

    char big[256], s[64];
    CHECK_EQ(vt_open(&r, PATH, big, sizeof(big)), 0);
    CHECK(vt_next(&r));
    CHECK(vt_next(&r));
    CHECK(!strcmp(r.name, "N"));
    CHECK(vt_param(r.params, "CHARSET", s, sizeof(s)) && !strcmp(s, "utf-8"));
    CHECK(vt_component(r.value, 0, s, sizeof(s)) == 5 && !strcmp(s, "Smith"));
    CHECK(vt_component(r.value, 1, s, sizeof(s)) > 0 && !strcmp(s, "Ann, Jr."));
    CHECK(vt_component(r.value, 2, s, sizeof(s)) == 0);
    CHECK(vt_component(r.value, 3, s, sizeof(s)) > 0 && !strcmp(s, "Dr."));
    CHECK(vt_component(r.value, 7, s, sizeof(s)) == 0);

    CHECK(vt_next(&r)); /* folded NOTE */
    uint32_t note_start = r.start;
    CHECK(!strcmp(r.name, "NOTE"));
    CHECK(vt_unescape(r.value, s, sizeof(s)) > 0 && !strcmp(s, "line one\nlinetwo"));
    CHECK_EQ(vt_unescape(r.value, s, 4), -1);

    CHECK(vt_next(&r)); /* blank line skipped */
    CHECK(!strcmp(r.name, "TEL"));
    CHECK(vt_has_type(r.params, "WORK") && vt_has_type(r.params, "voice"));
    CHECK(!vt_has_type(r.params, "HOME"));
    CHECK(!strcmp(r.value, "555"));
    CHECK(vt_next(&r));
    CHECK(vt_has_type(r.params, "home") && !vt_has_type(r.params, "WORK"));

    CHECK(vt_next(&r));
    CHECK(!strcmp(r.name, "X-LONG") && !r.truncated);
    CHECK(vt_next(&r));
    CHECK(r.bad);
    CHECK(vt_next(&r) && vt_is_end(&r, "VCARD"));
    uint32_t end_start = r.start, end_end = r.end;
    CHECK_EQ(end_end, (uint32_t)strlen(src));
    CHECK(!vt_next(&r));
    vt_close(&r);

    /* A line longer than the buffer is flagged, not interpreted. */
    CHECK_EQ(vt_open(&r, PATH, line, sizeof(line)), 0);
    CHECK(vt_next(&r) && vt_next(&r));
    CHECK(r.truncated);
    vt_close(&r);

    /* Writing: escaping and folding at 75 bytes, never inside a UTF-8 character; copying
     * kept ranges adds a missing final line break. */
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, "/flash/out.vcf"), 0);
    vt_put_text(&w, "NOTE", "a;b,c\\d\ne");
    char longv[200];
    memset(longv, 'x', sizeof(longv));
    memcpy(longv + 66, "\xc3\xa9", 2); /* é straddling the fold point */
    longv[150] = '\0';
    vt_put_text(&w, "SUMMARY", longv);
    vt_copy_t c;
    CHECK_EQ(vt_copy_open(&c, PATH), 0);
    CHECK_EQ(vt_copy(&c, &w, end_start, end_end - end_start), 0);
    CHECK_EQ(vt_copy(&c, &w, note_start, 30), 0); /* earlier range: reopens */
    vt_copy_close(&c);
    CHECK_EQ(fs_writer_commit(&w), 0);

    char out[512];
    int n = fs_read_file("/flash/out.vcf", out, sizeof(out));
    CHECK(n > 0);
    CHECK(!strncmp(out, "NOTE:a\\;b\\,c\\\\d\\ne\r\n", 20));
    const char *sum = out + 20;
    CHECK(!strncmp(sum, "SUMMARY:", 8));
    /* "SUMMARY:" + 66 x is 74 bytes, so é (2 bytes) goes to the next line. */
    const char *brk = strstr(sum, "\r\n ");
    CHECK(brk && brk - sum == 74);
    CHECK(((unsigned char)brk[3] & 0xC0) != 0x80);
    CHECK(strstr(out, "END:VCARD\r\nNOTE:line one\\nline\r\n two\r\n") != NULL);

    /* Read back what was written: unfolds to the same text. */
    CHECK_EQ(vt_open(&r, "/flash/out.vcf", big, sizeof(big)), 0);
    CHECK(vt_next(&r));
    CHECK(vt_unescape(r.value, s, sizeof(s)) > 0 && !strcmp(s, "a;b,c\\d\ne"));
    char back[200];
    CHECK(vt_next(&r));
    CHECK(vt_unescape(r.value, back, sizeof(back)) == 150 && !strcmp(back, longv));
    vt_close(&r);

    /* String pool. */
    char pool[16];
    sp_t p = {pool, sizeof(pool), 0};
    const char *run[] = {"ab", NULL, "cde"};
    uint32_t off = sp_add(&p, run, 3);
    CHECK_EQ(off, 0);
    CHECK(!strcmp(sp_get(&p, off, 0), "ab"));
    CHECK(!strcmp(sp_get(&p, off, 1), ""));
    CHECK(!strcmp(sp_get(&p, off, 2), "cde"));
    CHECK_EQ(sp_add(&p, run, 3), 8);
    CHECK_EQ(sp_add(&p, run, 3), SP_NONE);
    CHECK(!strcmp(sp_get(&p, SP_NONE, 1), ""));

    TEST_MAIN_END();
}
