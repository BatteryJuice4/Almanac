/*
 * vt.h — a VT100/xterm-style terminal emulator (docs/terminal.md): bytes from a connection
 * go in through vt_write(); the screen is a grid of cells the app draws; keys go out
 * through vt_key(). No UI or HAL code (tests/unit/test_vt.c).
 *
 * The caller gives one block of memory (vt_mem_size()) sized for the largest grid it will
 * use, so changing the width later (vt_resize) never allocates.
 */
#ifndef PDA_OS_VT_H
#define PDA_OS_VT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Cell attributes */
#define VT_A_BOLD    0x01u
#define VT_A_UNDER   0x02u
#define VT_A_REVERSE 0x04u
#define VT_A_DIM     0x08u /* SGR 2, faint: dotted underline (blue in colour) */

/* Colours: a nibble each for foreground (low) and background (high); 0-7 the ANSI colours
 * (black, red, green, yellow, blue, magenta, cyan, white), VT_C_DEFAULT the theme's. */
#define VT_C_DEFAULT     8u
#define VT_COLOR(fg, bg) ((uint8_t)((fg) | ((bg) << 4)))
#define VT_FG(c)         ((c) & 0x0Fu)
#define VT_BG(c)         ((c) >> 4)

/* Cell characters 0x20-0x7E are ASCII and 0xA0 on Unicode code points (the BMP; wide
 * characters show as '?'). 0x80-0x9F, never printed as C1 controls, are the cell's own
 * shapes. Line drawing: VT_CH_LINE | the arms that reach the cell's edges (up, down,
 * left, right); blocks: VT_CH_FULL ... VT_CH_SHADE. */
#define VT_CH_LINE  0x80u
#define VT_LINE_U   0x01u
#define VT_LINE_D   0x02u
#define VT_LINE_L   0x04u
#define VT_LINE_R   0x08u
#define VT_CH_FULL  0x90u
#define VT_CH_UPPER 0x91u
#define VT_CH_LOWER 0x92u
#define VT_CH_SHADE 0x93u

typedef struct {
    uint16_t ch;
    uint8_t attr, color;
} vt_cell_t;

/* Keys for vt_key() besides characters: in Unicode's private use area, so every
 * character (Latin, Greek, Cyrillic...) is a key too. */
enum {
    VT_KEY_UP = 0xF700,
    VT_KEY_DOWN,
    VT_KEY_RIGHT,
    VT_KEY_LEFT,
    VT_KEY_HOME,
    VT_KEY_END,
    VT_KEY_PGUP,
    VT_KEY_PGDN,
    VT_KEY_INSERT,
    VT_KEY_DELETE,
};

typedef struct {
    int x, y;
    uint8_t attr, color;
    bool g0_lines, origin, wrap_next;
} vt_saved_t;

typedef struct vt {
    /* Sizes */
    int cols, rows;         /* now */
    int max_cols, max_rows; /* what the memory was sized for */
    /* Grids (max_cols wide each row): the main screen, the alternate one */
    vt_cell_t *main, *alt, *scr; /* scr: the one showing */
    bool on_alt;
    /* Scrollback: a ring of sb_cap lines, max_cols wide; sb_count kept */
    vt_cell_t *sb;
    int sb_cap, sb_count, sb_head; /* sb_head: where the next line goes */
    uint32_t sb_total;             /* lines ever added (the app keeps its view still) */
    uint8_t *tabs;                 /* max_cols flags */
    uint8_t *dirty;                /* max_rows flags: rows to redraw */
    bool all_dirty;
    /* Cursor and state */
    int x, y;
    bool wrap_next; /* the last column was written: wrap before the next character */
    uint8_t attr, color;
    int top, bot; /* scroll region, inclusive rows */
    bool origin, autowrap, insert, cursor_on, app_keys, g0_lines;
    vt_saved_t saved, saved_alt;
    /* Parser */
    uint8_t state;
    uint8_t priv; /* '?' or '>' before CSI parameters, else 0 */
    uint8_t inter;
    int params[16], nparams;
    uint32_t utf, utf_left;
    char osc[48];
    int osc_n;
    /* Things for the app */
    char title[48]; /* set by OSC 0 / 2 */
    bool title_changed;
    int bells;
    void (*reply)(void *ctx, const char *s, int n); /* answers to DSR / DA */
    void *reply_ctx;
} vt_t;

/* Bytes needed for a grid of up to max_cols x max_rows with sb_lines of scrollback. */
size_t vt_mem_size(int max_cols, int max_rows, int sb_lines);
/* Sets up vt in mem (vt_mem_size bytes, any alignment) at cols x rows (<= the maxima). */
void vt_init(vt_t *vt, void *mem, int max_cols, int max_rows, int sb_lines, int cols, int rows);
/* Back to the start: clears the screens, scrollback kept. */
void vt_reset(vt_t *vt);
/* A new size (<= the maxima): keeps the text (the bottom rows if it gets shorter). */
void vt_resize(vt_t *vt, int cols, int rows);
/* Feeds received bytes. */
void vt_write(vt_t *vt, const void *data, int n);
static inline void vt_puts(vt_t *vt, const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    vt_write(vt, s, n);
}
/* Clears the scrollback. */
void vt_clear_scrollback(vt_t *vt);

/* Row `row` of what shows when the view is `back` lines into the scrollback (0: the live
 * screen). cols cells are valid. */
const vt_cell_t *vt_line(const vt_t *vt, int row, int back);
/* The bytes a key sends (a character, or VT_KEY_*); returns their count (0: none). */
int vt_key(const vt_t *vt, int key, char out[8]);
/* Row `row` of the live screen as text (line drawing as + - |), without trailing spaces;
 * for tests and the console. */
void vt_row_text(const vt_t *vt, int row, char *out, int cap);

#endif
