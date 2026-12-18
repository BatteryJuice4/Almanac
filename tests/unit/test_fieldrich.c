/* test_fieldrich.c — Markdown read for drawing, and the format commands (ui/fieldrich.c). */

#include <stdio.h>
#include <string.h>

#include "test.h"
#include "ui/fb.h"
#include "ui/fieldrich.h"

/* The spans of t's first paragraph as "a-b:fmt " text. */
static const char *spans(const char *t)
{
    static char out[256];
    ui_rich_span_t sp[32];
    int pe = (int)(strchr(t, '\n') ? strchr(t, '\n') - t : (long)strlen(t));
    int n = ui_rich_spans(t, 0, pe, sp, 32);
    out[0] = '\0';
    for (int k = 0; k < n; k++) {
        char one[24];
        snprintf(one, sizeof(one), "%d-%d:%x ", sp[k].a, sp[k].b, sp[k].fmt);
        strcat(out, one);
    }
    return out;
}

static char s_buf[128];
static ui_field_t s_fd;

static void field(const char *text, int a, int b)
{
    snprintf(s_buf, sizeof(s_buf), "%s", text);
    s_fd = (ui_field_t){.buf = s_buf, .cap = sizeof(s_buf), .len = (uint16_t)strlen(s_buf),
                        .multiline = true, .editable = true, .cursor = (uint16_t)b,
                        .sel_start = (uint16_t)a, .sel_end = (uint16_t)b};
}

int main(void)
{
    ui_fb_init();
    /* reading: a mark (0x80) carries the formats around it, not the one it opens */
    CHECK(!strcmp(spans("a **b** c"), "0-2:0 2-4:80 4-5:1 5-7:80 7-9:0 "));
    CHECK(!strcmp(spans("*i*"), "0-1:80 1-2:2 2-3:80 "));
    CHECK(!strcmp(spans("snake_case_name"), "0-15:0 "));        /* no italic inside words */
    CHECK(!strcmp(spans("2 * 3 * 4"), "0-9:0 "));               /* spaced stars stay */
    CHECK(!strcmp(spans("`a*b*`"), "0-1:80 1-5:8 5-6:80 "));     /* nothing inside code */
    CHECK(!strcmp(spans("**b *i* b**"), "0-2:80 2-4:1 4-5:81 5-6:3 6-7:81 7-9:1 9-11:80 "));
    CHECK(!strcmp(spans("# Head"), "0-2:90 2-6:10 "));
    CHECK(!strcmp(spans("- item"), "0-2:a0 2-6:0 "));
    CHECK(!strcmp(spans("> said"), "0-2:c0 2-6:0 "));
    CHECK(!strcmp(spans("- [ ] box"), "0-9:0 "));               /* Memo's check box stays */
    CHECK(!strcmp(spans("**open"), "0-6:0 "));                  /* never closed: plain */
    CHECK(ui_rich_formats_at("a **bc** d", 10, 5) == UI_FMT_BOLD);
    CHECK(ui_rich_formats_at("a **bc** d", 10, 6) == UI_FMT_BOLD); /* at its end */
    CHECK(ui_rich_formats_at("a **bc** d", 10, 9) == 0);
    CHECK(ui_rich_formats_at("# T", 3, 3) == UI_FMT_HEADING);
    /* putting marks on and taking them off */
    field("one two", 4, 7);
    CHECK(ui_rich_format(&s_fd, UI_FMT_BOLD) && !strcmp(s_buf, "one **two**"));
    CHECK(s_fd.sel_start == 6 && s_fd.sel_end == 9);
    CHECK(ui_rich_format(&s_fd, UI_FMT_BOLD) && !strcmp(s_buf, "one two"));
    field("one **two**", 4, 11);                                 /* chosen with its marks */
    CHECK(ui_rich_format(&s_fd, UI_FMT_BOLD) && !strcmp(s_buf, "one two"));
    field("ab", 1, 1);                                           /* no selection: a pair */
    CHECK(ui_rich_format(&s_fd, UI_FMT_ITALIC) && !strcmp(s_buf, "a**b") && s_fd.cursor == 2);
    field("x ~~yes~~ z", 5, 5);                                  /* inside: taken off */
    CHECK(ui_rich_format(&s_fd, UI_FMT_STRIKE) && !strcmp(s_buf, "x yes z"));
    /* line kinds */
    field("a\nb\nc", 0, 3);
    CHECK(ui_rich_format(&s_fd, UI_FMT_LIST) && !strcmp(s_buf, "- a\n- b\nc"));
    CHECK(ui_rich_format(&s_fd, UI_FMT_LIST) && !strcmp(s_buf, "a\nb\nc"));
    field("- item", 3, 3);
    CHECK(ui_rich_format(&s_fd, UI_FMT_HEADING) && !strcmp(s_buf, "# item"));
    CHECK(s_fd.cursor == 3);
    /* no room */
    field("x", 0, 1);
    s_fd.cap = 3;
    CHECK(!ui_rich_format(&s_fd, UI_FMT_BOLD) && !strcmp(s_buf, "x"));
    TEST_MAIN_END();
}
