#include "os/lang.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/cfg.h"
#include "ui/utf8.h"

#define CFG_KEY "lang"

const lang_info_t lang_known[] = {
    {"en", "English", "English"},
    {"en-US", "English (US)", "English (US)"},
    {"en-GB", "English (UK)", "English (UK)"},
    {"af", "Afrikaans", "Afrikaans"},
    {"id", "Bahasa Indonesia", "Indonesian"},
    {"ms", "Bahasa Melayu", "Malay"},
    {"bs", "Bosanski", "Bosnian"},
    {"ca", "Català", "Catalan"},
    {"cs", "Čeština", "Czech"},
    {"cy", "Cymraeg", "Welsh"},
    {"da", "Dansk", "Danish"},
    {"de", "Deutsch", "German"},
    {"de-DE", "Deutsch (Deutschland)", "German (Germany)"},
    {"de-AT", "Deutsch (Österreich)", "German (Austria)"},
    {"de-CH", "Deutsch (Schweiz)", "German (Switzerland)"},
    {"et", "Eesti", "Estonian"},
    {"es", "Español", "Spanish"},
    {"es-ES", "Español (España)", "Spanish (Spain)"},
    {"es-419", "Español (Latinoamérica)", "Spanish (Latin America)"},
    {"eo", "Esperanto", "Esperanto"},
    {"eu", "Euskara", "Basque"},
    {"fr", "Français", "French"},
    {"fr-FR", "Français (France)", "French (France)"},
    {"fr-CA", "Français (Canada)", "French (Canada)"},
    {"ga", "Gaeilge", "Irish"},
    {"gl", "Galego", "Galician"},
    {"hr", "Hrvatski", "Croatian"},
    {"is", "Íslenska", "Icelandic"},
    {"it", "Italiano", "Italian"},
    {"sw", "Kiswahili", "Swahili"},
    {"la", "Latina", "Latin"},
    {"lv", "Latviešu", "Latvian"},
    {"lt", "Lietuvių", "Lithuanian"},
    {"hu", "Magyar", "Hungarian"},
    {"mt", "Malti", "Maltese"},
    {"nl", "Nederlands", "Dutch"},
    {"nb", "Norsk bokmål", "Norwegian Bokmål"},
    {"nn", "Norsk nynorsk", "Norwegian Nynorsk"},
    {"pl", "Polski", "Polish"},
    {"pt", "Português", "Portuguese"},
    {"pt-BR", "Português (Brasil)", "Portuguese (Brazil)"},
    {"pt-PT", "Português (Portugal)", "Portuguese (Portugal)"},
    {"ro", "Română", "Romanian"},
    {"sq", "Shqip", "Albanian"},
    {"sk", "Slovenčina", "Slovak"},
    {"sl", "Slovenščina", "Slovenian"},
    {"sr-Latn", "Srpski (latinica)", "Serbian (Latin)"},
    {"fi", "Suomi", "Finnish"},
    {"sv", "Svenska", "Swedish"},
    {"tl", "Tagalog", "Tagalog"},
    {"tr", "Türkçe", "Turkish"},
    /* Greek and Cyrillic (stage 2) */
    {"el", "Ελληνικά", "Greek"},
    {"be", "Беларуская", "Belarusian"},
    {"bg", "Български", "Bulgarian"},
    {"mk", "Македонски", "Macedonian"},
    {"ru", "Русский", "Russian"},
    {"sr", "Српски", "Serbian"},
    {"uk", "Українська", "Ukrainian"},
    /* Drawn by ui/font_ja.c */
    {"ja", "日本語", "Japanese"},
};
const int lang_known_count = (int)(sizeof(lang_known) / sizeof(lang_known[0]));

static bool eq_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a == '_' ? '-' : (char)tolower((unsigned char)*a);
        char y = *b == '_' ? '-' : (char)tolower((unsigned char)*b);
        if (x != y) {
            return false;
        }
    }
    return *a == *b;
}

/* Whether have starts with the n characters of f followed by its end or a '-'. */
static bool starts_ci(const char *have, const char *f, int n)
{
    for (int i = 0; i < n; i++) {
        char x = have[i] == '_' ? '-' : (char)tolower((unsigned char)have[i]);
        char y = f[i] == '_' ? '-' : (char)tolower((unsigned char)f[i]);
        if (!have[i] || x != y) {
            return false;
        }
    }
    return have[n] == '\0' || have[n] == '-' || have[n] == '_';
}

const lang_info_t *lang_info(const char *tag)
{
    for (int i = 0; tag && i < lang_known_count; i++) {
        if (eq_ci(lang_known[i].tag, tag)) {
            return &lang_known[i];
        }
    }
    return NULL;
}

lang_script_t lang_script(const char *tag)
{
    if (!tag) {
        return LANG_SCRIPT_LATIN;
    }
    const char *p = tag;
    while (*p && *p != '-' && *p != '_') {
        p++;
    }
    int n = (int)(p - tag);
    /* a script subtag: four letters after the language */
    if (*p && strlen(p + 1) >= 4 && (p[5] == '\0' || p[5] == '-' || p[5] == '_')) {
        char sc[5];
        for (int i = 0; i < 4; i++) {
            sc[i] = (char)tolower((unsigned char)p[1 + i]);
        }
        sc[4] = '\0';
        if (!strcmp(sc, "grek")) {
            return LANG_SCRIPT_GREEK;
        }
        if (!strcmp(sc, "cyrl")) {
            return LANG_SCRIPT_CYRILLIC;
        }
        if (!strcmp(sc, "latn")) {
            return LANG_SCRIPT_LATIN;
        }
    }
    static const char cyr[][3] = {"be", "bg", "mk", "ru", "sr", "uk"};
    if (n == 2 && tolower((unsigned char)tag[0]) == 'e' && tolower((unsigned char)tag[1]) == 'l') {
        return LANG_SCRIPT_GREEK;
    }
    for (unsigned i = 0; n == 2 && i < sizeof(cyr) / sizeof(cyr[0]); i++) {
        if (tolower((unsigned char)tag[0]) == cyr[i][0] &&
            tolower((unsigned char)tag[1]) == cyr[i][1]) {
            return LANG_SCRIPT_CYRILLIC;
        }
    }
    return LANG_SCRIPT_LATIN;
}

static bool all(const char *s, int n, int (*is)(int))
{
    for (int i = 0; i < n; i++) {
        if (!is((unsigned char)s[i])) {
            return false;
        }
    }
    return true;
}

bool lang_tag_ok(const char *tag)
{
    if (!tag || !*tag || strlen(tag) > LANG_TAG_MAX) {
        return false;
    }
    int part = 0, stage = 0; /* stage: 1 language, 2 script, 3 region, 4 variants */
    for (const char *s = tag;; part++) {
        int n = (int)strcspn(s, "-_");
        if (part == 0) {
            if (n < 2 || n > 3 || !all(s, n, isalpha)) {
                return false;
            }
            stage = 1;
        } else if (n == 4 && stage < 2 && all(s, n, isalpha)) {
            stage = 2;
        } else if (stage < 3 &&
                   ((n == 2 && all(s, n, isalpha)) || (n == 3 && all(s, n, isdigit)))) {
            stage = 3;
        } else if (((n >= 5 && n <= 8) || (n == 4 && isdigit((unsigned char)s[0]))) &&
                   all(s, n, isalnum)) {
            stage = 4;
        } else {
            return false;
        }
        if (!s[n]) {
            return true;
        }
        s += n + 1;
    }
}

void lang_tag_norm(const char *tag, char out[LANG_TAG_MAX + 1])
{
    int o = 0, part = 0;
    for (const char *s = tag; *s && o < LANG_TAG_MAX; part++) {
        int n = (int)strcspn(s, "-_");
        if (part) {
            out[o++] = '-';
        }
        for (int i = 0; i < n && o < LANG_TAG_MAX; i++) {
            int c = (unsigned char)s[i];
            if (part && n == 2) {
                c = toupper(c); /* region */
            } else if (part && n == 4 && isalpha((unsigned char)s[0])) {
                c = i ? tolower(c) : toupper(c); /* script */
            } else {
                c = tolower(c);
            }
            out[o++] = (char)c;
        }
        s += n;
        if (*s) {
            s++;
        }
    }
    out[o] = '\0';
}

int lang_user(char tags[LANG_MAX][LANG_TAG_MAX + 1])
{
    const char *v = cfg_get_str(CFG_KEY, "en");
    int n = 0;
    while (*v && n < LANG_MAX) {
        int len = (int)strcspn(v, ",");
        char t[LANG_TAG_MAX + 1];
        if (len > 0 && len <= LANG_TAG_MAX) {
            memcpy(t, v, (size_t)len);
            t[len] = '\0';
            if (lang_tag_ok(t)) {
                lang_tag_norm(t, tags[n++]);
            }
        }
        v += len;
        if (*v == ',') {
            v++;
        }
    }
    if (n == 0) {
        strcpy(tags[0], "en");
        n = 1;
    }
    return n;
}

void lang_user_set(const char *const *tags, int n)
{
    char v[LANG_MAX * (LANG_TAG_MAX + 1)] = "";
    char kept[LANG_MAX][LANG_TAG_MAX + 1];
    int k = 0;
    for (int i = 0; i < n && k < LANG_MAX; i++) {
        if (!lang_tag_ok(tags[i])) {
            continue;
        }
        char t[LANG_TAG_MAX + 1];
        lang_tag_norm(tags[i], t);
        bool dup = false;
        for (int j = 0; j < k; j++) {
            dup = dup || !strcmp(kept[j], t);
        }
        if (dup) {
            continue;
        }
        strcpy(kept[k++], t);
        if ((int)(strlen(v) + strlen(t) + 2) >= CFG_STR_MAX) {
            break; /* the setting holds 39 characters */
        }
        if (v[0]) {
            strcat(v, ",");
        }
        strcat(v, t);
    }
    cfg_set_str(CFG_KEY, v[0] ? v : "en");
}

int lang_pick(const char *const *want, int nw, const char *const *have, int nh)
{
    for (int w = 0; w < nw; w++) {
        if (!want[w]) {
            continue;
        }
        int n = (int)strlen(want[w]);
        while (n > 0) {
            for (int h = 0; h < nh; h++) { /* the form itself */
                if (have[h] && (int)strlen(have[h]) == n && starts_ci(have[h], want[w], n)) {
                    return h;
                }
            }
            for (int h = 0; h < nh; h++) { /* a longer tag of the app's that starts with it */
                if (have[h] && starts_ci(have[h], want[w], n)) {
                    return h;
                }
            }
            while (n > 0 && want[w][n - 1] != '-' && want[w][n - 1] != '_') {
                n--; /* the next shorter form */
            }
            n--;
        }
    }
    return 0;
}

int lang_pick_user(const char *const *have, int nh)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    const char *want[LANG_MAX];
    for (int i = 0; i < n; i++) {
        want[i] = tags[i];
    }
    return lang_pick(want, n, have, nh);
}

/* ---- Plurals (CLDR's rules for whole numbers) --------------------------------------------- */

const char *lang_plural(const char *tag, long n)
{
    char l[4] = "";
    int i = 0;
    for (; tag && tag[i] && tag[i] != '-' && tag[i] != '_' && i < 3; i++) {
        l[i] = (char)tolower((unsigned char)tag[i]);
    }
    l[i] = '\0';
    long a = n < 0 ? -n : n, m10 = a % 10, m100 = a % 100;
#define IS(x) (!strcmp(l, x))
    if (IS("id") || IS("ms") || IS("vi") || IS("zh") || IS("ja") || IS("ko") || IS("th")) {
        return "other";
    }
    if (IS("fr") || (IS("pt") && !(tag[2] && (tag[3] == 'P' || tag[3] == 'p')))) {
        return a <= 1 ? "one" : "other"; /* French, Brazilian Portuguese: 0 and 1 */
    }
    if (IS("pl")) {
        if (a == 1)
            return "one";
        if (m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14))
            return "few";
        return "many";
    }
    if (IS("ru") || IS("uk") || IS("be")) {
        if (m10 == 1 && m100 != 11)
            return "one";
        if (m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14))
            return "few";
        return "many";
    }
    if (IS("mk")) {
        return m10 == 1 && m100 != 11 ? "one" : "other";
    }
    if (IS("cs") || IS("sk")) {
        return a == 1 ? "one" : a >= 2 && a <= 4 ? "few" : "other";
    }
    if (IS("hr") || IS("bs") || IS("sr")) {
        if (m10 == 1 && m100 != 11)
            return "one";
        if (m10 >= 2 && m10 <= 4 && !(m100 >= 12 && m100 <= 14))
            return "few";
        return "other";
    }
    if (IS("sl")) {
        return m100 == 1 ? "one" : m100 == 2 ? "two" : m100 == 3 || m100 == 4 ? "few" : "other";
    }
    if (IS("lt")) {
        if (m10 == 1 && !(m100 >= 11 && m100 <= 19))
            return "one";
        if (m10 >= 2 && !(m100 >= 11 && m100 <= 19))
            return "few";
        return "other";
    }
    if (IS("lv")) {
        if (m10 == 0 || (m100 >= 11 && m100 <= 19))
            return "zero";
        return m10 == 1 && m100 != 11 ? "one" : "other";
    }
    if (IS("ro")) {
        return a == 1 ? "one" : a == 0 || (m100 >= 2 && m100 <= 19) ? "few" : "other";
    }
    if (IS("is")) {
        return m10 == 1 && m100 != 11 ? "one" : "other";
    }
    if (IS("ga")) {
        return a == 1              ? "one"
               : a == 2            ? "two"
               : a >= 3 && a <= 6  ? "few"
               : a >= 7 && a <= 10 ? "many"
                                   : "other";
    }
    if (IS("cy")) {
        return a == 0   ? "zero"
               : a == 1 ? "one"
               : a == 2 ? "two"
               : a == 3 ? "few"
               : a == 6 ? "many"
                        : "other";
    }
    if (IS("mt")) {
        if (a == 1)
            return "one";
        if (a == 2)
            return "two";
        if (a == 0 || (m100 >= 3 && m100 <= 10))
            return "few";
        return m100 >= 11 && m100 <= 19 ? "many" : "other";
    }
    if (IS("tl")) {
        return a <= 3 || (m10 != 4 && m10 != 6 && m10 != 9) ? "one" : "other";
    }
#undef IS
    return a == 1 ? "one" : "other";
}

/* ---- String files ------------------------------------------------------------------------- */

const char *lang_find(const char *text, int len, const char *key, int *n)
{
    int klen = (int)strlen(key);
    for (int pos = 0; pos < len;) {
        int e = pos;
        while (e < len && text[e] != '\n') {
            e++;
        }
        int s = pos;
        while (s < e && (text[s] == ' ' || text[s] == '\t')) {
            s++;
        }
        if (s < e && text[s] != '#') {
            int k = s;
            while (k < e && text[k] != '=' && text[k] != ' ' && text[k] != '\t') {
                k++;
            }
            int ke = k;
            while (k < e && (text[k] == ' ' || text[k] == '\t')) {
                k++;
            }
            if (k < e && text[k] == '=' && ke - s == klen && !memcmp(text + s, key, (size_t)klen)) {
                int v = k + 1, ve = e;
                while (v < ve && (text[v] == ' ' || text[v] == '\t')) {
                    v++;
                }
                while (ve > v &&
                       (text[ve - 1] == ' ' || text[ve - 1] == '\t' || text[ve - 1] == '\r')) {
                    ve--;
                }
                *n = ve - v;
                return text + v;
            }
        }
        pos = e + 1;
    }
    return NULL;
}

int lang_format(const char *raw, int n, const char *const *args, char *out, int cap)
{
    if (cap <= 0) {
        return 0;
    }
    int nargs = 0;
    while (args && args[nargs] && nargs < 9) {
        nargs++;
    }
    int o = 0;
    bool full = false;
#define PUT(c)                                                                                     \
    do {                                                                                           \
        if (o < cap - 1) {                                                                         \
            out[o++] = (c);                                                                        \
        } else {                                                                                   \
            full = true;                                                                           \
        }                                                                                          \
    } while (0)
    for (int i = 0; i < n && !full; i++) {
        char c = raw[i];
        if (c == '\\' && i + 1 < n) {
            char k = raw[++i];
            PUT(k == 'n' ? '\n' : k == 't' ? '\t' : k);
        } else if (c == '{' && i + 2 < n && raw[i + 1] >= '1' && raw[i + 1] <= '9' &&
                   raw[i + 2] == '}') {
            int a = raw[i + 1] - '1';
            if (a < nargs) {
                for (const char *p = args[a]; *p && !full; p++) {
                    PUT(*p);
                }
                i += 2;
            } else {
                PUT(c);
            }
        } else {
            PUT(c);
        }
    }
#undef PUT
    if (full) {
        o = utf8_clip(out, o);
    }
    out[o] = '\0';
    return o;
}
