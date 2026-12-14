#include "os/shortcuts.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/tz.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

typedef struct {
    char code[SHORTCUT_CODE_MAX];
    char text[SHORTCUT_TEXT_MAX];
} sc_t;

static sc_t *s_sc;
static int s_n;

int shortcuts_count(void)
{
    return s_n;
}

const char *shortcuts_code(int i)
{
    return s_sc[i].code;
}

const char *shortcuts_text(int i)
{
    return s_sc[i].text;
}

/* The same letters in any case, over n bytes. */
static int find(const char *code, int n)
{
    for (int i = 0; i < s_n; i++) {
        int k;
        if ((int)strlen(s_sc[i].code) == n && ui_str_starts(code, s_sc[i].code, &k) && k == n) {
            return i;
        }
    }
    return -1;
}

const char *shortcuts_check(const char *code)
{
    int n = (int)strlen(code), chars = utf8_count(code, n);
    if (chars < 2) {
        return "A shortcut has two letters or more.";
    }
    for (int i = 0; i < n;) {
        int l;
        uint32_t cp = utf8_decode(code + i, n - i, &l);
        if (!utf8_is_letter(cp) && !(cp >= '0' && cp <= '9')) {
            return "A shortcut is letters and digits, without spaces.";
        }
        i += l > 0 ? l : 1;
    }
    return NULL;
}

static bool put(const char *code, const char *text)
{
    int i = find(code, (int)strlen(code));
    if (i < 0) {
        if (!s_sc || s_n >= SHORTCUTS_MAX) {
            return false;
        }
        for (i = s_n++; i > 0 && ui_str_collate(s_sc[i - 1].code, code) > 0; i--) {
            s_sc[i] = s_sc[i - 1];
        }
    }
    snprintf(s_sc[i].code, sizeof(s_sc[i].code), "%s", code);
    int n = utf8_clip(text, SHORTCUT_TEXT_MAX - 1);
    memcpy(s_sc[i].text, text, (size_t)n);
    s_sc[i].text[n] = '\0';
    return true;
}

void shortcuts_load(void *mem)
{
    s_sc = mem;
    s_n = 0;
    if (!mem) {
        return;
    }
    fs_reader_t r;
    if (fs_reader_open(&r, SHORTCUTS_FILE) < 0) {
        put("ddd", "{date}");
        put("ttt", "{time}");
        put("dtt", "{day} {date}, {time}");
        return;
    }
    char line[2 * SHORTCUT_TEXT_MAX + SHORTCUT_CODE_MAX];
    while (fs_reader_line(&r, line, sizeof(line)) >= 0) {
        char *t = strchr(line, '\t');
        if (!t) {
            continue;
        }
        *t++ = '\0';
        char *o = t;
        for (const char *p = t; *p; p++) {
            if (*p == '\\' && (p[1] == 'n' || p[1] == '\\')) {
                p++;
                *o++ = *p == 'n' ? '\n' : '\\';
            } else if (*p != '\r') {
                *o++ = *p;
            }
        }
        *o = '\0';
        if (strlen(line) < SHORTCUT_CODE_MAX && !shortcuts_check(line) && t[0]) {
            put(line, t);
        }
    }
    fs_reader_close(&r);
}

static bool save(void)
{
    if (!hal_fs_mounted("/sd")) {
        return false;
    }
    fs_mkdirs("/sd/PDA/words");
    fs_writer_t w;
    if (fs_writer_open(&w, SHORTCUTS_FILE) == 0) {
        for (int i = 0; i < s_n; i++) {
            fs_writer_puts(&w, s_sc[i].code);
            fs_writer_puts(&w, "\t");
            for (const char *p = s_sc[i].text; *p; p++) {
                char c[2] = {*p, '\0'};
                fs_writer_puts(&w, *p == '\n' ? "\\n" : *p == '\\' ? "\\\\" : c);
            }
            fs_writer_puts(&w, "\n");
        }
    }
    return fs_writer_commit(&w) == 0;
}

bool shortcuts_set(const char *code, const char *text)
{
    return put(code, text) && save();
}

bool shortcuts_remove(const char *code)
{
    int i = find(code, (int)strlen(code));
    if (i < 0) {
        return false;
    }
    memmove(&s_sc[i], &s_sc[i + 1], (size_t)(s_n - i - 1) * sizeof(*s_sc));
    s_n--;
    return save();
}

int shortcuts_expand(const char *code, int n, char *out, int cap)
{
    int i = find(code, n);
    return i < 0 ? 0 : shortcuts_fill(s_sc[i].text, INT32_MIN, out, cap);
}

int shortcuts_fill(const char *text, int32_t day, char *out, int cap)
{
    dt_t now;
    dt_from_secs(tz_now(), &now);
    if (day != INT32_MIN) {
        int y, m, d;
        dt_civil_from_days(day, &y, &m, &d);
        now.year = (int16_t)y;
        now.month = (uint8_t)m;
        now.day = (uint8_t)d;
        now.wday = (uint8_t)dt_weekday(y, m, d);
    }
    int o = 0;
    for (const char *p = text; *p && o < cap - 1;) {
        char v[40] = "";
        if (!strncmp(p, "{date}", 6)) {
            dt_format_date_short(now.year, now.month, now.day, v, sizeof(v));
            p += 6;
        } else if (!strncmp(p, "{time}", 6)) {
            dt_format_time(now.hour, now.min, v, sizeof(v));
            p += 6;
        } else if (!strncmp(p, "{day}", 5)) {
            snprintf(v, sizeof(v), "%s", dt_wday_short[now.wday]);
            p += 5;
        } else {
            out[o++] = *p++;
            continue;
        }
        int l = (int)strlen(v);
        if (o + l >= cap) {
            break;
        }
        memcpy(out + o, v, (size_t)l);
        o += l;
    }
    o = utf8_clip(out, o);
    out[o] = '\0';
    return o;
}
