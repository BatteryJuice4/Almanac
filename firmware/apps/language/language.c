/*
 * language — Settings > Language: up to four languages in order (os/lang.h, saved as
 * "lang"). Apps show their text in the first one they have (docs/unicode.md). Add...
 * chooses from the languages the fonts can write, each by its own name; Remove, Up and
 * Down change the list. A change makes the OS read the card's apps again, as their
 * language and name may change with it.
 */
#include "apps/language/language.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "apps/words/words.h"
#include "os/cfg.h"
#include "os/lang.h"
#include "os/tr.h"
#include "os/pkg.h"
#include "ui/form.h"
#include "ui/silk.h"

enum {
    ID_INTRO = 1,
    ID_LIST,
    ID_ADD,
    ID_REMOVE,
    ID_UP,
    ID_DOWN,
    ID_ABOUT,
    ID_NOTE,
    ID_DONE,
    ID_WORDS
};

static char s_tags[LANG_MAX][LANG_TAG_MAX + 1];
static int s_n;
static char s_rows[LANG_MAX][48];
static const char *s_items[LANG_MAX];
static ui_list_t s_list = {s_items, 0, 0, 0, NULL};
static char s_about[64];

static ui_widget_t s_w[] = {
    {ID_INTRO,
     UI_LABEL,
     0,
     {6, 18, 228, 24},
     "The system and the apps show the first language on this list that they have.",
     &ui_font_small,
     0,
     NULL,
     UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_LIST, UI_LIST, 0, {6, 46, 170, 68}, NULL, NULL, 0, &s_list, UI_A_WIDE},
    {ID_ADD, UI_BUTTON, 0, {182, 46, 52, 16}, "Add...", NULL, 0, NULL, UI_A_RIGHT},
    {ID_REMOVE, UI_BUTTON, 0, {182, 64, 52, 16}, "Remove", NULL, 0, NULL, UI_A_RIGHT},
    {ID_UP, UI_BUTTON, 0, {182, 82, 52, 16}, "Up", NULL, 0, NULL, UI_A_RIGHT},
    {ID_DOWN, UI_BUTTON, 0, {182, 100, 52, 16}, "Down", NULL, 0, NULL, UI_A_RIGHT},
    {ID_ABOUT, UI_LABEL, 0, {6, 118, 228, 11}, s_about, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_NOTE,
     UI_LABEL,
     0,
     {6, 136, 228, 72}, /* six small lines: the list of languages is long */
     "The system speaks English, Spanish, French, German, Italian, Portuguese, Polish, Ukrainian, Greek and Japanese so far. What is not translated shows in English.",
     &ui_font_small,
     0,
     NULL,
     UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_WORDS, UI_BUTTON, 0, {52, 216, 60, 16}, "Words...", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_form = {
    .title = "Language",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

static ui_widget_t *widget(int id)
{
    for (int i = 0; i < s_form.count; i++) {
        if (s_w[i].id == id) {
            return &s_w[i];
        }
    }
    return NULL;
}

static void enable(int id, bool on)
{
    ui_widget_t *w = widget(id);
    w->flags = (uint8_t)(on ? (w->flags & ~UI_F_DISABLED) : (w->flags | UI_F_DISABLED));
}

/* The rows and buttons from s_tags. */
static void sync(void)
{
    for (int i = 0; i < s_n; i++) {
        const lang_info_t *li = lang_info(s_tags[i]);
        snprintf(s_rows[i], sizeof(s_rows[i]), "%d. %s", i + 1, li ? li->name : s_tags[i]);
        s_items[i] = s_rows[i];
    }
    s_list.count = (int16_t)s_n;
    if (s_list.sel >= s_n) {
        s_list.sel = (int16_t)(s_n - 1);
    }
    int sel = s_list.sel;
    const lang_info_t *li = sel >= 0 ? lang_info(s_tags[sel]) : NULL;
    if (sel < 0) {
        s_about[0] = '\0';
    } else if (li) {
        snprintf(s_about, sizeof(s_about), "%s (%s)", li->english, li->tag);
    } else {
        snprintf(s_about, sizeof(s_about), "%s", s_tags[sel]);
    }
    enable(ID_ADD, s_n < LANG_MAX);
    enable(ID_REMOVE, sel >= 0 && s_n > 1);
    enable(ID_UP, sel > 0);
    enable(ID_DOWN, sel >= 0 && sel < s_n - 1);
}

/* Saves the list; the card's apps are read again (their language and name). */
static void save(void)
{
    const char *t[LANG_MAX];
    for (int i = 0; i < s_n; i++) {
        t[i] = s_tags[i];
    }
    lang_user_set(t, s_n);
    tr_refresh(); /* the system's own screens, this one too */
    ui_silk_draw();
    cfg_save();
    pkg_invalidate();
    sync();
    ui_form_draw(&s_form);
}

static void add(void)
{
    static const char *items[64];
    static int which[64];
    int n = 0;
    for (int i = 0; i < lang_known_count && n < 64; i++) {
        bool have = false;
        for (int k = 0; k < s_n; k++) {
            have = have || !strcmp(s_tags[k], lang_known[i].tag);
        }
        if (!have) {
            items[n] = lang_known[i].name;
            which[n++] = i;
        }
    }
    int k = ui_choose("Add a Language", items, n, 0);
    ui_form_draw(&s_form);
    if (k < 0 || k >= n || s_n >= LANG_MAX) {
        return;
    }
    snprintf(s_tags[s_n], sizeof(s_tags[s_n]), "%s", lang_known[which[k]].tag);
    s_list.sel = (int16_t)s_n++;
    save();
}

static void move(int d)
{
    int a = s_list.sel, b = a + d;
    if (a < 0 || b < 0 || b >= s_n) {
        return;
    }
    char t[LANG_TAG_MAX + 1];
    memcpy(t, s_tags[a], sizeof(t));
    memcpy(s_tags[a], s_tags[b], sizeof(t));
    memcpy(s_tags[b], t, sizeof(t));
    s_list.sel = (int16_t)b;
    save();
}

static void remove_sel(void)
{
    int a = s_list.sel;
    if (a < 0 || s_n <= 1) {
        return;
    }
    for (int i = a; i + 1 < s_n; i++) {
        memcpy(s_tags[i], s_tags[i + 1], sizeof(s_tags[i]));
    }
    s_n--;
    save();
}

static void language_start(void)
{
    s_n = lang_user(s_tags);
    s_list.sel = 0;
    s_list.top = 0;
    s_form.track = -1;
    sync();
    ui_form_draw(&s_form);
}

static void language_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT) {
        sync();
        ui_form_draw(&s_form);
    } else if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_ADD:
            add();
            break;
        case ID_REMOVE:
            remove_sel();
            break;
        case ID_UP:
            move(-1);
            break;
        case ID_DOWN:
            move(1);
            break;
        case ID_DONE:
            os_switch_app(&settings_app);
            break;
        case ID_WORDS:
            os_switch_app(&words_app); /* suggestions and spelling follow the languages */
            break;
        default:
            break;
        }
    }
}

const os_app_t language_app = {
    .name = "language",
    .title = "Language",
    .start = language_start,
    .handle = language_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
