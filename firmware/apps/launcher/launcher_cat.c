/*
 * launcher_cat.c — the launcher's Sort Apps, Edit Categories and Category dialogs.
 * Categories are saved on the card (launcher_db.h) as soon as a dialog closes.
 */
#include <stdio.h>
#include <string.h>

#include "apps/launcher/launcher.h"
#include "apps/launcher/launcher_db.h"
#include "hal.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/form.h"

#define ROW_MAX 48

/* Runs a dialog form until one of the buttons in `ends` (0-terminated) is tapped; other
 * events go to `handle` (may be NULL). Returns the button's id. No save-behind: the
 * launcher repaints after (its grid may have changed). */
static uint16_t run(ui_form_t *f, const uint16_t *ends, void (*handle)(const evt_t *e))
{
    f->track = -1;
    ui_form_draw(f);
    evt_t e;
    uint16_t done = 0;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(f);
            continue;
        }
        if (ui_form_handle(f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT) {
            for (const uint16_t *b = ends; *b; b++) {
                if (e.ctl.id == *b) {
                    done = *b;
                }
            }
        }
        if (!done && handle) {
            handle(&e);
        }
    }
    evt_post_simple(EVT_REDRAW);
    return done;
}

/* False (after saying why) if categories cannot be changed now. */
static bool can_edit(void)
{
    if (launcher_db_writable()) {
        return true;
    }
    ui_alert(UI_ALERT_INFO, "Categories",
             hal_fs_mounted("/sd")
                 ? "PDA/launcher.json on the memory card could not be read, so categories "
                   "cannot be changed. Fix or remove that file on a computer."
                 : "Categories are saved on the memory card. Insert a card to use them.",
             "OK");
    return false;
}

static void save(void)
{
    if (launcher_db_dirty() && launcher_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, "Categories", "The categories could not be saved to the card.",
                 "OK");
    }
}

/* ---- Sort Apps ------------------------------------------------------------------------- */

static const char *const s_sort_names[LAUNCHER_SORT_COUNT] = {
    "Name, A to Z",  "Name, Z to A",   "Newest first",  "Oldest first",
    "Largest first", "Smallest first", "By category",
};

enum { ID_S_NOTE = 1, ID_S_LIST, ID_S_OK, ID_S_CANCEL };
static ui_list_t s_sort_list;
static ui_widget_t s_sort_w[] = {
    {ID_S_NOTE, UI_LABEL, 0, {6, 22, 228, 14}, "Show the apps:", NULL, 0, NULL, UI_A_WIDE},
    {ID_S_LIST, UI_LIST, 0, {6, 40, 228, 116}, NULL, NULL, 0, &s_sort_list, UI_A_WIDE},
    {ID_S_OK, UI_BUTTON, 0, {6, 216, 60, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_S_CANCEL, UI_BUTTON, 0, {74, 216, 60, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_sort_form = {.title = "Sort Apps", .widgets = s_sort_w, .count = 4};

int launcher_choose_sort(int current)
{
    s_sort_list = (ui_list_t){.items = (const char **)s_sort_names,
                              .count = LAUNCHER_SORT_COUNT,
                              .sel = (int16_t)current};
    static const uint16_t ends[] = {ID_S_OK, ID_S_CANCEL, 0};
    return run(&s_sort_form, ends, NULL) == ID_S_OK ? s_sort_list.sel : -1;
}

/* ---- Edit Categories ------------------------------------------------------------------- */

enum { ID_E_LIST = 1, ID_E_OK, ID_E_NEW, ID_E_RENAME, ID_E_DELETE, ID_E_NOTE };
static ui_list_t s_cat_list;
static const char **s_cat_items;
static int *s_shown;
static ui_widget_t s_edit_w[] = {
    {ID_E_NOTE, UI_LABEL, 0, {6, 22, 228, 14}, NULL, NULL, 0, NULL, UI_A_WIDE},
    {ID_E_LIST, UI_LIST, 0, {6, 40, 228, 166}, NULL, NULL, 0, &s_cat_list, UI_A_WIDE | UI_A_TALL},
    {ID_E_OK, UI_BUTTON, 0, {6, 216, 40, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_NEW, UI_BUTTON, 0, {52, 216, 46, 16}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_RENAME, UI_BUTTON, 0, {104, 216, 60, 16}, "Rename", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_DELETE, UI_BUTTON, 0, {170, 216, 54, 16}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_edit_form = {.title = "Edit Categories", .widgets = s_edit_w, .count = 6};

static void fill_cats(int sel)
{
    int n = launcher_db_cat_count();
    for (int i = 0; i < n; i++) {
        s_cat_items[i] = launcher_cat_shown(i);
    }
    sel = sel >= n ? n - 1 : sel;
    s_cat_list = (ui_list_t){.items = s_cat_items, .count = (int16_t)n, .sel = (int16_t)sel};
    s_edit_w[0].text = n ? "Your categories:" : "No categories yet: tap New.";
}

/* Asks for a name until it is a good one (or Cancel). */
static bool ask_name(const char *title, char *name, int except)
{
    for (;;) {
        if (!ui_prompt(title, "Name:", name, LDB_CAT_NAME_MAX)) {
            return false;
        }
        const char *why = launcher_db_cat_check(name, except);
        if (!why) {
            return true;
        }
        ui_alert(UI_ALERT_WARNING, title, why, "OK");
    }
}

static void edit_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    int sel = s_cat_list.sel;
    char name[LDB_CAT_NAME_MAX] = "";
    if (e->ctl.id == ID_E_NEW) {
        if (launcher_db_cat_count() >= LDB_CAT_MAX) {
            ui_alert(UI_ALERT_INFO, "New Category", "That is as many categories as there can be.",
                     "OK");
        } else if (ask_name("New Category", name, -1)) {
            sel = launcher_db_cat_add(name);
        }
    } else if (e->ctl.id == ID_E_RENAME && sel >= 0) {
        snprintf(name, sizeof(name), "%s", launcher_db_cat_name(sel));
        if (ask_name("Rename Category", name, sel)) {
            launcher_db_cat_rename(sel, name);
        }
    } else if (e->ctl.id == ID_E_DELETE && sel >= 0) {
        char msg[128];
        snprintf(msg, sizeof(msg),
                 tr("Delete the category %s? Its apps go to their next own category, or Unfiled."),
                 launcher_db_cat_name(sel));
        if (ui_alert(UI_ALERT_WARNING, "Delete Category", msg, "Delete|Cancel") == 0) {
            launcher_db_cat_remove(sel);
            if (*s_shown == sel) {
                *s_shown = LAUNCHER_ALL;
            } else if (*s_shown > sel) {
                (*s_shown)--;
            }
        }
    } else {
        return;
    }
    fill_cats(sel);
    evt_post_simple(EVT_REDRAW);
}

void launcher_edit_categories(int *shown)
{
    if (!can_edit()) {
        return;
    }
    size_t mark = os_app_heap_mark();
    s_cat_items = os_app_alloc(LDB_CAT_MAX * sizeof(*s_cat_items));
    if (s_cat_items) {
        s_shown = shown;
        fill_cats(0);
        static const uint16_t ends[] = {ID_E_OK, 0};
        run(&s_edit_form, ends, edit_handle);
        save();
    }
    os_app_heap_release(mark);
}

/* ---- Category (put apps in categories) ------------------------------------------------- */

enum { ID_A_LIST = 1, ID_A_LABEL, ID_A_POPUP, ID_A_DONE };
static ui_list_t s_app_list, s_pick_list;
static const os_app_t **s_apps;
static char (*s_rows)[ROW_MAX];
static const char **s_row_items, **s_pick_items;
static char s_pick_text[LDB_CAT_NAME_MAX];
static ui_widget_t s_assign_w[] = {
    {ID_A_LIST, UI_LIST, 0, {6, 22, 228, 166}, NULL, NULL, 0, &s_app_list, UI_A_WIDE | UI_A_TALL},
    {ID_A_LABEL, UI_LABEL, 0, {6, 196, 64, 14}, "Category:", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_A_POPUP, UI_POPUP, 0, {72, 195, 162, 16}, s_pick_text, NULL, 0, &s_pick_list,
     UI_A_BOTTOM | UI_A_WIDE},
    {ID_A_DONE, UI_BUTTON, 0, {6, 216, 60, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_assign_form = {.title = "Category", .widgets = s_assign_w, .count = 4};

static void row_text(int i)
{
    int c = launcher_db_app_cat(s_apps[i]->name);
    if (c == LDB_UNFILED) {
        snprintf(s_rows[i], ROW_MAX, "%.40s", launcher_app_title(s_apps[i]));
    } else {
        snprintf(s_rows[i], ROW_MAX, "%.24s (%.20s)", launcher_app_title(s_apps[i]),
                 launcher_cat_shown(c));
    }
}

const char *launcher_cat_shown(int cat)
{
    static const char *const std[] = {PDA_CAT_ORGANIZER, PDA_CAT_UTILITIES, PDA_CAT_COMMUNICATION,
                                      PDA_CAT_READING, PDA_CAT_CREATIVE, PDA_CAT_GAMES,
                                      PDA_CAT_SYSTEM};
    const char *name = launcher_db_cat_name(cat);
    for (size_t i = 0; i < sizeof(std) / sizeof(std[0]); i++) {
        if (!strcmp(name, std[i])) {
            return tr(std[i]);
        }
    }
    return name;
}

/* The popup shows the selected app's category: "App's own" (where its own list puts
 * it) first, then Unfiled, then the categories. */
#define PICK_OWN 0
#define PICK_CAT(c) ((c) + 2) /* Unfiled (-1) is 1 */

static void show_pick(void)
{
    int i = s_app_list.sel;
    bool own = i >= 0 && !launcher_db_app_chosen(s_apps[i]->name);
    int c = i >= 0 ? launcher_db_app_cat(s_apps[i]->name) : LDB_UNFILED;
    int sel = own ? PICK_OWN : PICK_CAT(c);
    s_pick_list.sel = (int16_t)sel;
    snprintf(s_pick_text, sizeof(s_pick_text), "%s", tr_fixed(s_pick_items[sel]));
}

static void assign_handle(const evt_t *e)
{
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_A_LIST) {
        show_pick();
        ui_form_draw_widget(&s_assign_form, ID_A_POPUP);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_A_POPUP && s_app_list.sel >= 0) {
        int i = s_app_list.sel;
        if (e->ctl.value == PICK_OWN) {
            launcher_db_clear_app_cat(s_apps[i]->name);
            launcher_db_place(s_apps[i]->name, s_apps[i]->categories);
            if (launcher_db_cat_count() + 2 != s_pick_list.count) {
                /* It made a category: the picker lists it too. */
                int n = launcher_db_cat_count();
                const char **items = os_app_alloc((size_t)(n + 2) * sizeof(*items));
                if (items) {
                    memcpy(items, s_pick_items, (size_t)s_pick_list.count * sizeof(*items));
                    for (int c = s_pick_list.count - 2; c < n; c++) {
                        items[PICK_CAT(c)] = launcher_cat_shown(c);
                    }
                    s_pick_items = items;
                    s_pick_list.items = items;
                    s_pick_list.count = (int16_t)(n + 2);
                }
            }
        } else if (!launcher_db_set_app_cat(s_apps[i]->name, e->ctl.value - 2)) {
            ui_alert(UI_ALERT_ERROR, "Category", "There is no room for another app's category.",
                     "OK");
        }
        row_text(i);
        show_pick();
        ui_form_draw_widget(&s_assign_form, ID_A_LIST);
        ui_form_draw_widget(&s_assign_form, ID_A_POPUP);
    }
}

void launcher_assign_categories(const os_app_t **apps, int n)
{
    if (!can_edit()) {
        return;
    }
    if (launcher_db_cat_count() == 0) {
        ui_alert(UI_ALERT_INFO, "Category",
                 "There are no categories yet. Make some with Edit Categories first.", "OK");
        return;
    }
    size_t mark = os_app_heap_mark();
    int ncats = launcher_db_cat_count();
    s_apps = apps;
    s_rows = os_app_alloc((size_t)(n ? n : 1) * sizeof(*s_rows));
    s_row_items = os_app_alloc((size_t)(n ? n : 1) * sizeof(*s_row_items));
    s_pick_items = os_app_alloc((size_t)(ncats + 2) * sizeof(*s_pick_items));
    if (s_rows && s_row_items && s_pick_items) {
        for (int i = 0; i < n; i++) {
            row_text(i);
            s_row_items[i] = s_rows[i];
        }
        s_pick_items[PICK_OWN] = "App's own";
        s_pick_items[PICK_CAT(LDB_UNFILED)] = "Unfiled";
        for (int c = 0; c < ncats; c++) {
            s_pick_items[PICK_CAT(c)] = launcher_cat_shown(c);
        }
        s_app_list = (ui_list_t){.items = s_row_items, .count = (int16_t)n, .sel = n ? 0 : -1};
        s_pick_list = (ui_list_t){.items = s_pick_items, .count = (int16_t)(ncats + 2)};
        show_pick();
        static const uint16_t ends[] = {ID_A_DONE, 0};
        run(&s_assign_form, ends, assign_handle);
        save();
    }
    os_app_heap_release(mark);
}
