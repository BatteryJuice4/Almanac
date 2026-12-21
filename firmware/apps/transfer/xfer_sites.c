/*
 * xfer_sites.c — File Transfer's saved sites (xfer.h): /flash/transfer.json, in internal
 * flash like the Terminal's hosts, so it is not on the card a computer sees.
 *
 *   {"sites":[{"name":"Desk","host":"192.168.1.20","port":22,"user":"sam","key":"",
 *              "folder":"Documents"}]}
 *
 * Passwords are never saved: they are asked each time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/transfer/xfer.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"
#include "os/ssh_util.h"

#define SITES_FILE XF_SITES_FILE

static void read_site(json_t *j, xf_site_t *h)
{
    memset(h, 0, sizeof(*h));
    h->port = 22;
    if (!json_obj_begin(j))
        return;
    char key[16];
    int32_t n;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "name"))
            json_get_str(j, h->name, sizeof(h->name));
        else if (!strcmp(key, "host"))
            json_get_str(j, h->host, sizeof(h->host));
        else if (!strcmp(key, "user"))
            json_get_str(j, h->user, sizeof(h->user));
        else if (!strcmp(key, "key"))
            json_get_str(j, h->key, sizeof(h->key));
        else if (!strcmp(key, "folder"))
            json_get_str(j, h->folder, sizeof(h->folder));
        else if (!strcmp(key, "port") && json_get_int(j, &n))
            h->port = n > 0 && n < 65536 ? (uint16_t)n : 22;
        else
            json_skip(j);
    }
}

void xsites_load(xf_site_t *sites, int *count)
{
    *count = 0;
    enum { TEXT_MAX = 6144 };
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(TEXT_MAX);
    int len = text ? fs_read_file(SITES_FILE, text, TEXT_MAX) : -1;
    json_t j;
    if (len > 0) {
        json_init(&j, text, (size_t)len);
        if (json_obj_begin(&j)) {
            char key[16];
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "sites") && json_arr_begin(&j)) {
                    while (json_arr_next(&j)) {
                        if (*count >= XF_SITES_MAX) {
                            json_skip(&j);
                            continue;
                        }
                        read_site(&j, &sites[*count]);
                        if (sites[*count].host[0])
                            (*count)++;
                    }
                } else {
                    json_skip(&j);
                }
            }
            if (j.err)
                *count = 0;
        }
    }
    os_app_heap_release(mark);
}

int xsites_save(const xf_site_t *sites, int count)
{
    fs_writer_t w;
    int rc = fs_writer_open(&w, SITES_FILE);
    if (rc < 0)
        return rc;
    fs_writer_puts(&w, "{\"sites\":[");
    for (int i = 0; i < count; i++) {
        const xf_site_t *h = &sites[i];
        fs_writer_puts(&w, i ? ",\n {\"name\":" : "\n {\"name\":");
        json_write_str(&w, h->name);
        fs_writer_puts(&w, ",\"host\":");
        json_write_str(&w, h->host);
        fs_writer_printf(&w, ",\"port\":%u,\"user\":", h->port);
        json_write_str(&w, h->user);
        fs_writer_puts(&w, ",\"key\":");
        json_write_str(&w, h->key);
        fs_writer_puts(&w, ",\"folder\":");
        json_write_str(&w, h->folder);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, "]}\n");
    return fs_writer_commit(&w);
}

static int cmp_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int xsites_keys(char names[][24], int max)
{
    int n = 0, dh = hal_fs_dir_open("/flash/ssh/keys");
    if (dh < 0)
        return 0;
    hal_fs_entry_t e;
    while (n < max && hal_fs_dir_read(dh, &e) == 1) {
        size_t l = strlen(e.name);
        bool pub = l > 4 && !strcmp(e.name + l - 4, ".pub");
        if (!e.is_dir && !pub && l < 24)
            snprintf(names[n++], 24, "%.23s", e.name);
    }
    hal_fs_dir_close(dh);
    qsort(names, (size_t)n, 24, cmp_names);
    return n;
}
