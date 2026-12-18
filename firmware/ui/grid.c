/*
 * grid.c — editable grids (grid.h).
 */
#include "ui/grid.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/os.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/textcmp.h"
#include "ui/theme.h"
#include "ui/utf8.h"

static char *cell(const ui_grid_t *g, int row, int col)
{
    return g->cells + ((size_t)row * (size_t)g->cols + (size_t)col) * UI_GRID_CELL;
}

static bool inside(const ui_grid_t *g, int row, int col)
{
    return row >= 0 && row < g->rows && col >= 0 && col < g->cols;
}

bool ui_grid_init(ui_grid_t *g, char *cells, int rows, int cols, int max_rows)
{
    if (!cells || cols < 1 || cols > UI_GRID_MAX_COLS || max_rows < 1 || rows < 0 ||
        rows > max_rows || max_rows * cols > UI_GRID_MAX_CELLS) {
        return false;
    }
    *g = (ui_grid_t){.rows = (int16_t)rows,
                     .cols = (int16_t)cols,
                     .max_rows = (int16_t)max_rows,
                     .cur_row = -1,
                     .cur_col = -1,
                     .cells = cells};
    memset(cells, 0, (size_t)ui_grid_bytes(max_rows, cols));
    return true;
}

const char *ui_grid_get(const ui_grid_t *g, int row, int col)
{
    return inside(g, row, col) ? cell(g, row, col) : "";
}

bool ui_grid_set(ui_grid_t *g, int row, int col, const char *text)
{
    if (!inside(g, row, col)) {
        return false;
    }
    char *c = cell(g, row, col);
    int n = 0;
    text = text ? text : "";
    while (text[n] && text[n] != '\n' && text[n] != '\r' && n < UI_GRID_CELL - 1) {
        n++;
    }
    while (n > 0 && text[n] && ((unsigned char)text[n] & 0xC0) == 0x80) {
        n--; /* whole characters */
    }
    memcpy(c, text, (size_t)n);
    c[n] = '\0';
    return true;
}

static void clear_rows(ui_grid_t *g, int from, int to)
{
    if (to > from) {
        memset(cell(g, from, 0), 0, (size_t)(to - from) * (size_t)g->cols * UI_GRID_CELL);
    }
}

bool ui_grid_set_rows(ui_grid_t *g, int rows)
{
    if (rows < 0 || rows > g->max_rows) {
        return false;
    }
    if (rows > g->rows) {
        clear_rows(g, g->rows, rows);
    }
    g->rows = (int16_t)rows;
    if (g->cur_row >= rows) {
        g->cur_row = (int16_t)(rows - 1);
        g->cur_col = rows > 0 ? g->cur_col : -1;
    }
    return true;
}

bool ui_grid_insert_row(ui_grid_t *g, int row)
{
    if (row < 0 || row > g->rows || g->rows >= g->max_rows) {
        return false;
    }
    size_t rowb = (size_t)g->cols * UI_GRID_CELL;
    memmove(cell(g, row + 1, 0), cell(g, row, 0), (size_t)(g->rows - row) * rowb);
    memset(cell(g, row, 0), 0, rowb);
    g->rows++;
    if (g->cur_row >= row) {
        g->cur_row++;
    }
    return true;
}

bool ui_grid_delete_row(ui_grid_t *g, int row)
{
    if (row < 0 || row >= g->rows) {
        return false;
    }
    size_t rowb = (size_t)g->cols * UI_GRID_CELL;
    memmove(cell(g, row, 0), cell(g, row + 1, 0), (size_t)(g->rows - row - 1) * rowb);
    g->rows--;
    memset(cell(g, g->rows, 0), 0, rowb);
    if (g->cur_row > row || g->cur_row >= g->rows) {
        g->cur_row--;
    }
    if (g->cur_row < 0) {
        g->cur_col = -1;
    }
    return true;
}

/* A number as people write one: "12", "-3.5", "1,250.00", "$4", "75%". */
static bool as_number(const char *s, double *out)
{
    char digits[UI_GRID_CELL];
    int n = 0;
    bool any = false;
    for (; *s; s++) {
        if (*s == ' ' || *s == ',' || *s == '$' || *s == '%') {
            continue;
        }
        if ((*s < '0' || *s > '9') && *s != '.' && *s != '-' && *s != '+') {
            return false;
        }
        any = any || (*s >= '0' && *s <= '9');
        digits[n++] = *s;
    }
    digits[n] = '\0';
    if (!any) {
        return false;
    }
    char *end;
    *out = strtod(digits, &end);
    return *end == '\0';
}

/* ---- Sorting: a stable insertion of row numbers, then the rows moved into that order ---- */

/* < 0: row a first. Empty cells go last whichever way. */
static int compare(const ui_grid_t *g, int a, int b, int col, bool desc)
{
    const char *x = cell(g, a, col), *y = cell(g, b, col);
    if (!*x || !*y) {
        return !*x - !*y;
    }
    double p, q;
    bool np = as_number(x, &p), nq = as_number(y, &q);
    int c = np && nq ? (p < q ? -1 : p > q) : np != nq ? (np ? -1 : 1) /* numbers first */
                                                     : ui_str_collate(x, y);
    return desc ? -c : c;
}

void ui_grid_sort(ui_grid_t *g, int col, bool desc)
{
    if (col < 0 || col >= g->cols || g->rows < 2) {
        return;
    }
    int n = g->rows;
    size_t rowb = (size_t)g->cols * UI_GRID_CELL;
    size_t mark = os_app_heap_mark(); /* work memory, given back at the end */
    int16_t *order = os_app_alloc_raw((size_t)n * sizeof(int16_t));
    bool *done = os_app_alloc_raw((size_t)n);
    char *spare = os_app_alloc_raw(rowb);
    if (!order || !done || !spare) {
        os_app_heap_release(mark);
        return;
    }
    memset(done, 0, (size_t)n);
    for (int i = 0; i < n; i++) { /* binary insertion: stable, rows equal keep their order */
        int lo = 0, hi = i;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (compare(g, order[mid], i, col, desc) <= 0) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        memmove(order + lo + 1, order + lo, (size_t)(i - lo) * sizeof(int16_t));
        order[lo] = (int16_t)i;
    }
    /* Follow the cycles of the order through one spare row. */
    int cur_to = -1;
    for (int i = 0; i < n; i++) {
        if (order[i] == g->cur_row) {
            cur_to = i;
        }
    }
    for (int start = 0; start < n; start++) {
        if (done[start] || order[start] == start) {
            done[start] = true;
            continue;
        }
        memcpy(spare, cell(g, start, 0), rowb);
        int i = start;
        for (;;) {
            done[i] = true;
            int from = order[i];
            if (from == start) {
                memcpy(cell(g, i, 0), spare, rowb);
                break;
            }
            memcpy(cell(g, i, 0), cell(g, from, 0), rowb);
            i = from;
        }
    }
    if (cur_to >= 0) {
        g->cur_row = (int16_t)cur_to;
    }
    os_app_heap_release(mark);
}

/* ---- Drawing ---- */

void ui_grid_draw_cell(void *ctx, int row, int col, ui_rect_t r, bool selected)
{
    (void)selected; /* a grid's current cell is its own, not the table's row */
    const ui_grid_t *g = ctx;
    bool cur = row == g->cur_row && col == g->cur_col;
    ui_color_t fg = ui_role(cur ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (cur) {
        ui_fb_fill_rect(r.x + 1, r.y, r.w - 1, r.h - 1, ui_role(UI_ROLE_SELECT_BG));
    }
    const char *s = cell(g, row, col);
    const ui_font_t *fn = &ui_font_std;
    int ty = ui_text_center_y(fn, r.y, r.h - 1);
    double v;
    int room = r.w - 5;
    if (*s && as_number(s, &v) && ui_text_width(fn, s) <= room) {
        ui_text_draw(fn, r.x + r.w - 3 - ui_text_width(fn, s), ty, s, fg);
    } else {
        ui_text_draw_trunc(fn, r.x + 3, ty, s, room, fg);
    }
    ui_color_t line = ui_role(UI_ROLE_FRAME);
    ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, line);
    if (col > 0) {
        ui_draw_dotted_vline(r.x, r.y, r.h, line);
    }
}

/* ---- Moving and editing ---- */

void ui_grid_set_cursor(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, int row, int col)
{
    if (!inside(g, row, col)) {
        row = col = -1;
    }
    g->cur_row = (int16_t)row;
    g->cur_col = (int16_t)col;
    if (row >= 0) {
        ui_table_show_row(w, row);
    }
    ui_form_draw_widget(f, w->id);
    ui_form_sync_scrollbars(f);
}

/* The next cell one can type into after (row, col), across then down: Tab. */
static bool next_open(const ui_grid_t *g, int *row, int *col)
{
    int r = *row, c = *col;
    for (int k = 0; k < g->rows * g->cols; k++) {
        if (++c >= g->cols) {
            c = 0;
            if (++r >= g->rows) {
                return false;
            }
        }
        if (!(g->locked & (1u << c))) {
            *row = r;
            *col = c;
            return true;
        }
    }
    return false;
}

enum { EDIT_FIELD = 1 };

/* Edits the current cell in place; `first` (0: none) replaces its text. Returns true if its text
 * changed. */
static bool edit(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, uint32_t first)
{
    int row = g->cur_row, col = g->cur_col;
    ui_table_show_row(w, row);
    ui_form_draw_widget(f, w->id);
    ui_rect_t r = ui_table_cell_rect(w, row, col);
    if (r.w <= 0) {
        return false;
    }
    char buf[UI_GRID_CELL], was[UI_GRID_CELL];
    snprintf(was, sizeof(was), "%s", cell(g, row, col));
    snprintf(buf, sizeof(buf), "%s", first ? "" : was);
    if (first) {
        buf[utf8_encode(first, buf)] = '\0';
    }
    ui_field_t field = {.buf = buf, .cap = sizeof(buf), .editable = true};
    field.len = (uint16_t)strlen(buf);
    field.cursor = field.len;
    ui_widget_t fw[] = {{EDIT_FIELD, UI_FIELD, 0, {(int16_t)(r.x + 1), r.y, (int16_t)(r.w - 1),
                                                   (int16_t)(r.h - 1)}, NULL, NULL, 0, &field}};
    ui_form_t ef = {.widgets = fw, .count = 1, .track = -1};
    ui_fb_fill_rect(r.x + 1, r.y, r.w - 1, r.h - 1, ui_role(UI_ROLE_FORM_BG));
    ui_widget_draw(&ef, &fw[0], false);
    ui_fb_hline(r.x + 1, r.y + r.h - 2, r.w - 1, ui_role(UI_ROLE_FRAME));
    ui_form_set_focus(&ef, EDIT_FIELD);
    int move = 0; /* 1 down, 2 right */
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_CHAR && (e.key.code == '\n' || e.key.code == '\t')) {
            move = e.key.code == '\n' ? 1 : 2;
            break;
        }
        if (e.type == EVT_PEN_DOWN && !ui_rect_contains(&fw[0].r, e.pen.x, e.pen.y)) {
            ui_modal_pass_tap(&e); /* the tap goes on to whatever it was on */
            break;
        }
        ui_form_handle(&ef, &e);
    }
    ui_form_closed(&ef);
    ui_modal_over();
    ui_grid_set(g, row, col, buf);
    bool changed = strcmp(was, cell(g, row, col)) != 0;
    int nr = row, nc = col;
    if (move == 1 && row + 1 < g->rows) {
        nr = row + 1;
    } else if (move == 2) {
        next_open(g, &nr, &nc);
    }
    ui_grid_set_cursor(f, w, g, nr, nc);
    return changed;
}

int ui_grid_tap(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, int row, int col, int *changed_row,
                int *changed_col)
{
    if (!inside(g, row, col)) {
        return UI_GRID_NOTHING;
    }
    if (row != g->cur_row || col != g->cur_col || (g->locked & (1u << col))) {
        ui_grid_set_cursor(f, w, g, row, col);
        return UI_GRID_MOVED;
    }
    *changed_row = row;
    *changed_col = col;
    return edit(f, w, g, 0) ? UI_GRID_CHANGED : UI_GRID_NOTHING;
}

int ui_grid_char(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, uint32_t ch, int *changed_row,
                 int *changed_col)
{
    int row = g->cur_row, col = g->cur_col;
    if (!inside(g, row, col)) {
        return UI_GRID_NOTHING;
    }
    if (ch == '\n' || ch == '\t') {
        int nr = row, nc = col;
        if (ch == '\n' && row + 1 < g->rows) {
            nr = row + 1;
        } else if (ch == '\t') {
            next_open(g, &nr, &nc);
        }
        ui_grid_set_cursor(f, w, g, nr, nc);
        return UI_GRID_MOVED;
    }
    if (ch == '\b') { /* Backspace on a cell empties it */
        if ((g->locked & (1u << col)) || !*cell(g, row, col)) {
            return UI_GRID_NOTHING;
        }
        cell(g, row, col)[0] = '\0';
        ui_form_draw_widget(f, w->id);
        *changed_row = row;
        *changed_col = col;
        return UI_GRID_CHANGED;
    }
    if (ch < ' ' || (g->locked & (1u << col))) {
        return UI_GRID_NOTHING;
    }
    *changed_row = row;
    *changed_col = col;
    return edit(f, w, g, ch) ? UI_GRID_CHANGED : UI_GRID_NOTHING;
}
