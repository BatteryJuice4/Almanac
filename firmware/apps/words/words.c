/*
 * words — Settings > Words: Suggest words, Correct spelling and Learn new words (the
 * setting "words", os/words.h), the word lists in use (they follow Settings > Language),
 * Shortcuts... (shortcuts_page.c), and My Words..., the user's own words, each one forgotten on request.
 */
#include "apps/words/words.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "os/words.h"
#include "os/tr.h"
#include "ui/form.h"

enum {
    ID_SUGGEST = 1,
    ID_CORRECT,
    ID_LEARN,
    ID_LISTS_L,
    ID_LIST0,
    ID_LIST1,
    ID_LIST2,
    ID_LIST3,
    ID_MORE,
    ID_MINE,
    ID_MINE_N,
    ID_DONE,
    ID_SHORT
};

static char s_lines[WORDS_LISTS_MAX][48];
static char s_count[32];

static ui_widget_t s_w[] = {
    {ID_SUGGEST, UI_CHECK, 0, {6, 20, 200, 15}, "Suggest words", NULL, 0, NULL},
    {ID_CORRECT, UI_CHECK, 0, {6, 38, 200, 15}, "Correct spelling", NULL, 0, NULL},
    {ID_LEARN, UI_CHECK, 0, {6, 56, 200, 15}, "Learn new words", NULL, 0, NULL},
    {ID_LISTS_L, UI_LABEL, 0, {6, 80, 228, 14}, "Word lists:", &ui_font_bold, 0, NULL},
    {ID_LIST0, UI_LABEL, 0, {14, 96, 220, 13}, s_lines[0], NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST1, UI_LABEL, 0, {14, 110, 220, 13}, s_lines[1], NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST2, UI_LABEL, 0, {14, 124, 220, 13}, s_lines[2], NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST3, UI_LABEL, 0, {14, 138, 220, 13}, s_lines[3], NULL, 0, NULL, UI_A_WIDE},
    {ID_MORE,
     UI_LABEL,
     0,
     {6, 152, 228, 33},
     "The lists follow your languages. For another language, copy its .words file to "
     "PDA/words on the card.",
     &ui_font_small,
     0,
     NULL,
     UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_MINE, UI_BUTTON, 0, {6, 190, 76, 16}, "My Words...", NULL, 0, NULL},
    {ID_MINE_N, UI_LABEL, 0, {88, 192, 146, 12}, s_count, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SHORT, UI_BUTTON, 0, {54, 216, 76, 16}, "Shortcuts...", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_form = {
    .title = "Words",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

static void sync(void)
{
    unsigned set = words_settings();
    s_w[0].flags = set & WORDS_SUGGEST ? UI_F_ON : 0;
    s_w[1].flags = set & WORDS_CORRECT ? UI_F_ON : 0;
    s_w[2].flags = set & WORDS_LEARN ? UI_F_ON : 0;
    int n = words_describe(s_lines, WORDS_LISTS_MAX);
    if (n == 0) {
        snprintf(s_lines[0], sizeof(s_lines[0]), "%s", tr("None"));
        n = 1;
    }
    for (int i = 0; i < WORDS_LISTS_MAX; i++) {
        s_w[4 + i].flags = i < n ? 0 : UI_F_HIDDEN;
    }
    int m = words_mine_count();
    snprintf(s_count, sizeof(s_count), m == 1 ? tr("1 word") : tr("%d words"), m);
}

/* My Words...: the user's words; one chosen is forgotten after asking. */
static void my_words(void)
{
    for (;;) {
        int n = words_mine_count();
        if (n == 0) {
            ui_alert(UI_ALERT_INFO, "My Words",
                     "No words of your own yet. A word typed twice that no list has is added "
                     "here, and one put back after a correction.",
                     "OK");
            break;
        }
        size_t mark = os_app_heap_mark();
        const char **items = os_app_alloc((size_t)n * sizeof(*items));
        if (!items) {
            break;
        }
        for (int i = 0; i < n; i++) {
            items[i] = words_mine_word(i);
        }
        int k = ui_choose("My Words", items, n, -1);
        char w[WORDS_MAX] = "";
        if (k >= 0) {
            snprintf(w, sizeof(w), "%s", items[k]);
        }
        os_app_heap_release(mark);
        if (k < 0) {
            break;
        }
        char msg[WORDS_MAX + 64];
        snprintf(msg, sizeof(msg), tr("Forget \"%s\"? It may be suggested or corrected again."), w);
        if (ui_alert(UI_ALERT_CONFIRM, "Forget Word", msg, "Forget|Cancel") == 0) {
            words_forget(w);
        }
    }
    sync();
    ui_form_draw(&s_form);
}

static void words_start(void)
{
    s_form.track = -1;
    words_reload(); /* the card may have new lists */
    sync();
    ui_form_draw(&s_form);
}

static void words_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    unsigned set = words_settings(), bit = 0;
    switch (e->ctl.id) {
    case ID_SUGGEST:
        bit = WORDS_SUGGEST;
        break;
    case ID_CORRECT:
        bit = WORDS_CORRECT;
        break;
    case ID_LEARN:
        bit = WORDS_LEARN;
        break;
    case ID_MINE:
        my_words();
        return;
    case ID_SHORT:
        os_switch_app(&shortcuts_app);
        return;
    case ID_DONE:
        os_switch_app(&settings_app);
        return;
    default:
        return;
    }
    words_set_settings(e->ctl.value ? set | bit : set & ~bit);
}

const os_app_t words_app = {
    .name = "words",
    .title = "Words",
    .start = words_start,
    .handle = words_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
