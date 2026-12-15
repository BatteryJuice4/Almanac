#include "ui/kbd.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/lang.h"
#include "os/sounds.h"
#include "os/os.h"
#include "os/tr.h"
#include "ui/accent.h"
#include "ui/draw.h"
#include "ui/font.h"
#include "ui/form.h"
#include "ui/kana.h"
#include "ui/silk.h"
#include "ui/stroke.h"
#include "ui/utf8.h"

/* Special keys (not characters): in the private use area, above every character. */
enum { K_SHIFT = 0xF800, K_ALPHA, K_NUM, K_ACC, K_HIDE, K_LATIN, K_GREEK, K_CYR, K_LANG, K_KATA };

typedef struct {
    const char *label;
    uint16_t code;  /* character, or K_* */
    uint8_t width;  /* in half key units; every row adds up to row_units() */
} kbd_key_t;

#define ROWS      4
#define KANA_ROWS 5
#define FLICK_ROWS 4
#define ROW_UNITS 20 /* ten keys a row; the Cyrillic page has twelve (CYR_UNITS) */
#define CYR_UNITS 24

/* Key size from the room the silkscreen gives (ui_silk_kbd_rect()): 23 x 29 pixels in the
 * 2.7" panel's writing area, 23 x 19 across the 4.4" panel's whole silkscreen. */
typedef struct {
    int x, y, unit_w, key_h; /* unit_w: pixels per key (two half units) */
} kbd_geom_t;

static int row_units(void);
static int rows(void);
static bool several(void);

static bool katakana(void)
{
    return ui_stroke_alphabet() == UI_ALPHA_KATAKANA;
}

static kbd_geom_t geom(void)
{
    ui_rect_t r = ui_silk_kbd_rect();
    return (kbd_geom_t){r.x + 1, r.y + 1, (r.w - 2) / (row_units() / 2), (r.h - 2) / rows()};
}

#define K(l, c) {l, c, 2}

static const kbd_key_t s_alpha[ROWS][12] = {
    {K("q", 'q'), K("w", 'w'), K("e", 'e'), K("r", 'r'), K("t", 't'), K("y", 'y'), K("u", 'u'),
     K("i", 'i'), K("o", 'o'), K("p", 'p')},
    {K("a", 'a'), K("s", 's'), K("d", 'd'), K("f", 'f'), K("g", 'g'), K("h", 'h'), K("j", 'j'),
     K("k", 'k'), K("l", 'l'), K("'", '\'')},
    {{"Shift", K_SHIFT, 3}, K("z", 'z'), K("x", 'x'), K("c", 'c'), K("v", 'v'), K("b", 'b'),
     K("n", 'n'), K("m", 'm'), {"Back", '\b', 3}},
    {{"123", K_NUM, 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 2}, {"", ' ', 5}, K(".", '.'),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

static const kbd_key_t s_num[ROWS][12] = {
    {K("1", '1'), K("2", '2'), K("3", '3'), K("4", '4'), K("5", '5'), K("6", '6'), K("7", '7'),
     K("8", '8'), K("9", '9'), K("0", '0')},
    {K("-", '-'), K("/", '/'), K(":", ':'), K(";", ';'), K("(", '('), K(")", ')'), K("$", '$'),
     K("&", '&'), K("@", '@'), K("\"", '"')},
    {{"abc", K_ALPHA, 3}, K("+", '+'), K("=", '='), K("*", '*'), K("%", '%'), K("?", '?'),
     K("!", '!'), K("#", '#'), {"Back", '\b', 3}},
    {{"_", '_', 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 2}, {"", ' ', 5}, K(".", '.'),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

/* Accented letters and symbols (our own layout). Holding a letter on the letters page shows
 * the rest of its accented forms. */
static const kbd_key_t s_acc[ROWS][12] = {
    {K("\xc3\xa0", 0xE0), K("\xc3\xa1", 0xE1), K("\xc3\xa2", 0xE2), K("\xc3\xa4", 0xE4),
     K("\xc3\xa3", 0xE3), K("\xc3\xa5", 0xE5), K("\xc3\xa6", 0xE6), K("\xc3\xa7", 0xE7),
     K("\xc3\xa8", 0xE8), K("\xc3\xa9", 0xE9)},
    {K("\xc3\xaa", 0xEA), K("\xc3\xab", 0xEB), K("\xc3\xad", 0xED), K("\xc3\xae", 0xEE),
     K("\xc3\xaf", 0xEF), K("\xc3\xb1", 0xF1), K("\xc3\xb3", 0xF3), K("\xc3\xb4", 0xF4),
     K("\xc3\xb6", 0xF6), K("\xc3\xb8", 0xF8)},
    {{"Shift", K_SHIFT, 3}, K("\xc3\xba", 0xFA), K("\xc3\xbb", 0xFB), K("\xc3\xbc", 0xFC),
     K("\xc3\x9f", 0xDF), K("\xc5\x93", 0x153), K("\xc2\xbf", 0xBF), K("\xc2\xa1", 0xA1),
     {"Back", '\b', 3}},
    {{"abc", K_LATIN, 3}, {"\xce\xb1\xce\xb2\xce\xb3", K_GREEK, 3},
     {"\xd0\xb0\xd0\xb1\xd0\xb2", K_CYR, 3}, {"", ' ', 3}, K("\xe2\x82\xac", 0x20AC),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

/* Greek, in the order of the usual Greek keyboards; holding a vowel gives its tonos and
 * dialytika forms, holding σ gives ς. */
static const kbd_key_t s_greek[ROWS][12] = {
    {K(";", ';'), K("\xcf\x82", 0x3C2), K("\xce\xb5", 0x3B5), K("\xcf\x81", 0x3C1),
     K("\xcf\x84", 0x3C4), K("\xcf\x85", 0x3C5), K("\xce\xb8", 0x3B8), K("\xce\xb9", 0x3B9),
     K("\xce\xbf", 0x3BF), K("\xcf\x80", 0x3C0)},
    {K("\xce\xb1", 0x3B1), K("\xcf\x83", 0x3C3), K("\xce\xb4", 0x3B4), K("\xcf\x86", 0x3C6),
     K("\xce\xb3", 0x3B3), K("\xce\xb7", 0x3B7), K("\xce\xbe", 0x3BE), K("\xce\xba", 0x3BA),
     K("\xce\xbb", 0x3BB), K("\xc2\xb7", 0xB7)},
    {{"Shift", K_SHIFT, 3}, K("\xce\xb6", 0x3B6), K("\xcf\x87", 0x3C7), K("\xcf\x88", 0x3C8),
     K("\xcf\x89", 0x3C9), K("\xce\xb2", 0x3B2), K("\xce\xbd", 0x3BD), K("\xce\xbc", 0x3BC),
     {"Back", '\b', 3}},
    {{"123", K_NUM, 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 2}, {"", ' ', 5}, K(".", '.'),
     {"", '\n', 3}, {"Hide", K_HIDE, 3}},
};

/* Cyrillic: the Russian letters in the usual order, twelve keys a row. Holding a letter
 * gives the other languages' letters (и: і ї, г: ґ ѓ, у: ў, д: ђ џ, л: љ, ...). */
static const kbd_key_t s_cyr[ROWS][12] = {
    {K("\xd0\xb9", 0x439), K("\xd1\x86", 0x446), K("\xd1\x83", 0x443), K("\xd0\xba", 0x43A),
     K("\xd0\xb5", 0x435), K("\xd0\xbd", 0x43D), K("\xd0\xb3", 0x433), K("\xd1\x88", 0x448),
     K("\xd1\x89", 0x449), K("\xd0\xb7", 0x437), K("\xd1\x85", 0x445), K("\xd1\x8a", 0x44A)},
    {K("\xd1\x84", 0x444), K("\xd1\x8b", 0x44B), K("\xd0\xb2", 0x432), K("\xd0\xb0", 0x430),
     K("\xd0\xbf", 0x43F), K("\xd1\x80", 0x440), K("\xd0\xbe", 0x43E), K("\xd0\xbb", 0x43B),
     K("\xd0\xb4", 0x434), K("\xd0\xb6", 0x436), K("\xd1\x8d", 0x44D), K("\xd1\x91", 0x451)},
    {{"Shift", K_SHIFT, 3}, K("\xd1\x8f", 0x44F), K("\xd1\x87", 0x447), K("\xd1\x81", 0x441),
     K("\xd0\xbc", 0x43C), K("\xd0\xb8", 0x438), K("\xd1\x82", 0x442), K("\xd1\x8c", 0x44C),
     K("\xd0\xb1", 0x431), K("\xd1\x8e", 0x44E), {"Back", '\b', 3}},
    {{"123", K_NUM, 3}, K(",", ','), {"\xc3\xa0\xc3\xa9", K_ACC, 3}, {"", ' ', 6}, K(".", '.'),
     {"", '\n', 4}, {"Hide", K_HIDE, 4}},
};

/* The kana in their usual table, columns from the left; holding one shows its other forms. */
static const kbd_key_t s_kana[KANA_ROWS][12] = {
    {K("あ", 0x3042), K("か", 0x304B), K("さ", 0x3055), K("た", 0x305F), K("な", 0x306A), K("は", 0x306F), K("ま", 0x307E), K("や", 0x3084), K("ら", 0x3089), K("わ", 0x308F),
     {"Back", '\b', 4}},
    {K("い", 0x3044), K("き", 0x304D), K("し", 0x3057), K("ち", 0x3061), K("に", 0x306B), K("ひ", 0x3072), K("み", 0x307F), K("ゆ", 0x3086), K("り", 0x308A), K("を", 0x3092),
     {"゛゜小", UI_KANA_MARK, 4}},
    {K("う", 0x3046), K("く", 0x304F), K("す", 0x3059), K("つ", 0x3064), K("ぬ", 0x306C), K("ふ", 0x3075), K("む", 0x3080), K("よ", 0x3088), K("る", 0x308B), K("ん", 0x3093),
     {"ア", K_KATA, 2}, {"", K_LANG, 2}},
    {K("え", 0x3048), K("け", 0x3051), K("せ", 0x305B), K("て", 0x3066), K("ね", 0x306D), K("へ", 0x3078), K("め", 0x3081), K("、", 0x3001), K("れ", 0x308C), K("ー", 0x30FC),
     {"空白", ' ', 4}},
    {K("お", 0x304A), K("こ", 0x3053), K("そ", 0x305D), K("と", 0x3068), K("の", 0x306E), K("ほ", 0x307B), K("も", 0x3082), K("。", 0x3002), K("ろ", 0x308D),
     {"123", K_NUM, 2}, {"", '\n', 2}, {"▼", K_HIDE, 2}},
};

/* Whether there is more than one keyboard to choose from. */
static bool several(void)
{
    const ui_alphabet_t *a;
    return ui_silk_alphabets(&a) > 1;
}

/* The twelve keys, as on phones: touch a key for its first kana, or slide away from it for
 * the others (left, up, right, down: か き く け こ). ゛゜小 changes the kana typed last. */
static const kbd_key_t s_flick[FLICK_ROWS][12] = {
    {{"ア", K_KATA, 4}, {"あ", 0x3042, 4}, {"か", 0x304B, 4}, {"さ", 0x3055, 4}, {"Back", '\b', 4}},
    {{"123", K_NUM, 4}, {"た", 0x305F, 4}, {"な", 0x306A, 4}, {"は", 0x306F, 4}, {"空白", ' ', 4}},
    {{"", K_LANG, 4}, {"ま", 0x307E, 4}, {"や", 0x3084, 4}, {"ら", 0x3089, 4}, {"", '\n', 4}},
    {{"ー", 0x30FC, 4}, {"゛゜小", UI_KANA_MARK, 4}, {"わ", 0x308F, 4}, {"、。?!", 0x3001, 4},
     {"▼", K_HIDE, 4}},
};

/* Each flick key's kana: touched, then slid left, up, right and down (0: nothing that way). */
static const struct {
    uint16_t key, way[5];
} k_flick[] = {
    {0x3042, {0x3042, 0x3044, 0x3046, 0x3048, 0x304A}}, {0x304B, {0x304B, 0x304D, 0x304F, 0x3051, 0x3053}},
    {0x3055, {0x3055, 0x3057, 0x3059, 0x305B, 0x305D}}, {0x305F, {0x305F, 0x3061, 0x3064, 0x3066, 0x3068}},
    {0x306A, {0x306A, 0x306B, 0x306C, 0x306D, 0x306E}}, {0x306F, {0x306F, 0x3072, 0x3075, 0x3078, 0x307B}},
    {0x307E, {0x307E, 0x307F, 0x3080, 0x3081, 0x3082}}, {0x3084, {0x3084, 0x300C, 0x3086, 0x300D, 0x3088}},
    {0x3089, {0x3089, 0x308A, 0x308B, 0x308C, 0x308D}}, {0x308F, {0x308F, 0x3092, 0x3093, 0x30FC, 0}},
    {0x3001, {0x3001, 0x3002, 0xFF1F, 0xFF01, 0x2026}},
};

/* What holding a key that is not a letter offers. */
static const struct {
    uint16_t key;
    uint16_t more[6];
} k_hold_sym[] = {
    {'\'', {0x2019, 0x2018, 0x201A, 0x2039, 0x203A}},
    {'"', {0x201C, 0x201D, 0x201E, 0xAB, 0xBB}},
    {'.', {0x2026, 0x2022, 0xB7}},
    {',', {0x201E, 0x201A, 0xAB, 0xBB}},
    {'-', {0x2013, 0x2014, 0xB1}},
    {'?', {0xBF}},
    {'!', {0xA1}},
    {'$', {0x20AC, 0xA3, 0xA5, 0xA2}},
    {'/', {0xF7}},
    {'*', {0xD7, 0x2022, 0x2020, 0x2021}},
    {'%', {0x2030}},
    {'0', {0xB0}},
    {'1', {0xB9, 0xBD, 0xBC}},
    {'2', {0xB2}},
    {'3', {0xB3, 0xBE}},
    {'+', {0xB1}},
    {'&', {0xA7, 0xB6}},
    {'@', {0xA9, 0xAE, 0x2122}},
    {0x3001, {0x300C, 0x300D, 0x30FB}},
    {0x3002, {0xFF1F, 0xFF01, 0x2026}},
};


#define HOLD_MAX 10 /* choices a hold shows: one row of keys */

static ui_kbd_mode_t s_mode = UI_KBD_OFF;  /* never ALPHA: that is one of the next three */
static ui_kbd_mode_t s_letters = UI_KBD_LATIN; /* the letters page used last */
static uint64_t s_hold_at;           /* when the held key shows its choices; 0 = none */
static uint16_t s_alt[HOLD_MAX];     /* the choices shown, as typed (case applied) */
static int s_nalt;                   /* 0: no choices showing */
static int s_alt_sel = -1;           /* the choice under the pen */
static int s_alt_row;                /* the row of keys they cover */
static bool s_shift;
static int s_nboard; /* the keyboards in the list showing; 0: none */

/* The user's Japanese keyboard (KANA, FLICK or LATIN for romaji), kept in the setting "kbd.ja":
 * "kana", "flick" or "romaji". Read each time, so a reset or a restored backup is followed. */
static ui_kbd_mode_t ja_board(void)
{
    const char *v = cfg_get_str("kbd.ja", "kana");
    return !strcmp(v, "flick") ? UI_KBD_FLICK : !strcmp(v, "romaji") ? UI_KBD_LATIN : UI_KBD_KANA;
}

static void ja_choose(ui_kbd_mode_t mode)
{
    if (mode != ja_board()) {
        cfg_set_str("kbd.ja", mode == UI_KBD_FLICK ? "flick" : mode == UI_KBD_LATIN ? "romaji" : "kana");
    }
}

static int s_down_row = -1, s_down_col = -1; /* key the pen went down on */
static bool s_pressed;                      /* pen still on that key */

static const kbd_key_t (*layout(void))[12]
{
    switch (s_mode) {
    case UI_KBD_NUM:
        return s_num;
    case UI_KBD_ACC:
        return s_acc;
    case UI_KBD_GREEK:
        return s_greek;
    case UI_KBD_CYR:
        return s_cyr;
    case UI_KBD_KANA:
        return s_kana;
    case UI_KBD_FLICK:
        return s_flick;
    default:
        return s_alpha;
    }
}

static int row_units(void)
{
    return s_mode == UI_KBD_CYR || s_mode == UI_KBD_KANA ? CYR_UNITS : ROW_UNITS; /* FLICK: 20 */
}

static int rows(void)
{
    return s_mode == UI_KBD_KANA ? KANA_ROWS : s_mode == UI_KBD_FLICK ? FLICK_ROWS : ROWS;
}

/* A row's keys. With several keyboards (the user's languages) the letters pages have the
 * language key beside a shorter space bar; the kana page always does. */
static const kbd_key_t *row_keys(int row)
{
    static kbd_key_t last[12];
    const kbd_key_t *k = layout()[row];
    bool letters = s_mode == UI_KBD_LATIN || s_mode == UI_KBD_GREEK || s_mode == UI_KBD_CYR;
    if (!letters || row != ROWS - 1 || !several()) {
        return k;
    }
    int n = 0;
    for (int i = 0; i < 11 && k[i].width; i++) {
        kbd_key_t key = k[i];
        if (key.code == ' ') {
            last[n++] = (kbd_key_t){"", K_LANG, 2};
            key.width = (uint8_t)(key.width - 2);
        }
        last[n++] = key;
    }
    if (n < 12) {
        last[n].width = 0;
    }
    return last;
}

static bool kana_alphabet(void)
{
    return ui_stroke_alphabet() == UI_ALPHA_HIRAGANA || katakana();
}

/* The character a key types: the kana page has both kinds. */
static unsigned key_code(const kbd_key_t *k)
{
    return k->code >= 0x3041 && k->code <= 0x3096 && katakana() ? k->code + 0x60u : k->code;
}

ui_kbd_mode_t ui_kbd_mode(void)
{
    return s_mode == UI_KBD_LATIN ? UI_KBD_ALPHA : s_mode; /* callers ask "letters?" */
}

static ui_rect_t key_rect(int row, int col)
{
    const kbd_key_t *k = row_keys(row);
    int units = 0;
    for (int i = 0; i < col; i++) {
        units += k[i].width;
    }
    kbd_geom_t g = geom();
    int x0 = g.x + units * g.unit_w / 2;
    int x1 = g.x + (units + k[col].width) * g.unit_w / 2;
    return ui_rect(x0, g.y + row * g.key_h, x1 - x0, g.key_h);
}

static int row_len(int row)
{
    const kbd_key_t *k = row_keys(row);
    int n = 0, units = 0;
    while (n < 12 && units < row_units() && k[n].width) {
        units += k[n++].width;
    }
    return n;
}

/* A key's label centred in its box; a letter's tail (y, ρ, щ) is kept off the bottom edge on
 * short keys (19 px on the 4.4" panel) by raising it as far as it needs. */
static void draw_label(const ui_font_t *f, ui_rect_t in, const char *label, ui_color_t c)
{
    int ty = ui_text_center_y(f, in.y, in.h);
    int lowest = in.y + in.h - 2; /* the last row inside the border */
    lowest += (uint8_t)label[0] == 0xE3 ? 2 : 0; /* kana have no tails */
    if (ty + f->height - 1 > lowest) {
        ty = lowest - f->height + 1;
    }
    int w = ui_text_width(f, label);
    if (w > in.w) {
        ui_draw_text_centered(f, in, label, c);
        return;
    }
    ui_text_draw(f, in.x + (in.w - w) / 2, ty, label, c);
}

/* While letters become kana, the Latin page's "àé" key says which and changes it: あ, ア.
 * (The numbers page still leads to the accents.) */
static bool kana_key(const kbd_key_t *k)
{
    return k->code == K_ACC && s_mode == UI_KBD_LATIN && kana_alphabet();
}

/* The letters page to show: the one used last, or the kana table while kana are written,
 * unless the user writes them as romaji on the Latin page. */
static ui_kbd_mode_t letters_page(void)
{
    if (kana_alphabet() && ui_silk_kana()) {
        return ja_board();
    }
    return s_letters;
}

static void draw_globe(int x, int y, ui_color_t c)
{
    static const uint16_t rows11[11] = {0x0F8, 0x356, 0x28A, 0x489, 0x489, 0x7FF,
                                        0x489, 0x489, 0x28A, 0x356, 0x0F8};
    for (int r = 0; r < 11; r++) {
        for (int i = 0; i < 11; i++) {
            if (rows11[r] >> (10 - i) & 1) {
                ui_fb_fill_rect(x + i, y + r, 1, 1, c);
            }
        }
    }
}

static void draw_key(int row, int col, bool pressed)
{
    const kbd_key_t *k = &row_keys(row)[col];
    ui_rect_t r = key_rect(row, col);
    ui_rect_t in = ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    bool on = pressed || (k->code == K_SHIFT && s_shift);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    if (s_mode == UI_KBD_KANA || s_mode == UI_KBD_FLICK) { /* five rows: a table, its lines shared, has more room */
        ui_fb_fill_rect(r.x, r.y, r.w + 1, r.h + 1, on ? ink : bg);
        ui_fb_rect(r.x, r.y, r.w + 1, r.h + 1, ink);
    } else {
        ui_fill_round_rect(in, 2, on ? ink : bg);
        ui_draw_round_rect(in, 2, ink);
    }
    const char *label = kana_key(k) ? ui_silk_alphabet_label() : k->label;
    if (k->code == '\b' && strcmp(tr("back"), "back")) {
        label = tr("back"); /* (the button "Back" goes back) */
    }
    if (k->code == K_ALPHA) { /* back to the letters page used last */
        label = s_letters == UI_KBD_GREEK ? "\xce\xb1\xce\xb2\xce\xb3"
                : s_letters == UI_KBD_CYR ? "\xd0\xb0\xd0\xb1\xd0\xb2"
                : letters_page() == UI_KBD_KANA || letters_page() == UI_KBD_FLICK ? "かな"
                                          : "abc";
    }
    char up[5];
    if ((s_mode == UI_KBD_KANA || s_mode == UI_KBD_FLICK) && key_code(k) != k->code) {
        up[utf8_encode(key_code(k), up)] = '\0';
        label = up;
    } else if (k->code == K_KATA) { /* the other kind */
        label = katakana() ? "あ" : "ア";
    }
    if (s_shift && k->code < K_SHIFT && utf8_is_letter(k->code)) {
        int n = utf8_encode(utf8_upper(k->code), up); /* ß has no capital: stays */
        up[n] = '\0';
        label = up;
    }
    ui_color_t fg = on ? bg : ink;
    if (k->code == K_LANG) {
        draw_globe(in.x + (in.w - 11) / 2, in.y + (in.h - 11) / 2, fg);
        return;
    }
    if (k->code == '\n') {
        /* Return: a hooked arrow pointing left. */
        int cx = in.x + in.w / 2, cy = in.y + in.h / 2;
        ui_fb_vline(cx + 6, cy - 5, 6, fg);
        ui_fb_hline(cx - 5, cy, 12, fg);
        ui_fb_line(cx - 5, cy, cx - 2, cy - 3, fg);
        ui_fb_line(cx - 5, cy, cx - 2, cy + 3, fg);
        return;
    }
    const ui_font_t *f =
        (k->code < K_SHIFT && label[0] && utf8_count(label, -1) == 1) ? &ui_font_std
                                                                      : &ui_font_small;
    draw_label(f, in, label, fg);
}

void ui_kbd_draw(void)
{
    if (s_mode == UI_KBD_OFF) {
        return;
    }
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_rect_t kb = ui_silk_kbd_rect();
    ui_fb_fill_rect(kb.x, kb.y, kb.w, kb.h, ui_role(UI_ROLE_SILK_BG));
    for (int r = 0; r < rows(); r++) {
        for (int c = 0; c < row_len(r); c++) {
            draw_key(r, c, false);
        }
    }
    ui_fb_set_clip(&old);
}

void ui_kbd_set_mode(ui_kbd_mode_t mode)
{
    if (mode == UI_KBD_ALPHA) {
        mode = letters_page();
    }
    if (mode == UI_KBD_KANA || mode == UI_KBD_FLICK) {
        ja_choose(mode);
        if (ui_stroke_alphabet() != UI_ALPHA_HIRAGANA && !katakana()) {
            ui_stroke_set_alphabet(UI_ALPHA_HIRAGANA);
        }
    }
    if (mode == UI_KBD_LATIN || mode == UI_KBD_GREEK || mode == UI_KBD_CYR) {
        s_letters = mode;
    }
    s_mode = mode;
    s_nboard = 0;
    s_shift = false;
    s_down_row = s_down_col = -1;
    s_hold_at = 0;
    s_nalt = 0;
    ui_silk_draw();
}

static bool key_at(int x, int y, int *row, int *col)
{
    for (int r = 0; r < rows(); r++) {
        for (int c = 0; c < row_len(r); c++) {
            ui_rect_t kr = key_rect(r, c);
            if (ui_rect_contains(&kr, x, y)) {
                *row = r;
                *col = c;
                return true;
            }
        }
    }
    return false;
}

static void redraw_key(int row, int col, bool pressed)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    draw_key(row, col, pressed);
    ui_fb_set_clip(&old);
}

/* ---- The keyboards to choose from: the language key ----------------------------------- */

typedef struct {
    ui_kbd_mode_t mode;
    ui_alphabet_t alpha;
    char label[48];
} board_t;

#define BOARDS_MAX 7

static board_t s_board[BOARDS_MAX]; /* the list showing */
static int s_board_sel = -1;
static bool s_board_new;            /* the pen that opened it is still where it was */
static bool s_board_write;          /* for the writing area: alphabets, not keyboards */
static ui_rect_t s_board_r, s_board_key; /* the list; the key that opened it */

/* The user's languages written in alphabet a: "English, Deutsch"; "ABC" for none. */
static void board_name(ui_alphabet_t a, char *out, size_t cap)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    out[0] = '\0';
    for (int i = 0; i < n; i++) {
        const lang_info_t *li = lang_info(tags[i]);
        size_t len = strlen(out);
        const char *name = li ? li->name : tags[i];
        if (strncmp(tags[i], "ja", 2) != 0 && (ui_alphabet_t)lang_script(tags[i]) == a &&
            len + strlen(name) + 3 <= cap) {
            snprintf(out + len, cap - len, "%s%s", len ? ", " : "", name);
        }
    }
    if (!out[0]) {
        snprintf(out, cap, "ABC");
    }
}

/* Fills b with the keyboards (or, for the writing area, the alphabets) of the user's languages. */
static int boards(board_t *b, bool writing)
{
    const ui_alphabet_t *a;
    int na = ui_silk_alphabets(&a), n = 0;
    for (int i = 0; i < na && n + 1 < BOARDS_MAX; i++) {
        if (a[i] == UI_ALPHA_HIRAGANA || a[i] == UI_ALPHA_KATAKANA) {
            bool hira = a[i] == UI_ALPHA_HIRAGANA;
            if (writing) {
                b[n] = (board_t){UI_KBD_OFF, a[i], ""};
                snprintf(b[n++].label, sizeof(b->label), "日本語 %s", hira ? "ひらがな" : "カタカナ");
            } else if (hira) {
                b[n++] = (board_t){UI_KBD_KANA, a[i], "日本語 かな"};
                b[n++] = (board_t){UI_KBD_FLICK, a[i], "日本語 フリック"};
                b[n++] = (board_t){UI_KBD_LATIN, a[i], "日本語 ローマ字"};
            }
            continue;
        }
        b[n].mode = a[i] == UI_ALPHA_GREEK      ? UI_KBD_GREEK
                    : a[i] == UI_ALPHA_CYRILLIC ? UI_KBD_CYR
                                                : UI_KBD_LATIN;
        b[n].alpha = a[i];
        board_name(a[i], b[n].label, sizeof(b->label));
        n++;
    }
    return n;
}

static bool board_on(const board_t *b)
{
    if (s_board_write) {
        return b->alpha == ui_stroke_alphabet();
    }
    if (b->mode != s_mode) {
        return false;
    }
    return s_mode != UI_KBD_LATIN || kana_alphabet() == (b->alpha == UI_ALPHA_HIRAGANA);
}

static void board_use(const board_t *b, bool writing)
{
    if (!writing && b->alpha == UI_ALPHA_HIRAGANA) {
        ja_choose(b->mode); /* how kana are typed from now on */
    }
    ui_stroke_set_alphabet(b->alpha);
    if (writing) {
        ui_silk_set_alphabet(b->alpha);
    } else {
        ui_kbd_set_mode(b->mode);
    }
}

/* A tap: the next language's keyboard. Japanese counts once, as kana or romaji. */
static void next_board(void)
{
    board_t b[BOARDS_MAX];
    s_board_write = false;
    int n = boards(b, false), at = 0;
    for (int i = 0; i < n; i++) {
        at = board_on(&b[i]) ? i : at;
    }
    for (int i = 1; i <= n; i++) {
        const board_t *q = &b[(at + i) % n];
        if (q->alpha != UI_ALPHA_HIRAGANA ||
            (b[at].alpha != UI_ALPHA_HIRAGANA && q->mode == ja_board())) {
            board_use(q, false);
            return;
        }
    }
}

static ui_rect_t board_rect(int i)
{
    int h = s_board_r.h / s_nboard;
    return ui_rect(s_board_r.x, s_board_r.y + i * h, s_board_r.w, h);
}

static int board_at(int x, int y)
{
    for (int i = 0; i < s_nboard; i++) {
        ui_rect_t r = board_rect(i);
        if (ui_rect_contains(&r, x, y)) {
            return i;
        }
    }
    return -1;
}

void ui_kbd_list_draw(void)
{
    if (!s_nboard) {
        return;
    }
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    const ui_font_t *f = &ui_font_std;
    ui_rect_t a = ui_rect(s_board_r.x - 1, s_board_r.y - 1, s_board_r.w + 2, s_board_r.h + 2);
    ui_fb_fill_rect(a.x, a.y, a.w, a.h, bg);
    ui_fb_rect(a.x, a.y, a.w, a.h, ink);
    for (int i = 0; i < s_nboard; i++) {
        ui_rect_t r = board_rect(i);
        bool on = i == s_board_sel;
        if (on) {
            ui_fb_fill_rect(r.x, r.y, r.w, r.h, ink);
        }
        int y = ui_text_center_y(f, r.y, r.h);
        if (board_on(&s_board[i])) {
            ui_text_draw(f, r.x + 3, y, "\xe2\x9c\x93", on ? bg : ink); /* the one in use: a tick */
        }
        ui_text_draw_trunc(f, r.x + 16, y, s_board[i].label, r.w - 18, on ? bg : ink);
    }
    ui_fb_set_clip(&old);
}

void ui_kbd_list(bool writing, ui_rect_t key)
{
    s_board_key = key;
    int x = key.x + key.w / 2;
    s_board_write = writing;
    s_nboard = boards(s_board, writing);
    s_board_sel = -1;
    s_board_new = true;
    int w = 60;
    for (int i = 0; i < s_nboard; i++) {
        int tw = ui_text_width(&ui_font_std, s_board[i].label) + 22;
        w = tw > w ? tw : w;
    }
    ui_rect_t kb = writing ? ui_silk_write_rect() : ui_silk_kbd_rect();
    int h = (kb.h - 2) / (s_nboard ? s_nboard : 1);
    h = h > 20 ? 20 : h;
    w = w > kb.w - 4 ? kb.w - 4 : w;
    x -= w / 2;
    x = x + w > kb.x + kb.w - 2 ? kb.x + kb.w - 2 - w : x;
    x = x < kb.x + 2 ? kb.x + 2 : x;
    s_board_r = ui_rect(x, kb.y + (kb.h - h * s_nboard) / 2, w, h * s_nboard);
    ui_silk_draw();
}

bool ui_kbd_list_open(void)
{
    return s_nboard > 0;
}

void ui_kbd_list_close(void)
{
    if (s_nboard) {
        s_nboard = 0;
        ui_silk_draw();
    }
}

/* The pen slides from the key onto a keyboard and lifts, or lifts first and then taps one; a
 * tap beside the list closes it. */
void ui_kbd_list_pen(const evt_t *e)
{
    int x = e->pen.x, y = e->pen.y;
    if (s_board_new && e->type != EVT_PEN_DOWN && ui_rect_contains(&s_board_key, x, y)) {
        s_board_new = e->type != EVT_PEN_UP; /* still on the key: lifted there, it stays open */
        return;
    }
    s_board_new = false;
    int i = board_at(x, y);
    if (e->type != EVT_PEN_UP) {
        if (i != s_board_sel) {
            s_board_sel = i;
            ui_kbd_list_draw();
        }
        return;
    }
    board_t b = s_board[i < 0 ? 0 : i];
    s_nboard = 0;
    if (i >= 0) {
        board_use(&b, s_board_write);
    } else {
        ui_silk_draw();
    }
}

static void activate(const kbd_key_t *k)
{
    if (kana_key(k)) {
        ui_silk_set_alphabet(katakana() ? UI_ALPHA_HIRAGANA : UI_ALPHA_KATAKANA);
        return;
    }
    switch (k->code) {
    case K_SHIFT:
        s_shift = !s_shift;
        ui_kbd_draw(); /* letters change case */
        return;
    case K_ALPHA:
        ui_kbd_set_mode(UI_KBD_ALPHA);
        return;
    case K_NUM:
        ui_kbd_set_mode(UI_KBD_NUM);
        return;
    case K_ACC:
        ui_kbd_set_mode(UI_KBD_ACC);
        return;
    case K_HIDE:
        ui_kbd_set_mode(UI_KBD_OFF);
        return;
    case K_LANG:
        next_board();
        return;
    case K_KATA:
        ui_silk_set_alphabet(katakana() ? UI_ALPHA_HIRAGANA : UI_ALPHA_KATAKANA);
        return;
    case K_LATIN:
        ui_kbd_set_mode(UI_KBD_LATIN);
        return;
    case K_GREEK:
        ui_kbd_set_mode(UI_KBD_GREEK);
        return;
    case K_CYR:
        ui_kbd_set_mode(UI_KBD_CYR);
        return;
    default:
        break;
    }
    unsigned ch = key_code(k);
    if (s_shift) {
        ch = utf8_upper(ch);
    }
    evt_post_char(ch);
    if (s_shift) {
        s_shift = false; /* one letter only */
        ui_kbd_draw();
    }
}

/* ---- Holding a key: its other forms --------------------------------------------------- */

/* The choices for key code k (as on the letters and numbers pages); returns how many. */
static int hold_choices(unsigned k, uint16_t out[HOLD_MAX])
{
    int n = 0;
    if (s_shift) {
        k = utf8_upper(k);
    }
    for (unsigned i = 0; i < sizeof(k_hold_sym) / sizeof(k_hold_sym[0]); i++) {
        if (k_hold_sym[i].key == utf8_lower(k)) {
            for (int j = 0; j < 6 && k_hold_sym[i].more[j] && n < HOLD_MAX; j++) { /* symbols */
                out[n++] = k_hold_sym[i].more[j];
            }
            return n;
        }
    }
    if (k >= 0x3041 && k <= 0x30F6) { /* が; ば ぱ; っ づ */
        for (uint32_t c = ui_kana_mark(k); c != k; c = ui_kana_mark(c)) {
            out[n++] = (uint16_t)c;
        }
        return n;
    }
    return ui_accent_forms(k, out, HOLD_MAX); /* the letter's: è é ê ë ... */
}

/* Choice i's box: a key's size, in a row over the next row of keys (the one above, or
 * below for the top row), centred on the held key and kept on the keyboard. */
static ui_rect_t alt_rect(int i)
{
    kbd_geom_t g = geom();
    ui_rect_t key = key_rect(s_down_row, s_down_col);
    int w = g.unit_w, total = s_nalt * w;
    ui_rect_t kb = ui_silk_kbd_rect();
    int x0 = key.x + key.w / 2 - total / 2;
    x0 = x0 + total > kb.x + kb.w - 1 ? kb.x + kb.w - 1 - total : x0;
    x0 = x0 < kb.x + 1 ? kb.x + 1 : x0;
    return ui_rect(x0 + i * w, g.y + s_alt_row * g.key_h, w, g.key_h);
}

static void draw_alts(void)
{
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    ui_rect_t a = alt_rect(0), b = alt_rect(s_nalt - 1);
    ui_rect_t all = ui_rect(a.x - 1, a.y - 1, b.x + b.w - a.x + 2, a.h + 2);
    ui_fb_fill_rect(all.x, all.y, all.w, all.h, bg);
    ui_fb_rect(all.x, all.y, all.w, all.h, ink);
    for (int i = 0; i < s_nalt; i++) {
        ui_rect_t r = alt_rect(i);
        ui_rect_t in = ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
        bool on = i == s_alt_sel;
        ui_fill_round_rect(in, 2, on ? ink : bg);
        ui_draw_round_rect(in, 2, ink);
        char t[5];
        t[utf8_encode(s_alt[i], t)] = '\0';
        draw_label(&ui_font_std, in, t, on ? bg : ink);
    }
    ui_fb_set_clip(&old);
}

static void close_alts(void)
{
    s_nalt = 0;
    s_alt_sel = -1;
    ui_kbd_draw();
}

void ui_kbd_tick(void)
{
    if (!s_hold_at || s_nalt || s_down_row < 0 || !s_pressed) {
        return;
    }
    uint64_t now = hal_time_ms();
    if (now < s_hold_at) {
        os_set_timeout((int32_t)(s_hold_at - now));
        return;
    }
    s_hold_at = 0;
    if (row_keys(s_down_row)[s_down_col].code == K_LANG) {
        ui_rect_t k = key_rect(s_down_row, s_down_col);
        s_down_row = s_down_col = -1;
        s_pressed = false;
        ui_kbd_list(false, k);
        return;
    }
    uint16_t c[HOLD_MAX];
    int n = hold_choices(key_code(&row_keys(s_down_row)[s_down_col]), c);
    if (n == 0) {
        return;
    }
    for (int i = 0; i < n; i++) {
        s_alt[i] = c[i]; /* in the letter's case already */
    }
    s_nalt = n;
    s_alt_sel = -1;
    s_alt_row = s_down_row > 0 ? s_down_row - 1 : 1;
    draw_alts();
}

bool ui_kbd_holding(void)
{
    return s_hold_at != 0 || s_nalt > 0;
}

static int alt_at(int x, int y)
{
    for (int i = 0; i < s_nalt; i++) {
        ui_rect_t r = alt_rect(i);
        if (ui_rect_contains(&r, x, y)) {
            return i;
        }
    }
    return -1;
}

/* The pen while the choices show: moving picks one, lifting types it (or nothing, off
 * them). */
static void alts_pen(const evt_t *e)
{
    int i = alt_at(e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_MOVE) {
        if (i != s_alt_sel) {
            s_alt_sel = i;
            draw_alts();
        }
        return;
    }
    if (e->type == EVT_PEN_UP) {
        unsigned ch = i >= 0 ? s_alt[i] : 0;
        s_down_row = s_down_col = -1;
        s_pressed = false;
        close_alts();
        if (ch) {
            evt_post_char(ch);
            if (s_shift) {
                s_shift = false;
                ui_kbd_draw();
            }
        }
    }
}

/* ---- Flicking ---- */

static int s_flick_key = -1; /* k_flick's key under the pen */
static int s_flick_way;      /* 0 touched, 1-4 left, up, right, down */
static int s_flick_x, s_flick_y;
static int s_tap_key = -1, s_tap_way; /* the key tapped last and the kana it gave, for tapping again */
static uint64_t s_tap_ms;
#define FLICK_AGAIN_MS 1000 /* tapping a key again this soon: its next kana in place of the last */

static int flick_of(unsigned code)
{
    for (unsigned i = 0; i < sizeof(k_flick) / sizeof(k_flick[0]); i++) {
        if (k_flick[i].key == code) {
            return (int)i;
        }
    }
    return -1;
}

static unsigned flick_char(int key, int way)
{
    unsigned c = k_flick[key].way[way];
    return c >= 0x3041 && c <= 0x3096 && katakana() ? c + 0x60u : c;
}

/* The five kana around the key held, the one the pen points at dark; kept on the keyboard. */
static void draw_flick(void)
{
    ui_rect_t key = key_rect(s_down_row, s_down_col), kb = ui_silk_kbd_rect();
    int c = geom().key_h + 2;
    int cx = key.x + key.w / 2, cy = key.y + key.h / 2;
    cx = cx - c * 3 / 2 < kb.x + 1 ? kb.x + 1 + c * 3 / 2 : cx;
    cx = cx + c * 3 / 2 > kb.x + kb.w - 1 ? kb.x + kb.w - 1 - c * 3 / 2 : cx;
    cy = cy - c * 3 / 2 < kb.y + 1 ? kb.y + 1 + c * 3 / 2 : cy;
    cy = cy + c * 3 / 2 > kb.y + kb.h - 1 ? kb.y + kb.h - 1 - c * 3 / 2 : cy;
    static const int8_t dx[5] = {0, -1, 0, 1, 0}, dy[5] = {0, 0, -1, 0, 1};
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t ink = ui_role(UI_ROLE_SILK_INK), bg = ui_role(UI_ROLE_SILK_BG);
    for (int w = 0; w < 5; w++) {
        unsigned ch = flick_char(s_flick_key, w);
        if (!ch) {
            continue;
        }
        ui_rect_t r = ui_rect(cx - c / 2 + dx[w] * c, cy - c / 2 + dy[w] * c, c, c);
        bool on = w == s_flick_way;
        ui_fb_fill_rect(r.x, r.y, r.w, r.h, on ? ink : bg);
        ui_fb_rect(r.x, r.y, r.w, r.h, ink);
        char t[5];
        t[utf8_encode(ch, t)] = '\0';
        draw_label(&ui_font_std, ui_rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2), t, on ? bg : ink);
    }
    ui_fb_set_clip(&old);
}

static bool flick_pen(const evt_t *e)
{
    int row, col;
    if (e->type == EVT_PEN_DOWN) {
        s_flick_key = -1;
        if (s_mode == UI_KBD_FLICK && key_at(e->pen.x, e->pen.y, &row, &col) &&
            flick_of(row_keys(row)[col].code) != s_tap_key) {
            s_tap_key = -1; /* another key: tapping again starts over */
        }
        if (s_mode != UI_KBD_FLICK || !key_at(e->pen.x, e->pen.y, &row, &col) ||
            flick_of(row_keys(row)[col].code) < 0) {
            return false;
        }
        snd_key();
        s_flick_key = flick_of(row_keys(row)[col].code);
        s_flick_way = 0;
        s_flick_x = e->pen.x;
        s_flick_y = e->pen.y;
        s_down_row = row;
        s_down_col = col;
        draw_flick();
        return true;
    }
    if (s_flick_key < 0) {
        return false;
    }
    int dx = e->pen.x - s_flick_x, dy = e->pen.y - s_flick_y, way = 0;
    if (abs(dx) + abs(dy) >= 8) {
        way = abs(dx) >= abs(dy) ? (dx < 0 ? 1 : 3) : (dy < 0 ? 2 : 4);
    }
    way = k_flick[s_flick_key].way[way] ? way : 0;
    if (e->type == EVT_PEN_MOVE) {
        if (way != s_flick_way) {
            s_flick_way = way;
            draw_flick();
        }
        return true;
    }
    if (e->type == EVT_PEN_UP) {
        uint64_t now = hal_time_ms();
        bool tapped = way == 0;
        bool again = tapped && s_tap_key == s_flick_key && now - s_tap_ms < FLICK_AGAIN_MS;
        if (again) { /* the kana after the one given last, in its place: か き く け こ か ... */
            way = s_tap_way;
            do {
                way = (way + 1) % 5;
            } while (!k_flick[s_flick_key].way[way]);
        }
        unsigned ch = flick_char(s_flick_key, way);
        s_tap_key = tapped ? s_flick_key : -1; /* only taps go round */
        s_tap_way = way;
        s_tap_ms = now;
        s_flick_key = -1;
        s_down_row = s_down_col = -1;
        ui_silk_draw(); /* the cross goes */
        if (again) {
            evt_post_char('\b');
        }
        evt_post_char(ch);
    }
    return true;
}

void ui_kbd_pen(const evt_t *e)
{
    int row, col;
    if (flick_pen(e)) {
        return;
    }
    if (s_nalt) {
        alts_pen(e);
        return;
    }
    bool hit = key_at(e->pen.x, e->pen.y, &row, &col);
    switch (e->type) {
    case EVT_PEN_DOWN:
        if (s_nalt) {
            close_alts(); /* left showing: a new tap starts again */
        }
        s_down_row = hit ? row : -1;
        s_down_col = hit ? col : -1;
        s_pressed = hit;
        s_hold_at = 0;
        if (hit) {
            snd_key();
            redraw_key(row, col, true);
            if (s_mode != UI_KBD_ACC) {
                s_hold_at = hal_time_ms() + UI_HOLD_MS;
                os_set_timeout(UI_HOLD_MS);
            }
        }
        break;
    case EVT_PEN_MOVE:
        if (s_down_row >= 0) {
            bool on = hit && row == s_down_row && col == s_down_col;
            if (on != s_pressed) {
                s_pressed = on;
                s_hold_at = on ? s_hold_at : 0; /* slid off: no choices */
                redraw_key(s_down_row, s_down_col, on);
            }
        }
        break;
    case EVT_PEN_UP:
        s_hold_at = 0;
        if (s_down_row >= 0) {
            int r = s_down_row, c = s_down_col;
            s_down_row = s_down_col = -1;
            s_pressed = false;
            redraw_key(r, c, false);
            if (hit && row == r && col == c) {
                activate(&row_keys(r)[c]);
            }
        }
        break;
    default:
        break;
    }
}
