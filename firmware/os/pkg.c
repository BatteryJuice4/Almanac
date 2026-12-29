#include "os/aout.h"
#include "os/part.h"
#include "os/pkg.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/fs.h"
#include "os/appset.h"
#include "os/json.h"
#include "os/native_bin.h"
#include "pda.h"
#include "ui/form.h"
#include "ui/fb.h"
#include "ui/theme.h"
#include "ui/textcmp.h"

#define TAG       "pkg"
#define MAX_DEPTH 3 /* folders inside a package */

static pkg_t *s_pkgs; /* hal_pkg_area(), fetched on first use */
static int s_cap;
static bool s_stale;     /* pkg_invalidate() since the last scan */
static bool s_card_seen; /* card present at the last scan */
static int s_count;
static void (*s_start)(void);
static void (*s_handle)(const evt_t *e);
static void (*s_stop)(void);
static void (*s_nstart)(void);
static void (*s_nhandle)(const evt_t *e);
static void (*s_nstop)(void);

void pkg_set_native_runtime(void (*start)(void), void (*handle)(const evt_t *e),
                            void (*stop)(void))
{
    s_nstart = start;
    s_nhandle = handle;
    s_nstop = stop;
}

void pkg_native_host_name(const char *native, char *out, int cap)
{
    size_t n = strlen(native);
    if (n > 4 && !strcmp(native + n - 4, ".bin")) {
        snprintf(out, (size_t)cap, "%.*s.so", (int)(n - 4), native);
    } else {
        snprintf(out, (size_t)cap, "%s.so", native);
    }
}

/* A plain file name for "native": letters, digits, '.', '-', '_'; ends in ".bin". */
static bool native_name_ok(const char *s)
{
    size_t n = strlen(s);
    if (n < 5 || n > 15 || strcmp(s + n - 4, ".bin") != 0 || s[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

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
    snprintf(out, (size_t)cap, "%s/%s.pda", PKG_DIR, id);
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

static bool same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
    }
    return *a == *b;
}

bool pkg_category_ok(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n > PDA_CAT_NAME_MAX || name[0] == ' ' || name[n - 1] == ' ' ||
        same_ci(name, "All") || same_ci(name, "Unfiled")) {
        return false;
    }
    for (const char *c = name; *c; c++) {
        if ((unsigned char)*c < 0x20 || *c == 0x7f) {
            return false;
        }
    }
    return true;
}

/* "categories": up to PDA_CATS_MAX names, joined with '\n'. Bad or repeated names are
 * left out (the others still count). */
static void read_categories(json_t *j, char *out, size_t cap)
{
    out[0] = '\0';
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return;
    }
    int n = 0;
    json_arr_begin(j);
    while (json_arr_next(j)) {
        char name[PDA_CAT_NAME_MAX + 2];
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        name[0] = '\0';
        json_get_str(j, name, sizeof(name));
        bool dup = false;
        for (const char *p = out; *p && !dup;) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            char have[PDA_CAT_NAME_MAX + 1];
            snprintf(have, sizeof(have), "%.*s", (int)len, p);
            dup = same_ci(have, name);
            p += len + (e != NULL);
        }
        if (n < PDA_CATS_MAX && !dup && pkg_category_ok(name)) {
            size_t at = strlen(out);
            snprintf(out + at, cap - at, "%s%s", n ? "\n" : "", name);
            n++;
        }
    }
}

/* "qr": up to PKG_QR_MAX kinds (letters, digits, '-', '_', '.'; or "*"), joined with '\n'.
 * Others are left out. "find" is the same with '*' anywhere (`stars`). */
static void read_qr(json_t *j, char *out, size_t cap, bool stars)
{
    out[0] = '\0';
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return;
    }
    int n = 0;
    json_arr_begin(j);
    while (json_arr_next(j)) {
        char kind[PKG_QR_KIND_MAX + 2] = "";
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        json_get_str(j, kind, sizeof(kind));
        bool ok = kind[0] && strlen(kind) <= PKG_QR_KIND_MAX;
        for (const char *c = kind; *c && ok; c++) {
            ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
                 *c == '-' || *c == '_' || *c == '.' || (*c == '*' && (stars || !strcmp(kind, "*")));
        }
        if (ok && n < PKG_QR_MAX) {
            size_t at = strlen(out);
            snprintf(out + at, cap - at, "%s%s", n ? "\n" : "", kind);
            n++;
        }
    }
}

/* A manifest's text, for pkg_read_manifest and pkg_read_qr (UI task): os/appset.c's
 * buffer, APPSET_MANIFEST_MAX in PSRAM (1 KB without). */

/* Finds `want` in the app's manifest: true with `j` at its value. */
bool pkg_manifest_key(const char *id, const char *want, json_t *j)
{
    int tcap;
    char *text = appset_manifest_buf(&tcap);
    char dir[HAL_FS_PATH_MAX], p[HAL_FS_PATH_MAX];
    pkg_dir(id, dir, sizeof(dir));
    if (!join(p, sizeof(p), dir, "manifest.json")) {
        return false;
    }
    int n = fs_read_file(p, text, tcap);
    if (n < 0) {
        return false;
    }
    json_init(j, text, (size_t)n);
    if (!json_obj_begin(j)) {
        return false;
    }
    char key[16];
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, want)) {
            return true;
        }
        json_skip(j);
    }
    return false;
}

static void read_words(const char *id, const char *want, bool stars, char *out, int cap)
{
    json_t j;
    out[0] = '\0';
    if (pkg_manifest_key(id, want, &j)) {
        read_qr(&j, out, (size_t)cap, stars);
    }
}

void pkg_read_qr(const char *id, char *out, int cap)
{
    read_words(id, "qr", false, out, cap);
}

void pkg_read_find(const char *id, char *out, int cap)
{
    read_words(id, "find", true, out, cap);
}

static void read_opens(json_t *j, char *out, size_t cap);

void pkg_read_opens(const char *id, char *out, int cap)
{
    json_t j;
    out[0] = '\0';
    if (pkg_manifest_key(id, "opens", &j)) {
        read_opens(&j, out, (size_t)cap);
    }
}

#define PKG_LANGS 24 /* languages and names looked at in a manifest */

typedef struct {
    char tag[PKG_LANGS][LANG_TAG_MAX + 1];
    int n;
} tags_t;

/* "languages": well-formed tags, repeats left out, in order. */
static void read_languages(json_t *j, tags_t *t)
{
    t->n = 0;
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return;
    }
    json_arr_begin(j);
    while (json_arr_next(j)) {
        char v[LANG_TAG_MAX + 2] = "";
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        json_get_str(j, v, sizeof(v));
        if (!lang_tag_ok(v) || t->n == PKG_LANGS) {
            continue;
        }
        char norm[LANG_TAG_MAX + 1];
        lang_tag_norm(v, norm);
        bool dup = false;
        for (int i = 0; i < t->n && !dup; i++) {
            dup = !strcmp(t->tag[i], norm);
        }
        if (!dup) {
            strcpy(t->tag[t->n++], norm);
        }
    }
}

/* "names": {"de": "Hallo", ...}; tags in t, names in names[]. */
static void read_names(json_t *j, tags_t *t, char names[][32])
{
    t->n = 0;
    if (json_peek(j) != JSON_OBJ) {
        json_skip(j);
        return;
    }
    json_obj_begin(j);
    char k[LANG_TAG_MAX + 2];
    while (json_obj_key(j, k, sizeof(k))) {
        if (json_peek(j) != JSON_STR || !lang_tag_ok(k) || t->n == PKG_LANGS) {
            json_skip(j);
            continue;
        }
        names[t->n][0] = '\0';
        json_get_str(j, names[t->n], 32);
        if (names[t->n][0]) {
            lang_tag_norm(k, t->tag[t->n++]);
        }
    }
}

/* "uses": {"location": "needed", "camera": "optional"} (pda_feature). */
void pkg_read_uses(json_t *j, uint32_t *needs, uint32_t *uses)
{
    if (json_peek(j) != JSON_OBJ) {
        json_skip(j);
        return;
    }
    json_obj_begin(j);
    char k[16];
    while (json_obj_key(j, k, sizeof(k))) {
        int f = part_by_name(k);
        char v[12] = "";
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        json_get_str(j, v, sizeof(v));
        if (f && !strcmp(v, "needed")) {
            *needs |= HAL_FEAT(f);
        } else if (f) {
            *uses |= HAL_FEAT(f);
        }
    }
}

void pkg_tell_missing(const pkg_t *p)
{
    char msg[300];
    int n = 0;
    for (int f = 1; f < PDA_FEAT_COUNT && n < 3; f++) {
        if (!(p->info.needs & HAL_FEAT(f)) || aout_feature_src(f) != PDA_HERE_NO) {
            continue;
        }
        size_t l = n ? strlen(msg) : 0;
        const char *hint = part_src(PDA_FEAT_MODULES) ? part_module_hint(f) : NULL;
        if (hint) {
            snprintf(msg + l, sizeof(msg) - l, "%sThis app needs: %s. Plug in %s.", n ? " " : "",
                     part_title(f), hint);
        } else {
            snprintf(msg + l, sizeof(msg) - l, "%sThis app needs: %s. This device has none.",
                     n ? " " : "", part_title(f));
        }
        n++;
    }
    if (n) {
        ui_alert(UI_ALERT_INFO, p->info.name, msg, "OK");
    }
}

/* "opens": ["https:", ".ipuz"]: schemes (letters, then ':') and extensions ('.', then
 * letters), up to 8, a line each; others are left out. */
static void read_opens(json_t *j, char *out, size_t cap)
{
    out[0] = '\0';
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return;
    }
    int n = 0;
    json_arr_begin(j);
    while (json_arr_next(j)) {
        char v[16] = "";
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        json_get_str(j, v, sizeof(v));
        size_t len = strlen(v);
        bool ok = len >= 2 && len < sizeof(v) && n < 8 &&
                  ((v[0] == '.' && strspn(v + 1, "abcdefghijklmnopqrstuvwxyz0123456789") == len - 1) ||
                   (v[len - 1] == ':' && strspn(v, "abcdefghijklmnopqrstuvwxyz0123456789+-.") == len - 1));
        size_t at = strlen(out);
        if (ok && at + len + 2 <= cap) {
            snprintf(out + at, cap - at, "%s%s", at ? "\n" : "", v);
            n++;
        }
    }
}

/* "receives": ["text"]: true if it lists "text" (the one kind so far). */
static bool read_receives(json_t *j)
{
    bool text = false;
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return false;
    }
    json_arr_begin(j);
    while (json_arr_next(j)) {
        char v[16] = "";
        if (json_peek(j) != JSON_STR) {
            json_skip(j);
            continue;
        }
        json_get_str(j, v, sizeof(v));
        text = text || !strcmp(v, "text");
    }
    return text;
}

bool pkg_read_manifest(const char *dir, const char *id, pkg_info_t *out)
{
    static tags_t langs, ntags; /* the UI task only: kept off its stack */
    static char names[PKG_LANGS][32];
    langs.n = ntags.n = 0;
    int cap;
    char *text = appset_manifest_buf(&cap);
    char p[HAL_FS_PATH_MAX];
    memset(out, 0, sizeof(*out));
    snprintf(out->id, sizeof(out->id), "%s", id);
    if (!join(p, sizeof(p), dir, "manifest.json")) {
        return false;
    }
    int n = fs_read_file(p, text, cap);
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
    bool bad_native = false; /* whichever order "api" and "native" come in */
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "name")) {
            json_get_str(&j, out->name, sizeof(out->name));
        } else if (!strcmp(key, "version")) {
            json_get_str(&j, out->version, sizeof(out->version));
        } else if (!strcmp(key, "author")) {
            json_get_str(&j, out->author, sizeof(out->author));
        } else if (!strcmp(key, "api")) {
            json_get_int(&j, &api);
        } else if (!strcmp(key, "categories")) {
            read_categories(&j, out->categories, sizeof(out->categories));
        } else if (!strcmp(key, "screen")) {
            char v[8];
            json_get_str(&j, v, sizeof(v));
            out->any_screen = !strcmp(v, "any");
        } else if (!strcmp(key, "settings")) {
            out->has_settings = appset_parse(&j, NULL, 0) > 0;
        } else if (!strcmp(key, "net")) {
            json_get_bool(&j, &out->net);
        } else if (!strcmp(key, "records")) {
            json_get_bool(&j, &out->records);
        } else if (!strcmp(key, "tracks")) {
            json_get_bool(&j, &out->tracks);
        } else if (!strcmp(key, "mic")) {
            json_get_bool(&j, &out->mic);
        } else if (!strcmp(key, "bluetooth")) {
            json_get_bool(&j, &out->ble);
        } else if (!strcmp(key, "background")) {
            json_get_bool(&j, &out->background);
        } else if (!strcmp(key, "opens")) {
            char list[PKG_OPENS_MAX];
            read_opens(&j, list, sizeof(list));
            out->opens = list[0] != '\0';
        } else if (!strcmp(key, "receives")) {
            out->receives_text = read_receives(&j);
        } else if (!strcmp(key, "find")) {
            out->find = json_peek(&j) == JSON_ARR;
            json_skip(&j);
        } else if (!strcmp(key, "uses")) {
            pkg_read_uses(&j, &out->needs, &out->uses);
        } else if (!strcmp(key, "languages")) {
            read_languages(&j, &langs);
            out->lang_count = (uint8_t)(langs.n ? langs.n : 1);
        } else if (!strcmp(key, "names")) {
            read_names(&j, &ntags, names);
        } else if (!strcmp(key, "native")) {
            json_get_str(&j, out->native, sizeof(out->native));
            if (!native_name_ok(out->native)) {
                out->native[0] = '\0';
                bad_native = true; /* a native app we can't name: not an app */
            }
        } else {
            json_skip(&j);
        }
    }
    if (j.err || bad_native || api < 1 || api > 1000) {
        return false;
    }
    /* The app itself: main.lua, or the native binary (or its simulator build). */
    if (out->native[0]) {
        char so[32];
        pkg_native_host_name(out->native, so, sizeof(so));
        bool any = join(p, sizeof(p), dir, so) && fs_exists(p);
        for (int m = 0; m < PDA_MACHINES && !any; m++) { /* for any processor */
            char bin[32];
            any = native_bin_file(out->native, m, bin, sizeof(bin)) &&
                  join(p, sizeof(p), dir, bin) && fs_exists(p);
        }
        if (!any) {
            return false;
        }
    } else if (!join(p, sizeof(p), dir, "main.lua") || !fs_exists(p)) {
        return false;
    }
    out->api = (uint16_t)api;
    if (!out->name[0]) {
        snprintf(out->name, sizeof(out->name), "%s", id);
    }
    /* The language it shows for the user's list, and its name in the user's language. */
    const char *have[PKG_LANGS + 1];
    if (langs.n == 0) {
        strcpy(langs.tag[0], "en");
        langs.n = 1;
    }
    for (int i = 0; i < langs.n; i++) {
        have[i] = langs.tag[i];
    }
    strcpy(out->lang_default, langs.tag[0]);
    strcpy(out->lang, langs.tag[lang_pick_user(have, langs.n)]);
    if (ntags.n) {
        have[0] = out->lang_default; /* "name" is in the default language */
        for (int i = 0; i < ntags.n; i++) {
            have[i + 1] = ntags.tag[i];
        }
        int k = lang_pick_user(have, ntags.n + 1);
        if (k > 0) {
            snprintf(out->name, sizeof(out->name), "%s", names[k - 1]);
        }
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

/* Loads a package's icon.pbm. */
static bool load_icon(const char *dir, uint8_t *icon)
{
    static uint8_t b[PKG_PBM_MAX];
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
    return pkg_icon_from_pbm(b, n, icon);
}

bool pkg_icon_from_pbm(const uint8_t *b, int n, uint8_t icon[PKG_ICON * PKG_ICON / 8])
{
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

static int nth_entry(const char *dir, int index, hal_fs_entry_t *out);

/* Bytes in the files under `path` (folders up to MAX_DEPTH deep). */
static uint32_t tree_bytes(const char *path, int depth)
{
    uint32_t total = 0;
    int dh = hal_fs_dir_open(path);
    if (dh < 0) {
        return 0;
    }
    hal_fs_entry_t e;
    int n = 0;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir) {
            total += e.size;
        } else {
            n++;
        }
    }
    hal_fs_dir_close(dh);
    /* Sub-folders after the listing: one directory handle at a time. */
    for (int i = 0, k = 0; k < n && depth < MAX_DEPTH; i++) {
        if (nth_entry(path, i, &e) != 1) {
            break;
        }
        if (e.is_dir) {
            char child[HAL_FS_PATH_MAX];
            k++;
            if ((size_t)snprintf(child, sizeof(child), "%s/%s", path, e.name) < sizeof(child)) {
                total += tree_bytes(child, depth + 1);
            }
        }
    }
    return total;
}

static int cmp_name(const void *a, const void *b)
{
    int c = ui_str_collate(((const pkg_t *)a)->info.name, ((const pkg_t *)b)->info.name);
    return c ? c : strcmp(((const pkg_t *)a)->info.id, ((const pkg_t *)b)->info.id);
}

int pkg_capacity(void)
{
    if (!s_pkgs) {
        size_t size;
        s_pkgs = hal_pkg_area(&size);
        s_cap = (int)(size / sizeof(pkg_t));
    }
    return s_cap;
}

static int (*s_scan_hook)(void);

void pkg_set_scan_hook(int (*hook)(void))
{
    s_scan_hook = hook;
}

#define REPLACED PKG_DIR "/.replaced"

bool pkg_swap_in(const char *staged, const char *id)
{
    char dir[HAL_FS_PATH_MAX];
    pkg_dir(id, dir, sizeof(dir));
    pkg_remove_tree(REPLACED);
    hal_fs_entry_t st;
    bool had = hal_fs_stat(dir, &st) == 0;
    if (had && hal_fs_rename(dir, REPLACED) < 0) {
        return false;
    }
    if (hal_fs_rename(staged, dir) < 0) {
        if (had) {
            hal_fs_rename(REPLACED, dir); /* the old one back */
        }
        return false;
    }
    if (had) {
        pkg_remove_tree(REPLACED);
    }
    pkg_invalidate();
    pkg_refresh();
    return true;
}

void pkg_scan(void)
{
    if (s_scan_hook) {
        int (*hook)(void) = s_scan_hook;
        s_scan_hook = NULL; /* installing rescans: not again from inside */
        hook();
        s_scan_hook = hook;
    }
    appset_forget(); /* a page may have changed or gone */
    s_count = 0;
    s_stale = false;
    s_card_seen = hal_fs_mounted("/sd");
    int cap = pkg_capacity();
    int left_out = 0;
    int dh = hal_fs_dir_open(PKG_DIR);
    if (dh < 0) {
        LOG_I(TAG, "no apps (%s: %d)", PKG_DIR, dh);
        return;
    }
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        char id[PKG_ID_MAX + 1], dir[HAL_FS_PATH_MAX];
        if (!e.is_dir || !id_from_folder(e.name, id)) {
            continue;
        }
        if (s_count >= cap) {
            left_out++;
            continue;
        }
        pkg_t *p = &s_pkgs[s_count];
        pkg_dir(id, dir, sizeof(dir));
        if (!pkg_read_manifest(dir, id, &p->info)) {
            LOG_W(TAG, "%s: no main.lua (or native app) or bad manifest.json; skipped", e.name);
            continue;
        }
        if (p->info.api > PDA_API_VERSION) {
            LOG_W(TAG, "%s needs API %u (this system has %u); skipped", e.name,
                  (unsigned)p->info.api, (unsigned)PDA_API_VERSION);
            continue;
        }
        p->has_icon = false;
        s_count++;
    }
    hal_fs_dir_close(dh);
    if (left_out) {
        LOG_W(TAG, "%d app(s) not listed: no room (%d listed)", left_out, s_count);
    }
    /* Icons after the listing: one directory handle at a time. */
    for (int i = 0; i < s_count; i++) {
        char dir[HAL_FS_PATH_MAX];
        pkg_dir(s_pkgs[i].info.id, dir, sizeof(dir));
        s_pkgs[i].has_icon = load_icon(dir, s_pkgs[i].icon);
        s_pkgs[i].bytes = tree_bytes(dir, 0);
    }
    /* Name order. */
    qsort(s_pkgs, (size_t)s_count, sizeof(pkg_t), cmp_name);
    for (int i = 0; i < s_count; i++) {
        pkg_t *p = &s_pkgs[i];
        p->app = (os_app_t){.name = p->info.id,
                            .title = p->info.name,
                            .start = p->info.native[0] ? s_nstart : s_start,
                            .handle = p->info.native[0] ? s_nhandle : s_handle,
                            .stop = p->info.native[0] ? s_nstop : s_stop,
                            .categories = p->info.categories};
    }
    LOG_I(TAG, "%d app(s) installed", s_count);
}

bool pkg_refresh(void)
{
    if (s_stale || hal_fs_mounted("/sd") != s_card_seen) {
        pkg_scan();
        return true;
    }
    return false;
}

void pkg_invalidate(void)
{
    s_stale = true;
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

/* ---- Delete trees ------------------------------------------------------------- */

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

int pkg_remove_tree(const char *path)
{
    return remove_tree(path, 0);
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
        snprintf(p, sizeof(p), "%s/%s", FS_APPDATA_DIR, id);
        rc = remove_tree(p, 0);
    }
    LOG_I(TAG, "removed %s (%d)", id, rc);
    pkg_scan();
    return rc;
}
