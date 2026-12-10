#include "ui/accent.h"

#include <stdbool.h>

#include "ui/font.h"
#include "ui/utf8.h"

/* For each accent: a letter, then the letter with it, and so on (UTF-8). */
static const char *const k_add[] = {
    [UI_ACC_ACUTE] = "a\xc3\xa1" "e\xc3\xa9" "i\xc3\xad" "o\xc3\xb3" "u\xc3\xba" "y\xc3\xbd"
                     "c\xc4\x87" "n\xc5\x84" "s\xc5\x9b" "z\xc5\xba" "l\xc4\xba" "r\xc5\x95",
    [UI_ACC_GRAVE] = "a\xc3\xa0" "e\xc3\xa8" "i\xc3\xac" "o\xc3\xb2" "u\xc3\xb9",
    [UI_ACC_CIRCUMFLEX] = "a\xc3\xa2" "e\xc3\xaa" "i\xc3\xae" "o\xc3\xb4" "u\xc3\xbb"
                          "c\xc4\x89" "g\xc4\x9d" "h\xc4\xa5" "j\xc4\xb5" "s\xc5\x9d"
                          "w\xc5\xb5" "y\xc5\xb7",
    [UI_ACC_TILDE] = "a\xc3\xa3" "n\xc3\xb1" "o\xc3\xb5" "i\xc4\xa9" "u\xc5\xa9",
    [UI_ACC_DIAERESIS] = "a\xc3\xa4" "e\xc3\xab" "i\xc3\xaf" "o\xc3\xb6" "u\xc3\xbc" "y\xc3\xbf",
    [UI_ACC_CARON] = "c\xc4\x8d" "d\xc4\x8f" "e\xc4\x9b" "n\xc5\x88" "r\xc5\x99" "s\xc5\xa1"
                     "z\xc5\xbe" "t\xc5\xa5" "l\xc4\xbe",
    [UI_ACC_RING] = "a\xc3\xa5" "u\xc5\xaf",
};

uint32_t ui_accent_add(uint32_t letter, ui_accent_t accent)
{
    if (accent < UI_ACC_ACUTE || accent > UI_ACC_RING) {
        return 0;
    }
    uint32_t low = utf8_lower(letter);
    bool upper = low != letter;
    for (const char *p = k_add[accent]; *p;) {
        int n;
        uint32_t base = (unsigned char)*p++;
        uint32_t with = utf8_decode(p, -1, &n);
        p += n;
        if (base == low) {
            uint32_t r = upper ? utf8_upper(with) : with;
            return ui_font_has(&ui_font_std, r) ? r : 0;
        }
    }
    return 0;
}

/* Letters with no accent mark that belong with a letter. */
static const struct {
    char letter;
    uint16_t more[2];
} k_extra[] = {
    {'a', {0xE6}}, {'o', {0x153}}, {'s', {0xDF}}, {'d', {0xF0}}, {'t', {0xFE}},
};

int ui_accent_forms(uint32_t letter, uint16_t *out, int cap)
{
    uint32_t low = utf8_lower(letter);
    bool upper = low != letter;
    if (low < 'a' || low > 'z') {
        return 0;
    }
    int n = 0;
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
    for (unsigned i = 0; i < sizeof(k_extra) / sizeof(k_extra[0]); i++) {
        if ((uint32_t)k_extra[i].letter == low) {
            for (int j = 0; j < 2 && k_extra[i].more[j] && n < cap; j++) {
                uint32_t r = upper ? utf8_upper(k_extra[i].more[j]) : k_extra[i].more[j];
                out[n++] = (uint16_t)r; /* ß stays ß */
            }
        }
    }
    return n;
}
