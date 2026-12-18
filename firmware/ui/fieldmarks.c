/*
 * fieldmarks.c — check boxes and [[links]] in a text field's text (fieldmarks.h).
 */
#include "ui/fieldmarks.h"

#include <string.h>

int ui_mark_line_start(const char *t, int at)
{
    while (at > 0 && t[at - 1] != '\n') {
        at--;
    }
    return at;
}

int ui_mark_box(const char *t, int len, int ls, int *a, int *b)
{
    int p = ls, sp = 0;
    while (p < len && t[p] == ' ' && sp < 8) {
        p++;
        sp++;
    }
    if (p + 5 > len || (t[p] != '-' && t[p] != '*') || t[p + 1] != ' ' || t[p + 2] != '[' ||
        t[p + 4] != ']') {
        return UI_BOX_NONE;
    }
    char c = t[p + 3];
    if (c != ' ' && c != 'x' && c != 'X') {
        return UI_BOX_NONE;
    }
    if (p + 5 < len && t[p + 5] != ' ' && t[p + 5] != '\n') {
        return UI_BOX_NONE; /* "- [x]y" is text */
    }
    *a = p;
    *b = p + 5;
    return c == ' ' ? UI_BOX_OPEN : UI_BOX_TICKED;
}

bool ui_mark_link_next(const char *t, int from, int to, int *a, int *b)
{
    /* Links never cross a line: look from from's line start, so a link begun on an earlier
     * wrapped row is found too. */
    int p = ui_mark_line_start(t, from);
    while (p < to && t[p]) {
        if (t[p] == '[' && t[p + 1] == '[') {
            int q = p + 2;
            while (t[q] && t[q] != '\n' && t[q] != '[' && !(t[q] == ']' && t[q + 1] == ']')) {
                q++;
            }
            if (t[q] == ']' && q > p + 2) {
                if (q + 2 > from) {
                    *a = p;
                    *b = q + 2;
                    return true;
                }
                p = q + 2;
            } else {
                p = t[q] == '[' ? q : p + 1; /* "[[a [[b]]": the inner one */
            }
            continue;
        }
        p++;
    }
    return false;
}

bool ui_mark_link_at(const char *t, int len, int at, int *a, int *b)
{
    int la, lb;
    int from = ui_mark_line_start(t, at);
    while (ui_mark_link_next(t, from, len, &la, &lb)) {
        if (la > at) {
            return false;
        }
        if (at < lb) {
            *a = la + 2;
            *b = lb - 2;
            return true;
        }
        from = lb;
    }
    return false;
}

int ui_mark_continue(const char *t, int len, int cursor, char *out, int cap, bool *clear, int *a,
                     int *b)
{
    *clear = false;
    out[0] = '\0';
    int ls = ui_mark_line_start(t, cursor), ba, bb;
    if (!ui_mark_box(t, len, ls, &ba, &bb) || cursor < bb) {
        return 0;
    }
    int e = bb;
    while (e < len && t[e] == ' ') {
        e++;
    }
    if (e >= len || t[e] == '\n') { /* nothing after the box: Return ends the list */
        *clear = true;
        *a = ls;
        *b = e;
        return 0;
    }
    int indent = ba - ls;
    if (indent + 7 > cap) {
        return 0;
    }
    memset(out, ' ', (size_t)indent);
    out[indent] = t[ba]; /* the same - or * */
    memcpy(out + indent + 1, " [ ] ", 6);
    return indent + 6;
}
