#include "ui/kana.h"

#include <string.h>

#include "ui/utf8.h"

/* Romaji and its hiragana. Sorted by nothing: looked through only as a letter is typed. */
static const struct {
    char in[5];
    char out[7]; /* one or two kana */
} k_kana[] = {
    {"a", "あ"},    {"i", "い"},    {"u", "う"},    {"e", "え"},    {"o", "お"},
    {"ka", "か"},   {"ki", "き"},   {"ku", "く"},   {"ke", "け"},   {"ko", "こ"},
    {"sa", "さ"},   {"si", "し"},   {"shi", "し"},  {"su", "す"},   {"se", "せ"},
    {"so", "そ"},   {"ta", "た"},   {"ti", "ち"},   {"chi", "ち"},  {"tu", "つ"},
    {"tsu", "つ"},  {"te", "て"},   {"to", "と"},   {"na", "な"},   {"ni", "に"},
    {"nu", "ぬ"},   {"ne", "ね"},   {"no", "の"},   {"ha", "は"},   {"hi", "ひ"},
    {"hu", "ふ"},   {"fu", "ふ"},   {"he", "へ"},   {"ho", "ほ"},   {"ma", "ま"},
    {"mi", "み"},   {"mu", "む"},   {"me", "め"},   {"mo", "も"},   {"ya", "や"},
    {"yu", "ゆ"},   {"yo", "よ"},   {"ra", "ら"},   {"ri", "り"},   {"ru", "る"},
    {"re", "れ"},   {"ro", "ろ"},   {"wa", "わ"},   {"wo", "を"},   {"nn", "ん"},
    {"n'", "ん"},   {"ga", "が"},   {"gi", "ぎ"},   {"gu", "ぐ"},   {"ge", "げ"},
    {"go", "ご"},   {"za", "ざ"},   {"zi", "じ"},   {"ji", "じ"},   {"zu", "ず"},
    {"ze", "ぜ"},   {"zo", "ぞ"},   {"da", "だ"},   {"di", "ぢ"},   {"du", "づ"},
    {"de", "で"},   {"do", "ど"},   {"ba", "ば"},   {"bi", "び"},   {"bu", "ぶ"},
    {"be", "べ"},   {"bo", "ぼ"},   {"pa", "ぱ"},   {"pi", "ぴ"},   {"pu", "ぷ"},
    {"pe", "ぺ"},   {"po", "ぽ"},   {"kya", "きゃ"}, {"kyu", "きゅ"}, {"kyo", "きょ"},
    {"sya", "しゃ"}, {"syu", "しゅ"}, {"syo", "しょ"}, {"sha", "しゃ"}, {"shu", "しゅ"},
    {"sho", "しょ"}, {"she", "しぇ"}, {"tya", "ちゃ"}, {"tyu", "ちゅ"}, {"tyo", "ちょ"},
    {"cha", "ちゃ"}, {"chu", "ちゅ"}, {"cho", "ちょ"}, {"che", "ちぇ"}, {"nya", "にゃ"},
    {"nyu", "にゅ"}, {"nyo", "にょ"}, {"hya", "ひゃ"}, {"hyu", "ひゅ"}, {"hyo", "ひょ"},
    {"mya", "みゃ"}, {"myu", "みゅ"}, {"myo", "みょ"}, {"rya", "りゃ"}, {"ryu", "りゅ"},
    {"ryo", "りょ"}, {"gya", "ぎゃ"}, {"gyu", "ぎゅ"}, {"gyo", "ぎょ"}, {"zya", "じゃ"},
    {"zyu", "じゅ"}, {"zyo", "じょ"}, {"ja", "じゃ"},  {"ju", "じゅ"},  {"jo", "じょ"},
    {"je", "じぇ"},  {"jya", "じゃ"}, {"jyu", "じゅ"}, {"jyo", "じょ"}, {"bya", "びゃ"},
    {"byu", "びゅ"}, {"byo", "びょ"}, {"pya", "ぴゃ"}, {"pyu", "ぴゅ"}, {"pyo", "ぴょ"},
    {"fa", "ふぁ"},  {"fi", "ふぃ"},  {"fe", "ふぇ"},  {"fo", "ふぉ"},  {"va", "ゔぁ"},
    {"vi", "ゔぃ"},  {"vu", "ゔ"},   {"ve", "ゔぇ"},  {"vo", "ゔぉ"},  {"wi", "うぃ"},
    {"we", "うぇ"},  {"thi", "てぃ"}, {"dhi", "でぃ"}, {"dhu", "でゅ"}, {"twu", "とぅ"},
    {"dwu", "どぅ"}, {"tsa", "つぁ"}, {"tse", "つぇ"}, {"tso", "つぉ"}, {"xa", "ぁ"},
    {"xi", "ぃ"},   {"xu", "ぅ"},   {"xe", "ぇ"},   {"xo", "ぉ"},   {"la", "ぁ"},
    {"li", "ぃ"},   {"lu", "ぅ"},   {"le", "ぇ"},   {"lo", "ぉ"},   {"xya", "ゃ"},
    {"xyu", "ゅ"},  {"xyo", "ょ"},  {"lya", "ゃ"},  {"lyu", "ゅ"},  {"lyo", "ょ"},
    {"xtu", "っ"},  {"ltu", "っ"},  {"xwa", "ゎ"},  {"lwa", "ゎ"},
};

static bool vowel(char c)
{
    return c && strchr("aiueo", c) != NULL;
}

typedef struct {
    char *out;
    int n;
    bool kata;
} kout_t;

static void put_cp(kout_t *o, uint32_t cp)
{
    if (o->kata && cp >= 0x3041 && cp <= 0x3096) {
        cp += 0x60;
    }
    if (o->n + 4 < KANA_OUT) {
        o->n += utf8_encode(cp, o->out + o->n);
    }
}

static void put_str(kout_t *o, const char *s)
{
    int len;
    for (; *s; s += len) {
        put_cp(o, utf8_decode(s, -1, &len));
    }
}

/* Turns the syllables r starts with into kana and takes them off r. What stays in r may still
 * become one; with `end`, nothing is waited for. */
static void convert(char *r, bool end, kout_t *o)
{
    while (r[0]) {
        int take = 0;
        bool wait = false;
        const char *kana = NULL;
        size_t l = strlen(r);
        for (unsigned i = 0; i < sizeof(k_kana) / sizeof(k_kana[0]); i++) {
            size_t k = strlen(k_kana[i].in);
            if (k <= l && !strncmp(r, k_kana[i].in, k) && (int)k > take) {
                take = (int)k;
                kana = k_kana[i].out;
            } else if (k > l && !strncmp(r, k_kana[i].in, l)) {
                wait = true;
            }
        }
        if (kana) {
            put_str(o, kana);
        } else if (wait && !end) {
            return;
        } else if (r[0] == 'n') { /* before a consonant, or at the end */
            put_cp(o, 0x3093);
            take = 1;
        } else if (r[1] && !vowel(r[0]) && (r[0] == r[1] || (r[0] == 't' && r[1] == 'c'))) {
            put_cp(o, 0x3063); /* a doubled consonant: っ */
            take = 1;
        } else {
            put_cp(o, (uint8_t)r[0]); /* no syllable begins so: the letter stays */
            take = 1;
        }
        memmove(r, r + take, l - (size_t)take + 1);
    }
}

/* The Japanese sign for an ASCII one, or the character itself. */
static uint32_t sign(uint32_t ch, uint32_t before)
{
    static const struct {
        char in;
        uint16_t out;
    } k[] = {{',', 0x3001}, {'.', 0x3002}, {'-', 0x30FC}, {'[', 0x300C}, {']', 0x300D},
             {'/', 0x30FB}, {'~', 0xFF5E}, {'!', 0xFF01}, {'?', 0xFF1F}, {'(', 0xFF08},
             {')', 0xFF09}};
    bool ascii = before > ' ' && before < 0x80; /* in a number or a Latin word */
    if (ascii || ((ch == '-' || ch == '/') && before < 0x80)) {
        return ch;
    }
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if ((uint32_t)(uint8_t)k[i].in == ch) {
            return k[i].out;
        }
    }
    return ch;
}

int ui_kana_type(const char *pend, int np, uint32_t before, uint32_t ch, bool katakana,
                 char out[KANA_OUT], int *rest)
{
    char r[KANA_PEND + 2];
    np = np > KANA_PEND ? KANA_PEND : np;
    memcpy(r, pend, (size_t)np);
    r[np] = '\0';
    kout_t o = {out, 0, katakana};
    bool letter = (ch >= 'a' && ch <= 'z') || (ch == '\'' && np == 1 && r[0] == 'n');
    if (letter) {
        r[np] = (char)ch;
        r[np + 1] = '\0';
        convert(r, false, &o);
    } else {
        convert(r, true, &o);
        if (ch) {
            if (o.n) {
                out[o.n] = '\0';
                before = utf8_decode(out + utf8_prev(out, o.n), -1, NULL);
            }
            put_cp(&o, sign(ch, before));
        }
    }
    *rest = (int)strlen(r);
    memcpy(out + o.n, r, (size_t)*rest);
    o.n += *rest;
    out[o.n] = '\0';
    return o.n;
}

uint32_t ui_kana_mark(uint32_t cp)
{
    static const char k[] = "かがきぎくぐけげこごさざしじすずせぜそぞただちぢてでとど";
    static const char *const more[] = {"はばぱ", "ひびぴ", "ふぶぷ", "へべぺ", "ほぼぽ", "つっづ",
                                       "うぅゔ", "あぁ",   "いぃ",   "えぇ",   "おぉ",   "やゃ",
                                       "ゆゅ",   "よょ",   "わゎ"};
    uint32_t add = cp >= 0x30A1 && cp <= 0x30F6 ? 0x60 : 0, c = cp - add;
    for (int i = 0; k[i]; i += 6) { /* pairs of three-byte characters */
        uint32_t a = utf8_decode(k + i, -1, NULL), b = utf8_decode(k + i + 3, -1, NULL);
        if (c == a || c == b) {
            return (c == a ? b : a) + add;
        }
    }
    for (unsigned i = 0; i < sizeof(more) / sizeof(more[0]); i++) {
        for (const char *p = more[i]; *p; p += 3) {
            if (utf8_decode(p, -1, NULL) == c) {
                return utf8_decode(p[3] ? p + 3 : more[i], -1, NULL) + add;
            }
        }
    }
    return cp;
}
