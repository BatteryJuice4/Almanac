/* test_form.c — widget state logic: fields, push groups, check boxes, scroll bars, lists. */
#include <stdio.h>
#include <string.h>

#include "os/evt.h"
#include "test.h"
#include "ui/form.h"

static char s_buf[8];
static ui_field_t s_fld = {s_buf, sizeof(s_buf), 0, 0, 0, false, true, 0};
static char s_mbuf[64];
static ui_field_t s_mfld = {s_mbuf, sizeof(s_mbuf), 0, 0, 0, true, true, 9};
static ui_scroll_t s_sb;
static const char *const s_items[] = {"a", "b", "c", "d", "e", "f"};
static ui_list_t s_list = {s_items, 6, -1, 0, NULL};

static ui_widget_t s_w[] = {
    {1, UI_FIELD, 0, {0, 20, 100, 16}, NULL, NULL, 0, &s_fld},
    {2, UI_PUSH, UI_F_ON, {0, 40, 30, 18}, "A", NULL, 1, NULL},
    {3, UI_PUSH, 0, {29, 40, 30, 18}, "B", NULL, 1, NULL},
    {4, UI_CHECK, 0, {0, 60, 80, 16}, "C", NULL, 0, NULL},
    {5, UI_LIST, 0, {0, 80, 60, 3 * 16 + 2}, NULL, NULL, 0, &s_list},
    {8, UI_FIELD, 0, {100, 20, 60, 32}, NULL, NULL, 0, &s_mfld},
    {9, UI_SCROLL, 0, {160, 20, 10, 32}, NULL, NULL, 0, &s_sb},
};
static ui_form_t s_form = {"T", s_w, 7, NULL, NULL, 0, -1, 0, false, 0, 0, 0};

static int drain(evt_type_t want, evt_t *last)
{
    int n = 0;
    evt_t e;
    while (evt_poll(&e)) {
        if (e.type == want) {
            n++;
            *last = e;
        }
    }
    return n;
}

static void tap(int x, int y)
{
    evt_t e = {.type = EVT_PEN_DOWN};
    e.pen.x = (int16_t)x;
    e.pen.y = (int16_t)y;
    ui_form_handle(&s_form, &e);
    e.type = EVT_PEN_UP;
    ui_form_handle(&s_form, &e);
}

/* The clipboard history (ui/edit.c): newest first, at most UI_CLIP_COPIES, a repeat moves up,
 * what an app sets itself stays out, cleared at power-off. */
static void test_copies(void)
{
    ui_clip_copies_clear();
    ui_clip_set("secret", 6); /* an app's own (a password): the clipboard only */
    CHECK_EQ(ui_clip_copies(), 0);
    CHECK(!strcmp(ui_clip_text(), "secret"));
    ui_clip_copy("one", 3);
    ui_clip_copy("two", 3);
    CHECK_EQ(ui_clip_copies(), 2);
    CHECK(!strcmp(ui_clip_copy_at(0), "two"));
    CHECK(!strcmp(ui_clip_text(), "two"));
    ui_clip_copy("one", 3); /* again: to the top, not twice */
    CHECK_EQ(ui_clip_copies(), 2);
    CHECK(!strcmp(ui_clip_copy_at(0), "one"));
    CHECK(!strcmp(ui_clip_copy_at(1), "two"));
    CHECK(ui_clip_copy_at(2) == NULL);
    char t[8];
    for (int i = 0; i < 12; i++) {
        snprintf(t, sizeof(t), "n%d", i);
        ui_clip_copy(t, (int)strlen(t));
    }
    CHECK_EQ(ui_clip_copies(), UI_CLIP_COPIES);
    CHECK(!strcmp(ui_clip_copy_at(0), "n11"));
    CHECK(!strcmp(ui_clip_copy_at(UI_CLIP_COPIES - 1), "n2")); /* the oldest went */
    ui_clip_copy("", 0); /* nothing: not kept */
    CHECK_EQ(ui_clip_copies(), UI_CLIP_COPIES);
    ui_clip_copies_clear();
    CHECK_EQ(ui_clip_copies(), 0);
}

int main(void)
{
    evt_init();
    ui_fb_init();
    test_copies();
    {
        char c[12];
        CHECK(ui_find_code("Your code is 482913.", c, sizeof(c)) && !strcmp(c, "482913"));
        CHECK(ui_find_code("Code: 482 913, valid 10 min", c, sizeof(c)) && !strcmp(c, "482913"));
        CHECK(ui_find_code("G-123456 is your code", c, sizeof(c)) && !strcmp(c, "123456"));
        CHECK(ui_find_code("Meet at 12:30 on 17/12/2026, code 7741", c, sizeof(c)) && !strcmp(c, "7741"));
        CHECK(!ui_find_code("Call +44 7700 900123 about the 12.50 GBP", c, sizeof(c)));
        CHECK(!ui_find_code("Card ending A4421", c, sizeof(c)));
        CHECK(!ui_find_code("Seen 12 times", c, sizeof(c)));
    }
    ui_form_draw(&s_form);
    evt_t last;

    /* Field: insert up to capacity - 1, backspace, no newline in a single-line field. */
    ui_form_set_focus(&s_form, 1);
    for (const char *p = "abcdefghij"; *p; p++) {
        ui_field_insert(&s_form, 1, (unsigned char)*p);
    }
    CHECK(strcmp(s_buf, "abcdefg") == 0);
    CHECK_EQ(s_fld.len, 7);
    CHECK(!ui_field_insert(&s_form, 1, '\n'));
    CHECK(ui_field_insert(&s_form, 1, '\b'));
    CHECK(strcmp(s_buf, "abcdef") == 0);
    s_fld.cursor = 0;
    CHECK(!ui_field_insert(&s_form, 1, '\b'));
    CHECK(ui_field_insert(&s_form, 1, 'X'));
    CHECK(strcmp(s_buf, "Xabcdef") == 0);
    CHECK_EQ(drain(EVT_FLD_CHANGED, &last), 9); /* 7 + backspace + X */
    CHECK_EQ(last.ctl.id, 1);

    /* EVT_CHAR goes to the focused field. */
    ui_field_set_text(&s_form, 1, "");
    evt_t ch = {.type = EVT_CHAR};
    ch.key.code = 'z';
    CHECK(ui_form_handle(&s_form, &ch));
    CHECK(strcmp(s_buf, "z") == 0);
    drain(EVT_NIL, &last);

    /* Push buttons: one per group. */
    tap(40, 45);
    CHECK(!ui_form_is_on(&s_form, 2));
    CHECK(ui_form_is_on(&s_form, 3));
    CHECK_EQ(drain(EVT_CTL_SELECT, &last), 1);
    CHECK_EQ(last.ctl.id, 3);

    /* Check box toggles; releasing outside cancels. */
    tap(5, 65);
    CHECK(ui_form_is_on(&s_form, 4));
    CHECK_EQ(drain(EVT_CTL_SELECT, &last), 1);
    CHECK_EQ(last.ctl.value, 1);
    evt_t e = {.type = EVT_PEN_DOWN};
    e.pen.x = 5;
    e.pen.y = 65;
    ui_form_handle(&s_form, &e);
    e.type = EVT_PEN_UP;
    e.pen.x = 200;
    ui_form_handle(&s_form, &e);
    CHECK(ui_form_is_on(&s_form, 4));
    CHECK_EQ(drain(EVT_CTL_SELECT, &last), 0);

    /* List: tap selects; set_sel scrolls into view. */
    tap(10, 80 + 1 + 16 + 5);
    CHECK_EQ(s_list.sel, 1);
    CHECK_EQ(drain(EVT_LST_SELECT, &last), 1);
    CHECK_EQ(last.ctl.value, 1);
    ui_list_set_sel(&s_form, 5, 5);
    CHECK_EQ(s_list.top, 3);
    ui_list_set_sel(&s_form, 5, 0);
    CHECK_EQ(s_list.top, 0);

    /* Scroll bar clamps. */
    ui_scroll_set(&s_form, 9, 50, 0, 10, 2);
    CHECK_EQ(s_sb.value, 10);
    ui_scroll_set(&s_form, 9, 3, 5, 1, 2); /* max < min */
    CHECK_EQ(s_sb.max, 5);
    CHECK_EQ(s_sb.value, 5);

    /* Multi-line field keeps its linked scroll bar in sync: 2 visible lines. */
    ui_field_set_text(&s_form, 8, "1\n2\n3\n4\n5");
    CHECK_EQ(ui_field_line_count(ui_form_get(&s_form, 8)), 5);
    CHECK_EQ(s_sb.max, 3);   /* 5 lines - 2 visible */
    CHECK_EQ(s_sb.value, 3); /* cursor at the end, so scrolled to the bottom */
    ui_field_set_text(&s_form, 8, "a\n");
    CHECK_EQ(ui_field_line_count(ui_form_get(&s_form, 8)), 2); /* trailing newline */

    /* Undo and redo, several steps (2026-12-09): a typing run, each line, a paste. */
    ui_undo_clear();
    ui_field_set_text(&s_form, 8, "");
    ui_form_set_focus(&s_form, 8);
    for (const char *p = "one\ntwo\nthree"; *p; p++) {
        ui_field_insert(&s_form, 8, (unsigned char)*p);
    }
    CHECK(strcmp(s_mbuf, "one\ntwo\nthree") == 0);
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\ntwo\n") == 0);
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\n") == 0);
    CHECK_EQ(s_mfld.cursor, 4);
    CHECK(ui_redo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\ntwo\n") == 0);
    CHECK(ui_undo_can(&s_mfld, true));
    ui_field_insert(&s_form, 8, '4'); /* a new change: "three" can't come back */
    CHECK(!ui_undo_can(&s_mfld, true));
    CHECK(strcmp(s_mbuf, "one\ntwo\n4") == 0);
    /* Backspace joins the run; a cursor move ends it. */
    ui_field_insert(&s_form, 8, '\b');
    ui_field_insert(&s_form, 8, '5');
    ui_undo_break();
    ui_field_insert(&s_form, 8, '6');
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\ntwo\n5") == 0);
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\ntwo\n") == 0);
    CHECK(ui_redo(&s_mfld)); /* both back, in order */
    CHECK(strcmp(s_mbuf, "one\ntwo\n5") == 0);
    CHECK(ui_redo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\ntwo\n56") == 0);
    CHECK(!ui_redo(&s_mfld));
    ui_field_set_text(&s_form, 8, "");
    ui_undo_clear();
    for (const char *p = "one\ntwo\n"; *p; p++) {
        ui_field_insert(&s_form, 8, (unsigned char)*p);
    }
    /* Another field's steps are its own. */
    ui_field_set_text(&s_form, 1, "");
    ui_form_set_focus(&s_form, 1);
    ui_field_insert(&s_form, 1, 'q');
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "one\n") == 0);
    CHECK(strcmp(s_buf, "q") == 0);
    CHECK(ui_undo(&s_fld));
    CHECK(strcmp(s_buf, "") == 0);
    /* The app changed the text: the field's steps no longer fit and are dropped. */
    CHECK(ui_undo_can(&s_mfld, false));
    ui_field_set_text(&s_form, 8, "other");
    CHECK(!ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "other") == 0);
    CHECK(!ui_undo_can(&s_mfld, false));
    /* Replacing a selection by typing is one step with the run. */
    s_mfld.sel_start = 0;
    s_mfld.sel_end = s_mfld.cursor = 5;
    ui_form_set_focus(&s_form, 8);
    ui_field_insert(&s_form, 8, 'h');
    ui_field_insert(&s_form, 8, 'i');
    CHECK(strcmp(s_mbuf, "hi") == 0);
    CHECK(ui_undo(&s_mfld));
    CHECK(strcmp(s_mbuf, "other") == 0);
    CHECK(!ui_undo(&s_mfld));
    drain(EVT_NIL, &last);

    TEST_MAIN_END();
}
