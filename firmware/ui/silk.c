#include "os/tr.h"
#include "ui/silk.h"
#include "ui/theme.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/os.h"
#include "os/sounds.h"
#include "os/lang.h"
#include "os/words.h"
#include "ui/accent.h"
#include "ui/draw.h"
#include "ui/form.h" /* ui_field_word_before */
#include "ui/kbd.h"
#include "ui/phonebar.h"
#include "ui/stroke.h"
#include "ui/utf8.h"

/* Tall layout: a row of buttons, the writing area below. */
#define BTN_Y   (ui_silk_y() + 5)
#define BTN_H   28
#define BTN_W   ((ui_fb_width() - 24) / 4) /* 54 on a 240-pixel panel */
#define BTN_GAP 4
#define ICON    14
/* Compact layout: button columns at the sides. */
#define COL_W         38
#define COL_MARGIN    3
#define COMPACT_BELOW 140 /* rows: fewer than this use the compact layout */

typedef struct {
    evt_key_t key;
    const char *label;
    const char *key_tr; /* its row in assets/lang/strings.tsv: the word for this button */
} silk_button_t;

static const silk_button_t s_buttons[4] = {
    {KEY_HOME, "Home", "Home button"},
    {KEY_MENU, "Menu", "Menu button"},
    {KEY_CALC, "Calc", "Calc button"},
    {KEY_FIND, "Find", "Find button"},
};

static int s_pressed = -1; /* button index held by the pen */
static int s_down = -1;    /* button the pen went down on */

/* Where the current pen stroke started. */
enum {
    PEN_NONE,
    PEN_BUTTON,
    PEN_KBD,
    PEN_CORNER_ABC,
    PEN_CORNER_123,
    PEN_WRITE,
    PEN_NOTES,
    PEN_DND,
    PEN_REC,
    PEN_ALPHA
};
static int s_pen = PEN_NONE;

/* The alphabets the writing area offers: the user's languages' (Settings > Language), the
 * first language's first, and Latin always. With more than one, a box at the top of the
 * letters half shows the one in use; a tap changes it. */
static ui_alphabet_t s_alphas[5];
static int s_nalpha;
static uint64_t s_alpha_at; /* when the box held shows the list; 0: not held */
static uint64_t s_quick_at; /* when the pen held still in the writing area opens a quick note */
static int16_t s_quick_x, s_quick_y;
#define QUICK_HOLD_MS 1000
#define QUICK_STILL   4 /* pixels the pen may wander and still be held */
static const char *const k_alpha_label[] = {"abc", "\xce\xb1\xce\xb2\xce\xb3",
                                            "\xd0\xb0\xd0\xb1\xd0\xb2", "\xe3\x81\x82", "\xe3\x82\xa2" /* あ ア */};

/* Reads the user's languages; a changed list starts on the first one's alphabet. */
static void update_alphabets(void)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    ui_alphabet_t a[5];
    int na = 0;
    bool ja = false;
    for (int i = 0; i <= n; i++) {
        ui_alphabet_t x = i < n ? (ui_alphabet_t)lang_script(tags[i]) : UI_ALPHA_LATIN;
        bool have = false;
        for (int j = 0; j < na; j++) {
            have = have || a[j] == x;
        }
        if (i < n && !strncmp(tags[i], "ja", 2) && (!tags[i][2] || tags[i][2] == '-')) {
            if (!ja) {
                a[na++] = UI_ALPHA_HIRAGANA;
                a[na++] = UI_ALPHA_KATAKANA;
            }
            ja = true;
        } else if (!have) {
            a[na++] = x;
        }
    }
    bool same = na == s_nalpha;
    for (int j = 0; same && j < na; j++) {
        same = a[j] == s_alphas[j];
    }
    if (!same) {
        for (int j = 0; j < na; j++) {
            s_alphas[j] = a[j];
        }
        s_nalpha = na;
        ui_stroke_set_alphabet(a[0]);
    }
}

bool ui_silk_kana(void)
{
    for (int i = 0; i < s_nalpha; i++) {
        if (s_alphas[i] == UI_ALPHA_HIRAGANA) {
            return true;
        }
    }
    return false;
}

int ui_silk_alphabets(const ui_alphabet_t **list)
{
    *list = s_alphas;
    return s_nalpha;
}

const char *ui_silk_alphabet_label(void)
{
    return k_alpha_label[ui_stroke_alphabet()];
}

static ui_rect_t alpha_rect(void)
{
    if (s_nalpha < 2) {
        return ui_rect(0, 0, 0, 0);
    }
    ui_rect_t wa = ui_silk_write_rect();
    int w = ui_text_width(&ui_font_small, k_alpha_label[UI_ALPHA_CYRILLIC]) + 8;
    return ui_rect(ui_silk_divider_x() - 6 - w, wa.y + 2, w, 13);
}

static void draw_alpha(void)
{
    ui_rect_t r = alpha_rect();
    if (r.w == 0) {
        return;
    }
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK);
    ui_draw_round_rect(r, 2, ink);
    ui_draw_text_centered(&ui_font_small, r, k_alpha_label[ui_stroke_alphabet()], ink);
}

#define CORNER_W 34
#define CORNER_H 18

/* The stroke being written. */
#define INK_MAX   256
#define HELP_RISE 40 /* a stroke ending this far into the app area opens the help chart */
static ui_pt_t s_ink[INK_MAX];
static int s_ink_n;
static bool s_ink_numbers;
static uint8_t s_shift; /* 0, 1 = next letter capital, 2 = caps lock */
static bool s_command;  /* the command stroke was written: the next letter is a command */
/* The letter last written here, which an accent stroke changes (0: none, or something
 * else came in between). */
static uint32_t s_letter; /* as it is now: 'e', then 'é'... */
static uint32_t s_base;   /* as written: 'e' or 'E' */
static int s_form;        /* the accent stroke's step through its forms: -1 = the letter */
static int s_own_chars;   /* characters posted here not yet seen (ui_silk_saw_char) */
static void draw_notes(void);
static int s_notes; /* notifications in the list (os/notify.h) */
static bool s_notes_fresh;
static bool s_dnd; /* Do Not Disturb is on (os/sounds.h) */
static void draw_dnd(void);
static void (*s_notes_open)(void);
static void (*s_rec_stop)(void); /* a macro is being recorded: its mark's tap stops it */
static void draw_rec(void);

bool ui_silk_compact(void)
{
    return ui_silk_height() < COMPACT_BELOW;
}

static ui_rect_t button_rect(int i)
{
    bool left = ui_left_handed(); /* the buttons the other way round */
    if (ui_silk_compact()) {
        int h = (ui_silk_height() - 3 * COL_MARGIN) / 2;
        int x = (i < 2) != left ? COL_MARGIN : ui_fb_width() - COL_MARGIN - COL_W;
        return ui_rect(x, ui_silk_y() + COL_MARGIN + (i & 1) * (h + COL_MARGIN), COL_W, h);
    }
    return ui_rect(4 + (left ? 3 - i : i) * (BTN_W + BTN_GAP), BTN_Y, BTN_W, BTN_H);
}

ui_rect_t ui_silk_write_rect(void)
{
    if (ui_silk_compact()) {
        int x = COL_MARGIN + COL_W + COL_MARGIN;
        return ui_rect(x, ui_silk_y() + COL_MARGIN, ui_fb_width() - 2 * x,
                       ui_silk_height() - 2 * COL_MARGIN);
    }
    return ui_rect(4, ui_silk_y() + 38, ui_fb_width() - 8, ui_silk_height() - 42);
}

int ui_silk_divider_x(void)
{
    ui_rect_t wa = ui_silk_write_rect();
    return wa.x + wa.w * 140 / 232; /* letters get 60% */
}

ui_rect_t ui_silk_kbd_rect(void)
{
    if (ui_silk_compact()) { /* the whole silkscreen: the keys need the width */
        return ui_rect(0, ui_silk_y() + 1, ui_fb_width(), ui_silk_height() - 1);
    }
    return ui_silk_write_rect();
}

/* 14x14 soft-button icons, original line art. */
static void icon_home(int x, int y, ui_color_t c)
{
    ui_fb_line(x, y + 6, x + 6, y, c);
    ui_fb_line(x + 7, y, x + 13, y + 6, c);
    ui_fb_rect(x + 2, y + 6, 10, 8, c);
    ui_fb_fill_rect(x + 6, y + 9, 2, 5, c);
}

static void icon_menu(int x, int y, ui_color_t c)
{
    ui_fb_fill_rect(x, y, 14, 3, c);
    ui_fb_rect(x + 2, y + 3, 10, 11, c);
    for (int i = 0; i < 3; i++) {
        ui_fb_hline(x + 4, y + 6 + i * 3, 6, c);
    }
}

static void icon_calc(int x, int y, ui_color_t c)
{
    ui_fb_rect(x + 1, y, 12, 14, c);
    ui_fb_rect(x + 3, y + 2, 8, 3, c);
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            ui_fb_fill_rect(x + 3 + k * 3, y + 6 + r * 2 + r, 2, 2, c);
        }
    }
}

static void icon_find(int x, int y, ui_color_t c, ui_color_t bg)
{
    ui_fill_circle(x + 5, y + 5, 5, c);
    ui_fill_circle(x + 5, y + 5, 3, bg);
    for (int i = 0; i < 2; i++) {
        ui_fb_line(x + 9 + i, y + 9, x + 13, y + 13 - i, c);
    }
}

static void draw_button(int i, bool pressed)
{
    ui_rect_t r = button_rect(i);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SILK_INK : UI_ROLE_SILK_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SILK_BG : UI_ROLE_SILK_INK);
    ui_fill_round_rect(r, 3, bg);
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_SILK_INK));
    const ui_font_t *f = &ui_font_small;
    const char *l = tr(s_buttons[i].key_tr);
    l = l == s_buttons[i].key_tr ? s_buttons[i].label : l;
    bool tall_btn = ui_silk_compact(); /* icon above the label */
    int ix = r.x + 7, iy = r.y + (r.h - ICON) / 2;
    if (tall_btn) {
        ix = r.x + (r.w - ICON) / 2;
        iy = r.y + (r.h - ICON - 2 - f->line_height) / 2;
    }
    int lw = ui_text_width(f, l);
    if (lw > (tall_btn ? r.w - 2 : r.w - 7 - ICON - 5 - 2)) { /* no room: the picture alone */
        ix = r.x + (r.w - ICON) / 2;
        iy = r.y + (r.h - ICON) / 2;
        l = NULL;
    }
    switch (s_buttons[i].key) {
    case KEY_HOME:
        icon_home(ix, iy, fg);
        break;
    case KEY_MENU:
        icon_menu(ix, iy, fg);
        break;
    case KEY_CALC:
        icon_calc(ix, iy, fg);
        break;
    default:
        icon_find(ix, iy, fg, bg);
        break;
    }
    if (!l) {
        return;
    }
    if (tall_btn) {
        ui_text_draw(f, r.x + (r.w - lw) / 2, iy + ICON + 2, l, fg);
    } else {
        ui_text_draw(f, ix + ICON + 5, ui_text_center_y(f, r.y, r.h), l, fg);
    }
}

void ui_silk_draw(void)
{
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* no writing area: its place has the soft keys */
        ui_phonebar_draw();
        return;
    }
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK);
    ui_fb_fill_rect(0, ui_silk_y(), ui_fb_width(), ui_silk_height(), ui_role(UI_ROLE_SILK_BG));
    ui_fb_hline(0, ui_silk_y(), ui_fb_width(), ink);
    for (int i = 0; i < 4; i++) {
        draw_button(i, i == s_pressed);
    }

    /* Writing area with the letters/numbers divider and its tick marks, or the keyboard. */
    ui_rect_t wa = ui_silk_write_rect();
    update_alphabets();
    if (ui_kbd_mode() != UI_KBD_OFF) {
        ui_kbd_draw();
        ui_kbd_list_draw();
        ui_fb_set_clip(&old);
        return;
    }
    ui_draw_round_rect(wa, 4, ink);
    draw_alpha();
    int dx = ui_silk_divider_x();
    ui_draw_dotted_vline(dx, wa.y + 8, wa.h - 16, ink);
    ui_draw_arrow_down(dx - 3, wa.y + 1, 7, ink);
    ui_draw_arrow_up(dx - 3, wa.y + wa.h - 5, 7, ink);
    const ui_font_t *f = &ui_font_small;
    int ly = wa.y + wa.h - f->line_height - 2;
    ui_text_draw(f, wa.x + 6, ly, "abc", ink);
    ui_text_draw(f, wa.x + wa.w - 6 - ui_text_width(f, "123"), ly, "123", ink);
    if (s_command) {
        ui_fb_line(wa.x + 6, wa.y + 11, wa.x + 12, wa.y + 4, ink);
        ui_fb_line(wa.x + 7, wa.y + 11, wa.x + 13, wa.y + 4, ink);
        ui_text_draw(f, wa.x + 16, wa.y + 3, "Command", ink);
    } else if (s_shift) {
        const char *t = s_shift == 2 ? "Caps Lock" : "Shift";
        ui_draw_arrow_up(wa.x + 6, wa.y + 5, 7, ink);
        ui_text_draw(f, wa.x + 16, wa.y + 3, t, ink);
        if (s_shift == 2) {
            ui_fb_hline(wa.x + 6, wa.y + 10, 7, ink);
        }
    }
    draw_notes();
    draw_dnd();
    draw_rec();
    ui_kbd_list_draw();
    ui_fb_set_clip(&old);
}

/* The recording mark: on the divider, halfway down the writing area. */
ui_rect_t ui_silk_rec_rect(void)
{
    ui_rect_t wa = ui_silk_write_rect();
    int w = 8 + 6 + ui_text_width(&ui_font_small, "Stop") + 6;
    return ui_rect(ui_silk_divider_x() - w / 2, wa.y + wa.h / 2 - 7, w, 14);
}

/* A reversed box with a dot and "Stop". */
static void draw_rec(void)
{
    if (!s_rec_stop) {
        return;
    }
    ui_rect_t r = ui_silk_rec_rect();
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    ui_fb_fill_rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2, bg);
    ui_fill_round_rect(r, 3, ink);
    int cx = r.x + 4, cy = r.y + 3;
    ui_fb_fill_rect(cx + 2, cy, 4, 8, bg); /* the dot */
    ui_fb_fill_rect(cx + 1, cy + 1, 6, 6, bg);
    ui_fb_fill_rect(cx, cy + 2, 8, 4, bg);
    const ui_font_t *f = &ui_font_small;
    ui_text_draw(f, cx + 8 + 4, ui_text_center_y(f, r.y, r.h), "Stop", bg);
}

void ui_silk_set_rec(void (*stop)(void))
{
    s_rec_stop = stop;
}

static ui_rect_t notes_rect(void)
{
    ui_rect_t wa = ui_silk_write_rect();
    return ui_rect(wa.x + wa.w - CORNER_W - 1, wa.y + 2, CORNER_W - 1, 13);
}

/* A small bell and the count; reversed while some are new. */
static void draw_notes(void)
{
    if (s_notes <= 0) {
        return;
    }
    ui_rect_t r = notes_rect();
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    ui_color_t fg = s_notes_fresh ? bg : ink;
    if (s_notes_fresh) {
        ui_fill_round_rect(r, 3, ink);
    } else {
        ui_draw_round_rect(r, 3, ink);
    }
    int x = r.x + 5, y = r.y + 2;
    ui_draw_bell(x, y, false, fg, fg);
    char n[12];
    snprintf(n, sizeof(n), "%d", s_notes > 99 ? 99 : s_notes);
    const ui_font_t *f = &ui_font_small;
    ui_text_draw(f, x + 11, ui_text_center_y(f, r.y, r.h), n, fg);
}

bool ui_silk_set_notes(int count, bool fresh)
{
    if (count == s_notes && fresh == s_notes_fresh) {
        return false;
    }
    s_notes = count;
    s_notes_fresh = fresh;
    return true;
}

static ui_rect_t dnd_rect(void)
{
    ui_rect_t r = notes_rect();
    return ui_rect(r.x - 18, r.y, 17, r.h);
}

static void draw_dnd(void)
{
    if (s_dnd) {
        ui_rect_t r = dnd_rect();
        ui_draw_bell(r.x + 4, r.y + 2, true, ui_role(UI_ROLE_SILK_INK), ui_role(UI_ROLE_SILK_BG));
    }
}

bool ui_silk_set_dnd(bool on)
{
    bool changed = on != s_dnd;
    s_dnd = on;
    return changed;
}

void ui_silk_set_notes_open(void (*open)(void))
{
    s_notes_open = open;
}

static int button_at(int x, int y)
{
    for (int i = 0; i < 4; i++) {
        ui_rect_t r = button_rect(i);
        if (ui_rect_contains(&r, x, y)) {
            return i;
        }
    }
    return -1;
}

static ui_rect_t corner_rect(bool numbers)
{
    ui_rect_t wa = ui_silk_write_rect();
    int x = numbers ? wa.x + wa.w - CORNER_W : wa.x;
    return ui_rect(x, wa.y + wa.h - CORNER_H, CORNER_W, CORNER_H);
}

static bool in_write_area(int x, int y)
{
    ui_rect_t wa = ui_silk_write_rect();
    return ui_rect_contains(&wa, x, y);
}

void ui_silk_forget(void)
{
    s_letter = 0;
    ui_kbd_list_close(); /* the pen or a key is used elsewhere */
}

void ui_silk_saw_char(void)
{
    if (s_own_chars > 0) {
        s_own_chars--; /* one of ours */
    } else {
        s_letter = 0; /* typed elsewhere: an accent stroke must not change it */
    }
}

/* An accent stroke: the letter just written, changed. Returns the new letter, or 0. */
static uint32_t accent_stroke(int r)
{
    if (!s_letter) {
        return 0;
    }
    if (r == UI_STROKE_ACCENT) { /* the next form, and after the last, the letter again */
        uint16_t forms[16];
        int n = ui_accent_forms(s_base, forms, 16);
        if (n == 0) {
            return 0;
        }
        s_form = s_form + 1 >= n ? -1 : s_form + 1;
        return s_form < 0 ? s_base : forms[s_form];
    }
    ui_accent_t a = r == UI_STROKE_ACUTE   ? UI_ACC_ACUTE
                    : r == UI_STROKE_GRAVE ? UI_ACC_GRAVE
                                           : UI_ACC_CIRCUMFLEX;
    uint32_t c = ui_accent_add(s_base, a);
    if (c) {
        uint16_t forms[16];
        int n = ui_accent_forms(s_base, forms, 16);
        s_form = -1;
        for (int i = 0; i < n; i++) {
            s_form = forms[i] == c ? i : s_form; /* "more" goes on from here */
        }
    }
    return c;
}

void ui_silk_reset(void)
{
    s_letter = 0;
    s_pen = PEN_NONE;
    s_down = s_pressed = -1;
    s_ink_n = 0;
    s_shift = 0;
    if (ui_kbd_mode() != UI_KBD_OFF) {
        ui_kbd_set_mode(UI_KBD_OFF); /* redraws */
    }
}

static void button_pen(const evt_t *e);

static void ink_add(int x, int y)
{
    if (s_ink_n == INK_MAX) {
        /* A long stroke: keep every other point and go on. */
        for (int i = 0; i < INK_MAX / 2; i++) {
            s_ink[i] = s_ink[i * 2];
        }
        s_ink_n = INK_MAX / 2;
    }
    s_ink[s_ink_n++] = (ui_pt_t){(int16_t)x, (int16_t)y};
    if (s_ink_n >= 2) {
        /* Ink, two pixels wide, only inside the writing area. */
        ui_rect_t old = ui_fb_get_clip();
        ui_rect_t wa = ui_silk_write_rect();
        wa = ui_rect(wa.x + 1, wa.y + 1, wa.w - 2, wa.h - 2);
        ui_fb_set_clip(&wa);
        ui_pt_t a = s_ink[s_ink_n - 2], b = s_ink[s_ink_n - 1];
        ui_color_t c = ui_role(UI_ROLE_INK);
        ui_fb_line(a.x, a.y, b.x, b.y, c);
        ui_fb_line(a.x + 1, a.y, b.x + 1, b.y, c);
        ui_fb_set_clip(&old);
    }
}

#define WORD_HELP 20 /* scores this close (x1000): the word decides (docs/words.md) */

/* Two letters read nearly as well: the one that keeps the word in the focused field on its
 * way to a real word, if only one of them does. */
static int word_help(int a, int b)
{
    if (a == UI_STROKE_NONE || b == UI_STROKE_NONE || !utf8_is_letter((uint32_t)a) ||
        !utf8_is_letter((uint32_t)b) || !(words_settings() & (WORDS_SUGGEST | WORDS_CORRECT))) {
        return a;
    }
    char w[WORDS_MAX + 8];
    int n = ui_field_word_before(w, WORDS_MAX);
    if (n == 0) {
        return a; /* a word's first letter: no help */
    }
    char wa[WORDS_MAX + 8], wb[WORDS_MAX + 8];
    memcpy(wa, w, (size_t)n);
    memcpy(wb, w, (size_t)n);
    int la = utf8_encode((uint32_t)a, wa + n), lb = utf8_encode((uint32_t)b, wb + n);
    if (!words_prefix_known(wa, n + la) && words_prefix_known(wb, n + lb)) {
        return b;
    }
    return a;
}

/* The pen left the writing area: read the stroke and type what it was. */
static void write_end(int x, int y)
{
    (void)x;
    bool help = y < ui_silk_y() - HELP_RISE;
    int r = UI_STROKE_NONE;
    if (!help && s_ink_n > 0) {
        int alt[2], score[2];
        r = ui_stroke_recognize_alts(s_ink, s_ink_n, s_ink_numbers, alt, score);
        if (!s_command && !s_ink_numbers && score[1] - score[0] <= WORD_HELP) {
            r = word_help(alt[0], alt[1]);
        }
    }
    s_ink_n = 0;
    int ch = UI_STROKE_NONE;
    bool replace = false; /* an accent: the letter before is taken back first */
    if (r == UI_STROKE_ACUTE || r == UI_STROKE_GRAVE || r == UI_STROKE_CIRCUMFLEX ||
        r == UI_STROKE_ACCENT) {
        uint32_t c = s_command ? 0 : accent_stroke(r);
        if (c && c != s_letter) {
            ch = (int)c;
            replace = true;
            s_letter = c;
        }
    } else if (r == UI_STROKE_COMMAND) {
        s_command = !s_command; /* written twice: never mind */
    } else if (s_command && r != UI_STROKE_NONE) {
        s_command = false;
        if ((r >= 'a' && r <= 'z') || (r >= '0' && r <= '9')) { /* else: never mind */
            evt_t e = {.type = EVT_COMMAND};
            e.key.code = (uint16_t)(r >= 'a' && r <= 'z' ? r - 'a' + 'A' : r);
            evt_post(&e);
        }
    } else if (r == UI_STROKE_SHIFT) {
        s_shift = (uint8_t)((s_shift + 1) % 3);
    } else if (r != UI_STROKE_NONE) {
        ch = r;
        if (s_shift && utf8_is_letter((uint32_t)ch) && utf8_upper((uint32_t)ch) != (uint32_t)ch) {
            ch = (int)utf8_upper((uint32_t)ch);
            if (s_shift == 1) {
                s_shift = 0;
            }
        }
    }
    if (!replace && r != UI_STROKE_SHIFT) {
        bool letter = ch != UI_STROKE_NONE && utf8_is_letter((uint32_t)ch);
        s_letter = letter ? (uint32_t)ch : 0; /* what an accent stroke would change */
        s_base = s_letter;
        s_form = -1;
    }
    ui_silk_draw(); /* clears the ink, shows the shift state */
    if (help) {
        ui_stroke_help();
    } else if (ch != UI_STROKE_NONE) {
        if (replace) {
            evt_post_char('\b');
            s_own_chars++;
        }
        evt_post_char((unsigned)ch);
        s_own_chars++;
    }
}

void ui_silk_pen(const evt_t *e)
{
    int x = e->pen.x, y = e->pen.y;
    if (ui_kbd_list_open()) {
        ui_kbd_list_pen(e);
        return;
    }
    if (e->type == EVT_PEN_DOWN) {
        s_alpha_at = 0;
        ui_rect_t abc = corner_rect(false), num = corner_rect(true);
        ui_rect_t kb = ui_silk_kbd_rect();
        ui_rect_t nr = notes_rect();
        ui_rect_t rr = ui_silk_rec_rect();
        ui_rect_t dr = dnd_rect();
        ui_rect_t ar = alpha_rect();
        if (ui_kbd_mode() == UI_KBD_OFF && ar.w && ui_rect_contains(&ar, x, y)) {
            s_pen = PEN_ALPHA;
            s_alpha_at = hal_time_ms() + UI_HOLD_MS; /* held: the list */
            os_set_timeout(UI_HOLD_MS);
        } else if (s_rec_stop && ui_kbd_mode() == UI_KBD_OFF && ui_rect_contains(&rr, x, y)) {
            s_pen = PEN_REC;
        } else if (ui_kbd_mode() != UI_KBD_OFF && ui_rect_contains(&kb, x, y)) {
            s_pen = PEN_KBD;
        } else if (button_at(x, y) >= 0) {
            s_pen = PEN_BUTTON;
        } else if (s_notes > 0 && s_notes_open && ui_kbd_mode() == UI_KBD_OFF &&
                   ui_rect_contains(&nr, x, y)) {
            s_pen = PEN_NOTES;
        } else if (s_dnd && ui_kbd_mode() == UI_KBD_OFF && ui_rect_contains(&dr, x, y)) {
            s_pen = PEN_DND;
        } else if (ui_rect_contains(&abc, x, y)) {
            s_pen = PEN_CORNER_ABC;
        } else if (ui_rect_contains(&num, x, y)) {
            s_pen = PEN_CORNER_123;
        } else if (in_write_area(x, y)) {
            s_pen = PEN_WRITE;
            s_ink_n = 0;
            s_ink_numbers = x >= ui_silk_divider_x();
            s_quick_at = hal_time_ms() + QUICK_HOLD_MS; /* held still: a quick note */
            s_quick_x = (int16_t)x;
            s_quick_y = (int16_t)y;
            os_set_timeout(QUICK_HOLD_MS);
        } else {
            s_pen = PEN_NONE;
        }
    }
    switch (s_pen) {
    case PEN_BUTTON:
        button_pen(e);
        break;
    case PEN_KBD:
        ui_kbd_pen(e);
        break;
    case PEN_WRITE:
        if (e->type == EVT_PEN_UP ||
            abs(x - s_quick_x) > QUICK_STILL || abs(y - s_quick_y) > QUICK_STILL) {
            s_quick_at = 0; /* writing, not holding */
        }
        if (e->type != EVT_PEN_UP || s_ink_n == 0 || s_ink[s_ink_n - 1].x != x ||
            s_ink[s_ink_n - 1].y != y) {
            ink_add(x, y);
        }
        if (e->type == EVT_PEN_UP) {
            s_pen = PEN_NONE;
            write_end(x, y);
        }
        break;
    case PEN_REC:
        if (e->type == EVT_PEN_UP) {
            ui_rect_t r = ui_silk_rec_rect();
            s_pen = PEN_NONE;
            if (s_rec_stop && ui_rect_contains(&r, x, y)) {
                s_rec_stop();
            }
        }
        break;
    case PEN_DND:
        if (e->type == EVT_PEN_UP) {
            ui_rect_t r = dnd_rect();
            if (ui_rect_contains(&r, x, y)) {
                snd_set_dnd(false);
            }
        }
        break;
    case PEN_NOTES:
        if (e->type == EVT_PEN_UP) {
            ui_rect_t r = notes_rect();
            if (ui_rect_contains(&r, x, y)) {
                s_notes_open();
            }
        }
        break;
    case PEN_ALPHA:
        if (e->type == EVT_PEN_UP) {
            s_alpha_at = 0;
            ui_rect_t r = alpha_rect();
            if (s_nalpha > 1 && ui_rect_contains(&r, x, y)) {
                ui_silk_next_alphabet(false);
            }
        }
        break;
    case PEN_CORNER_ABC:
    case PEN_CORNER_123:
        if (e->type == EVT_PEN_UP) {
            ui_rect_t r = corner_rect(s_pen == PEN_CORNER_123);
            if (ui_rect_contains(&r, x, y)) {
                /* letters: the page of the alphabet being written, if there is a choice */
                ui_alphabet_t a = ui_stroke_alphabet();
                ui_kbd_mode_t m = s_nalpha < 2             ? UI_KBD_ALPHA
                                  : a == UI_ALPHA_GREEK    ? UI_KBD_GREEK
                                  : a == UI_ALPHA_CYRILLIC ? UI_KBD_CYR
                                  : a != UI_ALPHA_LATIN    ? UI_KBD_ALPHA /* kana or romaji */
                                                           : UI_KBD_LATIN;
                ui_kbd_set_mode(s_pen == PEN_CORNER_123 ? UI_KBD_NUM : m);
            }
        }
        break;
    default:
        break;
    }
    if (e->type == EVT_PEN_UP) {
        s_pen = PEN_NONE;
    }
}

void ui_silk_tick(void)
{
    uint64_t now = hal_time_ms();
    if (s_quick_at && s_pen == PEN_WRITE) {
        if (now < s_quick_at) {
            os_set_timeout((int32_t)(s_quick_at - now));
        } else {
            s_quick_at = 0;
            s_pen = PEN_NONE; /* the rest of the touch is not a stroke */
            s_ink_n = 0;
            ui_silk_draw();
            evt_post_simple(EVT_QUICKNOTE);
        }
    }
    if (!s_alpha_at) {
        return;
    }
    if (now < s_alpha_at) {
        os_set_timeout((int32_t)(s_alpha_at - now));
        return;
    }
    s_alpha_at = 0;
    ui_rect_t r = alpha_rect();
    ui_kbd_list(true, r);
}

void ui_silk_next_alphabet(bool kana_only)
{
    int i = 0;
    while (i < s_nalpha && s_alphas[i] != ui_stroke_alphabet()) {
        i++;
    }
    ui_alphabet_t a;
    do {
        a = s_alphas[++i % (s_nalpha ? s_nalpha : 1)];
    } while (kana_only && (a == UI_ALPHA_GREEK || a == UI_ALPHA_CYRILLIC));
    ui_silk_set_alphabet(a);
}

void ui_silk_set_alphabet(ui_alphabet_t a)
{
    ui_stroke_set_alphabet(a);
    s_letter = 0; /* an accent stroke next would change a letter of the old one */
    ui_silk_draw();
}

bool ui_silk_home_held(void)
{
    return s_down >= 0 && s_pressed == s_down && s_buttons[s_down].key == KEY_HOME;
}

void ui_silk_let_go(void)
{
    if (s_down >= 0) {
        s_pressed = -1;
        draw_button(s_down, false);
        s_down = -1;
    }
}

static void button_pen(const evt_t *e)
{
    int b = button_at(e->pen.x, e->pen.y);
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_down = b;
        s_pressed = b;
        if (b >= 0) {
            snd_key();
            draw_button(b, true);
        }
        break;
    case EVT_PEN_MOVE:
        if (s_down >= 0) {
            int p = b == s_down ? b : -1;
            if (p != s_pressed) {
                s_pressed = p;
                draw_button(s_down, p >= 0);
            }
        }
        break;
    case EVT_PEN_UP:
        if (s_down >= 0) {
            s_pressed = -1;
            draw_button(s_down, false);
            if (b == s_down) {
                evt_post_key(EVT_KEY_DOWN, s_buttons[b].key);
                evt_post_key(EVT_KEY_UP, s_buttons[b].key);
            }
        }
        s_down = -1;
        break;
    default:
        break;
    }
}
