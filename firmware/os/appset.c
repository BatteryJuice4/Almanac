/*
 * appset.c — card apps' settings pages (appset.h).
 */
#include "os/appset.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/pkg.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "appset"

typedef struct {
    char manifest[APPSET_MANIFEST_MAX];
    char id[PKG_ID_MAX + 1];
    int count; /* -1: nothing loaded */
    appset_item_t items[APPSET_MAX];
} appset_area_t;

_Static_assert(HAL_CLIP_AREA_BYTES - HAL_CLIP_APPSET_AT >= sizeof(appset_area_t),
               "the settings pages need more of the clip area");

static appset_area_t *s_a;
static char s_small[1024]; /* without PSRAM: small manifests, no settings pages */

static appset_area_t *area(void)
{
    if (!s_a) {
        size_t size = 0;
        char *a = hal_clip_area(&size);
        if (a && size >= HAL_CLIP_AREA_BYTES) {
            s_a = (appset_area_t *)(void *)(a + HAL_CLIP_APPSET_AT);
            s_a->count = -1;
            s_a->id[0] = '\0';
        }
    }
    return s_a;
}

char *appset_manifest_buf(int *cap)
{
    appset_area_t *a = area();
    if (!a) {
        *cap = (int)sizeof(s_small);
        return s_small;
    }
    *cap = (int)sizeof(a->manifest);
    return a->manifest;
}

/* ---- The manifest's "settings" --------------------------------------------------------- */

static bool key_ok(const char *k)
{
    if (!k[0]) {
        return false;
    }
    for (; *k; k++) {
        if (!((*k >= 'a' && *k <= 'z') || (*k >= 'A' && *k <= 'Z') || (*k >= '0' && *k <= '9') ||
              *k == '_' || *k == '.' || *k == '-')) {
            return false;
        }
    }
    return true;
}

static bool read_item(json_t *j, appset_item_t *it)
{
    char key[16], type[12] = "";
    bool has_def = false, def_bool = false;
    memset(it, 0, sizeof(*it));
    it->max = -1;
    if (!json_obj_begin(j)) {
        return false;
    }
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "key")) {
            json_get_str(j, it->key, sizeof(it->key));
        } else if (!strcmp(key, "label")) {
            json_get_str(j, it->label, sizeof(it->label));
        } else if (!strcmp(key, "type")) {
            json_get_str(j, type, sizeof(type));
        } else if (!strcmp(key, "min")) {
            json_get_int(j, &it->min);
        } else if (!strcmp(key, "max")) {
            json_get_int(j, &it->max);
        } else if (!strcmp(key, "default")) {
            json_type_t t = json_peek(j);
            has_def = true;
            if (t == JSON_BOOL) {
                json_get_bool(j, &def_bool);
                it->def = def_bool;
            } else if (t == JSON_STR) {
                json_get_str(j, it->def_text, sizeof(it->def_text));
            } else if (t == JSON_NUM) {
                json_get_int(j, &it->def);
            } else {
                json_skip(j);
            }
        } else if (!strcmp(key, "items") && json_peek(j) == JSON_ARR) {
            json_arr_begin(j);
            while (json_arr_next(j)) {
                if (it->nitems < APPSET_ITEMS && json_peek(j) == JSON_STR) {
                    json_get_str(j, it->items[it->nitems], APPSET_ITEM_MAX + 1);
                    it->nitems++;
                } else {
                    json_skip(j);
                }
            }
        } else {
            json_skip(j);
        }
    }
    if (j->err) {
        return false;
    }
    if (!strcmp(type, "heading")) {
        it->kind = APPSET_HEADING;
        return it->label[0] != '\0';
    }
    if (!key_ok(it->key) || !it->label[0]) {
        return false;
    }
    if (!strcmp(type, "switch")) {
        it->kind = APPSET_SWITCH;
        it->def = it->def ? 1 : 0;
    } else if (!strcmp(type, "choice")) {
        it->kind = APPSET_CHOICE;
        if (it->nitems < 2 || it->def < 0 || it->def >= it->nitems) {
            return false;
        }
    } else if (!strcmp(type, "number")) {
        it->kind = APPSET_NUMBER;
        if (it->max < it->min || it->def < it->min || it->def > it->max) {
            return false;
        }
    } else if (!strcmp(type, "text")) {
        it->kind = APPSET_TEXT;
        if (it->max <= 0 || it->max > APPSET_TEXT_MAX) {
            it->max = APPSET_TEXT_MAX;
        }
        it->def_text[it->max] = '\0';
    } else {
        return false;
    }
    (void)has_def;
    return true;
}

int appset_parse(json_t *j, appset_item_t *out, int max)
{
    appset_item_t tmp;
    int n = 0;
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return -1;
    }
    json_arr_begin(j);
    while (json_arr_next(j)) {
        appset_item_t *it = out && n < max ? &out[n] : &tmp;
        if (!read_item(j, it)) {
            return -1; /* a page we can't draw as written: none rather than a wrong one */
        }
        for (int k = 0; k < n && out && it->kind != APPSET_HEADING; k++) {
            if (!strcmp(out[k].key, it->key)) {
                return -1; /* the same key twice */
            }
        }
        if (++n > APPSET_MAX) {
            return -1;
        }
    }
    return j->err ? -1 : n;
}

/* ---- Loading and saving ---------------------------------------------------------------- */

static void values_path(const char *id, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s/settings.json", FS_APPDATA_DIR, id);
}

static appset_item_t *find(appset_area_t *a, const char *key)
{
    for (int i = 0; i < a->count; i++) {
        if (a->items[i].kind != APPSET_HEADING && !strcmp(a->items[i].key, key)) {
            return &a->items[i];
        }
    }
    return NULL;
}

static void set_defaults(appset_area_t *a)
{
    for (int i = 0; i < a->count; i++) {
        appset_item_t *it = &a->items[i];
        it->value = it->def;
        memcpy(it->text, it->def_text, sizeof(it->text));
    }
}

static void read_values(appset_area_t *a)
{
    char p[HAL_FS_PATH_MAX], key[APPSET_KEY_MAX + 2];
    values_path(a->id, p, sizeof(p));
    int n = fs_read_file(p, a->manifest, (int)sizeof(a->manifest));
    if (n <= 0) {
        return;
    }
    json_t j;
    json_init(&j, a->manifest, (size_t)n);
    if (!json_obj_begin(&j)) {
        return;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        appset_item_t *it = find(a, key);
        json_type_t t = json_peek(&j);
        bool b;
        int32_t v;
        char text[APPSET_TEXT_MAX + 1];
        if (!it) {
            json_skip(&j);
        } else if (it->kind == APPSET_SWITCH && t == JSON_BOOL && json_get_bool(&j, &b)) {
            it->value = b;
        } else if ((it->kind == APPSET_CHOICE || it->kind == APPSET_NUMBER) && t == JSON_NUM &&
                   json_get_int(&j, &v)) {
            bool ok =
                it->kind == APPSET_CHOICE ? v >= 0 && v < it->nitems : v >= it->min && v <= it->max;
            if (ok) {
                it->value = v;
            }
        } else if (it->kind == APPSET_TEXT && t == JSON_STR &&
                   json_get_str(&j, text, sizeof(text))) {
            text[it->max] = '\0';
            snprintf(it->text, sizeof(it->text), "%s", text);
        } else {
            json_skip(&j);
        }
    }
}

static bool load(const char *id)
{
    appset_area_t *a = area();
    if (!a) {
        return false;
    }
    if (a->count >= 0 && !strcmp(a->id, id)) {
        return a->count > 0;
    }
    a->count = 0;
    snprintf(a->id, sizeof(a->id), "%s", id);
    char dir[HAL_FS_PATH_MAX], p[HAL_FS_PATH_MAX + 16];
    pkg_dir(id, dir, sizeof(dir));
    snprintf(p, sizeof(p), "%s/manifest.json", dir);
    int n = fs_read_file(p, a->manifest, (int)sizeof(a->manifest));
    if (n <= 0) {
        return false;
    }
    json_t j;
    json_init(&j, a->manifest, (size_t)n);
    char key[16];
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "settings")) {
            int c = appset_parse(&j, a->items, APPSET_MAX);
            a->count = c > 0 ? c : 0;
            break;
        }
        json_skip(&j);
    }
    set_defaults(a);
    if (a->count > 0) {
        read_values(a);
    }
    return a->count > 0;
}

static int save(appset_area_t *a)
{
    char p[HAL_FS_PATH_MAX];
    snprintf(p, sizeof(p), "%s/%s", FS_APPDATA_DIR, a->id);
    fs_mkdirs(p);
    values_path(a->id, p, sizeof(p));
    fs_writer_t w;
    if (fs_writer_open(&w, p) != 0) {
        return PDA_E_IO;
    }
    fs_writer_puts(&w, "{");
    bool first = true;
    for (int i = 0; i < a->count; i++) {
        appset_item_t *it = &a->items[i];
        if (it->kind == APPSET_HEADING) {
            continue;
        }
        fs_writer_puts(&w, first ? "" : ",");
        first = false;
        json_write_str(&w, it->key);
        fs_writer_puts(&w, ":");
        if (it->kind == APPSET_SWITCH) {
            fs_writer_puts(&w, it->value ? "true" : "false");
        } else if (it->kind == APPSET_TEXT) {
            json_write_str(&w, it->text);
        } else {
            fs_writer_printf(&w, "%ld", (long)it->value);
        }
    }
    fs_writer_puts(&w, "}\n");
    return fs_writer_commit(&w) == 0 ? PDA_OK : PDA_E_IO;
}

const appset_item_t *appset_items(const char *id, int *count)
{
    *count = 0;
    if (!id || !load(id)) {
        return NULL;
    }
    *count = s_a->count;
    return s_a->items;
}

const appset_item_t *appset_find(const char *id, const char *key)
{
    return id && key && load(id) ? find(s_a, key) : NULL;
}

int appset_set_int(const char *id, const char *key, int32_t v)
{
    appset_item_t *it = id && key && load(id) ? find(s_a, key) : NULL;
    if (!it || it->kind == APPSET_TEXT) {
        return PDA_E_INVAL;
    }
    if ((it->kind == APPSET_SWITCH && v != 0 && v != 1) ||
        (it->kind == APPSET_CHOICE && (v < 0 || v >= it->nitems)) ||
        (it->kind == APPSET_NUMBER && (v < it->min || v > it->max))) {
        return PDA_E_INVAL;
    }
    if (it->value == v) {
        return PDA_OK;
    }
    it->value = v;
    return save(s_a);
}

int appset_set_text(const char *id, const char *key, const char *text)
{
    appset_item_t *it = id && key && load(id) ? find(s_a, key) : NULL;
    if (!it || it->kind != APPSET_TEXT || !text || (int)strlen(text) > it->max) {
        return PDA_E_INVAL;
    }
    if (!strcmp(it->text, text)) {
        return PDA_OK;
    }
    snprintf(it->text, sizeof(it->text), "%s", text);
    return save(s_a);
}

void appset_forget(void)
{
    if (area()) {
        s_a->count = -1;
        s_a->id[0] = '\0';
    }
}

/* ---- The page -------------------------------------------------------------------------- */

#define ROW_Y0    20
#define ROW_H     19
#define ID_OK     1
#define ID_CANCEL 2
#define ID_ROW    10 /* + 2 * i (label), + 2 * i + 1 (control) */

bool appset_dialog(const char *id, const char *title)
{
    int n;
    if (!appset_items(id, &n)) {
        return false;
    }
    appset_area_t *a = s_a;
    static ui_widget_t w[2 + 2 * APPSET_MAX];
    static ui_list_t lists[APPSET_MAX];
    static const char *items[APPSET_MAX][APPSET_ITEMS];
    static ui_field_t fields[APPSET_MAX];
    static char bufs[APPSET_MAX][APPSET_TEXT_MAX + 1];
    static char ttl[48];
    int c = 0;
    snprintf(ttl, sizeof(ttl), "%.36s Settings", title);
    for (int i = 0; i < n; i++) {
        const appset_item_t *it = &a->items[i];
        int16_t y = (int16_t)(ROW_Y0 + i * ROW_H);
        ui_widget_t *l = &w[c++], *x = &w[c++];
        memset(l, 0, sizeof(*l));
        memset(x, 0, sizeof(*x));
        l->id = (uint16_t)(ID_ROW + 2 * i);
        x->id = (uint16_t)(ID_ROW + 2 * i + 1);
        l->kind = UI_LABEL;
        l->font = &ui_font_bold;
        l->text = it->label;
        x->r = (ui_rect_t){104, y, 132, 16};
        x->anchor = UI_A_WIDE;
        switch (it->kind) {
        case APPSET_HEADING:
            l->r = (ui_rect_t){4, y + 2, 232, 15};
            l->anchor = UI_A_WIDE;
            x->kind = UI_LABEL;
            x->flags = UI_F_HIDDEN;
            x->text = "";
            break;
        case APPSET_SWITCH:
            l->kind = UI_LABEL; /* the label is the check box's own text */
            l->flags = UI_F_HIDDEN;
            l->text = "";
            x->kind = UI_CHECK;
            x->r = (ui_rect_t){8, y, 228, 16};
            x->text = it->label;
            x->flags = it->value ? UI_F_ON : 0;
            break;
        case APPSET_CHOICE:
            for (int k = 0; k < it->nitems; k++) {
                items[i][k] = it->items[k];
            }
            lists[i] = (ui_list_t){items[i], it->nitems, (int16_t)it->value, 0, NULL};
            x->kind = UI_POPUP;
            x->data = &lists[i];
            x->text = it->items[it->value];
            break;
        case APPSET_NUMBER:
        case APPSET_TEXT:
            if (it->kind == APPSET_NUMBER) {
                snprintf(bufs[i], sizeof(bufs[i]), "%ld", (long)it->value);
            } else {
                snprintf(bufs[i], sizeof(bufs[i]), "%s", it->text);
            }
            fields[i] = (ui_field_t){0};
            fields[i].buf = bufs[i];
            fields[i].cap = (uint16_t)(it->kind == APPSET_NUMBER ? 12 : it->max + 1);
            fields[i].len = (uint16_t)strlen(bufs[i]);
            fields[i].cursor = fields[i].len;
            fields[i].editable = true;
            fields[i].numeric = it->kind == APPSET_NUMBER;
            x->kind = UI_FIELD;
            x->style = UI_S_FIELD_BOXED;
            x->data = &fields[i];
            if (it->kind == APPSET_NUMBER) {
                x->r.w = 60;
                x->anchor = 0;
            }
            break;
        }
        if (it->kind != APPSET_HEADING && it->kind != APPSET_SWITCH) {
            l->r = (ui_rect_t){4, y + 1, 96, 15};
            l->flags = UI_F_RIGHT;
        }
    }
    w[c++] = (ui_widget_t){ID_OK, UI_BUTTON, 0, {4, 222, 50, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM};
    w[c++] = (ui_widget_t){ID_CANCEL, UI_BUTTON, 0,    {60, 222, 50, 16}, "Cancel",
                           NULL,      0,         NULL, UI_A_BOTTOM};
    ui_form_t f = {.title = ttl, .widgets = w, .count = c};
    f.track = -1;
    f.focus = 0;
    ui_form_draw(&f);
    bool ok = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_POPUP_SELECT && e.ctl.id >= ID_ROW && e.ctl.value >= 0) {
            int i = (e.ctl.id - ID_ROW) / 2;
            if (i < n && a->items[i].kind == APPSET_CHOICE && e.ctl.value < a->items[i].nitems) {
                lists[i].sel = (int16_t)e.ctl.value;
                ui_form_get(&f, e.ctl.id)->text = a->items[i].items[e.ctl.value];
                ui_form_draw_widget(&f, e.ctl.id);
            }
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_OK) {
            ok = true;
            break;
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == ID_CANCEL) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    bool changed = false;
    if (ok && load(id)) {
        a = s_a;
        for (int i = 0; i < n; i++) {
            appset_item_t *it = &a->items[i];
            uint16_t cid = (uint16_t)(ID_ROW + 2 * i + 1);
            int32_t v = it->value;
            if (it->kind == APPSET_SWITCH) {
                v = ui_form_is_on(&f, cid);
            } else if (it->kind == APPSET_CHOICE) {
                v = lists[i].sel;
            } else if (it->kind == APPSET_NUMBER) {
                long t = strtol(bufs[i], NULL, 10);
                v = (int32_t)(t < it->min ? it->min : t > it->max ? it->max : t);
            } else if (it->kind == APPSET_TEXT) {
                if (strcmp(it->text, bufs[i])) {
                    snprintf(it->text, sizeof(it->text), "%s", bufs[i]);
                    changed = true;
                }
                continue;
            } else {
                continue;
            }
            if (v != it->value) {
                it->value = v;
                changed = true;
            }
        }
        if (changed && save(a) != PDA_OK) {
            ui_alert(UI_ALERT_ERROR, ttl, "The settings could not be saved.", "OK");
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
    return changed;
}
