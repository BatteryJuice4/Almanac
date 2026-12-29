/*
 * find — the Find soft button's results screen (os/find.h).
 *
 * The button asks for a word over the open app. On OK that app stops (saving its work)
 * and this screen searches every registered source with the app heap to itself, lists
 * the matches under each app's heading, and opens the one tapped in its app. Cancel goes
 * back to the app Find was started from; Find Again asks for another word.
 */
#include "apps/find/find.h"

#include <stdio.h>
#include <string.h>

#include "os/find.h"
#include "os/tr.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

#define ROWS 60

enum { ID_STATUS = 1, ID_LIST, ID_CANCEL, ID_AGAIN };

typedef struct {
    int8_t src;
    bool heading;
    int16_t ref;
    char label[FIND_LABEL_MAX];
} row_t;

#define SRC_APP (-1) /* a card app's file: ref is its place in s_files */

static char s_text[FIND_TEXT_MAX]; /* the last word looked for */
static const os_app_t *s_prev;     /* the app Find was started from */
static row_t *s_rows;              /* app heap */
static find_file_hit_t *s_files;   /* ROWS, app heap */
static int s_nfiles;
static const char *s_items[ROWS];
static int s_n, s_hits;
static bool s_more; /* more matches than ROWS */
static char s_status[96];

static void draw_row(int i, ui_rect_t r, bool sel);
static bool is_heading(int i);
static ui_list_t s_list = {s_items, 0, -1, 0, draw_row, .skip = is_heading};
static ui_widget_t s_w[] = {
    {ID_STATUS, UI_LABEL, 0, {6, 18, 228, 12}, s_status, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, 0, {6, 32, 228, 180}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_CANCEL, UI_BUTTON, 0, {6, 218, 50, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_AGAIN, UI_BUTTON, 0, {62, 218, 76, 16}, "Find Again...", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Find", .widgets = s_w, .count = 4};

static bool is_heading(int i)
{
    return i < s_n && s_rows[i].heading;
}

static void draw_row(int i, ui_rect_t r, bool sel)
{
    if (i < 0 || i >= s_n) {
        return;
    }
    const row_t *row = &s_rows[i];
    if (row->heading) {
        ui_color_t c = ui_role(UI_ROLE_TEXT);
        ui_text_draw_trunc(&ui_font_bold, r.x + 2, ui_text_center_y(&ui_font_bold, r.y, r.h),
                           row->label, r.w - 4, c);
        ui_fb_fill_rect(r.x + 2, r.y + r.h - 1, r.w - 4, 1, c);
        return;
    }
    ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_text_draw_trunc(&ui_font_std, r.x + 12, ui_text_center_y(&ui_font_std, r.y, r.h), row->label,
                       r.w - 14, c);
}

static row_t *add_row(int src, bool heading, int ref, const char *label)
{
    if (s_n == ROWS) {
        return NULL;
    }
    row_t *row = &s_rows[s_n];
    row->src = (int8_t)src;
    row->heading = heading;
    row->ref = (int16_t)ref;
    snprintf(row->label, sizeof(row->label), "%s", label);
    s_items[s_n] = row->label;
    s_n++;
    return row;
}

static bool hit(void *ctx, const char *label, int ref)
{
    if (s_n == ROWS) {
        s_more = true;
        return false;
    }
    add_row((int)(intptr_t)ctx, false, ref, label);
    s_hits++;
    return true;
}

static bool file_hit(void *ctx, const char *label, const find_file_hit_t *h)
{
    (void)ctx;
    if (s_n == ROWS || !s_files) {
        s_more = true;
        return false;
    }
    s_files[s_nfiles] = *h;
    add_row(SRC_APP, false, s_nfiles++, label);
    s_hits++;
    return true;
}

static void search(void)
{
    s_n = s_hits = s_nfiles = 0;
    s_more = false;
    snprintf(s_status, sizeof(s_status), tr("Searching for \"%s\"..."), s_text);
    s_list.count = 0;
    ui_form_draw(&s_form);
    ui_fb_flush();
    for (int i = 0; i < find_source_count() && !s_more; i++) {
        const find_source_t *src = find_source(i);
        int head = s_n;
        if (!add_row(i, true, 0, src->heading)) {
            s_more = true;
            break;
        }
        int before = s_hits;
        size_t mark = os_app_heap_mark();
        src->search(s_text, hit, (void *)(intptr_t)i);
        os_app_heap_release(mark);
        if (s_hits == before) {
            s_n = head; /* no matches here: no heading either */
        }
    }
    for (int i = 0; i < pkg_count() && !s_more; i++) { /* card apps that let it look */
        const pkg_t *p = pkg_get(i);
        int head = s_n, before = s_hits;
        if (!p->info.find) {
            continue;
        }
        if (!add_row(SRC_APP, true, 0, p->info.name)) {
            s_more = true;
            break;
        }
        size_t mark = os_app_heap_mark();
        find_in_package(p, s_text, file_hit, NULL);
        os_app_heap_release(mark);
        s_n = s_hits == before ? head : s_n;
    }
    if (s_hits == 0) {
        snprintf(s_status, sizeof(s_status), tr("No matches for \"%s\"."), s_text);
    } else {
        snprintf(s_status, sizeof(s_status), s_hits == 1 ? tr("%d match for \"%s\"%s") : tr("%d matches for \"%s\"%s"),
                 s_hits, s_text, s_more ? tr(" (showing first results)") : ":");
    }
    s_list.count = (int16_t)s_n;
    s_list.sel = -1;
    s_list.top = 0;
    ui_form_draw(&s_form);
}

/* The Find soft button (os_set_find). */
static void find_button(void)
{
    char text[FIND_TEXT_MAX];
    snprintf(text, sizeof(text), "%s", s_text);
    if (!ui_prompt("Find", "Find:", text, sizeof(text)) || !text[0]) {
        return;
    }
    snprintf(s_text, sizeof(s_text), "%s", text);
    if (os_current_app() == &find_app) {
        search();
        return;
    }
    s_prev = os_current_app();
    os_switch_app(&find_app);
}

void find_setup(void)
{
    os_set_find(find_button);
}

static void app_start(void)
{
    s_rows = os_app_alloc(ROWS * sizeof(row_t));
    s_files = os_app_alloc(ROWS * sizeof(*s_files));
    s_form.track = -1;
    if (!s_rows || !s_text[0]) {
        os_switch_app(os_home());
        return;
    }
    search();
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < s_n) {
        const row_t *row = &s_rows[e->ctl.value];
        if (row->heading) {
            s_list.sel = -1;
            ui_form_draw_widget(&s_form, ID_LIST);
            return;
        }
        if (row->src == SRC_APP) {
            const find_file_hit_t *h = &s_files[row->ref];
            const pkg_t *p = pkg_find(h->app);
            if (p) {
                find_target_set(h, s_text);
                os_switch_app(&p->app);
            }
            return;
        }
        const find_source_t *src = find_source(row->src);
        src->open(row->ref);
        os_switch_app(src->app);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_CANCEL) {
        os_switch_app(s_prev ? s_prev : os_home());
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_AGAIN) {
        find_button();
    }
}

const os_app_t find_app = {
    .name = "find",
    .title = "Find",
    .start = app_start,
    .handle = app_handle,
    .flags = OS_APP_HIDDEN | OS_APP_NEEDS_CARD,
};
