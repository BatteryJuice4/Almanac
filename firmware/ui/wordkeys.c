/* wordkeys.c — words on number keys (wordkeys.h). */
#include "ui/wordkeys.h"

#include <stdio.h>
#include <string.h>

#include "os/evt.h"
#include "os/keypad.h"
#include "os/tr.h"
#include "os/words.h"
#include "ui/font.h"
#include "ui/utf8.h"

#define KEYS  24 /* letters of a word */
#define CANDS 10

typedef struct {
    const ui_field_t *fd; /* NULL: no word is being typed */
    uint16_t end;
    char keys[KEYS + 1];
    int n;
    int pick, count; /* which candidate shows, of how many */
    int capitals;    /* 0: as the word is written, 1: its first letter, 2: all */
    char word[WORDS_MAX]; /* the candidate as the lists have it */
    char text[WORDS_MAX]; /* as it stands in the field */
} word_t;

static word_t s_w;

static char s_cand[CANDS][WORDS_MAX];

int ui_wordkeys_len(const ui_field_t *fd)
{
    int n = (int)strlen(s_w.text);
    if (!s_w.fd || fd != s_w.fd || fd->cursor != s_w.end || fd->sel_start != fd->sel_end ||
        n > fd->cursor || fd->cursor > fd->len || memcmp(fd->buf + fd->cursor - n, s_w.text, (size_t)n)) {
        return 0;
    }
    return n;
}

static void cased(const char *w, char *out)
{
    int k = 0;
    bool first = true;
    while (*w) {
        int len;
        uint32_t cp = utf8_decode(w, -1, &len);
        w += len > 0 ? len : 1;
        if (s_w.capitals == 2 || (s_w.capitals == 1 && first && utf8_is_letter(cp))) {
            cp = utf8_upper(cp);
        }
        first = first && !utf8_is_letter(cp);
        char b[4];
        int bl = utf8_encode(cp, b);
        if (k + bl >= WORDS_MAX) {
            break;
        }
        memcpy(out + k, b, (size_t)bl);
        k += bl;
    }
    out[k] = '\0';
}

/* Puts word in the field in place of what stands there. */
static void put(ui_form_t *f, ui_widget_t *w, const char *word)
{
    ui_field_t *fd = w->data;
    char text[WORDS_MAX];
    int old = ui_wordkeys_len(fd);
    snprintf(s_w.word, sizeof(s_w.word), "%s", word);
    cased(s_w.word, text);
    const ui_field_t *was = s_w.fd;
    char before[WORDS_MAX];
    memcpy(before, s_w.text, sizeof(before));
    s_w.fd = fd;
    s_w.end = (uint16_t)(fd->cursor - old + (int)strlen(text));
    memcpy(s_w.text, text, sizeof(s_w.text)); /* for the drawing in there */
    if (!ui_field_type_over(f, w, old, text)) { /* the field is full */
        s_w.fd = was;
        s_w.end = fd->cursor;
        memcpy(s_w.text, before, sizeof(s_w.text));
    }
}

/* The candidates for the keys pressed; false if no word begins so. */
static bool look(void)
{
    bool part;
    s_w.pick = 0;
    s_w.count = words_by_keys(s_w.keys, s_w.n, s_cand, CANDS, &part);
    bool any = s_w.count > 0;
    if (s_w.n == 1) { /* one key: its letters too */
        for (int i = 0; s_w.count < CANDS; i++) {
            char b[5];
            uint32_t cp = keypad_letter(s_w.keys[0] - '0', i);
            if (!utf8_is_letter(cp)) {
                break;
            }
            b[utf8_encode(cp, b)] = '\0';
            int j = 0;
            while (j < s_w.count && strcmp(s_cand[j], b)) {
                j++;
            }
            if (j == s_w.count) {
                snprintf(s_cand[s_w.count++], WORDS_MAX, "%s", b);
            }
        }
    }
    return any || s_w.count > 0;
}

void ui_wordkeys_end(ui_form_t *f)
{
    const ui_field_t *fd = s_w.fd;
    if (!fd) {
        return;
    }
    bool on = ui_wordkeys_len(fd) > 0;
    s_w.fd = NULL;
    if (!on) {
        return;
    }
    if (s_w.pick > 0 && s_w.n > 1) {
        words_picked(s_w.word);
    }
    ui_widget_t *w = f->focus ? ui_form_get(f, f->focus) : NULL;
    if (w && w->kind == UI_FIELD && w->data == fd) {
        ui_form_draw_widget(f, w->id); /* without its line */
    }
}

/* All the words it could be, and spelling one that is in no list. */
static void list(ui_form_t *f, ui_widget_t *w)
{
    char shown[CANDS][WORDS_MAX];
    const char *items[CANDS + 1];
    const ui_font_t *fn = w->font ? w->font : &ui_font_std;
    int wide = ui_text_width(fn, tr("Spell..."));
    for (int i = 0; i < s_w.count; i++) {
        cased(s_cand[i], shown[i]);
        items[i] = shown[i];
        int x = ui_text_width(fn, shown[i]);
        wide = x > wide ? x : wide;
    }
    items[s_w.count] = tr("Spell...");
    int x, y;
    ui_field_place(w, ((ui_field_t *)w->data)->cursor - (int)strlen(s_w.text), &x, &y);
    wide += 16;
    x = x + wide > ui_app_width() - 3 ? ui_app_width() - 3 - wide : x;
    ui_list_t l = {.items = items, .count = (int16_t)(s_w.count + 1),
                   .sel = (int16_t)(s_w.pick + 1)};
    int c = ui_popup_list(&l, ui_rect(x < 1 ? 1 : x, y, wide, 0), 8);
    if (c >= 0 && c < s_w.count) {
        s_w.pick = c;
        put(f, w, s_cand[c]);
        ui_wordkeys_end(f);
    } else if (c == s_w.count) {
        char t[WORDS_MAX];
        snprintf(t, sizeof(t), "%s", s_w.text);
        word_t keep = s_w; /* typing in the dialog ends the word out here */
        bool ok = ui_prompt_spelled("Spell", "Word:", t, sizeof(t)) && t[0];
        s_w = keep;
        if (ok) {
            s_w.capitals = 0;
            put(f, w, t);
            s_w.pick = 0;
            ui_wordkeys_end(f);
            if (!words_known(t, -1)) {
                words_learn(t, -1, true);
            }
            words_picked(t);
        }
    }
}

static void shorten(ui_form_t *f, ui_widget_t *w)
{
    s_w.keys[--s_w.n] = '\0';
    if (s_w.n == 0) {
        put(f, w, "");
        s_w.fd = NULL;
        return;
    }
    if (look()) {
        put(f, w, s_cand[0]);
        return;
    }
    char t[WORDS_MAX]; /* still no word: one letter less */
    snprintf(t, sizeof(t), "%s", s_w.word);
    t[utf8_prev(t, (int)strlen(t))] = '\0';
    put(f, w, t);
}

static void press(ui_form_t *f, ui_widget_t *w, int d)
{
    bool on = ui_wordkeys_len(w->data) > 0;
    if (d <= 1) { /* a space, or . , ? !: an apostrophe is left out (dont: don't) */
        ui_wordkeys_end(f);
        if (d) {
            keypad_tap(1); /* . , ? ! as without words */
        } else {
            ui_field_insert(f, w->id, ' ');
        }
        return;
    }
    if (!on) {
        ui_wordkeys_end(f);
        memset(&s_w, 0, sizeof(s_w));
        s_w.capitals = keypad_take_capitals();
    }
    if (s_w.n == KEYS) {
        return;
    }
    s_w.keys[s_w.n++] = (char)('0' + d);
    s_w.keys[s_w.n] = '\0';
    if (look()) {
        put(f, w, s_cand[0]);
        return;
    }
    char t[WORDS_MAX], b[5]; /* no such word: its letters, to be spelled (Down) */
    b[utf8_encode(keypad_letter(d, 0), b)] = '\0';
    snprintf(t, sizeof(t), "%.50s%s", s_w.word, b);
    put(f, w, t);
}

bool ui_wordkeys_key(ui_form_t *f, ui_widget_t *w, uint16_t code)
{
    ui_field_t *fd = w->data;
    bool on = ui_wordkeys_len(fd) > 0;
    if (code >= KEY_WORDS && code <= KEY_WORDS + 9) {
        press(f, w, code - KEY_WORDS);
        return true;
    }
    if (code >= KEY_WORDS_HELD && code <= KEY_WORDS_HELD + 9) {
        if (on) {
            shorten(f, w);
            ui_wordkeys_end(f);
        } else {
            ui_field_insert(f, w->id, '\b'); /* the space of 0 */
        }
        ui_field_insert(f, w->id, '0' + code - KEY_WORDS_HELD);
        return true;
    }
    switch (code) {
    case KEY_WORDS_STAR:
        if (on && s_w.count > 1) {
            s_w.pick = (s_w.pick + 1) % s_w.count;
            put(f, w, s_cand[s_w.pick]);
            return true;
        }
        ui_wordkeys_end(f);
        int c = ui_pick_symbol();
        if (c) {
            ui_field_insert(f, w->id, (unsigned)c);
        }
        return true;
    case KEY_WORDS_HASH:
        if (on) {
            s_w.capitals = (s_w.capitals + 1) % 3;
            char t[WORDS_MAX];
            memcpy(t, s_w.word, sizeof(t));
            put(f, w, t);
        } else {
            keypad_next_mode();
        }
        return true;
    case KEY_WORDS_BACK:
        if (on) {
            shorten(f, w);
        } else {
            ui_field_insert(f, w->id, '\b');
        }
        return true;
    case KEY_DOWN:
        if (on) {
            list(f, w);
            return true;
        }
        break;
    default:
        break;
    }
    ui_wordkeys_end(f);
    return false;
}
