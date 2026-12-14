#include "os/recent.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "os/fs.h"

#define NAME_MAX_ 25 /* as LDB_APP_NAME_MAX */

static char s_name[RECENT_MAX][NAME_MAX_];
static int s_n;
static bool s_dirty;

int recent_rank(const char *app)
{
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(s_name[i], app)) {
            return i;
        }
    }
    return -1;
}

void recent_note(const char *app)
{
    int i = recent_rank(app);
    if (i == 0 || !app[0] || strlen(app) >= NAME_MAX_) {
        return;
    }
    if (i < 0) {
        i = s_n < RECENT_MAX ? s_n++ : s_n - 1;
    }
    memmove(s_name[1], s_name[0], (size_t)i * NAME_MAX_);
    snprintf(s_name[0], NAME_MAX_, "%s", app);
    s_dirty = true;
}

void recent_clear(void)
{
    s_dirty = s_dirty || s_n;
    s_n = 0;
}

void recent_load(void)
{
    char buf[RECENT_MAX * (NAME_MAX_ + 1)];
    int len = fs_read_file(RECENT_FILE, buf, sizeof(buf));
    s_n = 0;
    for (char *p = len > 0 ? strtok(buf, "\n") : NULL; p && s_n < RECENT_MAX; p = strtok(NULL, "\n")) {
        if (strlen(p) < NAME_MAX_ && recent_rank(p) < 0) {
            snprintf(s_name[s_n++], NAME_MAX_, "%s", p);
        }
    }
    s_dirty = false;
}

void recent_save(void)
{
    if (!s_dirty) {
        return;
    }
    fs_writer_t w;
    if (fs_writer_open(&w, RECENT_FILE) == 0) {
        for (int i = 0; i < s_n; i++) {
            fs_writer_puts(&w, s_name[i]);
            fs_writer_puts(&w, "\n");
        }
    }
    if (fs_writer_commit(&w) == 0) {
        s_dirty = false;
    }
}
