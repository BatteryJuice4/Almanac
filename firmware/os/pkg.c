#include "os/pkg.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "pda.h"
#include "ui/fb.h"
#include "ui/theme.h"

#define TAG       "pkg"
#define MAX_DEPTH 3 /* folders inside a package */

static pkg_t s_pkgs[PKG_MAX];
static int s_count;
static void (*s_start)(void);
static void (*s_handle)(const evt_t *e);
static void (*s_stop)(void);

void pkg_set_runtime(void (*start)(void), void (*handle)(const evt_t *e), void (*stop)(void))
{
    s_start = start;
    s_handle = handle;
    s_stop = stop;
}

bool pkg_valid_id(const char *id)
{
    size_t n = id ? strlen(id) : 0;
    if (n == 0 || n > PKG_ID_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

void pkg_dir(const char *id, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s.pda", PKG_FLASH_DIR, id);
}

/* "<id>.pda" -> id; false for anything else. */
static bool id_from_folder(const char *name, char *id)
{
    size_t n = strlen(name);
    if (n < 5 || strcmp(name + n - 4, ".pda") != 0 || n - 4 > PKG_ID_MAX) {
        return false;
    }
    memcpy(id, name, n - 4);
    id[n - 4] = '\0';
    return pkg_valid_id(id);
}

/* ---- Manifest and icon ----------------------------------------------------------------- */

/* out = dir + "/" + name; false if it does not fit. */
static bool join(char *out, size_t cap, const char *dir, const char *name)
{
    return (size_t)snprintf(out, cap, "%s/%s", dir, name) < cap;
}

bool pkg_read_manifest(const char *dir, const char *id, pkg_info_t *out)
{
    static char text[1024];
    char p[HAL_FS_PATH_MAX];
    memset(out, 0, sizeof(*out));
    snprintf(out->id, sizeof(out->id), "%s", id);
    if (!join(p, sizeof(p), dir, "main.lua") || !fs_exists(p) ||
        !join(p, sizeof(p), dir, "manifest.json")) {
        return false;
    }
    int n = fs_read_file(p, text, sizeof(text));
    if (n < 0) {
        return false;
    }
    json_t j;
    json_init(&j, text, (size_t)n);
    if (!json_obj_begin(&j)) {
        return false;
    }
    char key[16];
    int32_t api = 0;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "name")) {
            json_get_str(&j, out->name, sizeof(out->name));
        } else if (!strcmp(key, "version")) {
            json_get_str(&j, out->version, sizeof(out->version));
        } else if (!strcmp(key, "author")) {
            json_get_str(&j, out->author, sizeof(out->author));
        } else if (!strcmp(key, "api")) {
            json_get_int(&j, &api);
        } else {
            json_skip(&j);
        }
    }
    if (j.err || api < 1 || api > 1000) {
        return false;
    }
    out->api = (uint16_t)api;
    if (!out->name[0]) {
        snprintf(out->name, sizeof(out->name), "%s", id);
    }
    return true;
}

/* Next PBM header number, skipping white space and comments. -1 on error. */
static int pbm_num(const uint8_t *b, int n, int *pos)
{
    for (;;) {
        while (*pos < n &&
               (b[*pos] == ' ' || b[*pos] == '\t' || b[*pos] == '\r' || b[*pos] == '\n')) {
            (*pos)++;
        }
        if (*pos < n && b[*pos] == '#') {
            while (*pos < n && b[*pos] != '\n') {
                (*pos)++;
            }
            continue;
        }
        break;
    }
    int v = 0, digits = 0;
    while (*pos < n && b[*pos] >= '0' && b[*pos] <= '9' && digits < 6) {
        v = v * 10 + (b[*pos] - '0');
        (*pos)++;
        digits++;
    }
    return digits ? v : -1;
}

/* Loads a 1-bit PBM (P1 text or P4 binary) up to 32x32, centred in the icon. */
static bool load_icon(const char *dir, uint8_t *icon)
{
    static uint8_t b[1200];
    char p[HAL_FS_PATH_MAX];
    if (!join(p, sizeof(p), dir, "icon.pbm")) {
        return false;
    }
    int fd = hal_fs_open(p, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, b, sizeof(b));
    hal_fs_close(fd);
    if (n < 3 || b[0] != 'P' || (b[1] != '1' && b[1] != '4')) {
        return false;
    }
    int pos = 2;
    int w = pbm_num(b, n, &pos), h = pbm_num(b, n, &pos);
    if (w < 1 || h < 1 || w > PKG_ICON || h > PKG_ICON) {
        return false;
    }
    memset(icon, 0, PKG_ICON * PKG_ICON / 8);
    int ox = (PKG_ICON - w) / 2, oy = (PKG_ICON - h) / 2;
    if (b[1] == '4') {
        pos++; /* the single white-space character before the raster */
        int stride = (w + 7) / 8;
        if (pos + stride * h > n) {
            return false;
        }
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                if (b[pos + y * stride + x / 8] & (0x80 >> (x % 8))) {
                    int ix = ox + x, iy = oy + y;
                    icon[iy * 4 + ix / 8] |= (uint8_t)(0x80 >> (ix % 8));
                }
            }
        }
        return true;
    }
    for (int i = 0; i < w * h; i++) {
        while (pos < n && b[pos] != '0' && b[pos] != '1') {
            if (b[pos] == '#') {
                while (pos < n && b[pos] != '\n') {
                    pos++;
                }
            } else {
                pos++;
            }
        }
        if (pos >= n) {
            return false;
        }
        if (b[pos++] == '1') {
            int ix = ox + i % w, iy = oy + i / w;
            icon[iy * 4 + ix / 8] |= (uint8_t)(0x80 >> (ix % 8));
        }
    }
    return true;
}

/* ---- Installed packages ---------------------------------------------------------------- */

static int cmp_name(const pkg_t *a, const pkg_t *b)
{
    return strcmp(a->info.name, b->info.name);
}

void pkg_scan(void)
{
    s_count = 0;
    int dh = hal_fs_dir_open(PKG_FLASH_DIR);
    if (dh < 0) {
        return;
    }
    hal_fs_entry_t e;
    while (s_count < PKG_MAX && hal_fs_dir_read(dh, &e) == 1) {
        char id[PKG_ID_MAX + 1], dir[HAL_FS_PATH_MAX];
        if (!e.is_dir || !id_from_folder(e.name, id)) {
            continue;
        }
        pkg_t *p = &s_pkgs[s_count];
        pkg_dir(id, dir, sizeof(dir));
        if (!pkg_read_manifest(dir, id, &p->info)) {
            LOG_W(TAG, "%s: no main.lua or bad manifest.json; skipped", e.name);
            continue;
        }
        p->has_icon = false;
        s_count++;
    }
    hal_fs_dir_close(dh);
    /* Icons after the listing: one directory handle at a time. */
    for (int i = 0; i < s_count; i++) {
        char dir[HAL_FS_PATH_MAX];
        pkg_dir(s_pkgs[i].info.id, dir, sizeof(dir));
        s_pkgs[i].has_icon = load_icon(dir, s_pkgs[i].icon);
    }
    /* Name order (insertion sort: a handful of entries). */
    for (int i = 1; i < s_count; i++) {
        pkg_t t = s_pkgs[i];
        int k = i - 1;
        while (k >= 0 && cmp_name(&s_pkgs[k], &t) > 0) {
            s_pkgs[k + 1] = s_pkgs[k];
            k--;
        }
        s_pkgs[k + 1] = t;
    }
    for (int i = 0; i < s_count; i++) {
        pkg_t *p = &s_pkgs[i];
        p->app = (os_app_t){.name = p->info.id,
                            .title = p->info.name,
                            .start = s_start,
                            .handle = s_handle,
                            .stop = s_stop};
    }
    LOG_I(TAG, "%d app(s) installed", s_count);
}

int pkg_count(void)
{
    return s_count;
}

const pkg_t *pkg_get(int i)
{
    return i >= 0 && i < s_count ? &s_pkgs[i] : NULL;
}

const pkg_t *pkg_of(const os_app_t *app)
{
    for (int i = 0; i < s_count; i++) {
        if (app == &s_pkgs[i].app) {
            return &s_pkgs[i];
        }
    }
    return NULL;
}

const pkg_t *pkg_find(const char *id)
{
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_pkgs[i].info.id, id) == 0) {
            return &s_pkgs[i];
        }
    }
    return NULL;
}

bool pkg_draw_icon(const os_app_t *app, int x, int y, bool selected)
{
    const pkg_t *p = pkg_of(app);
    if (!p) {
        return false;
    }
    if (!p->has_icon) {
        icon_generic(x, y, selected);
        return true;
    }
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (selected) {
        ui_fb_fill_rect(x, y, PKG_ICON, PKG_ICON, ui_role(UI_ROLE_SELECT_BG));
    }
    ui_fb_bitmap(x, y, p->icon, PKG_ICON, PKG_ICON, PKG_ICON / 8, fg);
    return true;
}

/* ---- Card ------------------------------------------------------------------------------ */

int pkg_list_card(pkg_info_t *out, int cap)
{
    int n = 0;
    int dh = hal_fs_dir_open(PKG_CARD_DIR);
    if (dh < 0) {
        return 0;
    }
    hal_fs_entry_t e;
    /* Names first (one directory handle at a time), manifests after. */
    while (n < cap && hal_fs_dir_read(dh, &e) == 1) {
        if (e.is_dir && id_from_folder(e.name, out[n].id)) {
            n++;
        }
    }
    hal_fs_dir_close(dh);
    int k = 0;
    for (int i = 0; i < n; i++) {
        char dir[HAL_FS_PATH_MAX], id[PKG_ID_MAX + 1];
        snprintf(id, sizeof(id), "%s", out[i].id);
        snprintf(dir, sizeof(dir), "%s/%s.pda", PKG_CARD_DIR, id);
        if (pkg_read_manifest(dir, id, &out[k])) {
            k++;
        } else {
            LOG_W(TAG, "card: %s.pda has no main.lua or a bad manifest.json", id);
        }
    }
    for (int i = 1; i < k; i++) { /* by name, whatever order the card lists them in */
        pkg_info_t t = out[i];
        int j = i - 1;
        while (j >= 0 && strcmp(out[j].name, t.name) > 0) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = t;
    }
    return k;
}

/* ---- Copy and delete trees ------------------------------------------------------------- */

/* The index-th entry of `dir` (re-opening the listing each time keeps one handle open). */
static int nth_entry(const char *dir, int index, hal_fs_entry_t *out)
{
    int dh = hal_fs_dir_open(dir);
    if (dh < 0) {
        return dh;
    }
    int rc;
    while ((rc = hal_fs_dir_read(dh, out)) == 1 && index-- > 0) {
    }
    hal_fs_dir_close(dh);
    return rc;
}

static int remove_tree(const char *path, int depth)
{
    hal_fs_entry_t e;
    int rc = hal_fs_stat(path, &e);
    if (rc < 0) {
        return rc == HAL_FS_ENOENT ? 0 : rc;
    }
    if (e.is_dir) {
        if (depth > MAX_DEPTH + 1) {
            return HAL_FS_EINVAL;
        }
        while ((rc = nth_entry(path, 0, &e)) == 1) {
            char child[HAL_FS_PATH_MAX];
            if ((size_t)snprintf(child, sizeof(child), "%s/%s", path, e.name) >= sizeof(child)) {
                return HAL_FS_EINVAL;
            }
            rc = remove_tree(child, depth + 1);
            if (rc < 0) {
                return rc;
            }
        }
        if (rc < 0) {
            return rc;
        }
    }
    return hal_fs_remove(path);
}

static int copy_file(const char *from, const char *to)
{
    static uint8_t buf[512];
    int in = hal_fs_open(from, HAL_FS_READ);
    if (in < 0) {
        return in;
    }
    int out = hal_fs_open(to, HAL_FS_WRITE);
    if (out < 0) {
        hal_fs_close(in);
        return out;
    }
    int rc = 0, n;
    while ((n = hal_fs_read(in, buf, sizeof(buf))) > 0) {
        int w = hal_fs_write(out, buf, n);
        if (w != n) {
            rc = w < 0 ? w : HAL_FS_ENOSPC;
            break;
        }
    }
    if (n < 0 && rc == 0) {
        rc = n;
    }
    hal_fs_close(in);
    int c = hal_fs_close(out);
    return rc ? rc : c < 0 ? c : 0;
}

static int copy_tree(const char *from, const char *to, int depth)
{
    int rc = hal_fs_mkdir(to);
    if (rc < 0 && rc != HAL_FS_EEXIST) {
        return rc;
    }
    hal_fs_entry_t e;
    for (int i = 0; (rc = nth_entry(from, i, &e)) == 1; i++) {
        char a[HAL_FS_PATH_MAX], b[HAL_FS_PATH_MAX];
        if ((size_t)snprintf(a, sizeof(a), "%s/%s", from, e.name) >= sizeof(a) ||
            (size_t)snprintf(b, sizeof(b), "%s/%s", to, e.name) >= sizeof(b)) {
            return HAL_FS_EINVAL;
        }
        if (e.is_dir) {
            if (depth >= MAX_DEPTH) {
                continue; /* deeper folders are not part of a package */
            }
            rc = copy_tree(a, b, depth + 1);
        } else {
            rc = copy_file(a, b);
        }
        if (rc < 0) {
            return rc;
        }
    }
    return rc;
}

int pkg_install(const char *id)
{
    if (!pkg_valid_id(id)) {
        return HAL_FS_EINVAL;
    }
    char src[HAL_FS_PATH_MAX], tmp[HAL_FS_PATH_MAX], dst[HAL_FS_PATH_MAX];
    snprintf(src, sizeof(src), "%s/%s.pda", PKG_CARD_DIR, id);
    snprintf(tmp, sizeof(tmp), "%s/%s.new", PKG_FLASH_DIR, id);
    pkg_dir(id, dst, sizeof(dst));
    pkg_info_t info;
    if (!pkg_read_manifest(src, id, &info)) {
        return PKG_E_BAD;
    }
    if (info.api > PDA_API_VERSION) {
        return PKG_E_API;
    }
    fs_mkdirs(PKG_FLASH_DIR);
    remove_tree(tmp, 0); /* left over from an interrupted install */
    int rc = copy_tree(src, tmp, 0);
    if (rc < 0) {
        LOG_W(TAG, "install %s: copy failed (%d)", id, rc);
        remove_tree(tmp, 0);
        return rc;
    }
    /* Swap in the new copy. A power cut here leaves <id>.new, which pkg_scan ignores and
     * the next install removes. */
    rc = remove_tree(dst, 0);
    if (rc == 0) {
        rc = hal_fs_rename(tmp, dst);
    }
    if (rc < 0) {
        LOG_W(TAG, "install %s: could not replace the old copy (%d)", id, rc);
        remove_tree(tmp, 0);
        return rc;
    }
    LOG_I(TAG, "installed %s %s", id, info.version);
    pkg_scan();
    return 0;
}

int pkg_remove(const char *id)
{
    if (!pkg_valid_id(id)) {
        return HAL_FS_EINVAL;
    }
    char p[HAL_FS_PATH_MAX];
    pkg_dir(id, p, sizeof(p));
    int rc = remove_tree(p, 0);
    if (rc == 0) {
        snprintf(p, sizeof(p), "%s/apps/%s", FS_DATA_DIR, id);
        rc = remove_tree(p, 0);
    }
    LOG_I(TAG, "removed %s (%d)", id, rc);
    pkg_scan();
    return rc;
}
