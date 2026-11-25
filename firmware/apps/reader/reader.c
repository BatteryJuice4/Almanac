/*
 * reader — Reader: long text (.txt) and Markdown (.md) files from the card's PDA/books/,
 * a page at a time, with bookmarks.
 *
 * Tap the lower part of the page (or press down) for the next page, the upper part (or
 * up) for the previous one. Only a few KB of the book are read at a time, so books of any
 * size open at once. Where you are and your bookmarks are kept per book in
 * PDA/books/bookmarks/<book>.json: {"at": 1234, "marks": [{"at": 100, "name": "Ch. 2"}]}
 * (byte offsets into the file). The text size (standard or small) is a setting,
 * "reader.small".
 *
 * The forms are const templates copied to the app heap at start, and everything else
 * lives there too (SRAM was tight when it was written; the pattern still saves SRAM).
 */
#include "apps/reader/reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/reader/reader_text.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/json.h"
#include "ui/form.h"
#include "pda.h"

#define BOOK_DIR   "/sd/PDA/books"
#define MARK_DIR   BOOK_DIR "/bookmarks"
#define MAX_BOOKS  256
#define MAX_MARKS  20
#define MARK_NAME  28
#define WIN        3072 /* bytes read for a page */
#define BACK_WIN   2048 /* bytes looked at before a page to find the previous one */
#define MAX_LINES  24
#define TEXT_Y     18
#define TEXT_H     (200 + ui_app_height() - UI_DESIGN_H) /* the page widget's (anchored) */
#define TEXT_X     4
#define TEXT_W     (232 + ui_app_width() - UI_DESIGN_W)

enum { CMD_MARK = 1, CMD_CLEAR_MARKS, CMD_START, CMD_SIZE, CMD_ABOUT };

/* ---- Forms (templates; copies on the app heap) ------------------------------------------ */

enum { ID_TABLE = 1, ID_TABLE_SCROLL };

#define ROW_H     16
#define LIST_Y    20
#define LIST_ROWS 12

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);
static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

static const ui_widget_t s_list_w0[] = {
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
};

static const ui_menu_item_t s_opt_items[] = {{CMD_SIZE, "Text Size", 'T'},
                                             {CMD_ABOUT, "About Reader", 0}};
static const ui_menu_t s_list_menus[] = {{"Options", s_opt_items, 2}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 1};

enum { ID_PAGE = 1, ID_DONE, ID_MARKS, ID_POS };

static void page_draw(ui_widget_t *w);
static bool page_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_page = {page_draw, page_handle};
static ui_list_t s_mark_list;

static const ui_widget_t s_read_w0[] = {
    {ID_PAGE, UI_GADGET, 0, {0, TEXT_Y, 240, 200}, NULL, NULL, 0, &s_page, UI_A_WIDE | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 221, 44, 17}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_MARKS, UI_POPUP, 0, {56, 222, 110, 16}, "Bookmarks", NULL, 0, &s_mark_list, UI_A_BOTTOM},
    {ID_POS, UI_LABEL, UI_F_RIGHT, {170, 223, 66, 16}, NULL, NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_read_rec[] = {{CMD_MARK, "Add Bookmark...", 'B'},
                                            {CMD_CLEAR_MARKS, "Delete Bookmarks...", 0},
                                            {CMD_START, "Go to Start", 'G'}};
static const ui_menu_t s_read_menus[] = {{"Book", s_read_rec, 3}, {"Options", s_opt_items, 2}};
static const ui_menubar_t s_read_menubar = {s_read_menus, 2};

static ui_form_t s_list_form = {.title = "Reader",
                                .count = 2,
                                .menu = &s_list_menubar,
                                .draw = list_draw};
static ui_form_t s_read_form = {.count = 4, .menu = &s_read_menubar};

/* ---- State (app heap) ------------------------------------------------------------------ */

typedef struct {
    char name[HAL_FS_NAME_MAX];
    uint32_t size;
    int8_t pct; /* where it was left, -1 = never opened */
} book_t;

typedef struct {
    uint32_t at;
    char name[MARK_NAME];
} mark_t;

typedef struct {
    ui_widget_t list_w[2], read_w[4];
    book_t books[MAX_BOOKS];
    int nbooks;
    int cur;           /* book open */
    uint32_t size;     /* its size */
    uint32_t at;       /* page start (byte offset) */
    uint32_t end;      /* page end */
    bool at_para;      /* the page starts a paragraph */
    mark_t marks[MAX_MARKS];
    int nmarks;
    const char *mark_items[MAX_MARKS + 1];
    char title[32], pos[12];
    char buf[WIN + 1]; /* text window */
    uint32_t buf_at;   /* file offset of buf[0] */
    int buf_n;
    rt_line_t lines[MAX_LINES];
    int nlines;
    bool bold_end; /* the last line drawn was a heading */
} rd_t;

static rd_t *s;
static ui_form_t *s_form;

static const ui_font_t *text_font(void)
{
    return cfg_get_bool("reader.small", false) ? &ui_font_small : &ui_font_std;
}

static const ui_font_t *head_font(void)
{
    return cfg_get_bool("reader.small", false) ? &ui_font_small : &ui_font_bold;
}

static int lines_per_page(void)
{
    int n = TEXT_H / text_font()->line_height;
    return n < MAX_LINES ? n : MAX_LINES;
}

/* ---- Book state files ------------------------------------------------------------------ */

static void state_path(const char *book, char *out, int cap)
{
    snprintf(out, (size_t)cap, MARK_DIR "/%.*s.json", HAL_FS_NAME_MAX - 6, book);
}

/* Reads a book's place and bookmarks (marks may be NULL). Returns the place. */
static uint32_t load_state(const char *book, mark_t *marks, int *nmarks)
{
    char path[HAL_FS_PATH_MAX], text[1200];
    state_path(book, path, sizeof(path));
    int n = fs_read_file(path, text, sizeof(text));
    if (nmarks) {
        *nmarks = 0;
    }
    if (n <= 0) {
        return UINT32_MAX;
    }
    json_t j;
    json_init(&j, text, (size_t)n);
    int32_t at = -1;
    char key[8];
    if (json_obj_begin(&j)) {
        while (json_obj_key(&j, key, sizeof(key))) {
            if (!strcmp(key, "at")) {
                json_get_int(&j, &at);
            } else if (!strcmp(key, "marks") && marks && json_arr_begin(&j)) {
                while (json_arr_next(&j)) {
                    mark_t m = {0, ""};
                    int32_t mat = -1;
                    if (json_obj_begin(&j)) {
                        while (json_obj_key(&j, key, sizeof(key))) {
                            if (!strcmp(key, "at")) {
                                json_get_int(&j, &mat);
                            } else if (!strcmp(key, "name")) {
                                json_get_str(&j, m.name, sizeof(m.name));
                            } else {
                                json_skip(&j);
                            }
                        }
                    }
                    if (mat >= 0 && *nmarks < MAX_MARKS) {
                        m.at = (uint32_t)mat;
                        marks[(*nmarks)++] = m;
                    }
                }
            } else {
                json_skip(&j);
            }
        }
    }
    return at >= 0 ? (uint32_t)at : UINT32_MAX;
}

static void save_state(void)
{
    if (!s || s->cur < 0) {
        return;
    }
    char path[HAL_FS_PATH_MAX];
    state_path(s->books[s->cur].name, path, sizeof(path));
    fs_mkdirs(MARK_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0) {
        return;
    }
    fs_writer_printf(&w, "{\"at\": %lu, \"marks\": [", (unsigned long)s->at);
    for (int i = 0; i < s->nmarks; i++) {
        fs_writer_printf(&w, "%s{\"at\": %lu, \"name\": ", i ? ", " : "",
                         (unsigned long)s->marks[i].at);
        json_write_str(&w, s->marks[i].name);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, "]}\n");
    fs_writer_commit(&w);
    if (s->size) {
        s->books[s->cur].pct = (int8_t)((uint64_t)s->end * 100 / s->size);
    }
}

/* ---- Reading the book ------------------------------------------------------------------ */

static void book_path(int i, char *out, int cap)
{
    snprintf(out, (size_t)cap, BOOK_DIR "/%s", s->books[i].name);
}

/* Reads WIN bytes from `at` into the window. */
static bool read_window(uint32_t at)
{
    char path[HAL_FS_PATH_MAX];
    book_path(s->cur, path, sizeof(path));
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int32_t got = hal_fs_seek(fd, at);
    int n = got == (int32_t)at ? hal_fs_read(fd, s->buf, WIN) : -1;
    hal_fs_close(fd);
    if (n < 0) {
        return false;
    }
    s->buf_at = at;
    s->buf_n = n;
    s->buf[n] = '\0';
    return true;
}

/* Is the byte before `at` a line break (or `at` the start)? Reads one byte if needed. */
static bool starts_para(uint32_t at)
{
    if (at == 0) {
        return true;
    }
    if (at > s->buf_at && at <= s->buf_at + (uint32_t)s->buf_n) {
        return s->buf[at - 1 - s->buf_at] == '\n';
    }
    char path[HAL_FS_PATH_MAX], c = 0;
    book_path(s->cur, path, sizeof(path));
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd >= 0) {
        if (hal_fs_seek(fd, at - 1) == (int32_t)(at - 1)) {
            hal_fs_read(fd, &c, 1);
        }
        hal_fs_close(fd);
    }
    return c == '\n';
}

/* Lays out the page that starts at `at` (from a window read there). */
static void layout(uint32_t at)
{
    s->at = at;
    s->nlines = 0;
    s->at_para = starts_para(at);
    if (!read_window(at)) {
        s->end = at;
        return;
    }
    bool more = at + (uint32_t)s->buf_n < s->size;
    int pos = 0, want = lines_per_page();
    bool para = s->at_para, bold = false;
    rt_line_t l;
    while (s->nlines < want &&
           rt_line(text_font(), head_font(), s->buf, s->buf_n, pos, para, bold, more, TEXT_W, &l)) {
        s->lines[s->nlines++] = l;
        para = l.next > 0 && s->buf[l.next - 1] == '\n';
        bold = l.bold;
        pos = l.next;
    }
    s->end = at + (uint32_t)pos;
    if (s->end > s->size) {
        s->end = s->size;
    }
}

/* Start of the page before the one at `at`: lay out from a line break somewhat earlier
 * and take the lines just before `at`. */
static uint32_t prev_start(uint32_t at)
{
    if (at == 0) {
        return 0;
    }
    uint32_t from = at > BACK_WIN ? at - BACK_WIN : 0;
    if (!read_window(from)) {
        return 0;
    }
    int n = (int)(at - from) < s->buf_n ? (int)(at - from) : s->buf_n;
    int pos = 0;
    if (from > 0) {
        const char *nl = memchr(s->buf, '\n', (size_t)n);
        pos = nl ? (int)(nl - s->buf) + 1 : 0;
    }
    /* The line starts before `at`, in a ring of one page. */
    int want = lines_per_page();
    uint32_t ring[MAX_LINES];
    int count = 0;
    bool para = from == 0 || pos > 0, bold = false;
    rt_line_t l;
    while (pos < n && rt_line(text_font(), head_font(), s->buf, n, pos, para, bold, false, TEXT_W,
                              &l)) {
        ring[count++ % want] = from + (uint32_t)pos;
        para = s->buf[l.next - 1] == '\n';
        bold = l.bold;
        pos = l.next;
    }
    if (count == 0) {
        return from;
    }
    return count >= want ? ring[count % want] : (from == 0 ? 0 : ring[0]);
}

static void set_pos_label(void)
{
    int pct = s->size ? (int)((uint64_t)s->end * 100 / s->size) : 100;
    snprintf(s->pos, sizeof(s->pos), "%d%%", pct);
}

static void page_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    const ui_font_t *f = text_font();
    int y = TEXT_Y + 2;
    for (int i = 0; i < s->nlines; i++) {
        rt_draw(s->lines[i].bold ? head_font() : f, TEXT_X, y, s->buf, &s->lines[i],
                ui_role(UI_ROLE_TEXT));
        y += f->line_height;
    }
    if (s->nlines == 0) {
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              s->size ? "The book could not be read." : "This book is empty.",
                              ui_role(UI_ROLE_TEXT));
    }
    ui_fb_hline(0, TEXT_Y + TEXT_H, ui_app_width(), ui_role(UI_ROLE_FRAME));
}

static void show_page(uint32_t at)
{
    layout(at);
    set_pos_label();
    if (s_form == &s_read_form) {
        ui_form_draw_widget(&s_read_form, ID_PAGE);
        ui_form_draw_widget(&s_read_form, ID_POS);
    }
}

static void next_page(void)
{
    if (s->end < s->size) {
        show_page(s->end);
    }
}

static void prev_page(void)
{
    if (s->at > 0) {
        show_page(prev_start(s->at));
    }
}

static bool page_handle(ui_widget_t *w, const evt_t *e)
{
    if (e->type != EVT_PEN_UP || !ui_rect_contains(&w->r, e->pen.x, e->pen.y)) {
        return e->type == EVT_PEN_DOWN || e->type == EVT_PEN_MOVE;
    }
    if (e->pen.y < w->r.y + w->r.h / 3) {
        prev_page();
    } else {
        next_page();
    }
    return true;
}

/* ---- Bookmarks ------------------------------------------------------------------------- */

static void build_mark_list(void)
{
    s->mark_items[0] = "Add Bookmark...";
    for (int i = 0; i < s->nmarks; i++) {
        s->mark_items[i + 1] = s->marks[i].name;
    }
    s_mark_list.items = s->mark_items;
    s_mark_list.count = (int16_t)(s->nmarks + 1);
    s_mark_list.sel = -1;
    s->read_w[2].text = "Bookmarks";
}

static int cmp_mark(const void *a, const void *b)
{
    uint32_t x = ((const mark_t *)a)->at, y = ((const mark_t *)b)->at;
    return x < y ? -1 : x > y;
}

static void add_mark(void)
{
    if (s->nmarks == MAX_MARKS) {
        ui_alert(UI_ALERT_INFO, "Reader", "This book has as many bookmarks as it can hold.", "OK");
        return;
    }
    /* Suggest the first words of the page. */
    char name[MARK_NAME] = "";
    for (int i = 0; i < s->nlines && !name[0]; i++) {
        int k = 0;
        for (int b = s->lines[i].start; b < s->lines[i].start + s->lines[i].len && k < MARK_NAME - 1;) {
            int used;
            const char *a = rt_char(s->buf + b, s->lines[i].start + s->lines[i].len - b, &used);
            for (; *a && k < MARK_NAME - 1; a++) {
                name[k++] = *a;
            }
            b += used;
        }
        name[k] = '\0';
        if (k == MARK_NAME - 1 && strrchr(name, ' ') && strrchr(name, ' ') > name + 8) {
            *strrchr(name, ' ') = '\0'; /* cut at a whole word */
            k = (int)strlen(name);
        }
        while (k > 0 && name[k - 1] == ' ') {
            name[--k] = '\0';
        }
    }
    if (!ui_prompt("Add Bookmark", "Name:", name, sizeof(name)) || !name[0]) {
        ui_form_draw(&s_read_form);
        return;
    }
    s->marks[s->nmarks].at = s->at;
    snprintf(s->marks[s->nmarks].name, MARK_NAME, "%s", name);
    s->nmarks++;
    qsort(s->marks, (size_t)s->nmarks, sizeof(mark_t), cmp_mark);
    build_mark_list();
    save_state();
    ui_form_draw(&s_read_form);
}

/* ---- List ------------------------------------------------------------------------------ */

static bool is_book(const char *name)
{
    size_t n = strlen(name);
    return name[0] != '.' && ((n > 4 && !strcasecmp(name + n - 4, ".txt")) ||
                              (n > 3 && !strcasecmp(name + n - 3, ".md")));
}

static int cmp_book(const void *a, const void *b)
{
    return strcasecmp(((const book_t *)a)->name, ((const book_t *)b)->name);
}

static void scan_books(void)
{
    s->nbooks = 0;
    fs_mkdirs(BOOK_DIR);
    int dh = hal_fs_dir_open(BOOK_DIR);
    if (dh < 0) {
        return;
    }
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && is_book(e.name) && s->nbooks < MAX_BOOKS) {
            book_t *b = &s->books[s->nbooks++];
            snprintf(b->name, sizeof(b->name), "%s", e.name);
            b->size = e.size;
        }
    }
    hal_fs_dir_close(dh);
    qsort(s->books, (size_t)s->nbooks, sizeof(book_t), cmp_book);
    for (int i = 0; i < s->nbooks; i++) {
        uint32_t at = load_state(s->books[i].name, NULL, NULL);
        s->books[i].pct = at == UINT32_MAX ? -1
                          : s->books[i].size ? (int8_t)((uint64_t)(at < s->books[i].size ? at : s->books[i].size) * 100 / s->books[i].size)
                                             : 100;
    }
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row < 0 || row >= s->nbooks) {
        return;
    }
    const book_t *b = &s->books[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    char name[HAL_FS_NAME_MAX], pct[8] = "";
    snprintf(name, sizeof(name), "%s", b->name);
    char *dot = strrchr(name, '.');
    if (dot) {
        *dot = '\0';
    }
    if (b->pct >= 0) {
        snprintf(pct, sizeof(pct), "%d%%", b->pct);
    }
    int pw = ui_text_width(&ui_font_small, pct);
    ui_text_draw_trunc(f, r.x + 4, ty, name, r.w - pw - 14, fg);
    ui_text_draw(&ui_font_small, r.x + r.w - 2 - pw, ui_text_center_y(&ui_font_small, r.y, r.h),
                 pct, fg);
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (s->nbooks == 0) {
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 90, 240, 16), UI_A_WIDE | UI_A_VCENTER), "No books yet.",
                              ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 110, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                              "Copy .txt or .md files to PDA/books", ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 122, 240, 11), UI_A_WIDE | UI_A_VCENTER), "on the card.",
                              ui_role(UI_ROLE_TEXT));
    }
}

static void show_list(void)
{
    s_form = &s_list_form;
    s->cur = -1;
    s_table.rows = (int16_t)s->nbooks;
    s_table.sel = -1;
    int max_top = s_table.rows - LIST_ROWS;
    s_table.top = (int16_t)(s_table.top > max_top ? max_top : s_table.top);
    s_table.top = (int16_t)(s_table.top < 0 ? 0 : s_table.top);
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

static void open_book(int i)
{
    s->cur = i;
    char path[HAL_FS_PATH_MAX];
    hal_fs_entry_t st;
    book_path(i, path, sizeof(path));
    s->size = hal_fs_stat(path, &st) == 0 ? st.size : s->books[i].size;
    s->buf_n = 0;
    s->buf_at = 0;
    uint32_t at = load_state(s->books[i].name, s->marks, &s->nmarks);
    if (at == UINT32_MAX || at >= s->size) {
        at = 0; /* new, or the file got shorter */
    }
    snprintf(s->title, sizeof(s->title), "%.31s", s->books[i].name);
    char *dot = strrchr(s->title, '.');
    if (dot) {
        *dot = '\0';
    }
    s_read_form.title = s->title;
    build_mark_list();
    s_form = &s_read_form;
    layout(at);
    set_pos_label();
    ui_form_draw(&s_read_form);
}

static void close_book(void)
{
    save_state();
    show_list();
}

/* ---- App ------------------------------------------------------------------------------- */

static void reader_start(void)
{
    s = os_app_alloc(sizeof(*s));
    if (!s) {
        ui_alert(UI_ALERT_ERROR, "Reader", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memset(s, 0, sizeof(*s));
    memcpy(s->list_w, s_list_w0, sizeof(s_list_w0));
    memcpy(s->read_w, s_read_w0, sizeof(s_read_w0));
    s_list_form.widgets = s->list_w;
    s_read_form.widgets = s->read_w;
    s->read_w[3].text = s->pos;
    s->cur = -1;
    s_table.top = 0;
    scan_books();
    show_list();
}

static void reader_stop(void)
{
    if (s && s->cur >= 0) {
        save_state();
    }
    s = NULL;
}

static void toggle_size(void)
{
    cfg_set_bool("reader.small", !cfg_get_bool("reader.small", false));
    cfg_save();
    if (s_form == &s_read_form) {
        show_page(s->at);
    }
}

static void reader_handle(const evt_t *e)
{
    if (!s) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        ui_form_sync_scrollbars(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_MARK:
            add_mark();
            break;
        case CMD_CLEAR_MARKS:
            if (s->nmarks && ui_alert(UI_ALERT_CONFIRM, "Delete Bookmarks",
                                      "Delete every bookmark in this book?", "OK|Cancel") == 0) {
                s->nmarks = 0;
                build_mark_list();
                save_state();
            }
            break;
        case CMD_START:
            show_page(0);
            break;
        case CMD_SIZE:
            toggle_size();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Reader",
                     "Reads .txt and .md files from PDA/books on the card. Tap low on the page to "
                     "go on, high to go back.",
                     "OK");
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT && e->ctl.value >= 0 && e->ctl.value < s->nbooks) {
            open_book(e->ctl.value);
        }
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        close_book();
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_MARKS) {
        build_mark_list(); /* the trigger keeps saying "Bookmarks" */
        if (e->ctl.value == 0) {
            add_mark();
        } else if (e->ctl.value <= s->nmarks) {
            show_page(s->marks[e->ctl.value - 1].at);
            ui_form_draw_widget(&s_read_form, ID_MARKS);
        }
    } else if (e->type == EVT_KEY_DOWN && e->key.code == KEY_DOWN) {
        next_page();
    } else if (e->type == EVT_KEY_DOWN && e->key.code == KEY_UP) {
        prev_page();
    }
}

const os_app_t reader_app = {
    .name = "reader",
    .title = "Reader",
    .start = reader_start,
    .handle = reader_handle,
    .stop = reader_stop,
    .draw_icon = icon_reader,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_READING,
};
