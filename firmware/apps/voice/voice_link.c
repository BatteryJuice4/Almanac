/*
 * voice_link.c — links from memos to voice memos (voice_link.h).
 */
#include "apps/voice/voice_link.h"

#include <stdio.h>
#include <string.h>

static int encode(const char *s, char *out, int cap)
{
    int n = 0;
    for (; *s; s++) {
        bool esc = *s == ' ' || *s == '(' || *s == ')' || *s == '%';
        if (n + (esc ? 3 : 1) >= cap) {
            return -1;
        }
        if (esc) {
            n += snprintf(out + n, (size_t)(cap - n), "%%%02X", (unsigned char)*s);
        } else {
            out[n++] = *s;
        }
    }
    out[n] = '\0';
    return n;
}

static int hexval(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

/* Decodes s[0..len) into out. False if it does not fit. */
static bool decode(const char *s, int len, char *out, int cap)
{
    int n = 0;
    for (int i = 0; i < len; i++) {
        char c = s[i];
        if (c == '%' && i + 2 < len && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            c = (char)(hexval(s[i + 1]) << 4 | hexval(s[i + 2]));
            i += 2;
        }
        if (n + 1 >= cap) {
            return false;
        }
        out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

/* The name without ".wav". */
static void stem(const char *file, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", file);
    size_t n = strlen(out);
    if (n > 4 && !strcmp(out + n - 4, ".wav")) {
        out[n - 4] = '\0';
    }
}

int voice_link_make(const char *file, uint32_t ms, char *out, int cap)
{
    char enc[200], st[80];
    if (encode(file, enc, sizeof(enc)) < 0) {
        return -1;
    }
    stem(file, st, sizeof(st));
    uint32_t secs = (ms + 500) / 1000;
    int n = snprintf(out, (size_t)cap, "[" VOICE_LINK_LABEL "%s (%lu:%02lu)](" VOICE_LINK_DIR "%s)",
                     st, (unsigned long)(secs / 60), (unsigned long)(secs % 60), enc);
    return n < cap ? n : -1;
}

/* The next link at or after p: *label at its '[', *dest at its file name, *dlen its length,
 * *end after its ')'. */
static bool next(const char *p, const char **label, const char **dest, int *dlen, const char **end)
{
    const char *key = "](" VOICE_LINK_DIR;
    for (const char *k = strstr(p, key); k; k = strstr(k + 1, key)) {
        const char *d = k + strlen(key);
        const char *close = strchr(d, ')');
        const char *nl = strchr(d, '\n');
        if (!close || (nl && nl < close) || close == d) {
            continue;
        }
        const char *open = k;
        while (open > p && open[-1] != '\n' && *open != '[') {
            open--;
        }
        if (*open != '[') {
            continue;
        }
        *label = open;
        *dest = d;
        *dlen = (int)(close - d);
        *end = close + 1;
        return true;
    }
    return false;
}

bool voice_link_find(const char *text, char *file, int cap)
{
    const char *label, *dest, *end;
    int dlen;
    return next(text, &label, &dest, &dlen, &end) && decode(dest, dlen, file, cap);
}

/* Replaces text[at..at+len) with rep. False if it would not fit in cap. */
static bool splice(char *text, int cap, int at, int len, const char *rep)
{
    int tl = (int)strlen(text), rl = (int)strlen(rep);
    if (tl - len + rl + 1 > cap) {
        return false;
    }
    memmove(text + at + rl, text + at + len, (size_t)(tl - at - len + 1));
    memcpy(text + at, rep, (size_t)rl);
    return true;
}

int voice_link_rename(char *text, int cap, const char *old_file, const char *new_file)
{
    char enc[200], name[200], olds[80], news[80], oldlab[120], newlab[120];
    if (encode(new_file, enc, sizeof(enc)) < 0) {
        return -1;
    }
    stem(old_file, olds, sizeof(olds));
    stem(new_file, news, sizeof(news));
    snprintf(oldlab, sizeof(oldlab), "[" VOICE_LINK_LABEL "%s (", olds);
    snprintf(newlab, sizeof(newlab), "[" VOICE_LINK_LABEL "%s (", news);
    int changed = 0;
    const char *p = text;
    const char *label, *dest, *end;
    int dlen;
    while (next(p, &label, &dest, &dlen, &end)) {
        if (!decode(dest, dlen, name, sizeof(name)) || strcmp(name, old_file) != 0) {
            p = end;
            continue;
        }
        int la = (int)(label - text), da = (int)(dest - text);
        if (!splice(text, cap, da, dlen, enc)) {
            return -1;
        }
        int after = da + (int)strlen(enc) + 1; /* past the ')' */
        if (!strncmp(text + la, oldlab, strlen(oldlab))) {
            if (!splice(text, cap, la, (int)strlen(oldlab), newlab)) {
                return -1;
            }
            after += (int)strlen(newlab) - (int)strlen(oldlab);
        }
        changed++;
        p = text + after;
    }
    return changed;
}
