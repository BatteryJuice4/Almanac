#include "ui/accent.h"

#include <stdbool.h>

#include "ui/font.h"
#include "ui/utf8.h"

/* For each accent: a lower-case letter, then the letter with it, and so on (UTF-8). */
/* clang-format off */
static const char *const k_add[] = {
    [UI_ACC_ACUTE] = "a\xc3\xa1" "e\xc3\xa9" "i\xc3\xad" "o\xc3\xb3" "u\xc3\xba" "y\xc3\xbd"
                     "c\xc4\x87" "n\xc5\x84" "s\xc5\x9b" "z\xc5\xba" "l\xc4\xba" "r\xc5\x95"
                     /* Greek tonos: ά έ ή ί ό ύ ώ; Macedonian ѓ ќ */
                     "\xce\xb1\xce\xac" "\xce\xb5\xce\xad" "\xce\xb7\xce\xae" "\xce\xb9\xce\xaf"
                     "\xce\xbf\xcf\x8c" "\xcf\x85\xcf\x8d" "\xcf\x89\xcf\x8e"
                     "\xd0\xb3\xd1\x93" "\xd0\xba\xd1\x9c",
    [UI_ACC_GRAVE] = "a\xc3\xa0" "e\xc3\xa8" "i\xc3\xac" "o\xc3\xb2" "u\xc3\xb9"
                     "\xd0\xb5\xd1\x90" "\xd0\xb8\xd1\x9d", /* ѐ ѝ */
    [UI_ACC_CIRCUMFLEX] = "a\xc3\xa2" "e\xc3\xaa" "i\xc3\xae" "o\xc3\xb4" "u\xc3\xbb"
                          "c\xc4\x89" "g\xc4\x9d" "h\xc4\xa5" "j\xc4\xb5" "s\xc5\x9d"
                          "w\xc5\xb5" "y\xc5\xb7",
    [UI_ACC_TILDE] = "a\xc3\xa3" "n\xc3\xb1" "o\xc3\xb5" "i\xc4\xa9" "u\xc5\xa9",
    [UI_ACC_DIAERESIS] = "a\xc3\xa4" "e\xc3\xab" "i\xc3\xaf" "o\xc3\xb6" "u\xc3\xbc" "y\xc3\xbf"
                         /* Greek ϊ ϋ, Russian ё, Ukrainian ї */
                         "\xce\xb9\xcf\x8a" "\xcf\x85\xcf\x8b" "\xd0\xb5\xd1\x91" "\xd1\x96\xd1\x97",
    [UI_ACC_CARON] = "c\xc4\x8d" "d\xc4\x8f" "e\xc4\x9b" "n\xc5\x88" "r\xc5\x99" "s\xc5\xa1"
                     "z\xc5\xbe" "t\xc5\xa5" "l\xc4\xbe",
    [UI_ACC_RING] = "a\xc3\xa5" "u\xc5\xaf",
};
/* clang-format on */

uint32_t ui_accent_add(uint32_t letter, ui_accent_t accent)
{
    if (accent < UI_ACC_ACUTE || accent > UI_ACC_RING) {
        return 0;
    }
    uint32_t low = utf8_lower(letter);
    bool upper = low != letter;
    for (const char *p = k_add[accent]; *p;) {
        int n;
        uint32_t base = utf8_decode(p, -1, &n);
        p += n;
        uint32_t with = utf8_decode(p, -1, &n);
        p += n;
        if (base == low) {
            uint32_t r = upper ? utf8_upper(with) : with;
            return ui_font_has(&ui_font_std, r) ? r : 0;
        }
    }
    return 0;
}

/* Letters with no accent mark that belong with a letter: Latin ligatures and letters, and
 * the Cyrillic letters other languages than Russian add (Ukrainian є ґ ї, Serbian ђ ћ љ њ
 * џ ј, Macedonian ѕ), under the Russian letter closest in sound or shape. */
static const struct {
    uint16_t letter;
    uint16_t more[3];
} k_extra[] = {
    {'a', {0xE6}},           {'o', {0x153}}, {'s', {0xDF}},
    {'d', {0xF0}},           {'t', {0xFE}},  {0x3C3, {0x3C2}}, /* σ: ς */
    {0x435, {0x454}},                                          /* е: є */
    {0x44D, {0x454}},                                          /* э: є */
    {0x438, {0x456, 0x457}},                                   /* и: і ї */
    {0x433, {0x491}},                                          /* г: ґ */
    {0x434, {0x452, 0x45F}},                                   /* д: ђ џ */
    {0x447, {0x45B, 0x45F}},                                   /* ч: ћ џ */
    {0x446, {0x45F}},                                          /* ц: џ */
    {0x43B, {0x459}},                                          /* л: љ */
    {0x43D, {0x45A}},                                          /* н: њ */
    {0x439, {0x458}},                                          /* й: ј */
    {0x437, {0x455}},                                          /* з: ѕ */
};

/* The accented forms of a base letter (lower case: low) the fonts draw. */
static int add_bases(uint32_t low, bool upper, uint16_t *out, int n, int cap)
{
    for (int i = 0; i < ui_font_nbases && n < cap; i++) {
        uint32_t cp = ui_font_bases[i][0];
        if (ui_font_bases[i][1] == low && cp >= 0xC0 && utf8_is_letter(cp) &&
            ui_font_has(&ui_font_std, cp)) {
            uint32_t r = upper ? utf8_upper(cp) : cp;
            if (r < 0x80 || (r != cp && !ui_font_has(&ui_font_std, r))) { /* ı's capital is I */
                continue; /* a capital the fonts don't draw */
            }
            out[n++] = (uint16_t)r;
        }
    }
    return n;
}

static int add_extras(uint32_t letter, uint32_t low, bool upper, uint16_t *out, int n, int cap)
{
    for (unsigned i = 0; i < sizeof(k_extra) / sizeof(k_extra[0]); i++) {
        if (k_extra[i].letter == low) {
            for (int j = 0; j < 3 && k_extra[i].more[j] && n < cap; j++) {
                uint32_t r = upper ? utf8_upper(k_extra[i].more[j]) : k_extra[i].more[j];
                if (r == letter) {
                    continue; /* ς's capital is Σ */
                }
                out[n++] = (uint16_t)r; /* ß stays ß */
            }
        }
    }
    return n;
}

int ui_accent_forms(uint32_t letter, uint16_t *out, int cap)
{
    uint32_t low = utf8_lower(letter);
    bool upper = low != letter;
    if (!((low >= 'a' && low <= 'z') || (low >= 0x3B1 && low <= 0x3C9) ||
          (low >= 0x430 && low <= 0x45F))) {
        return 0; /* the base letters of Latin, Greek and Cyrillic */
    }
    if (low >= 0x430) { /* Cyrillic: the other languages' own letters first (и: і ї й ѝ) */
        int n = add_extras(letter, low, upper, out, 0, cap);
        return add_bases(low, upper, out, n, cap);
    }
    int n = add_bases(low, upper, out, 0, cap);
    return add_extras(letter, low, upper, out, n, cap);
}
