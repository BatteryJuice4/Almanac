/*
 * reader — Reader: books from the card's PDA/books/, a page at a time, with bookmarks:
 * text (.txt), Markdown (.md), EPUB (.epub) and web pages (.htm, .html, .xhtml). EPUB and
 * HTML books are turned into text once, the first time they are opened (reader_book.h:
 * PDA/books/.cache/), and then read like a .txt book, with a Chapters list.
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
 *
 * Read Aloud (Book menu) reads from the page shown on, a sentence or so at a time, through
 * os/speech.h, turning the pages as the voice reaches them; turning a page by hand goes on
 * from there. The voice ("reader.voice", else the user's language) and the speed
 * ("speech.speed") are chosen under Options. The voice's memory comes from the app heap
 * after Reader's own and goes back when the book is closed.
 */
#include "apps/reader/reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/reader/reader_book.h"
#include "apps/reader/reader_text.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/jreading.h"
#include "os/json.h"
#include "os/open.h"
#include "os/readtext.h"
#include "os/speech.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"
#include "pda.h"

#define BOOK_DIR   "/sd/PDA/books"
#define MARK_DIR   BOOK_DIR "/bookmarks"
#define CACHE_DIR  BOOK_DIR "/.cache" /* EPUB / HTML books as text (reader_book.h) */
#define TOC_DIR    CACHE_DIR "/toc"
#define MAX_BOOKS  256
#define MAX_MARKS  20
#define PCT_ASK    -2
#define MARK_NAME  28
#define WIN        3072 /* bytes read for a page */
#define BACK_WIN   2048 /* bytes looked at before a page to find the previous one */
#define MAX_LINES  24
#define TEXT_Y     18
#define TEXT_H     (200 + ui_app_height() - UI_DESIGN_H) /* the page widget's (anchored) */
#define TEXT_X     4
#define TEXT_W     (232 + ui_app_width() - UI_DESIGN_W)

enum { CMD_MARK = 1, CMD_CLEAR_MARKS, CMD_START, CMD_SIZE, CMD_ABOUT, CMD_SPEAK, CMD_VOICE, CMD_SPEED, CMD_PREFS };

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
                                             {CMD_VOICE, "Reading Voice...", 0},
                                             {CMD_SPEED, "Reading Speed...", 0},
                                             {CMD_PREFS, "Preferences...", 0},
                                             {CMD_ABOUT, "About Reader", 0}};
static const ui_menu_t s_list_menus[] = {{"Options", s_opt_items, 5}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 1};

enum { ID_PAGE = 1, ID_DONE, ID_MARKS, ID_POS, ID_CHAPTERS };

static void page_draw(ui_widget_t *w);
static bool page_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_page = {page_draw, page_handle};
static ui_list_t s_mark_list;
static ui_list_t s_ch_list;

static const ui_widget_t s_read_w0[] = {
    {ID_PAGE, UI_GADGET, UI_F_HOLD, {0, TEXT_Y, 240, 200}, NULL, NULL, 0, &s_page, UI_A_WIDE | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 221, 44, 17}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_MARKS, UI_POPUP, 0, {56, 222, 110, 16}, "Bookmarks", NULL, 0, &s_mark_list, UI_A_BOTTOM},
    {ID_POS, UI_LABEL, UI_F_RIGHT, {170, 223, 66, 16}, NULL, NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_CHAPTERS, UI_POPUP, UI_F_HIDDEN, {52, 222, 76, 16}, "Chapters", NULL, 0, &s_ch_list, UI_A_BOTTOM},
};
/* With chapters the bookmarks popup moves over and says less, and the place narrows */
static const ui_rect_t s_marks_r = {56, 222, 110, 16}, s_marks_ch_r = {130, 222, 62, 16};
static const ui_rect_t s_pos_r = {170, 223, 66, 16}, s_pos_ch_r = {194, 223, 42, 16};

/* Not const: Read Aloud says Stop Reading while it reads. */
static ui_menu_item_t s_read_rec[] = {{CMD_MARK, "Add Bookmark...", 'B'},
                                      {CMD_CLEAR_MARKS, "Delete Bookmarks...", 0},
                                      {CMD_START, "Go to Start", 'G'},
                                      {CMD_SPEAK, "Read Aloud", 'R'}};
#define SPEAK_ITEM 3
static const ui_menu_t s_read_menus[] = {{"Book", s_read_rec, 4}, {"Options", s_opt_items, 5}};
static const ui_menubar_t s_read_menubar = {s_read_menus, 2};

static ui_form_t s_list_form = {.title = "Reader",
                                .count = 2,
                                .menu = &s_list_menubar,
                                .draw = list_draw};
static ui_form_t s_read_form = {.count = 5, .menu = &s_read_menubar, .kfocus = ID_MARKS,
                                 .kgen = UI_KEYS_STAY};

/* ---- State (app heap) ------------------------------------------------------------------ */

typedef struct {
    char name[HAL_FS_NAME_MAX];
    char title[RB_TITLE]; /* an EPUB's own title, once converted; else "" */
    uint32_t size;
    int8_t pct; /* where it was left, -1 = never opened, PCT_ASK = not looked up yet */
} book_t;

typedef struct {
    uint32_t at;
    char name[MARK_NAME];
} mark_t;

typedef struct {
    ui_widget_t list_w[2], read_w[5];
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
    char path[HAL_FS_PATH_MAX]; /* the text read: the book, or its converted copy */
    rb_toc_t toc;               /* chapters (EPUB / HTML) */
    const char *ch_items[RB_MAX_CH];
    char toc_buf[RB_TOC_FILE_MAX];
    char buf[WIN + 1]; /* text window */
    uint32_t buf_at;   /* file offset of buf[0] */
    int buf_n;
    rt_line_t lines[MAX_LINES];
    int nlines;
    bool bold_end; /* the last line drawn was a heading */
    bool emphasis; /* *italic* and **bold** marks read: Markdown and converted books */
    bool speaking;     /* Read Aloud is on */
    uint32_t speak_at; /* where the next part to be queued starts */
    char said[SPEECH_PART + 8]; /* a part as read from the book */
    uint32_t hl_at;    /* the word heard: its place in the book */
    uint16_t hl_len;   /* and length (0: none) */
    jr_t *jr;          /* the Japanese dictionary kept open (keep_dic) */
    size_t jr_mark;    /* the app heap before it */
    int wk_at, wk_len; /* the word the keys are on (in buf; wk_len 0: none) */
    bool wk_ctl;       /* a phone's keys went past the words to the controls (Back: the words) */
} rd_t;

static rd_t *s;
static ui_form_t *s_form;

static const ui_font_t *text_font(void)
{
    return cfg_get_bool("reader.small", false) ? &ui_font_small : ui_font_body();
}

static const ui_font_t *head_font(void)
{
    if (cfg_get_bool("reader.small", false)) {
        return &ui_font_small;
    }
    return ui_text_large() ? &ui_font_large : &ui_font_bold; /* no bold large: headings large */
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

/* Where an EPUB / HTML book's text and contents go. */
static void cache_paths(const char *name, char *text, char *toc)
{
    snprintf(text, HAL_FS_PATH_MAX, CACHE_DIR "/%s", name);
    snprintf(toc, HAL_FS_PATH_MAX, TOC_DIR "/%s", name);
}

/* Reads WIN bytes from `at` into the window. */
static bool read_window(uint32_t at)
{
    int fd = hal_fs_open(s->path, HAL_FS_READ);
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
    char c = 0;
    int fd = hal_fs_open(s->path, HAL_FS_READ);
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
    int em = s->emphasis ? 0 : RT_PLAIN; /* a page starting inside a paragraph starts plain */
    rt_line_t l;
    while (s->nlines < want && rt_line_marks(text_font(), head_font(), s->buf, s->buf_n, pos,
                                             para, bold, em, more, TEXT_W, &l)) {
        s->lines[s->nlines++] = l;
        para = l.next > 0 && s->buf[l.next - 1] == '\n';
        bold = l.bold;
        em = l.emph_next;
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
    int em = s->emphasis ? 0 : RT_PLAIN;
    rt_line_t l;
    while (pos < n && rt_line_marks(text_font(), head_font(), s->buf, n, pos, para, bold, em,
                                    false, TEXT_W, &l)) {
        ring[count++ % want] = from + (uint32_t)pos;
        para = s->buf[l.next - 1] == '\n';
        bold = l.bold;
        em = l.emph_next;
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

/* Line i of the page, with the word heard shown selected if it is on it. */
static void page_line(int i, int y)
{
    const rt_line_t *l = &s->lines[i];
    const ui_font_t *f = l->bold ? head_font() : text_font();
    rt_draw(f, head_font(), TEXT_X, y, s->buf, l, ui_role(UI_ROLE_TEXT));
    int x0, x1;
    int from = (int)(s->hl_at - s->buf_at);
    if (s->hl_len && s->hl_at >= s->buf_at &&
        rt_span(f, head_font(), s->buf, l, from, from + s->hl_len, &x0, &x1)) {
        /* the word in the selection's colours */
        ui_color_t text = ui_role(UI_ROLE_TEXT), fg = ui_role(UI_ROLE_SELECT_TEXT),
                   bg = ui_role(UI_ROLE_SELECT_BG);
        int h = text_font()->line_height;
        for (int py = y; py < y + h; py++) {
            for (int px = TEXT_X + x0 - 1; px < TEXT_X + x1 + 1; px++) {
                ui_fb_set_pixel(px, py, ui_fb_get_pixel(px, py) == text ? fg : bg);
            }
        }
    }
}

/* The lines holding bytes [at, at + len) of the book redrawn (the word heard came or went). */
static void page_redraw_span(uint32_t at, int len)
{
    ui_widget_t *w = ui_form_get(&s_read_form, ID_PAGE);
    if (!w || len <= 0 || s_form != &s_read_form) {
        return;
    }
    int lh = text_font()->line_height;
    for (int i = 0; i < s->nlines; i++) {
        uint32_t a = s->buf_at + (uint32_t)s->lines[i].start;
        uint32_t b = s->buf_at + (uint32_t)s->lines[i].next;
        if (at < b && at + (uint32_t)len > a) {
            int y = TEXT_Y + 2 + i * lh;
            ui_fb_fill_rect(w->r.x, y, w->r.w, lh, ui_role(UI_ROLE_FORM_BG));
            page_line(i, y);
        }
    }
}

/* The word heard moved: its old and new lines drawn again. */
static void set_heard(uint32_t at, int len)
{
    uint32_t old_at = s->hl_at;
    int old_len = s->hl_len;
    s->hl_at = at;
    s->hl_len = (uint16_t)len;
    page_redraw_span(old_at, old_len);
    page_redraw_span(at, len);
}

static void page_draw(ui_widget_t *w)
{
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, ui_role(UI_ROLE_FORM_BG));
    const ui_font_t *f = text_font();
    int y = TEXT_Y + 2;
    for (int i = 0; i < s->nlines; i++) {
        page_line(i, y);
        y += f->line_height;
    }
    if (s->nlines == 0) {
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              s->size ? "Couldn't open the book." : "This book is empty.",
                              ui_role(UI_ROLE_TEXT));
    }
    ui_fb_hline(0, TEXT_Y + TEXT_H, ui_app_width(), ui_role(UI_ROLE_FRAME));
}

static void show_page(uint32_t at)
{
    if (s->wk_len) { /* the keys' word stays with its page */
        s->wk_len = 0;
        s->hl_len = s->speaking ? s->hl_len : 0;
    }
    s->wk_ctl = false; /* a new page: the keys on its words */
    layout(at);
    set_pos_label();
    if (s_form == &s_read_form) {
        ui_form_draw_widget(&s_read_form, ID_PAGE);
        ui_form_draw_widget(&s_read_form, ID_POS);
    }
}

/* ---- Read Aloud ------------------------------------------------------------------------ */

static void show_busy(const char *msg);

/* Queues parts from speak_at until the voice has a few to go on with. */
static void speak_more(void)
{
    while (s->speaking && speech_queued() < 3 && s->speak_at < s->size) {
        int fd = hal_fs_open(s->path, HAL_FS_READ);
        int n = -1;
        if (fd >= 0) {
            if (hal_fs_seek(fd, s->speak_at) == (int32_t)s->speak_at) {
                n = hal_fs_read(fd, s->said, SPEECH_PART + 4);
            }
            hal_fs_close(fd);
        }
        if (n <= 0) {
            s->speak_at = s->size;
            break;
        }
        bool last = s->speak_at + (uint32_t)n >= s->size;
        int len = readtext_part_end(s->said, n, last);
        uint32_t at = s->speak_at;
        s->speak_at += (uint32_t)len;
        if (readtext_part_words(s->said, len) && !speech_say(s->said, len, at)) {
            s->speak_at = at; /* full after all: later */
            break;
        }
    }
}

static void speak_label(void)
{
    s_read_rec[SPEAK_ITEM].label = s->speaking ? "Stop Reading" : "Read Aloud";
}

static void speak_stop(void)
{
    if (s->speaking) {
        s->speaking = false;
        speech_stop();
        speak_label();
        set_heard(0, 0);
    }
}

static void drop_dic(void);
static void word_show(int at, int len);

static void speak_start(void)
{
    const char *voice = readtext_voice();
    int err = voice ? SPEECH_OK : SPEECH_NO_VOICE;
    if (voice && (!speech_is_open() || speech_is_aside())) {
        show_busy("Loading voice...");
        drop_dic(); /* its memory for the voice (keep_dic) */
        if (s->wk_len) {
            word_show(0, 0); /* the words heard are shown instead */
        }
        err = speech_open(voice);
        ui_form_draw(&s_read_form);
    }
    if (err != SPEECH_OK) {
        ui_alert(UI_ALERT_ERROR, "Read Aloud", speech_err_text(err), "OK");
        return;
    }
    speech_set_speed(cfg_get_int("speech.speed", 100));
    speech_words(true); /* the word heard is shown */
    s->speaking = true;
    s->speak_at = s->at;
    speak_label();
    speak_more();
    if (!speech_busy()) {
        speak_stop(); /* nothing left to read */
    }
}

/* The page was turned by hand: read on from it. */
static void speak_from_page(void)
{
    if (s->speaking) {
        speech_stop();
        s->hl_len = 0; /* the page is drawn again anyway */
        s->speak_at = s->at;
        speak_more();
    }
}

/* The voice's news: the part heard now (turning to its page), the end, a stop. */
static void speak_event(const evt_t *e)
{
    if (!s->speaking) {
        return;
    }
    if (e->ctl.id == SPEECH_EV_WORD) {
        uint32_t tag;
        int at, len;
        if (speech_word(&tag, &at, &len)) {
            uint32_t w = tag + (uint32_t)at;
            if (s_form == &s_read_form && w >= s->end && s->end < s->size) {
                s->hl_at = w; /* on a later page: turn to it, the word shown */
                s->hl_len = (uint16_t)len;
                while (w >= s->end && s->end < s->size) {
                    show_page(s->end);
                }
            } else {
                set_heard(w, len);
            }
        }
    } else if (e->ctl.id == SPEECH_EV_NOW) {
        uint32_t at = (uint32_t)e->ctl.value;
        while (s_form == &s_read_form && at >= s->end && s->end < s->size) {
            show_page(s->end);
        }
        speak_more();
    } else if (e->ctl.id == SPEECH_EV_DONE) {
        speak_more();
        if (!speech_busy()) {
            speak_stop(); /* the end of the book */
        }
    } else {
        s->speaking = false; /* the sound went elsewhere, or an alarm took it */
        speak_label();
        set_heard(0, 0);
    }
}

static void choose_voice(void)
{
    const char *have[SPEECH_VOICES], *names[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES), sel = 0;
    if (!n) {
        ui_alert(UI_ALERT_INFO, "Reading Voice",
                 "To have books read aloud, copy a voice to PDA/voices on the SD card. The help has the details.",
                 "OK");
        return;
    }
    const char *now = readtext_voice();
    for (int i = 0; i < n; i++) {
        names[i] = speech_voice_name(have[i]);
        if (now && !strcmp(have[i], now)) {
            sel = i;
        }
    }
    int pick = ui_choose("Reading Voice", names, n, sel);
    if (pick >= 0 && pick != sel) {
        bool was = s->speaking;
        speak_stop();
        speech_close();
        cfg_set_str("reader.voice", have[pick]);
        cfg_save();
        if (was && s_form == &s_read_form) {
            speak_start();
        }
    }
}

static void choose_speed(void)
{
    static const char *const names[] = {"Slow", "Normal", "Fast", "Very Fast"};
    static const int pct[] = {75, 100, 130, 160};
    int now = cfg_get_int("speech.speed", 100), sel = 1;
    for (int i = 0; i < 4; i++) {
        if (pct[i] == now) {
            sel = i;
        }
    }
    int pick = ui_choose("Reading Speed", names, 4, sel);
    if (pick >= 0) {
        cfg_set_int("speech.speed", pct[pick]);
        cfg_save();
        speech_set_speed(pct[pick]);
        if (s->speaking) {
            speak_from_page(); /* from this page at the new speed */
        }
    }
}

static void next_page(void)
{
    if (s->end < s->size) {
        show_page(s->end);
        speak_from_page();
    }
}

static void prev_page(void)
{
    if (s->at > 0) {
        show_page(prev_start(s->at));
        speak_from_page();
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

/* ---- Holding the pen on the page (2026-12-31) -------------------------------------------- */

/* The byte of the book's buffer drawn at (x, y), or -1. */
static int page_byte_at(int x, int y)
{
    int lh = text_font()->line_height, i = (y - (TEXT_Y + 2)) / lh;
    if (y < TEXT_Y + 2 || i < 0 || i >= s->nlines) {
        return -1;
    }
    const rt_line_t *l = &s->lines[i];
    const ui_font_t *f = l->bold ? head_font() : text_font();
    for (int b = l->start; b < l->start + l->len;) {
        int n = 1;
        while (b + n < l->start + l->len && ((unsigned char)s->buf[b + n] & 0xC0) == 0x80) {
            n++;
        }
        int x0, x1;
        if (rt_span(f, head_font(), s->buf, l, b, b + n, &x0, &x1) && x >= TEXT_X + x0 - 1 && x < TEXT_X + x1 + 1) {
            return b;
        }
        b += n;
    }
    return -1;
}

/* The Japanese dictionary, kept open from the first reading asked for until the book closes,
 * Read Aloud starts or Reader stops: the next readings read the card less (os/jreading.h). It is
 * the app heap's last lasting block, so drop_dic can give it back: never kept while a voice is
 * in the app's memory (speech_close releases to a mark taken before it). */
static jr_t *keep_dic(void)
{
    if (s->jr || (speech_is_open() && !speech_is_aside())) {
        return s->jr;
    }
    size_t mark = os_app_heap_mark();
    size_t size = jr_size(os_app_heap_free());
    void *mem = size ? os_app_alloc_raw(size) : NULL;
    if (!mem || jr_open(&s->jr, mem, size) != JR_OK) {
        s->jr = NULL;
        os_app_heap_release(mark);
        return NULL;
    }
    s->jr_mark = mark;
    return s->jr;
}

static void drop_dic(void)
{
    if (s && s->jr) {
        jr_close(s->jr);
        s->jr = NULL;
        os_app_heap_release(s->jr_mark);
    }
}

/* A Japanese word's reading, and its dictionary form if it differs (Japanese read aloud's
 * dictionary: os/jreading.h). */
static void show_reading(int at)
{
    jr_t *dic = keep_dic(); /* (before the mark: it outlasts this) */
    size_t mark = os_app_heap_mark();
    jr_word_t *w = os_app_alloc_raw(sizeof(*w));
    if (!w) {
        return;
    }
    int r = jr_lookup(dic, s->buf, s->buf_n, at, w);
    if (r == JR_NO_DIC) {
        os_app_heap_release(mark);
        ui_alert(UI_ALERT_INFO, tr("Word Reading"),
                 tr("To see readings, add the Japanese voice to the SD card. On a computer, use Almanac Desktop: File > Voices on Card."),
                 tr("OK"));
        return;
    }
    if (r != JR_OK) {
        os_app_heap_release(mark);
        ui_alert(UI_ALERT_INFO, tr("Word Reading"), tr("No reading found for this word."), tr("OK"));
        return;
    }
    char msg[400];
    int n = snprintf(msg, sizeof(msg), "%s", w->surface);
    if (w->reading[0]) {
        n += snprintf(msg + n, sizeof(msg) - (size_t)n, " (%s)", w->reading);
    }
    if (w->base[0]) {
        char form[200];
        snprintf(form, sizeof(form), w->base_reading[0] ? "%s (%s)" : "%s%s", w->base, w->base_reading);
        n += snprintf(msg + n, sizeof(msg) - (size_t)n, "\n");
        snprintf(msg + n, sizeof(msg) - (size_t)n, tr("Dictionary form: %s"), form);
    }
    /* Send To (2026-12-31): the word on the first line and its reading on the second, so Flashcards
     * makes a card of it (its front and back); the dictionary form when the page's is inflected. */
    char card[200];
    if (w->base[0]) {
        snprintf(card, sizeof(card), "%s\n%s", w->base, w->base_reading[0] ? w->base_reading : w->reading);
    } else {
        snprintf(card, sizeof(card), "%s\n%s", w->surface, w->reading);
    }
    set_heard(w->at + s->buf_at, w->len); /* the word shown selected while the reading shows */
    os_app_heap_release(mark);            /* (msg and card have it all) */
    if (ui_alert(UI_ALERT_INFO, tr("Word Reading"), msg, "OK|Send To...") == 1) {
        open_share(card); /* the app chosen starts once Reader stops */
    }
    set_heard(0, 0);
}

/* The page held: Copy Text and Select Text... (ui_text_hold_menu) for the page, and on a
 * Japanese word its reading first. */
static void page_hold_at(int at)
{
    if (s->nlines == 0) {
        return;
    }
    size_t mark = os_app_heap_mark();
    int from = s->lines[0].start, to = s->lines[s->nlines - 1].next;
    char *t = os_app_alloc_raw((size_t)(to - from) + 1);
    if (t) {
        memcpy(t, s->buf + from, (size_t)(to - from));
        t[to - from] = '\0';
        const char *more[1] = {tr("Show Reading...")};
        bool ja = at >= 0 && jr_near_kanji(s->buf, s->buf_n, at);
        if (ui_text_hold_menu_more(t, more, ja ? 1 : 0) == 0) {
            show_reading(at);
        }
    }
    os_app_heap_release(mark);
    if (s->wk_len) { /* the keys' word shown again (Show Reading's selection went) */
        set_heard(s->buf_at + (uint32_t)s->wk_at, s->wk_len);
    }
}

static void page_hold(void)
{
    int x, y;
    ui_form_hold_point(&x, &y);
    page_hold_at(page_byte_at(x, y));
}

/* ---- Words with the keys (2026-12-31) --------------------------------------------------
 * Off unless Reader's preferences turn it on ("reader.word_keys"), so stray presses don't
 * select anything: Left and Right then step through the page's words, shown selected, and OK
 * (or a keyboard's Return) opens the menu a hold would: Show Reading on a Japanese word. Past
 * the page's first or last word the arrow is the form's again (Done, Bookmarks): on a phone,
 * whose keys always ring a control, until Back or another page brings them back. Japanese has
 * no spaces: a run of kanji, of hiragana or of katakana counts as a word (Show Reading finds
 * the dictionary's). */
enum { WC_GAP, WC_WORD, WC_KANJI, WC_HIRA, WC_KATA };

static int word_class(unsigned c)
{
    if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || c == 0x3005) {
        return WC_KANJI; /* (々 too) */
    }
    if (c >= 0x3041 && c <= 0x309F) {
        return WC_HIRA;
    }
    if ((c >= 0x30A0 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF) || (c >= 0xFF66 && c <= 0xFF9D)) {
        return WC_KATA;
    }
    if (c <= ' ' || c == 0xA0 || (c < 0x80 && strchr("!\"#$%&()*+,-./:;<=>?@[\\]^_`{|}~", (int)c)) ||
        (c >= 0x3000 && c <= 0x303F) || (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0x2010 && c <= 0x2027 && c != 0x2019)) {
        return WC_GAP; /* spaces, punctuation, dashes, quotes (’ stays in "don’t") */
    }
    return WC_WORD;
}

static int class_at(int i, int *len)
{
    unsigned c = utf8_decode(s->buf + i, s->buf_n - i, len);
    if (*len <= 0) {
        *len = 1;
    }
    return word_class(c);
}

/* The page's first word at or after i. */
static bool word_after(int i, int *at, int *len)
{
    int end = s->lines[s->nlines - 1].next, n;
    while (i < end && class_at(i, &n) == WC_GAP) {
        i += n;
    }
    if (i >= end) {
        return false;
    }
    int k = class_at(i, &n), j = i + n, m;
    while (j < end && class_at(j, &m) == k) {
        j += m;
    }
    *at = i;
    *len = j - i;
    return true;
}

/* The page's last word ending at or before i. */
static bool word_before(int i, int *at, int *len)
{
    int start = s->lines[0].start, n;
    while (i > start && class_at(utf8_prev(s->buf, i), &n) == WC_GAP) {
        i = utf8_prev(s->buf, i);
    }
    if (i <= start) {
        return false;
    }
    int a = utf8_prev(s->buf, i), k = class_at(a, &n);
    while (a > start && class_at(utf8_prev(s->buf, a), &n) == k) {
        a = utf8_prev(s->buf, a);
    }
    *at = a;
    *len = i - a;
    return true;
}

static void word_show(int at, int len)
{
    s->wk_at = at;
    s->wk_len = len;
    set_heard(len ? s->buf_at + (uint32_t)at : 0, len);
}

/* A key for the words; false: not theirs. */
static bool word_key(const evt_t *e)
{
    if (!cfg_get_bool("reader.word_keys", false) || s->speaking || s->nlines == 0) {
        return false;
    }
    bool on = s->wk_len > 0;
    if (on && ((e->type == EVT_KEY_DOWN && e->key.code == KEY_OK) || (e->type == EVT_CHAR && e->key.code == '\n'))) {
        page_hold_at(s->wk_at);
        return true;
    }
    if (on && e->type == EVT_KEY_DOWN && e->key.code == KEY_BACK) {
        word_show(0, 0);
        return true;
    }
    bool phone = hal_keypad() == HAL_KEYPAD_PHONE;
    if (phone && s->wk_ctl) { /* on the controls */
        if (e->type == EVT_KEY_DOWN && e->key.code == KEY_BACK) {
            s->wk_ctl = false;
            return true;
        }
        return false;
    }
    if (e->type != EVT_KEY_DOWN || (e->key.code != KEY_LEFT && e->key.code != KEY_RIGHT)) {
        return false;
    }
    if (!phone && !on && s_read_form.kring && s_read_form.kfocus && s_read_form.kfocus != ID_PAGE) {
        return false; /* a keyboard's Tab put the keys on a control */
    }
    bool right = e->key.code == KEY_RIGHT;
    int at = 0, len = 0;
    bool found = on ? (right ? word_after(s->wk_at + s->wk_len, &at, &len) : word_before(s->wk_at, &at, &len))
                    : (right ? word_after(s->lines[0].start, &at, &len)
                             : word_before(s->lines[s->nlines - 1].next, &at, &len));
    if (!found) {
        if (on) {
            word_show(0, 0);
        }
        s->wk_ctl = phone;
        return false; /* past the page: the form's controls */
    }
    word_show(at, len);
    return true;
}

/* Settings ▸ App Settings ▸ Reader, and Options ▸ Preferences. */
static bool reader_prefs(void)
{
    enum { P_WORDS = 1, P_HINT, P_OK, P_CANCEL };
    static ui_widget_t w[] = {
        {P_WORDS, UI_CHECK, 0, {6, 24, 230, 16}, "Select words with the arrow keys", NULL, 0, NULL, UI_A_WIDE},
        {P_HINT, UI_LABEL, 0, {24, 42, 212, 60}, "Left and Right move between the words on the page. OK opens a menu for the word, with its reading if it's Japanese.",
         &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
        {P_OK, UI_BUTTON, 0, {6, 220, 40, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
        {P_CANCEL, UI_BUTTON, 0, {52, 220, 50, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    };
    static ui_form_t f = {.title = "Reader Preferences", .widgets = w, .count = 4};
    w[0].flags = cfg_get_bool("reader.word_keys", false) ? UI_F_ON : 0;
    f.track = -1;
    f.focus = 0;
    ui_form_draw(&f);
    bool changed = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == P_OK) {
            bool on = (w[0].flags & UI_F_ON) != 0;
            changed = on != cfg_get_bool("reader.word_keys", false);
            if (changed) {
                cfg_set_bool("reader.word_keys", on);
                cfg_save();
            }
            break;
        }
        if ((e.type == EVT_CTL_SELECT && e.ctl.id == P_CANCEL) ||
            (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
    if (s && s->wk_len && !cfg_get_bool("reader.word_keys", false)) {
        word_show(0, 0);
    }
    return changed;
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
    s->read_w[2].text = s->toc.nch ? "Marks" : "Bookmarks";
}

static int cmp_mark(const void *a, const void *b)
{
    uint32_t x = ((const mark_t *)a)->at, y = ((const mark_t *)b)->at;
    return x < y ? -1 : x > y;
}

static void add_mark(void)
{
    if (s->nmarks == MAX_MARKS) {
        ui_alert(UI_ALERT_INFO, "Reader", "Bookmark limit reached for this book.", "OK");
        return;
    }
    /* Suggest the first words of the page. */
    char name[MARK_NAME] = "";
    for (int i = 0; i < s->nlines && !name[0]; i++) {
        int k = 0;
        bool full = false;
        for (int b = s->lines[i].start; b < s->lines[i].start + s->lines[i].len && !full;) {
            int used;
            const char *a = rt_char(s->buf + b, s->lines[i].start + s->lines[i].len - b, &used);
            int al = (int)strlen(a);
            if (k + al > MARK_NAME - 1) {
                full = true; /* whole characters only */
                break;
            }
            memcpy(name + k, a, (size_t)al);
            k += al;
            b += used;
        }
        name[k] = '\0';
        if ((full || k == MARK_NAME - 1) && strrchr(name, ' ') && strrchr(name, ' ') > name + 8) {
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
                              (n > 3 && !strcasecmp(name + n - 3, ".md")) || rb_needs_text(name));
}

static int cmp_book(const void *a, const void *b)
{
    return ui_str_collate(((const book_t *)a)->name, ((const book_t *)b)->name);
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
            b->title[0] = '\0';
            b->pct = PCT_ASK;
            if (rb_needs_text(e.name)) { /* its title and its text's size, if converted */
                char text[HAL_FS_PATH_MAX], toc[HAL_FS_PATH_MAX];
                hal_fs_entry_t st;
                cache_paths(e.name, text, toc);
                if (rb_toc_title(toc, e.size, e.mtime, b->title, sizeof(b->title)) &&
                    hal_fs_stat(text, &st) == 0) {
                    b->size = st.size;
                } else {
                    b->title[0] = '\0';
                    b->size = 0; /* not converted yet: no place to show */
                }
            }
        }
    }
    hal_fs_dir_close(dh);
    qsort(s->books, (size_t)s->nbooks, sizeof(book_t), cmp_book);
}

/* How far a book was read: each has a file for it, so only those shown are looked up. */
static int book_pct(book_t *b)
{
    if (b->pct == PCT_ASK) {
        uint32_t at = load_state(b->name, NULL, NULL);
        if (at == UINT32_MAX || (!b->size && rb_needs_text(b->name))) {
            b->pct = -1;
        } else {
            at = at < b->size ? at : b->size;
            b->pct = b->size ? (int8_t)((uint64_t)at * 100 / b->size) : 100;
        }
    }
    return b->pct;
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row < 0 || row >= s->nbooks) {
        return;
    }
    book_t *b = &s->books[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    char name[HAL_FS_NAME_MAX], pct[8] = "";
    snprintf(name, sizeof(name), "%s", b->title[0] ? b->title : b->name);
    char *dot = b->title[0] ? NULL : strrchr(name, '.');
    if (dot) {
        *dot = '\0';
    }
    if (book_pct(b) >= 0) {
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
                              "Copy books (.epub, .txt, .md, .html)", ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 122, 240, 11), UI_A_WIDE | UI_A_VCENTER), "to PDA/books on the SD card.",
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

/* strncpy that always ends the string (GCC's -Wrestrict cannot tell that these fields of
 * *s never overlap, and warns about snprintf). */
static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    n = n < cap - 1 ? n : cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* A box over the list while a book is turned into text. */
static void show_busy(const char *msg)
{
    ui_rect_t r = ui_anchor_rect(ui_rect(30, 100, 180, 36), UI_A_WIDE | UI_A_VCENTER);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_FRAME));
    ui_draw_text_centered(&ui_font_bold, r, msg, ui_role(UI_ROLE_TEXT));
    ui_fb_flush();
}

/* Makes sure an EPUB / HTML book's text is there and up to date (converting it if not),
 * then points s->path at it and loads its chapters. False (after saying why) if not. */
static bool prepare_text(int i)
{
    char src[HAL_FS_PATH_MAX], toc[HAL_FS_PATH_MAX];
    hal_fs_entry_t st, tst;
    book_path(i, src, sizeof(src));
    cache_paths(s->books[i].name, s->path, toc);
    if (hal_fs_stat(src, &st) != 0) {
        return false;
    }
    if (rb_toc_load_buf(toc, &s->toc, st.size, st.mtime, s->toc_buf, sizeof(s->toc_buf)) &&
        hal_fs_stat(s->path, &tst) == 0) {
        return true;
    }
    show_busy("Opening book...");
    fs_mkdirs(TOC_DIR);
    size_t mark = os_app_heap_mark();
    void *work = os_app_alloc(RB_WORK_SIZE);
    int rc = work ? rb_convert(src, s->path, &s->toc, work, RB_WORK_SIZE) : RB_EWRITE;
    os_app_heap_release(mark);
    if (!work) {
        ui_alert(UI_ALERT_ERROR, "Reader", "Not enough memory to open this book.", "OK");
    } else if (rc != RB_OK) {
        char msg[160];
        snprintf(msg, sizeof(msg), tr("Couldn't open the book. %s"), tr(rb_error_text(rc)));
        ui_alert(UI_ALERT_ERROR, "Reader", msg, "OK");
    } else {
        rb_toc_save(toc, &s->toc, st.size, st.mtime);
        copy_str(s->books[i].title, sizeof(s->books[i].title), s->toc.title);
        return true;
    }
    ui_form_draw(&s_list_form);
    return false;
}

/* The chapter popup (shown only if the book has chapters), the current one selected. */
static void build_ch_list(void)
{
    bool any = s->toc.nch > 0;
    ui_widget_t *ch = &s->read_w[4], *marks = &s->read_w[2];
    ch->flags = any ? 0 : UI_F_HIDDEN;
    ch->text = "Chapters";
    ui_rect_t r = any ? s_marks_ch_r : s_marks_r, pr = any ? s_pos_ch_r : s_pos_r;
    bool laid = s_read_form.laid_w != 0; /* then rects are where the layout put them */
    marks->r = laid ? ui_anchor_rect(r, UI_A_BOTTOM) : r;
    s->read_w[3].r = laid ? ui_anchor_rect(pr, UI_A_BOTTOM | UI_A_RIGHT) : pr;
    marks->text = any ? "Marks" : "Bookmarks";
    for (int i = 0; i < s->toc.nch; i++) {
        s->ch_items[i] = s->toc.ch[i].name;
    }
    s_ch_list.items = s->ch_items;
    s_ch_list.count = (int16_t)s->toc.nch;
    s_ch_list.sel = -1;
    for (int i = 0; i < s->toc.nch && s->toc.ch[i].at <= s->at; i++) {
        s_ch_list.sel = (int16_t)i;
    }
}

static void open_book(int i)
{
    s->cur = i;
    hal_fs_entry_t st;
    memset(&s->toc, 0, sizeof(s->toc));
    size_t nl = strlen(s->books[i].name);
    s->emphasis = rb_needs_text(s->books[i].name) ||
                  (nl > 3 && !strcasecmp(s->books[i].name + nl - 3, ".md"));
    if (rb_needs_text(s->books[i].name)) {
        if (!prepare_text(i)) {
            s->cur = -1;
            return;
        }
    } else {
        book_path(i, s->path, sizeof(s->path));
    }
    s->size = hal_fs_stat(s->path, &st) == 0 ? st.size : s->books[i].size;
    s->books[i].size = s->size;
    s->buf_n = 0;
    s->buf_at = 0;
    uint32_t at = load_state(s->books[i].name, s->marks, &s->nmarks);
    if (at == UINT32_MAX || at >= s->size) {
        at = 0; /* new, or the file got shorter */
    }
    if (s->toc.title[0]) {
        copy_str(s->title, sizeof(s->title), s->toc.title);
    } else {
        copy_str(s->title, sizeof(s->title), s->books[i].name);
        char *dot = strrchr(s->title, '.');
        if (dot) {
            *dot = '\0';
        }
    }
    s_read_form.title = s->title;
    s_form = &s_read_form;
    layout(at);
    build_mark_list();
    build_ch_list();
    set_pos_label();
    ui_form_draw(&s_read_form);
}

static void close_book(void)
{
    speak_stop();
    speech_close(); /* the voice's memory back, before the list's */
    drop_dic();
    save_state();
    show_list();
}

/* ---- App ------------------------------------------------------------------------------- */

static char s_open[HAL_FS_NAME_MAX]; /* a book to open at start (Files) */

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
    ui_form_set_widgets(&s_list_form, s->list_w);
    ui_form_set_widgets(&s_read_form, s->read_w);
    s->read_w[3].text = s->pos;
    s->cur = -1;
    s_table.top = 0;
    scan_books();
    show_list();
    if (s_open[0]) { /* Files asked for this book */
        for (int i = 0; i < s->nbooks; i++) {
            if (!strcmp(s->books[i].name, s_open)) {
                open_book(i);
                break;
            }
        }
        s_open[0] = '\0';
    }
}

static bool reader_open_file(const char *path)
{
    char name[HAL_FS_NAME_MAX];
    if (!fs_in_dir(path, BOOK_DIR, name, sizeof(name)) || !is_book(name)) {
        return false;
    }
    snprintf(s_open, sizeof(s_open), "%s", name);
    return true;
}

static void reader_stop(void)
{
    if (s && s->cur >= 0) {
        save_state();
    }
    speech_close();
    drop_dic();
    s = NULL;
    s_read_rec[SPEAK_ITEM].label = "Read Aloud";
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
    if (e->type == EVT_SPEECH) {
        speak_event(e);
        return;
    }
    if (s_form == &s_read_form && word_key(e)) {
        return;
    }
    /* On a phone Up and Down turn the pages, whatever control the keys are on. */
    bool turn = hal_keypad() == HAL_KEYPAD_PHONE && s_form == &s_read_form &&
                e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN);
    if (!turn && ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_MARK:
            add_mark();
            break;
        case CMD_CLEAR_MARKS:
            if (s->nmarks && ui_alert(UI_ALERT_CONFIRM, "Delete Bookmarks",
                                      "Delete all bookmarks in this book?", "OK|Cancel") == 0) {
                s->nmarks = 0;
                build_mark_list();
                save_state();
            }
            break;
        case CMD_START:
            show_page(0);
            speak_from_page();
            break;
        case CMD_SIZE:
            toggle_size();
            break;
        case CMD_SPEAK:
            if (s->speaking) {
                speak_stop();
            } else if (s_form == &s_read_form) {
                speak_start();
            }
            break;
        case CMD_VOICE:
            choose_voice();
            break;
        case CMD_SPEED:
            choose_speed();
            break;
        case CMD_PREFS:
            reader_prefs();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Reader",
                     "Reads books from PDA/books on the SD card: EPUB (without DRM), .txt, .md and .html. Tap the bottom of the page to go forward, the top to go back.",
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
            speak_from_page();
            ui_form_draw_widget(&s_read_form, ID_MARKS);
        }
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_CHAPTERS) {
        if (e->ctl.value >= 0 && e->ctl.value < s->toc.nch) {
            show_page(s->toc.ch[e->ctl.value].at);
            speak_from_page();
        }
        build_ch_list(); /* the trigger keeps saying "Chapters"; the new one selected */
        ui_form_draw_widget(&s_read_form, ID_CHAPTERS);
    } else if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_PAGE) {
        page_hold();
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
    .open_file = reader_open_file,
    .handle = reader_handle,
    .stop = reader_stop,
    .settings = reader_prefs,
    .draw_icon = icon_reader,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_READING,
};
