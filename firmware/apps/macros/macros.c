/*
 * macros.c — the Macros app (2026-12-09): the macros on the card (.txt files in PDA/macros/, format
 * in os/macro_fmt.h), each run with a tap on Run. Record opens the launcher with a Stop
 * mark on the writing area; everything done until Stop is tapped becomes the macro, saved
 * under the name asked for then. Steps shows a macro's steps; one can be deleted. Hold a
 * macro for Run, Steps, Rename... and Delete...
 */
#include "apps/macros/macros.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/macro.h"
#include "os/macro_fmt.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "ui/textcmp.h"

#define MAX_MACROS 100
#define MAX_STEPS  600
#define DESC_W     44

enum { ID_LIST = 1, ID_EMPTY, ID_SPEED, ID_RUN, ID_RECORD, ID_STEPS };
enum { ID_SLIST = 1, ID_SDONE, ID_SDELETE };
enum { CMD_RENAME = 1, CMD_DELETE, CMD_STEPS };

typedef struct {
    char name[MACRO_NAME_MAX + 1];
    char path[96];
} entry_t;

static entry_t *s_ent; /* app heap */
static const char **s_names;
static int s_count;
static ui_list_t s_list;
static bool s_real; /* play at recorded speed (until the next restart) */

/* Steps of the macro opened. */
static bool s_steps_mode;
static int s_cur;
static size_t s_file_mark; /* the app heap before it was read */
static char *s_file;       /* its text (app heap), lines split in place */
static int s_file_len;
static char **s_lines; /* every line */
static int s_nlines;
static int *s_step_line; /* the steps' lines */
static char (*s_desc)[DESC_W];
static const char **s_desc_items;
static int s_nsteps;
static ui_list_t s_slist;

static ui_widget_t s_w[] = {
    {ID_LIST, UI_LIST, UI_F_HOLD, {0, 18, 240, 182}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_EMPTY,
     UI_LABEL,
     UI_F_HIDDEN,
     {16, 70, 208, 60},
     "No macros yet. Tap Record, do what the macro should do, then tap Stop on the writing "
     "area.",
     NULL,
     0,
     NULL,
     UI_A_WIDE | UI_A_VCENTER,
     UI_S_LABEL_WRAP},
    {ID_SPEED,
     UI_CHECK,
     0,
     {2, 202, 200, 15},
     "Play at recorded speed",
     NULL,
     0,
     NULL,
     UI_A_BOTTOM},
    {ID_RUN, UI_BUTTON, 0, {4, 220, 36, 18}, "Run", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_RECORD, UI_BUTTON, 0, {46, 220, 50, 18}, "Record", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STEPS, UI_BUTTON, 0, {102, 220, 44, 18}, "Steps", NULL, 0, NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_mitems[] = {
    {CMD_STEPS, "Steps", 'T'},
    {CMD_RENAME, "Rename...", 'R'},
    {CMD_DELETE, "Delete...", 'D'},
};
static const ui_menu_t s_menus[] = {{"Macro", s_mitems, 3}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Macros",
    .widgets = s_w,
    .count = 6,
    .menu = &s_menubar,
};

static ui_widget_t s_sw[] = {
    {ID_SLIST, UI_LIST, 0, {0, 18, 240, 198}, NULL, NULL, 0, &s_slist, UI_A_WIDE | UI_A_TALL},
    {ID_SDONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SDELETE, UI_BUTTON, 0, {50, 220, 50, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_sform = {
    .title = "Steps",
    .widgets = s_sw,
    .count = 3,
};

static int by_name(const void *a, const void *b)
{
    return ui_str_collate(((const entry_t *)a)->name, ((const entry_t *)b)->name);
}

/* A file's "name" line, or its file name without ".txt". */
static void read_name(const char *path, const char *file, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%.*s", (int)strlen(file) - 4, file);
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return;
    }
    char buf[MACRO_TEXT_MAX + 40];
    int n = hal_fs_read(fd, buf, sizeof(buf) - 1);
    hal_fs_close(fd);
    buf[n > 0 ? n : 0] = '\0';
    char *p = strstr(buf, "\nname ");
    if (p) {
        p += 6;
        int k = (int)strcspn(p, "\r\n");
        if (k > 0) {
            snprintf(out, (size_t)cap, "%.*s", k, p);
        }
    }
}

static void load(void)
{
    s_count = 0;
    int dh = hal_fs_dir_open(MACRO_DIR);
    hal_fs_entry_t e;
    while (dh >= 0 && hal_fs_dir_read(dh, &e) == 1 && s_count < MAX_MACROS) {
        size_t l = strlen(e.name);
        if (e.is_dir || l < 5 || strcmp(e.name + l - 4, ".txt") != 0 || e.name[0] == '.') {
            continue;
        }
        entry_t *en = &s_ent[s_count];
        snprintf(en->path, sizeof(en->path), "%s/%s", MACRO_DIR, e.name);
        read_name(en->path, e.name, en->name, sizeof(en->name));
        s_count++;
    }
    if (dh >= 0) {
        hal_fs_dir_close(dh);
    }
    qsort(s_ent, (size_t)s_count, sizeof(entry_t), by_name);
    for (int i = 0; i < s_count; i++) {
        s_names[i] = s_ent[i].name;
    }
    s_list.items = s_names;
    s_list.count = (int16_t)s_count;
    if (s_list.sel >= s_count) {
        s_list.sel = (int16_t)(s_count - 1);
    }
}

static void show(void)
{
    s_steps_mode = false;
    ui_form_get(&s_form, ID_SPEED)->flags = s_real ? UI_F_ON : 0;
    ui_form_get(&s_form, ID_EMPTY)->flags = s_count ? UI_F_HIDDEN : 0;
    s_form.track = -1;
    ui_form_draw(&s_form);
}

/* The selected macro, or -1 after saying so. */
static int chosen(void)
{
    if (s_list.sel >= 0 && s_list.sel < s_count) {
        return s_list.sel;
    }
    ui_alert(UI_ALERT_INFO, "Macros",
             s_count ? "Choose a macro first." : "There are no macros yet.", "OK");
    return -1;
}

/* ---- A macro's text, its steps ---- */

static bool read_file(int i)
{
    s_file_mark = os_app_heap_mark();
    s_file = NULL;
    s_nlines = s_nsteps = 0;
    hal_fs_entry_t st;
    if (hal_fs_stat(s_ent[i].path, &st) != 0 || st.size > HAL_MACRO_AREA_BYTES) {
        return false;
    }
    s_file = os_app_alloc(st.size + 1);
    s_lines = os_app_alloc(sizeof(char *) * (MAX_STEPS + 8));
    if (!s_file || !s_lines) {
        return false;
    }
    int fd = hal_fs_open(s_ent[i].path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, s_file, (int)st.size);
    hal_fs_close(fd);
    s_file_len = n < 0 ? 0 : n;
    s_file[s_file_len] = '\0';
    char *p = s_file;
    while (*p && s_nlines < MAX_STEPS + 8) {
        s_lines[s_nlines++] = p;
        char *nl = strchr(p, '\n');
        if (!nl) {
            break;
        }
        *nl = '\0';
        if (nl > p && nl[-1] == '\r') {
            nl[-1] = '\0';
        }
        p = nl + 1;
    }
    return true;
}

/* Writes the macro back without line `skip` (-1: none), under `name` at `path`. */
static bool write_back(const char *path, const char *name, int skip)
{
    int cap = s_file_len + 1, len = 0;
    char *steps = os_app_alloc((size_t)cap);
    if (!steps) {
        return false;
    }
    macro_step_t st;
    for (int i = 0; i < s_nlines; i++) {
        bool ok = macro_parse(s_lines[i], &st);
        if (i == skip || (ok && (st.kind == MACRO_HEADER || st.kind == MACRO_NAME))) {
            continue;
        }
        int l = (int)strlen(s_lines[i]);
        if (len + l + 1 > cap) {
            break;
        }
        memcpy(steps + len, s_lines[i], (size_t)l);
        len += l;
        steps[len++] = '\n';
    }
    return macro_write(path, name, steps, len); /* free_file() takes `steps` back too */
}

static void free_file(void)
{
    if (s_file || s_lines) {
        os_app_heap_release(s_file_mark);
    }
    s_desc_items = NULL;
    s_desc = NULL;
    s_step_line = NULL;
    s_lines = NULL;
    s_file = NULL;
}

static void show_steps(void)
{
    s_steps_mode = true;
    s_sform.title = s_ent[s_cur].name;
    s_sform.track = -1;
    ui_form_draw(&s_sform);
}

static bool open_steps(int i)
{
    free_file();
    if (!read_file(i)) {
        free_file();
        ui_alert(UI_ALERT_ERROR, "Macros", "The macro could not be read.", "OK");
        return false;
    }
    s_step_line = os_app_alloc(sizeof(int) * MAX_STEPS);
    s_desc = os_app_alloc(sizeof(*s_desc) * MAX_STEPS);
    s_desc_items = os_app_alloc(sizeof(char *) * MAX_STEPS);
    if (!s_step_line || !s_desc || !s_desc_items) {
        free_file();
        return false;
    }
    s_nsteps = 0;
    macro_step_t st;
    for (int k = 0; k < s_nlines && s_nsteps < MAX_STEPS; k++) {
        if (!macro_parse(s_lines[k], &st) || st.kind == MACRO_NONE || st.kind == MACRO_HEADER ||
            st.kind == MACRO_NAME) {
            continue;
        }
        macro_describe(&st, s_desc[s_nsteps], DESC_W);
        s_desc_items[s_nsteps] = s_desc[s_nsteps];
        s_step_line[s_nsteps++] = k;
    }
    s_cur = i;
    s_slist = (ui_list_t){.items = s_desc_items, .count = (int16_t)s_nsteps, .sel = -1};
    show_steps();
    return true;
}

static void delete_step(void)
{
    int k = s_slist.sel;
    if (k < 0 || k >= s_nsteps) {
        ui_alert(UI_ALERT_INFO, "Steps", "Choose a step first.", "OK");
        return;
    }
    char msg[80];
    snprintf(msg, sizeof(msg), "Delete the step \"%s\"?", s_desc[k]);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Step", msg, "Delete|Cancel") != 0) {
        return;
    }
    if (!write_back(s_ent[s_cur].path, s_ent[s_cur].name, s_step_line[k])) {
        ui_alert(UI_ALERT_ERROR, "Steps", "The macro could not be saved.", "OK");
        return;
    }
    int sel = k;
    open_steps(s_cur);
    s_slist.sel = (int16_t)(sel < s_nsteps ? sel : s_nsteps - 1);
    show_steps();
}

/* ---- The list's actions ---- */

static void run(int i)
{
    macro_play(s_ent[i].path, s_real);
}

static void record(void)
{
    if (ui_alert(UI_ALERT_INFO, "Record Macro",
                 "Recording starts at the launcher. Do what the macro should do, then tap "
                 "Stop on the writing area.",
                 "Record|Cancel") != 0) {
        return;
    }
    if (!macro_record_start(&macros_app)) {
        ui_alert(UI_ALERT_ERROR, "Record Macro", "A macro is already recording or playing.", "OK");
    }
}

static void rename_macro(int i)
{
    char name[MACRO_NAME_MAX + 1];
    snprintf(name, sizeof(name), "%s", s_ent[i].name);
    if (!ui_prompt("Rename Macro", "Name:", name, sizeof(name)) || !name[0] ||
        !strcmp(name, s_ent[i].name)) {
        return;
    }
    char path[96];
    macro_path(name, false, path, sizeof(path));
    bool same_file = !strcmp(path, s_ent[i].path);
    if (!same_file) {
        macro_path(name, true, path, sizeof(path));
    }
    bool ok = read_file(i) && write_back(path, name, -1);
    free_file();
    if (!ok) {
        ui_alert(UI_ALERT_ERROR, "Rename Macro", "The macro could not be saved.", "OK");
        return;
    }
    if (!same_file) {
        hal_fs_remove(s_ent[i].path);
    }
    load();
    for (int k = 0; k < s_count; k++) {
        if (!strcmp(s_ent[k].path, path)) {
            s_list.sel = (int16_t)k;
        }
    }
    show();
}

static void delete_macro(int i)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "Delete the macro \"%s\"?", s_ent[i].name);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Macro", msg, "Delete|Cancel") != 0) {
        return;
    }
    hal_fs_remove(s_ent[i].path);
    load();
    show();
}

static void app_start(void)
{
    s_ent = os_app_alloc(sizeof(entry_t) * MAX_MACROS);
    s_names = os_app_alloc(sizeof(char *) * MAX_MACROS);
    s_list = (ui_list_t){.items = s_names, .count = 0, .sel = -1};
    s_file = NULL;
    s_lines = NULL;
    s_step_line = NULL;
    s_desc = NULL;
    s_desc_items = NULL;
    if (!s_ent || !s_names) {
        s_count = 0;
        show();
        return;
    }
    load();
    if (s_count) {
        s_list.sel = 0;
    }
    show();
}

static void steps_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show_steps();
        return;
    }
    if (ui_form_handle(&s_sform, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SDONE) {
        free_file();
        show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SDELETE) {
        delete_step();
    }
}

static void app_handle(const evt_t *e)
{
    if (s_steps_mode) {
        steps_handle(e);
        return;
    }
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    int i;
    if (e->type == EVT_MENU) {
        if ((i = chosen()) < 0) {
            return;
        }
        if (e->ctl.id == CMD_STEPS) {
            open_steps(i);
        } else if (e->ctl.id == CMD_RENAME) {
            rename_macro(i);
        } else if (e->ctl.id == CMD_DELETE) {
            delete_macro(i);
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SPEED) {
        s_real = e->ctl.value != 0;
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_RUN) {
        if ((i = chosen()) >= 0) {
            run(i);
        }
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_RECORD) {
        record();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_STEPS) {
        if ((i = chosen()) >= 0) {
            open_steps(i);
        }
    } else if (e->type == EVT_ROW_HOLD && e->ctl.value < s_count) {
        static const char *const items[] = {"Run", "Steps", "Rename...", "Delete..."};
        i = e->ctl.value;
        ui_list_set_sel(&s_form, ID_LIST, i);
        int c = ui_row_menu(items, 4);
        if (c == 0) {
            run(i);
        } else if (c == 1) {
            open_steps(i);
        } else if (c == 2) {
            rename_macro(i);
        } else if (c == 3) {
            delete_macro(i);
        } else {
            show();
        }
    }
}

const os_app_t macros_app = {
    .name = "macros",
    .title = "Macros",
    .start = app_start,
    .handle = app_handle,
    .draw_icon = icon_macros,
    .flags = OS_APP_NEEDS_CARD | OS_APP_NEEDS_PEN, /* it records the pen */
    .categories = PDA_CAT_UTILITIES,
};
