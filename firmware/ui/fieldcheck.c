/*
 * fieldcheck.c — field checks (fieldcheck.h).
 */
#include "ui/fieldcheck.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"
#include "ui/utf8.h"

static bool is_number(const char *t, long long *v)
{
    const char *p = t;
    while (*p == ' ') {
        p++;
    }
    if (*p == '-' || *p == '+') {
        p++;
    }
    if (*p < '0' || *p > '9') {
        return false;
    }
    char *end;
    *v = strtoll(t, &end, 10);
    while (*end == ' ') {
        end++;
    }
    return *end == '\0';
}

static bool is_email(const char *t)
{
    const char *at = strchr(t, '@');
    if (!at || at == t || strchr(at + 1, '@') || strchr(t, ' ')) {
        return false;
    }
    const char *dot = strrchr(at + 1, '.');
    return dot && dot > at + 1 && dot[1] != '\0';
}

bool ui_check_text(const char *text, unsigned flags, int32_t min, int32_t max, char *msg,
                   int size)
{
    const char *t = text ? text : "";
    const char *p = t;
    while (*p == ' ') {
        p++;
    }
    if (!*p) { /* nothing typed: only "needed" applies */
        if (flags & UI_CHECK_REQUIRED) {
            snprintf(msg, (size_t)size, "%s", tr("Required"));
            return true;
        }
        return false;
    }
    if (flags & UI_CHECK_NUMBER) {
        long long v;
        if (!is_number(t, &v)) {
            snprintf(msg, (size_t)size, "%s", tr("Not a number"));
            return true;
        }
        if (v < min || v > max) {
            snprintf(msg, (size_t)size, tr("From %d to %d"), (int)min, (int)max);
            return true;
        }
    }
    if (flags & UI_CHECK_LENGTH) {
        int n = utf8_count(t, (int)strlen(t));
        if (n < min || n > max) {
            if (min <= 1) {
                snprintf(msg, (size_t)size, tr("Up to %d characters"), (int)max);
            } else {
                snprintf(msg, (size_t)size, tr("%d to %d characters"), (int)min, (int)max);
            }
            return true;
        }
    }
    if ((flags & UI_CHECK_EMAIL) && !is_email(t)) {
        snprintf(msg, (size_t)size, "%s", tr("Not an email address"));
        return true;
    }
    return false;
}

ui_rect_t ui_check_strip(const ui_widget_t *w)
{
    /* to the app area's right edge: a narrow field's message still fits */
    int right = ui_app_width();
    int wd = right - w->r.x > w->r.w ? right - w->r.x : w->r.w;
    return ui_rect(w->r.x, w->r.y + w->r.h, wd, ui_font_small.line_height + 1);
}

void ui_check_draw(const ui_widget_t *w, const char *msg)
{
    ui_color_t c = ui_role(UI_ROLE_ALERT_ICON), bg = ui_role(UI_ROLE_FORM_BG);
    /* the underline made solid and thick */
    int ly = w->r.y + w->r.h - 2;
    ui_fb_fill_rect(w->r.x, ly, w->r.w, 2, c);
    /* a "!" in a dark square at the right of the field's first line */
    int fh = ui_font_std.height, s = fh - 2;
    int bx = w->r.x + w->r.w - s, by = w->r.y + 1;
    ui_fb_fill_rect(bx - 1, by - 1, s + 1, s + 1, bg);
    ui_fill_round_rect(ui_rect(bx, by, s, s), 2, c);
    int ex = bx + s / 2;
    ui_fb_fill_rect(ex - 1, by + 2, 2, s - 7, bg);
    ui_fb_fill_rect(ex - 1, by + s - 4, 2, 2, bg);
    ui_rect_t st = ui_check_strip(w);
    ui_fb_fill_rect(st.x, st.y, st.w, st.h, bg);
    ui_text_draw_trunc(&ui_font_small, st.x, st.y + 1, msg, st.w, c);
}
