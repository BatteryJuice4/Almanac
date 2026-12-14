/* templates.c — see templates.h. */
#include "os/templates.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

#define DELETE_ROW "Delete a Template..."

static struct {
    char name[TPL_MAX][TPL_NAME];
    const char *item[TPL_MAX + 1];
} s_mem; /* PSRAM would do, but Date Book has none to spare: 1.4 KB */

static int by_name(const void *a, const void *b)
{
    return ui_str_collate(a, b);
}

static int list(const char *dir, const char *ext)
{
    int n = 0, dh = hal_fs_dir_open(dir);
    hal_fs_entry_t e;
    while (dh >= 0 && n < TPL_MAX && hal_fs_dir_read(dh, &e) == 1) {
        size_t l = strlen(e.name), x = strlen(ext);
        if (!e.is_dir && e.name[0] != '.' && l > x && l - x < TPL_NAME &&
            !strcmp(e.name + l - x, ext)) {
            snprintf(s_mem.name[n++], TPL_NAME, "%.*s", (int)(l - x), e.name);
        }
    }
    if (dh >= 0) {
        hal_fs_dir_close(dh);
    }
    qsort(s_mem.name, (size_t)n, TPL_NAME, by_name);
    for (int i = 0; i < n; i++) {
        s_mem.item[i] = s_mem.name[i];
    }
    return n;
}

static void path_of(const char *dir, const char *name, const char *ext, char out[HAL_FS_PATH_MAX])
{
    snprintf(out, HAL_FS_PATH_MAX, "%s/%s%s", dir, name, ext);
}

bool tpl_choose(const char *dir, const char *ext, const char *help, char *buf)
{
    char path[HAL_FS_PATH_MAX];
    bool deleting = false;
    for (;;) {
        int n = list(dir, ext);
        if (n == 0) {
            if (!deleting) {
                ui_alert(UI_ALERT_INFO, "Templates", help, "OK");
            }
            return false;
        }
        if (!deleting) {
            s_mem.item[n] = DELETE_ROW;
        }
        int row = ui_choose(deleting ? "Delete Template" : "New from Template", s_mem.item,
                            n + !deleting, deleting ? -1 : 0);
        if (row < 0) {
            return false;
        }
        if (row == n) {
            deleting = true;
            continue;
        }
        path_of(dir, s_mem.name[row], ext, path);
        if (deleting) {
            char ask[TPL_NAME + 40];
            snprintf(ask, sizeof(ask), tr("Delete the template \"%s\"?"), s_mem.name[row]);
            if (ui_alert(UI_ALERT_CONFIRM, "Delete Template", ask, "OK|Cancel") == 0 &&
                hal_fs_remove(path) < 0) {
                ui_alert(UI_ALERT_ERROR, "Templates", "It could not be deleted.", "OK");
            }
            return false;
        }
        int len = fs_read_file(path, buf, TPL_BYTES);
        if (len == HAL_FS_ENOSPC) { /* made on a computer: what fits */
            buf[utf8_clip(buf, TPL_BYTES - 1)] = '\0';
        } else if (len < 0) {
            ui_alert(UI_ALERT_ERROR, "Templates", "That template could not be read.", "OK");
            return false;
        }
        return true;
    }
}

/* A title as a file name: what FAT refuses left out, and no blanks or dots at the ends. */
static void clean(char *s)
{
    char *w = s;
    for (const char *p = s; *p; p++) {
        if ((unsigned char)*p >= ' ' && !strchr("/\\:*?\"<>|", *p) &&
            (w > s || (*p != ' ' && *p != '.'))) {
            *w++ = *p;
        }
    }
    while (w > s && (w[-1] == ' ' || w[-1] == '.')) {
        w--;
    }
    *w = '\0';
}

bool tpl_save(const char *dir, const char *ext, const char *suggest, bool priv, const char *text)
{
    char name[TPL_NAME], path[HAL_FS_PATH_MAX];
    if (strlen(text) >= TPL_BYTES) {
        ui_alert(UI_ALERT_INFO, "Save as Template", "This is too long for a template.", "OK");
        return false;
    }
    if (priv && ui_alert(UI_ALERT_WARNING, "Save as Template",
                         "This record is private. Its template would not be: anyone can see it.",
                         "Cancel|Save Anyway") != 1) {
        return false;
    }
    int l = (int)strlen(suggest);
    l = l < TPL_NAME ? l : utf8_clip(suggest, TPL_NAME - 1);
    snprintf(name, sizeof(name), "%.*s", l, suggest);
    clean(name);
    for (;;) {
        if (!ui_prompt("Save as Template", "Name:", name, sizeof(name))) {
            return false;
        }
        clean(name);
        if (name[0]) {
            break;
        }
    }
    path_of(dir, name, ext, path);
    if (fs_exists(path)) {
        char ask[TPL_NAME + 60];
        snprintf(ask, sizeof(ask), tr("There is a template \"%s\" already. Replace it?"), name);
        if (ui_alert(UI_ALERT_CONFIRM, "Save as Template", ask, "Replace|Cancel") != 0) {
            return false;
        }
    } else if (list(dir, ext) >= TPL_MAX) {
        ui_alert(UI_ALERT_INFO, "Save as Template", "There are as many templates as fit.", "OK");
        return false;
    }
    fs_mkdirs(dir);
    fs_writer_t w;
    if (fs_writer_open(&w, path) == 0) {
        fs_writer_puts(&w, text);
    }
    if (fs_writer_commit(&w) < 0) {
        ui_alert(UI_ALERT_ERROR, "Save as Template", "The template could not be saved.", "OK");
        return false;
    }
    return true;
}
