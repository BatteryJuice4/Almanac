/* macro_fmt.c — reading and writing a macro file's lines (see macro_fmt.h). */
#include "os/macro_fmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    return p;
}

/* A word up to a space: into out (cap including the '\0'). NULL if there is none. */
static const char *read_word(const char *p, char *out, int cap)
{
    p = skip_space(p);
    int n = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '#') {
        if (n + 1 < cap) {
            out[n++] = *p;
        }
        p++;
    }
    out[n] = '\0';
    return n ? p : NULL;
}

/* A quoted string: into out. NULL if it is not one. */
static const char *read_quoted(const char *p, char *out, int cap)
{
    p = skip_space(p);
    if (*p != '"') {
        return NULL;
    }
    p++;
    int n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            char e = *p++;
            c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'b' ? '\b' : e;
        }
        if (n + 1 < cap) {
            out[n++] = c;
        }
    }
    if (*p != '"') {
        return NULL;
    }
    out[n] = '\0';
    return p + 1;
}

static const char *read_int(const char *p, int *v)
{
    p = skip_space(p);
    char *end;
    long x = strtol(p, &end, 10);
    if (end == p || x < -100000 || x > 1000000) {
        return NULL;
    }
    *v = (int)x;
    return end;
}

/* Nothing but a comment or spaces left? */
static bool rest_empty(const char *p)
{
    p = skip_space(p);
    return *p == '\0' || *p == '#';
}

/* The note: what follows '#' outside quotes, trimmed. */
static void read_note(const char *line, macro_step_t *s)
{
    bool quoted = false;
    for (const char *p = line; *p; p++) {
        if (*p == '\\' && quoted && p[1]) {
            p++;
        } else if (*p == '"') {
            quoted = !quoted;
        } else if (*p == '#' && !quoted) {
            p = skip_space(p + 1);
            int n = 0;
            while (p[n] && n < MACRO_WORD_MAX) {
                s->note[n] = p[n];
                n++;
            }
            while (n > 0 && (s->note[n - 1] == ' ' || s->note[n - 1] == '\r')) {
                n--;
            }
            s->note[n] = '\0';
            return;
        }
    }
}

static bool parse_step(const char *line, macro_step_t *s);

bool macro_parse(const char *line, macro_step_t *s)
{
    bool ok = parse_step(line, s);
    if (ok && s->kind != MACRO_NAME && s->kind != MACRO_NONE) {
        read_note(line, s);
    }
    return ok;
}

static bool parse_step(const char *line, macro_step_t *s)
{
    memset(s, 0, sizeof(*s));
    s->col = -1;
    char cmd[16];
    const char *p = read_word(line, cmd, sizeof(cmd));
    if (!p) {
        s->kind = MACRO_NONE;
        return rest_empty(line);
    }
    if (!strcmp(cmd, "almanac-macro")) {
        s->kind = MACRO_HEADER;
        return (p = read_int(p, &s->id)) && rest_empty(p);
    }
    if (!strcmp(cmd, "name")) {
        s->kind = MACRO_NAME;
        p = skip_space(p);
        int n = 0;
        while (p[n] && n < MACRO_TEXT_MAX) {
            s->text[n] = p[n];
            n++;
        }
        while (n > 0 && (s->text[n - 1] == ' ' || s->text[n - 1] == '\r')) {
            n--;
        }
        s->text[n] = '\0';
        return n > 0;
    }
    if (!strcmp(cmd, "app")) {
        s->kind = MACRO_APP;
        return (p = read_word(p, s->word, sizeof(s->word))) && rest_empty(p);
    }
    if (!strcmp(cmd, "in")) {
        s->kind = MACRO_IN;
        return (p = read_word(p, s->word, sizeof(s->word))) &&
               (p = read_quoted(p, s->text, sizeof(s->text))) && rest_empty(p);
    }
    if (!strcmp(cmd, "control")) {
        s->kind = MACRO_CONTROL;
        return (p = read_int(p, &s->id)) && s->id > 0 && rest_empty(p);
    }
    if (!strcmp(cmd, "row")) {
        s->kind = MACRO_ROW;
        if (!(p = read_int(p, &s->id)) || !(p = read_int(p, &s->row)) || s->row < 0) {
            return false;
        }
        if (!rest_empty(p)) {
            return (p = read_int(p, &s->col)) && s->col >= 0 && rest_empty(p);
        }
        return true;
    }
    if (!strcmp(cmd, "type")) {
        s->kind = MACRO_TYPE;
        return (p = read_quoted(p, s->text, sizeof(s->text))) && s->text[0] && rest_empty(p);
    }
    if (!strcmp(cmd, "menu")) {
        s->kind = MACRO_MENU;
        return (p = read_quoted(p, s->word, sizeof(s->word))) &&
               (p = read_quoted(p, s->text, sizeof(s->text))) && rest_empty(p);
    }
    if (!strcmp(cmd, "key")) {
        s->kind = MACRO_KEY;
        return (p = read_word(p, s->word, sizeof(s->word))) && rest_empty(p);
    }
    if (!strcmp(cmd, "wait")) {
        s->kind = MACRO_WAIT;
        return (p = read_int(p, &s->id)) && s->id >= 0 && rest_empty(p);
    }
    if (!strcmp(cmd, "pen")) {
        s->kind = MACRO_PEN;
        for (;;) {
            p = skip_space(p);
            if (*p == '\0' || *p == '#') {
                break;
            }
            int x, y;
            char *end;
            x = (int)strtol(p, &end, 10);
            if (end == p || *end != ',') {
                return false;
            }
            p = end + 1;
            y = (int)strtol(p, &end, 10);
            if (end == p || s->npts >= MACRO_PEN_MAX || x < 0 || y < 0 || x > 4000 || y > 4000) {
                return false;
            }
            p = end;
            s->px[s->npts] = (int16_t)x;
            s->py[s->npts] = (int16_t)y;
            s->npts++;
        }
        return s->npts > 0;
    }
    return false;
}

/* Appends to out at *n, if it fits. */
static bool put(char *out, int cap, int *n, const char *t)
{
    int l = (int)strlen(t);
    if (*n + l >= cap) {
        return false;
    }
    memcpy(out + *n, t, (size_t)l + 1);
    *n += l;
    return true;
}

static bool put_quoted(char *out, int cap, int *n, const char *t)
{
    if (!put(out, cap, n, " \"")) {
        return false;
    }
    for (; *t; t++) {
        char e[3] = {*t, 0, 0};
        if (*t == '\n' || *t == '\t' || *t == '\b' || *t == '"' || *t == '\\') {
            e[0] = '\\';
            e[1] = *t == '\n' ? 'n' : *t == '\t' ? 't' : *t == '\b' ? 'b' : *t;
        } else if ((unsigned char)*t < ' ') {
            continue; /* other control characters are not kept */
        }
        if (!put(out, cap, n, e)) {
            return false;
        }
    }
    return put(out, cap, n, "\"");
}

int macro_format(const macro_step_t *s, char *out, int cap)
{
    int n = 0;
    char b[48];
    out[0] = '\0';
    bool ok = true;
    switch (s->kind) {
    case MACRO_HEADER:
        snprintf(b, sizeof(b), "almanac-macro %d", s->id);
        ok = put(out, cap, &n, b);
        break;
    case MACRO_NAME:
        ok = put(out, cap, &n, "name ") && put(out, cap, &n, s->text);
        break;
    case MACRO_APP:
        ok = put(out, cap, &n, "app ") && put(out, cap, &n, s->word);
        break;
    case MACRO_IN:
        ok = put(out, cap, &n, "in ") && put(out, cap, &n, s->word) &&
             put_quoted(out, cap, &n, s->text);
        break;
    case MACRO_CONTROL:
        snprintf(b, sizeof(b), "control %d", s->id);
        ok = put(out, cap, &n, b);
        break;
    case MACRO_ROW:
        if (s->col >= 0) {
            snprintf(b, sizeof(b), "row %d %d %d", s->id, s->row, s->col);
        } else {
            snprintf(b, sizeof(b), "row %d %d", s->id, s->row);
        }
        ok = put(out, cap, &n, b);
        break;
    case MACRO_TYPE:
        ok = put(out, cap, &n, "type") && put_quoted(out, cap, &n, s->text);
        break;
    case MACRO_MENU:
        ok = put(out, cap, &n, "menu") && put_quoted(out, cap, &n, s->word) &&
             put_quoted(out, cap, &n, s->text);
        break;
    case MACRO_KEY:
        ok = put(out, cap, &n, "key ") && put(out, cap, &n, s->word);
        break;
    case MACRO_WAIT:
        snprintf(b, sizeof(b), "wait %d", s->id);
        ok = put(out, cap, &n, b);
        break;
    case MACRO_PEN:
        ok = put(out, cap, &n, "pen");
        for (int i = 0; ok && i < s->npts; i++) {
            snprintf(b, sizeof(b), " %d,%d", s->px[i], s->py[i]);
            ok = put(out, cap, &n, b);
        }
        break;
    default:
        break;
    }
    if (ok && s->note[0] && s->kind != MACRO_NAME) {
        char note[MACRO_WORD_MAX + 1];
        int k = 0;
        for (const char *p = s->note; *p && k < MACRO_WORD_MAX; p++) {
            if ((unsigned char)*p >= ' ') {
                note[k++] = *p; /* one line */
            }
        }
        note[k] = '\0';
        ok = put(out, cap, &n, "  # ") && put(out, cap, &n, note);
    }
    return ok ? n : -1;
}

bool macro_title_matches(const char *recorded, const char *now)
{
    for (const char *p = recorded; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            return true;
        }
    }
    return strcmp(recorded, now ? now : "") == 0;
}

/* The text cut to fit, with "..." */
static void clip(char *out, int cap, const char *t, int most)
{
    int n = 0;
    for (; *t && n < most && n + 4 < cap; t++) {
        out[n++] = *t == '\n' ? ' ' : *t;
    }
    if (*t && n + 4 <= cap) {
        memcpy(out + n, "...", 3);
        n += 3;
    }
    out[n] = '\0';
}

void macro_describe(const macro_step_t *s, char *out, int cap)
{
    char t[40];
    switch (s->kind) {
    case MACRO_APP:
        snprintf(out, (size_t)cap, "Open %s", s->note[0] ? s->note : s->word);
        break;
    case MACRO_IN:
        clip(t, sizeof(t), s->text, 24);
        snprintf(out, (size_t)cap, "Check: %s%s%s", s->word, t[0] ? ", " : "", t);
        break;
    case MACRO_CONTROL:
        if (s->note[0]) {
            clip(t, sizeof(t), s->note, 26);
            snprintf(out, (size_t)cap, "Tap %s", t);
        } else {
            snprintf(out, (size_t)cap, "Tap control %d", s->id);
        }
        break;
    case MACRO_ROW:
        if (s->note[0]) {
            clip(t, sizeof(t), s->note, 24);
            snprintf(out, (size_t)cap, "Choose \"%s\"", t);
        } else {
            snprintf(out, (size_t)cap, "Choose row %d", s->row + 1);
        }
        break;
    case MACRO_TYPE:
        clip(t, sizeof(t), s->text, 26);
        snprintf(out, (size_t)cap, "Type \"%s\"", t);
        break;
    case MACRO_MENU:
        clip(t, sizeof(t), s->text, 24);
        snprintf(out, (size_t)cap, "Menu %s > %s", s->word, t);
        break;
    case MACRO_KEY:
        snprintf(out, (size_t)cap, "Press %s", s->word);
        break;
    case MACRO_PEN:
        snprintf(out, (size_t)cap, "Draw (%d points)", s->npts);
        break;
    case MACRO_WAIT:
        snprintf(out, (size_t)cap, "Wait %d.%d s", s->id / 1000, s->id % 1000 / 100);
        break;
    default:
        snprintf(out, (size_t)cap, "?");
        break;
    }
}
