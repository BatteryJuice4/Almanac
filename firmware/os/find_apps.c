/*
 * find_apps.c — Find in card apps (os/find.h). The manifest's "find" lists the app's own
 * text files to look in, so none of the app's code runs to search it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/find.h"
#include "os/fs.h"
#include "pda.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

#define FILES_MAX 1000
#define BUF       (16 * 1024)

static struct {
    find_file_hit_t at;
    char text[FIND_TEXT_MAX];
} s_target;

bool find_name_fits(const char *pat, const char *name)
{
    const char *star = NULL, *back = NULL;
    while (*name) {
        if (*pat == '*') {
            star = ++pat;
            back = name;
        } else if (*pat == *name) {
            pat++;
            name++;
        } else if (star) {
            pat = star;
            name = ++back;
        } else {
            return false;
        }
    }
    while (*pat == '*') {
        pat++;
    }
    return *pat == '\0';
}

static bool wanted(const char *pats, const char *name)
{
    char p[PKG_QR_KIND_MAX + 1];
    while (*pats) {
        size_t n = strcspn(pats, "\n");
        snprintf(p, sizeof(p), "%.*s", (int)n, pats);
        if (find_name_fits(p, name)) {
            return true;
        }
        pats += n + (pats[n] == '\n');
    }
    return false;
}

static int by_name(const void *a, const void *b)
{
    return ui_str_collate(a, b);
}

/* A line of the file as the results show it: no marks at its start, tabs as commas. */
static void tidy(const char *s, int n, char *out, int cap)
{
    while (n > 0 && strchr("#-*> \t", *s)) {
        s++;
        n--;
    }
    int o = 0;
    for (int i = 0; i < n && o < cap - 3; i++) {
        if (s[i] == '\t') {
            out[o++] = ',';
            out[o++] = ' ';
        } else if (s[i] != '"' && (unsigned char)s[i] >= ' ') {
            out[o++] = s[i];
        }
    }
    o = utf8_clip(out, o);
    out[o] = '\0';
}

/* False when no more matches are wanted. */
static bool search_file(const char *dir, find_file_hit_t *h, const char *text, char *buf,
                        find_file_fn hit, void *ctx)
{
    char path[HAL_FS_PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/%s", dir, h->file) >= (int)sizeof(path)) {
        return true;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return true;
    }
    const char *dot = strrchr(h->file, '.');
    bool page = dot && !strcmp(dot, ".md");
    char title[48] = "";
    int y, m, d;
    bool dated = false;
    if (page) { /* a page is named after its date, its heading, or the file */
        snprintf(title, sizeof(title), "%.*s", (int)(dot - h->file), h->file);
        dated = dt_parse_iso_date(title, &y, &m, &d);
        if (dated) {
            dt_format_date_short(y, m, d, title, sizeof(title));
        }
    }
    uint32_t base = 0;
    int have = 0;
    bool more = true, first = true, eof = false;
    while (more && !eof) {
        int got = hal_fs_read(fd, buf + have, BUF - have);
        if (got < 0) {
            break;
        }
        have += got;
        eof = have < BUF && got == 0;
        if (!eof && have < BUF) {
            continue; /* a short read: the rest of it first */
        }
        int n = have; /* whole lines only, unless the file ends */
        if (!eof) {
            while (n > 0 && buf[n - 1] != '\n') {
                n--;
            }
            n = n ? n : utf8_clip(buf, have);
        }
        if (first && page && n > 2 && buf[0] == '#' && buf[1] == ' ' &&
            !dated) {
            const char *nl = memchr(buf, '\n', (size_t)n);
            tidy(buf, nl ? (int)(nl - buf) : n, title, sizeof(title));
        }
        first = false;
        for (int p = 0, at, len; more && p < n && ui_str_find_n(buf + p, n - p, text, &at, &len);) {
            int a = p + at, s = a;
            while (s > 0 && buf[s - 1] != '\n') {
                s--;
            }
            const char *nl = memchr(buf + a, '\n', (size_t)(n - a));
            int e = nl ? (int)(nl - buf) : n;
            char line[FIND_LABEL_MAX] = "", label[FIND_LABEL_MAX + sizeof(title) + 2];
            if (a - s > (page ? 14 : 24)) { /* far into its line: from a word just before it */
                int b = a - 10;
                while (b < a && buf[b - 1] != ' ' && buf[b - 1] != ',' && buf[b - 1] != '\t') {
                    b++;
                }
                tidy(buf + s, page ? 0 : utf8_clip(buf + s, 10), line, sizeof(line));
                size_t k = strlen(line);
                memcpy(line + k, "...", 4);
                tidy(buf + b, e - b, line + k + 3, (int)(sizeof(line) - k) - 3);
            } else {
                tidy(buf + s, e - s, line, sizeof(line));
            }
            if (page && strcmp(title, line) != 0) {
                snprintf(label, sizeof(label), "%s: %s", title, line);
            } else {
                snprintf(label, sizeof(label), "%s", line);
            }
            label[utf8_clip(label, FIND_LABEL_MAX - 1)] = '\0';
            h->offset = base + (uint32_t)a;
            more = hit(ctx, label, h);
            p = e + 1;
            if (page) {
                hal_fs_close(fd);
                return more; /* one for a page */
            }
        }
        memmove(buf, buf + n, (size_t)(have - n));
        base += (uint32_t)n;
        have -= n;
    }
    hal_fs_close(fd);
    return more;
}

bool find_in_package(const pkg_t *p, const char *text, find_file_fn hit, void *ctx)
{
    char pats[PKG_QR_MAX * (PKG_QR_KIND_MAX + 1)], dir[HAL_FS_PATH_MAX];
    pkg_read_find(p->info.id, pats, sizeof(pats));
    snprintf(dir, sizeof(dir), "%s/%s", FS_APPDATA_DIR, p->info.id);
    int dh = pats[0] ? hal_fs_dir_open(dir) : -1;
    if (dh < 0) {
        return true;
    }
    char(*names)[PDA_FILE_NAME_MAX + 1] = os_app_alloc_raw(FILES_MAX * sizeof(*names));
    char *buf = names ? os_app_alloc_raw(BUF) : NULL;
    int n = 0;
    hal_fs_entry_t e;
    while (buf && n < FILES_MAX && hal_fs_dir_read(dh, &e) > 0) {
        if (!e.is_dir && strlen(e.name) <= PDA_FILE_NAME_MAX && wanted(pats, e.name)) {
            memcpy(names[n++], e.name, strlen(e.name) + 1);
        }
    }
    hal_fs_dir_close(dh);
    qsort(names, (size_t)n, sizeof(*names), by_name);
    find_file_hit_t h;
    snprintf(h.app, sizeof(h.app), "%s", p->info.id);
    bool more = true;
    for (int i = 0; i < n && more; i++) {
        snprintf(h.file, sizeof(h.file), "%s", names[i]);
        more = search_file(dir, &h, text, buf, hit, ctx);
    }
    return more;
}

void find_target_set(const find_file_hit_t *h, const char *text)
{
    s_target.at = *h;
    snprintf(s_target.text, sizeof(s_target.text), "%s", text);
}

void find_target_stopped(const os_app_t *app)
{
    if (pkg_of(app)) {
        s_target.at.app[0] = '\0';
    }
}

int pda_find_target(pda_find_target_t *out)
{
    if (!out) {
        return PDA_E_INVAL;
    }
    memset(out, 0, sizeof(*out));
    const os_app_t *app = os_current_app();
    if (!s_target.at.app[0] || !app || strcmp(app->name, s_target.at.app) != 0) {
        return 0;
    }
    snprintf(out->file, sizeof(out->file), "%s", s_target.at.file);
    snprintf(out->text, sizeof(out->text), "%s", s_target.text);
    out->offset = s_target.at.offset;
    return 1;
}
