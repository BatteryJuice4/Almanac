/*
 * grid.h — editable grids (2026-12-17, pda.h revision 55): a table whose cells are text the
 * toolkit keeps, drawn with lines between them, typed into in place.
 *
 * A grid is a UI_TABLE whose draw_cell is ui_grid_draw_cell and ctx the ui_grid_t. One cell is
 * the current one (drawn dark). A tap on a cell makes it current; a tap on the current one, or a
 * character written or typed while the grid was the last thing touched, edits it in place: a
 * one-line field over the cell (Edit menu, selection, undo, accents and word suggestions as in
 * any field). Return ends the edit and moves down, Tab moves right; a tap elsewhere ends it and
 * goes on to wherever it was. Locked columns are not typed into. Numbers are drawn at the right
 * of their cells. Column titles (ui_table_t.heads) sort the rows by the toolkit (numbers as
 * numbers, text ignoring case and accents).
 */
#ifndef PDA_UI_GRID_H
#define PDA_UI_GRID_H

#include <stdbool.h>
#include <stdint.h>

#include "ui/form.h"

#define UI_GRID_CELL      64   /* bytes a cell holds, with its NUL */
#define UI_GRID_MAX_CELLS 4096 /* max_rows x cols */
#define UI_GRID_MAX_COLS  16

typedef struct {
    int16_t rows, cols, max_rows;
    int16_t cur_row, cur_col; /* the current cell; -1: none */
    uint16_t locked;          /* bit c: column c is not typed into */
    char *cells;              /* max_rows x cols x UI_GRID_CELL, the caller's */
} ui_grid_t;

/* Bytes of cells for max_rows x cols. */
static inline int ui_grid_bytes(int max_rows, int cols)
{
    return max_rows * cols * UI_GRID_CELL;
}

/* Sets it up empty over `cells` (ui_grid_bytes); false if the sizes are out of range. */
bool ui_grid_init(ui_grid_t *g, char *cells, int rows, int cols, int max_rows);
/* The cell's text ("" outside the grid); set copies at most UI_GRID_CELL - 1 bytes, whole
 * characters, one line. */
const char *ui_grid_get(const ui_grid_t *g, int row, int col);
bool ui_grid_set(ui_grid_t *g, int row, int col, const char *text);
/* Rows: a new count (new rows empty), a row put in before `row` (moving the rest down), one
 * taken out. False when out of range or full. */
bool ui_grid_set_rows(ui_grid_t *g, int rows);
bool ui_grid_insert_row(ui_grid_t *g, int row);
bool ui_grid_delete_row(ui_grid_t *g, int row);
/* Sorts the rows by column `col`; the current cell follows its row. */
void ui_grid_sort(ui_grid_t *g, int col, bool desc);

/* The table's draw_cell (ctx = the grid). */
void ui_grid_draw_cell(void *ctx, int row, int col, ui_rect_t r, bool selected);

/* What the app hears of (ui_grid_tap / ui_grid_char). */
enum { UI_GRID_NOTHING = 0, UI_GRID_MOVED = 1, UI_GRID_CHANGED = 2 };
/* A tap on cell (row, col) of grid widget w (its EVT_TBL_SELECT): makes it current, or edits
 * the current one. *changed_row / *changed_col get the cell typed into for UI_GRID_CHANGED. */
int ui_grid_tap(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, int row, int col, int *changed_row,
                int *changed_col);
/* A character (EVT_CHAR) while the grid has a current cell: starts editing it with that
 * character in place of its text; Return and Tab only move. */
int ui_grid_char(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, uint32_t ch, int *changed_row,
                 int *changed_col);
/* Moves the current cell (scrolling it into sight) and draws the grid again. */
void ui_grid_set_cursor(ui_form_t *f, ui_widget_t *w, ui_grid_t *g, int row, int col);

#endif
