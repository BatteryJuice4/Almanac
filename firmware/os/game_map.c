/*
 * game_map.c — Tiled maps for games (pda.h revision 66, docs/games.md): orthogonal ".tmj" maps
 * read with os/json.c (layers in arrays, base64, zlib or gzip; groups flattened), their tilesets
 * through game_img.c, drawn by layer with a camera, collisions against solid tiles, paths (A*).
 * Our own code from Tiled's JSON map format documentation. Memory from pda_malloc.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/game.h"
#include "os/gzip.h"
#include "os/inflate.h"
#include "os/json.h"
#include "os/pda_rt.h"
#include "ui/draw.h"
#include "ui/fb.h"

#define TILESETS_MAX 16
#define FLIP_X       0x80000000u
#define FLIP_Y       0x40000000u
#define FLIP_D       0x20000000u
#define GID_MASK     0x0FFFFFFFu /* (0x10000000 is Tiled's hexagonal turn: ignored) */

enum { L_TILE, L_OBJECT, L_IMAGE };

typedef struct {
    char name[32];
    uint8_t kind;
    bool visible, above, collision;
    int16_t offx, offy;
    int16_t par_x, par_y; /* percent */
    int16_t w, h;
    uint32_t *tiles;
    int16_t image;
    bool rep_x, rep_y;
} layer_t;

typedef struct {
    uint32_t first;
    int16_t sheet;
    uint16_t count;
} tset_t;

typedef struct {
    bool used;
    int16_t cols, rows, tw, th;
    tset_t ts[TILESETS_MAX];
    int nts;
    layer_t *layers;
    int nlayers;
    pda_map_object_t *objs;
    int nobjs;
    game_prop_t *props;
    uint8_t *gflags; /* GAME_T_* by global id */
    uint32_t maxgid;
    uint64_t t0;
} map_t;

static map_t s_map[PDA_MAPS_MAX];

void game_map_reset(void)
{
    memset(s_map, 0, sizeof(s_map));
}

static map_t *map_of(int id)
{
    return id >= 1 && id <= PDA_MAPS_MAX && s_map[id - 1].used ? &s_map[id - 1] : NULL;
}

void pda_map_free(int id)
{
    map_t *m = map_of(id);
    if (!m) {
        return;
    }
    for (int i = 0; i < m->nlayers; i++) {
        pda_free(m->layers[i].tiles);
        pda_image_free(m->layers[i].image);
    }
    for (game_prop_t *p = m->props, *n; p; p = n) {
        n = p->next;
        pda_free(p->text);
        pda_free(p);
    }
    pda_free(m->layers);
    pda_free(m->objs);
    pda_free(m->gflags);
    /* the tilesets' sheets stay loaded until the app stops (another map may use them) */
    memset(m, 0, sizeof(*m));
}

/* ---- Reading ----------------------------------------------------------------------------- */

static int b64v(int c)
{
    return c >= 'A' && c <= 'Z'   ? c - 'A'
           : c >= 'a' && c <= 'z' ? c - 'a' + 26
           : c >= '0' && c <= '9' ? c - '0' + 52
           : c == '+'             ? 62
           : c == '/'             ? 63
                                  : -1;
}

/* Decodes base64 in place; the bytes' count. */
static int b64_decode(char *s)
{
    int n = 0, bits = 0;
    uint32_t acc = 0;
    for (char *c = s; *c; c++) {
        int v = b64v((unsigned char)*c);
        if (v < 0) {
            continue;
        }
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            s[n++] = (char)(acc >> bits & 0xFF);
        }
    }
    return n;
}

typedef struct {
    uint8_t *out;
    int cap, n;
    const uint8_t *in;
    int in_n, in_pos;
} unz_t;

static int unz_read(void *ctx, uint8_t *buf, int cap)
{
    unz_t *u = ctx;
    int k = u->in_n - u->in_pos < cap ? u->in_n - u->in_pos : cap;
    memcpy(buf, u->in + u->in_pos, (size_t)k);
    u->in_pos += k;
    return k;
}

static int unz_write(void *ctx, const uint8_t *data, int n)
{
    unz_t *u = ctx;
    if (u->n + n > u->cap) {
        return -1;
    }
    memcpy(u->out + u->n, data, (size_t)n);
    u->n += n;
    return 0;
}

/* A tile layer's "data" into tiles (w * h), given its encoding and compression. */
static bool layer_data(json_t *j, layer_t *L, const char *encoding, const char *compression)
{
    size_t cells = (size_t)L->w * (size_t)L->h;
    L->tiles = pda_malloc(cells * 4 + 4);
    if (!L->tiles) {
        return false;
    }
    memset(L->tiles, 0, cells * 4);
    if (json_peek(j) == JSON_ARR) {
        size_t i = 0;
        json_arr_begin(j);
        while (json_arr_next(j)) {
            uint32_t g = 0;
            json_get_u32(j, &g);
            if (i < cells) {
                L->tiles[i++] = g;
            }
        }
        return !j->err;
    }
    if (strcmp(encoding, "base64") != 0 || json_peek(j) != JSON_STR) {
        json_skip(j);
        return false;
    }
    /* the string's length: at most what is left of the file */
    size_t room = (size_t)(j->end - j->p);
    char *text = pda_malloc(room + 1);
    if (!text) {
        return false;
    }
    json_get_str(j, text, room + 1);
    int n = b64_decode(text);
    const uint8_t *raw = (const uint8_t *)text;
    uint8_t *plain = NULL;
    bool ok = true;
    if (compression[0]) {
        plain = pda_malloc(cells * 4);
        inflate_t *z = pda_malloc(sizeof(inflate_t));
        unz_t u = {plain, (int)(cells * 4), 0, raw, n, 0};
        if (!plain || !z) {
            ok = false;
        } else if (!strcmp(compression, "zlib") && n > 2) {
            u.in_pos = 2; /* the zlib header */
            z->read = unz_read;
            z->read_ctx = &u;
            z->write = unz_write;
            z->write_ctx = &u;
            ok = inflate_run(z) == INFLATE_OK || u.n == (int)(cells * 4);
        } else if (!strcmp(compression, "gzip")) {
            ok = gzip_unpack(raw, n, z, unz_write, &u) == GZIP_OK;
        } else {
            ok = false; /* zstd: not read */
        }
        pda_free(z);
        raw = plain;
        n = u.n;
    }
    for (size_t i = 0; ok && i < cells && (int)(i * 4 + 3) < n; i++) {
        const uint8_t *q = raw + i * 4;
        L->tiles[i] = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
    }
    pda_free(plain);
    pda_free(text);
    return ok;
}

static layer_t *layer_new(map_t *m)
{
    layer_t *nl = pda_realloc(m->layers, sizeof(layer_t) * (size_t)(m->nlayers + 1));
    if (!nl) {
        return NULL;
    }
    m->layers = nl;
    layer_t *L = &m->layers[m->nlayers++];
    memset(L, 0, sizeof(*L));
    L->visible = true;
    L->par_x = L->par_y = 100;
    return L;
}

static bool object_one(json_t *j, map_t *m, int layer, bool visible_layer)
{
    pda_map_object_t *no = pda_realloc(m->objs, sizeof(pda_map_object_t) * (size_t)(m->nobjs + 1));
    if (!no) {
        return false;
    }
    m->objs = no;
    int idx = m->nobjs;
    pda_map_object_t *o = &m->objs[idx];
    memset(o, 0, sizeof(*o));
    o->layer = (uint8_t)layer;
    o->visible = 1;
    char k[16];
    int32_t v;
    if (!json_obj_begin(j)) {
        return false;
    }
    while (json_obj_key(j, k, sizeof(k))) {
        if (!strcmp(k, "name")) {
            json_get_str(j, o->name, sizeof(o->name));
        } else if (!strcmp(k, "type") || !strcmp(k, "class")) {
            char t[32];
            json_get_str(j, t, sizeof(t));
            if (t[0]) {
                snprintf(o->type, sizeof(o->type), "%s", t);
            }
        } else if (!strcmp(k, "x")) {
            json_get_dec(j, 0, &o->x);
        } else if (!strcmp(k, "y")) {
            json_get_dec(j, 0, &o->y);
        } else if (!strcmp(k, "width")) {
            json_get_dec(j, 0, &o->w);
        } else if (!strcmp(k, "height")) {
            json_get_dec(j, 0, &o->h);
        } else if (!strcmp(k, "gid")) {
            json_get_u32(j, &o->tile);
        } else if (!strcmp(k, "id") && json_get_int(j, &v)) {
            o->id = (uint16_t)v;
        } else if (!strcmp(k, "visible")) {
            bool b = true;
            json_get_bool(j, &b);
            o->visible = b;
        } else if (!strcmp(k, "properties")) {
            if (!game_props_read(j, &m->props, idx)) {
                return false;
            }
        } else {
            json_skip(j);
        }
    }
    if (o->tile) {
        o->y -= o->h; /* Tiled keeps a tile object's bottom left */
    }
    (void)visible_layer;
    m->nobjs++;
    return !j->err;
}

static bool layers_read(json_t *j, map_t *m, const char *dir, int depth);

static bool layer_one(json_t *j, map_t *m, const char *dir, int depth)
{
    char k[16], type[16] = "", encoding[16] = "", compression[16] = "", image[128] = "";
    const char *data_at = NULL, *objects_at = NULL, *layers_at = NULL, *props_at = NULL;
    layer_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.visible = true;
    tmp.par_x = tmp.par_y = 100;
    int32_t v;
    bool b;
    if (!json_obj_begin(j)) {
        return false;
    }
    /* the layer's fields in any order: arrays found first, read once the type is known */
    while (json_obj_key(j, k, sizeof(k))) {
        if (!strcmp(k, "type")) {
            json_get_str(j, type, sizeof(type));
        } else if (!strcmp(k, "name")) {
            json_get_str(j, tmp.name, sizeof(tmp.name));
        } else if (!strcmp(k, "encoding")) {
            json_get_str(j, encoding, sizeof(encoding));
        } else if (!strcmp(k, "compression")) {
            json_get_str(j, compression, sizeof(compression));
        } else if (!strcmp(k, "image")) {
            json_get_str(j, image, sizeof(image));
        } else if (!strcmp(k, "width") && json_get_int(j, &v)) {
            tmp.w = (int16_t)v;
        } else if (!strcmp(k, "height") && json_get_int(j, &v)) {
            tmp.h = (int16_t)v;
        } else if (!strcmp(k, "visible") && json_get_bool(j, &b)) {
            tmp.visible = b;
        } else if (!strcmp(k, "offsetx") && json_get_dec(j, 0, &v)) {
            tmp.offx = (int16_t)v;
        } else if (!strcmp(k, "offsety") && json_get_dec(j, 0, &v)) {
            tmp.offy = (int16_t)v;
        } else if (!strcmp(k, "parallaxx") && json_get_dec(j, 2, &v)) {
            tmp.par_x = (int16_t)v;
        } else if (!strcmp(k, "parallaxy") && json_get_dec(j, 2, &v)) {
            tmp.par_y = (int16_t)v;
        } else if (!strcmp(k, "repeatx") && json_get_bool(j, &b)) {
            tmp.rep_x = b;
        } else if (!strcmp(k, "repeaty") && json_get_bool(j, &b)) {
            tmp.rep_y = b;
        } else if (!strcmp(k, "data")) {
            data_at = j->p;
            json_skip(j);
        } else if (!strcmp(k, "objects")) {
            objects_at = j->p;
            json_skip(j);
        } else if (!strcmp(k, "layers")) {
            layers_at = j->p;
            json_skip(j);
        } else if (!strcmp(k, "properties")) {
            props_at = j->p;
            json_skip(j);
        } else {
            json_skip(j);
        }
    }
    if (j->err) {
        return false;
    }
    if (!strcmp(type, "group")) {
        if (!layers_at || depth > 8) {
            return true;
        }
        json_t g;
        json_init(&g, layers_at, (size_t)(j->end - layers_at));
        return layers_read(&g, m, dir, depth + 1);
    }
    layer_t *L = layer_new(m);
    if (!L) {
        return false;
    }
    *L = tmp;
    L->collision = !strcmp(L->name, "collision") || !strcmp(L->name, "Collision");
    int li = m->nlayers - 1;
    json_t sub;
    if (props_at) {
        json_init(&sub, props_at, (size_t)(j->end - props_at));
        if (!game_props_read(&sub, &m->props, -2 - li)) {
            return false;
        }
        L->above = game_prop_int(game_prop_find(m->props, -2 - li, "above")) != 0;
    }
    if (!strcmp(type, "tilelayer")) {
        L->kind = L_TILE;
        if (L->w < 1 || L->h < 1 || L->w > 4096 || L->h > 4096 || !data_at) {
            return false;
        }
        json_init(&sub, data_at, (size_t)(j->end - data_at));
        return layer_data(&sub, L, encoding, compression);
    }
    if (!strcmp(type, "objectgroup")) {
        L->kind = L_OBJECT;
        if (objects_at) {
            json_init(&sub, objects_at, (size_t)(j->end - objects_at));
            if (!json_arr_begin(&sub)) {
                return false;
            }
            while (json_arr_next(&sub)) {
                if (!object_one(&sub, m, li, L->visible)) {
                    return false;
                }
            }
        }
        return true;
    }
    if (!strcmp(type, "imagelayer")) {
        L->kind = L_IMAGE;
        L->image = 0;
        if (image[0] && !strstr(image, "..")) {
            char path[HAL_FS_PATH_MAX];
            if ((size_t)snprintf(path, sizeof(path), "%s/%.*s", dir, 100, image) >= sizeof(path)) {
                return false;
            }
            int img = game_img_load_path(path);
            if (img < 0) {
                return false;
            }
            L->image = (int16_t)img;
        }
        return true;
    }
    m->nlayers--; /* a kind we don't know */
    return true;
}

static bool layers_read(json_t *j, map_t *m, const char *dir, int depth)
{
    if (!json_arr_begin(j)) {
        return false;
    }
    while (json_arr_next(j)) {
        if (!layer_one(j, m, dir, depth)) {
            return false;
        }
    }
    return !j->err;
}

/* One entry of "tilesets": a .tsj beside the map, or the tileset itself. */
static int tileset_one(json_t *j, map_t *m, const char *dir)
{
    if (m->nts >= TILESETS_MAX) {
        return PDA_E_LIMIT;
    }
    const char *start = j->p;
    char k[16], source[128] = "";
    uint32_t first = 0;
    if (!json_obj_begin(j)) {
        return PDA_E_FORMAT;
    }
    while (json_obj_key(j, k, sizeof(k))) {
        if (!strcmp(k, "firstgid")) {
            json_get_u32(j, &first);
        } else if (!strcmp(k, "source")) {
            json_get_str(j, source, sizeof(source));
        } else {
            json_skip(j);
        }
    }
    if (j->err || !first) {
        return PDA_E_FORMAT;
    }
    int sheet;
    if (source[0]) {
        size_t n = strlen(source);
        if (strstr(source, "..") || n < 5 || strcmp(source + n - 4, ".tsj") != 0) {
            return PDA_E_FORMAT; /* .tsx (XML) tilesets are not read: save them as JSON */
        }
        char path[HAL_FS_PATH_MAX];
        if ((size_t)snprintf(path, sizeof(path), "%s/%.*s", dir, 100, source) >= sizeof(path)) {
            return PDA_E_INVAL;
        }
        sheet = game_sheet_load_path(path);
    } else {
        sheet = game_sheet_from_json(start, (int)(j->p - start), dir);
    }
    if (sheet < 0) {
        return sheet;
    }
    tset_t *t = &m->ts[m->nts++];
    t->first = first;
    t->sheet = (int16_t)sheet;
    t->count = (uint16_t)game_sheet_tiles(sheet);
    return PDA_OK;
}

static bool flags_build(map_t *m)
{
    for (int i = 0; i < m->nts; i++) {
        uint32_t last = m->ts[i].first + m->ts[i].count;
        m->maxgid = last > m->maxgid ? last : m->maxgid;
    }
    m->gflags = pda_malloc(m->maxgid + 1);
    if (!m->gflags) {
        return false;
    }
    memset(m->gflags, 0, m->maxgid + 1);
    for (int i = 0; i < m->nts; i++) {
        for (int f = 0; f < m->ts[i].count; f++) {
            m->gflags[m->ts[i].first + (uint32_t)f] = game_sheet_flags(m->ts[i].sheet, f);
        }
    }
    return true;
}

int pda_map_load(const char *name)
{
    char path[HAL_FS_PATH_MAX], dir[HAL_FS_PATH_MAX];
    if (!pda_rt_image_path(name, path, sizeof(path))) {
        return PDA_E_INVAL;
    }
    int id = 0;
    for (int i = 0; i < PDA_MAPS_MAX && !id; i++) {
        if (!s_map[i].used) {
            id = i + 1;
        }
    }
    if (!id) {
        return PDA_E_LIMIT;
    }
    int len = 0;
    char *text = game_read_file(path, &len);
    if (!text) {
        return PDA_E_NOENT;
    }
    game_dirname(path, dir, sizeof(dir));
    map_t *m = &s_map[id - 1];
    memset(m, 0, sizeof(*m));
    m->used = true;
    int rc = PDA_OK;
    json_t j;
    char k[20], orient[16] = "orthogonal";
    int32_t v;
    bool infinite = false;
    /* first pass: the map's size, its tilesets and properties */
    json_init(&j, text, (size_t)len);
    if (!json_obj_begin(&j)) {
        rc = PDA_E_FORMAT;
    }
    while (rc == PDA_OK && json_obj_key(&j, k, sizeof(k))) {
        if (!strcmp(k, "width") && json_get_int(&j, &v)) {
            m->cols = (int16_t)v;
        } else if (!strcmp(k, "height") && json_get_int(&j, &v)) {
            m->rows = (int16_t)v;
        } else if (!strcmp(k, "tilewidth") && json_get_int(&j, &v)) {
            m->tw = (int16_t)v;
        } else if (!strcmp(k, "tileheight") && json_get_int(&j, &v)) {
            m->th = (int16_t)v;
        } else if (!strcmp(k, "infinite")) {
            json_get_bool(&j, &infinite);
        } else if (!strcmp(k, "orientation")) {
            json_get_str(&j, orient, sizeof(orient));
        } else if (!strcmp(k, "tilesets") && json_arr_begin(&j)) {
            while (rc == PDA_OK && json_arr_next(&j)) {
                rc = tileset_one(&j, m, dir);
            }
        } else if (!strcmp(k, "properties")) {
            if (!game_props_read(&j, &m->props, -1)) {
                rc = PDA_E_FORMAT;
            }
        } else {
            json_skip(&j);
        }
    }
    if (rc == PDA_OK && (j.err || infinite || strcmp(orient, "orthogonal") != 0 || m->cols < 1 ||
                         m->rows < 1 || m->tw < 1 || m->th < 1)) {
        rc = PDA_E_FORMAT;
    }
    if (rc == PDA_OK && !flags_build(m)) {
        rc = PDA_E_NOMEM;
    }
    /* second pass: the layers */
    if (rc == PDA_OK) {
        json_init(&j, text, (size_t)len);
        json_obj_begin(&j);
        while (rc == PDA_OK && json_obj_key(&j, k, sizeof(k))) {
            if (!strcmp(k, "layers")) {
                if (!layers_read(&j, m, dir, 0)) {
                    rc = j.err ? PDA_E_FORMAT : PDA_E_NOMEM;
                }
            } else {
                json_skip(&j);
            }
        }
    }
    pda_free(text);
    if (rc != PDA_OK) {
        pda_map_free(id);
        return rc;
    }
    m->t0 = hal_time_ms();
    return id;
}

int pda_map_info(int id, pda_map_info_t *out)
{
    map_t *m = map_of(id);
    if (!m || !out) {
        return PDA_E_INVAL;
    }
    out->cols = m->cols;
    out->rows = m->rows;
    out->tile_w = m->tw;
    out->tile_h = m->th;
    out->w = (int32_t)m->cols * m->tw;
    out->h = (int32_t)m->rows * m->th;
    out->layers = (uint16_t)m->nlayers;
    out->objects = (uint16_t)m->nobjs;
    return PDA_OK;
}

int pda_map_layer(int id, const char *name)
{
    map_t *m = map_of(id);
    if (!m || !name) {
        return PDA_E_INVAL;
    }
    for (int i = 0; i < m->nlayers; i++) {
        if (!strcmp(m->layers[i].name, name)) {
            return i;
        }
    }
    return PDA_E_NOENT;
}

int pda_map_layer_show(int id, int layer, bool visible)
{
    map_t *m = map_of(id);
    if (!m || layer < 0 || layer >= m->nlayers) {
        return PDA_E_INVAL;
    }
    m->layers[layer].visible = visible;
    return PDA_OK;
}

/* ---- Drawing ----------------------------------------------------------------------------- */

static const tset_t *tset_of(const map_t *m, uint32_t gid)
{
    const tset_t *best = NULL;
    for (int i = 0; i < m->nts; i++) {
        if (m->ts[i].first <= gid && (!best || m->ts[i].first > best->first)) {
            best = &m->ts[i];
        }
    }
    return best && gid < best->first + best->count ? best : NULL;
}

static uint32_t draw_flags(uint32_t t)
{
    return (t & FLIP_X ? PDA_DRAW_FLIP_X : 0) | (t & FLIP_Y ? PDA_DRAW_FLIP_Y : 0) |
           (t & FLIP_D ? PDA_DRAW_TURN : 0);
}

/* A tile with its bottom left at the cell's bottom left (as Tiled draws bigger tiles). */
static void tile_draw(const map_t *m, uint32_t t, int x, int y, uint32_t ms)
{
    uint32_t gid = t & GID_MASK;
    const tset_t *ts = gid ? tset_of(m, gid) : NULL;
    if (!ts) {
        return;
    }
    int w, h, frame = game_sheet_now(ts->sheet, (int)(gid - ts->first), ms);
    game_sheet_size(ts->sheet, &w, &h);
    game_sheet_blit(ts->sheet, frame, x, y + m->th - h, draw_flags(t));
}

static int fdiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static void layer_draw(const map_t *m, const layer_t *L, int cam_x, int cam_y, int x, int y, int w,
                       int h, uint32_t ms)
{
    int cx = cam_x * L->par_x / 100 - L->offx, cy = cam_y * L->par_y / 100 - L->offy;
    if (L->kind == L_TILE) {
        int c0 = fdiv(cx, m->tw), r0 = fdiv(cy, m->th) - 1; /* a row above: taller tiles */
        int c1 = fdiv(cx + w - 1, m->tw), r1 = fdiv(cy + h - 1, m->th);
        c0 = c0 < 0 ? 0 : c0;
        r0 = r0 < 0 ? 0 : r0;
        c1 = c1 >= L->w ? L->w - 1 : c1;
        r1 = r1 >= L->h ? L->h - 1 : r1;
        for (int r = r0; r <= r1; r++) {
            for (int c = c0; c <= c1; c++) {
                uint32_t t = L->tiles[(size_t)r * (size_t)L->w + (size_t)c];
                if (t) {
                    tile_draw(m, t, x + c * m->tw - cx, y + r * m->th - cy, ms);
                }
            }
        }
    } else if (L->kind == L_IMAGE) {
        const game_img_t *im = game_img(L->image);
        if (!im) {
            return;
        }
        int ix = x - cx, iy = y - cy;
        if (L->rep_x) {
            ix = x - ((cx % im->w) + im->w) % im->w;
        }
        if (L->rep_y) {
            iy = y - ((cy % im->h) + im->h) % im->h;
        }
        for (int py = iy; py < y + h; py += im->h) {
            for (int px = ix; px < x + w; px += im->w) {
                game_img_blit(im, 0, 0, im->w, im->h, px, py, 0);
                if (!L->rep_x) {
                    break;
                }
            }
            if (!L->rep_y) {
                break;
            }
        }
    } else {
        int li = (int)(L - m->layers);
        for (int i = 0; i < m->nobjs; i++) {
            const pda_map_object_t *o = &m->objs[i];
            if (o->layer == li && o->visible && o->tile) {
                uint32_t gid = o->tile & GID_MASK;
                const tset_t *ts = tset_of(m, gid);
                if (ts) {
                    int frame = game_sheet_now(ts->sheet, (int)(gid - ts->first), ms);
                    game_sheet_blit(ts->sheet, frame, x + o->x - cx, y + o->y - cy, draw_flags(o->tile));
                }
            }
        }
    }
}

static int32_t s_last_cam_x, s_last_cam_y, s_last_vx, s_last_vy; /* for the game tools' boxes */

void game_map_last_view(int32_t *cx, int32_t *cy)
{
    *cx = s_last_cam_x - s_last_vx;
    *cy = s_last_cam_y - s_last_vy;
}

void pda_map_draw(int id, int layer, int cam_x, int cam_y, int x, int y, int w, int h)
{
    map_t *m = map_of(id);
    if (!m || w < 1 || h < 1) {
        return;
    }
    s_last_cam_x = cam_x;
    s_last_cam_y = cam_y;
    s_last_vx = x;
    s_last_vy = y;
    uint32_t ms = (uint32_t)(hal_time_ms() - m->t0);
    pda_rt_clip_begin();
    ui_rect_t clip = ui_fb_get_clip(), view = ui_rect_intersect(clip, ui_rect(x, y, w, h));
    ui_fb_set_clip(&view);
    for (int i = 0; i < m->nlayers; i++) {
        const layer_t *L = &m->layers[i];
        bool want = layer >= 0 ? i == layer
                               : L->visible && (layer == PDA_MAP_ABOVE ? L->above : !L->above);
        if (want) {
            layer_draw(m, L, cam_x, cam_y, x, y, w, h, ms);
        }
    }
    ui_fb_set_clip(&clip);
    pda_rt_clip_end();
}

/* ---- Tiles, properties and objects ------------------------------------------------------- */

uint32_t pda_map_tile(int id, int layer, int col, int row)
{
    map_t *m = map_of(id);
    if (!m || layer < 0 || layer >= m->nlayers || m->layers[layer].kind != L_TILE) {
        return 0;
    }
    const layer_t *L = &m->layers[layer];
    return col >= 0 && row >= 0 && col < L->w && row < L->h ? L->tiles[(size_t)row * (size_t)L->w + (size_t)col] : 0;
}

int pda_map_set_tile(int id, int layer, int col, int row, uint32_t tile)
{
    map_t *m = map_of(id);
    if (!m || layer < 0 || layer >= m->nlayers || m->layers[layer].kind != L_TILE) {
        return PDA_E_INVAL;
    }
    layer_t *L = &m->layers[layer];
    if (col < 0 || row < 0 || col >= L->w || row >= L->h) {
        return PDA_E_INVAL;
    }
    L->tiles[(size_t)row * (size_t)L->w + (size_t)col] = tile;
    return PDA_OK;
}

static const game_prop_t *tile_prop(const map_t *m, uint32_t tile, const char *key)
{
    uint32_t gid = tile & GID_MASK;
    const tset_t *ts = gid ? tset_of(m, gid) : NULL;
    return ts ? game_prop_find(game_sheet_props(ts->sheet), (int32_t)(gid - ts->first), key) : NULL;
}

int32_t pda_map_tile_int(int id, uint32_t tile, const char *key)
{
    map_t *m = map_of(id);
    return m ? game_prop_int(tile_prop(m, tile, key)) : 0;
}

int pda_map_tile_text(int id, uint32_t tile, const char *key, char *out, int cap)
{
    map_t *m = map_of(id);
    return m ? game_prop_text(tile_prop(m, tile, key), out, cap) : PDA_E_INVAL;
}

int32_t pda_map_int(int id, int object, const char *key)
{
    map_t *m = map_of(id);
    return m && object >= -1 && object < m->nobjs ? game_prop_int(game_prop_find(m->props, object, key)) : 0;
}

int pda_map_text(int id, int object, const char *key, char *out, int cap)
{
    map_t *m = map_of(id);
    if (!m || object < -1 || object >= m->nobjs) {
        return PDA_E_INVAL;
    }
    return game_prop_text(game_prop_find(m->props, object, key), out, cap);
}

int pda_map_object(int id, int object, pda_map_object_t *out)
{
    map_t *m = map_of(id);
    if (!m || !out || object < 0 || object >= m->nobjs) {
        return PDA_E_INVAL;
    }
    *out = m->objs[object];
    return PDA_OK;
}

int pda_map_find(int id, const char *what, int from)
{
    map_t *m = map_of(id);
    if (!m || !what) {
        return PDA_E_INVAL;
    }
    for (int i = from < 0 ? 0 : from; i < m->nobjs; i++) {
        if (!strcmp(m->objs[i].name, what) || !strcmp(m->objs[i].type, what)) {
            return i;
        }
    }
    return PDA_E_NOENT;
}

int pda_map_object_set(int id, int object, int32_t x, int32_t y, bool visible)
{
    map_t *m = map_of(id);
    if (!m || object < 0 || object >= m->nobjs) {
        return PDA_E_INVAL;
    }
    m->objs[object].x = x;
    m->objs[object].y = y;
    m->objs[object].visible = visible;
    return PDA_OK;
}

/* ---- Collisions -------------------------------------------------------------------------- */

/* GAME_T_SOLID or GAME_T_PLATFORM at a cell, from every tile layer. */
static int cell_kind(const map_t *m, int col, int row)
{
    if (col < 0 || row < 0 || col >= m->cols || row >= m->rows) {
        return 0;
    }
    int kind = 0;
    for (int i = 0; i < m->nlayers; i++) {
        const layer_t *L = &m->layers[i];
        if (L->kind != L_TILE || col >= L->w || row >= L->h) {
            continue;
        }
        uint32_t gid = L->tiles[(size_t)row * (size_t)L->w + (size_t)col] & GID_MASK;
        if (!gid) {
            continue;
        }
        uint8_t f = gid <= m->maxgid ? m->gflags[gid] : 0;
        if (f & GAME_T_PLATFORM) {
            kind |= GAME_T_PLATFORM;
        } else if ((f & GAME_T_SOLID) || (L->collision && !(f & GAME_T_NOT_SOLID))) {
            return GAME_T_SOLID;
        }
    }
    return kind;
}

bool pda_map_solid(int id, int32_t x, int32_t y)
{
    map_t *m = map_of(id);
    return m && cell_kind(m, fdiv(x, m->tw), fdiv(y, m->th)) == GAME_T_SOLID;
}

int pda_map_move(int id, pda_box_t *b, int32_t dx, int32_t dy)
{
    map_t *m = map_of(id);
    if (!m || !b) {
        return 0;
    }
    int hit = 0;
    int32_t w = b->w > 0 ? b->w : 1, h = b->h > 0 ? b->h : 1;
    /* across, a tile at most at a time */
    while (dx != 0) {
        int32_t step = dx > m->tw ? m->tw : dx < -m->tw ? -m->tw : dx;
        int32_t nx = b->x + step;
        int col = step > 0 ? fdiv(nx + w - 1, m->tw) : fdiv(nx, m->tw);
        bool blocked = false;
        for (int r = fdiv(b->y, m->th); r <= fdiv(b->y + h - 1, m->th) && !blocked; r++) {
            blocked = cell_kind(m, col, r) == GAME_T_SOLID;
        }
        if (blocked) {
            b->x = step > 0 ? col * m->tw - w : (col + 1) * m->tw;
            hit |= step > 0 ? PDA_HIT_RIGHT : PDA_HIT_LEFT;
            break;
        }
        b->x = nx;
        dx -= step;
    }
    while (dy != 0) {
        int32_t step = dy > m->th ? m->th : dy < -m->th ? -m->th : dy;
        int32_t ny = b->y + step;
        int row = step > 0 ? fdiv(ny + h - 1, m->th) : fdiv(ny, m->th);
        bool blocked = false;
        for (int c = fdiv(b->x, m->tw); c <= fdiv(b->x + w - 1, m->tw) && !blocked; c++) {
            int k = cell_kind(m, c, row);
            blocked = k == GAME_T_SOLID ||
                      (step > 0 && (k & GAME_T_PLATFORM) && b->y + h <= row * m->th);
        }
        if (blocked) {
            b->y = step > 0 ? row * m->th - h : (row + 1) * m->th;
            hit |= step > 0 ? PDA_HIT_BOTTOM : PDA_HIT_TOP;
            break;
        }
        b->y = ny;
        dy -= step;
    }
    if (!(hit & (PDA_HIT_BOTTOM | PDA_HIT_TOP)) && (b->y + h) % m->th == 0) {
        /* resting on something, even without falling this time (dy 0, or a small step) */
        int row = fdiv(b->y + h, m->th);
        for (int c = fdiv(b->x, m->tw); c <= fdiv(b->x + w - 1, m->tw); c++) {
            if (cell_kind(m, c, row)) {
                hit |= PDA_HIT_BOTTOM;
                break;
            }
        }
    }
    game_note_box(b);
    return hit;
}

/* ---- Paths ------------------------------------------------------------------------------- */

typedef struct {
    uint32_t f;
    int32_t cell;
} node_t;

static void heap_push(node_t *hp, int *n, node_t v)
{
    int i = (*n)++;
    while (i > 0) {
        int p = (i - 1) / 2;
        if (hp[p].f <= v.f) {
            break;
        }
        hp[i] = hp[p];
        i = p;
    }
    hp[i] = v;
}

static node_t heap_pop(node_t *hp, int *n)
{
    node_t top = hp[0], last = hp[--(*n)];
    int i = 0;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= *n) {
            break;
        }
        if (c + 1 < *n && hp[c + 1].f < hp[c].f) {
            c++;
        }
        if (last.f <= hp[c].f) {
            break;
        }
        hp[i] = hp[c];
        i = c;
    }
    if (*n > 0) {
        hp[i] = last;
    }
    return top;
}

int pda_map_path(int id, int fc, int fr, int tc, int tr, int16_t *steps, int max, uint32_t flags)
{
    map_t *m = map_of(id);
    if (!m || !steps || max < 0 || fc < 0 || fr < 0 || tc < 0 || tr < 0 || fc >= m->cols ||
        tc >= m->cols || fr >= m->rows || tr >= m->rows) {
        return PDA_E_INVAL;
    }
    if (fc == tc && fr == tr) {
        return 0;
    }
    if (cell_kind(m, tc, tr) == GAME_T_SOLID) {
        return PDA_E_NOENT;
    }
    int cells = m->cols * m->rows;
    bool diag = flags & PDA_PATH_DIAGONAL;
    uint32_t *g = pda_malloc(sizeof(uint32_t) * (size_t)cells);
    int32_t *from = pda_malloc(sizeof(int32_t) * (size_t)cells);
    int hcap = cells * 2;
    node_t *hp = pda_malloc(sizeof(node_t) * (size_t)hcap);
    int rc = PDA_E_NOENT;
    if (!g || !from || !hp) {
        rc = PDA_E_NOMEM;
        goto out;
    }
    for (int i = 0; i < cells; i++) {
        g[i] = UINT32_MAX;
        from[i] = -1;
    }
    int n = 0, start = fr * m->cols + fc, goal = tr * m->cols + tc;
    g[start] = 0;
    heap_push(hp, &n, (node_t){0, start});
    static const int8_t dc[8] = {1, -1, 0, 0, 1, 1, -1, -1}, dr[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (n > 0) {
        node_t cur = heap_pop(hp, &n);
        int c = cur.cell % m->cols, r = cur.cell / m->cols;
        if (cur.cell == goal) {
            rc = 0;
            break;
        }
        for (int d = 0; d < (diag ? 8 : 4); d++) {
            int nc = c + dc[d], nr = r + dr[d];
            if (nc < 0 || nr < 0 || nc >= m->cols || nr >= m->rows || cell_kind(m, nc, nr) == GAME_T_SOLID) {
                continue;
            }
            if (d >= 4 && (cell_kind(m, nc, r) == GAME_T_SOLID || cell_kind(m, c, nr) == GAME_T_SOLID)) {
                continue; /* never past a solid corner */
            }
            int ni = nr * m->cols + nc;
            uint32_t ng = g[cur.cell] + (d >= 4 ? 14 : 10);
            if (ng < g[ni]) {
                g[ni] = ng;
                from[ni] = cur.cell;
                int ddx = abs(tc - nc), ddy = abs(tr - nr);
                uint32_t hcost = diag ? (uint32_t)(10 * (ddx + ddy) - 6 * (ddx < ddy ? ddx : ddy))
                                      : (uint32_t)(10 * (ddx + ddy));
                if (n >= hcap) {
                    rc = PDA_E_NOMEM;
                    goto out;
                }
                heap_push(hp, &n, (node_t){ng + hcost, ni});
            }
        }
    }
    if (rc == 0) {
        int len = 0;
        for (int at = goal; at != start; at = from[at]) {
            len++;
        }
        if (len > max) {
            rc = PDA_E_LIMIT;
        } else {
            int i = len;
            for (int at = goal; at != start; at = from[at]) {
                i--;
                steps[i * 2] = (int16_t)(at % m->cols);
                steps[i * 2 + 1] = (int16_t)(at / m->cols);
            }
            rc = len;
        }
    }
out:
    pda_free(g);
    pda_free(from);
    pda_free(hp);
    return rc;
}

const game_prop_t *game_map_prop(int id, int32_t owner, const char *key)
{
    map_t *m = map_of(id);
    return m ? game_prop_find(m->props, owner, key) : NULL;
}

const game_prop_t *game_map_tile_prop(int id, uint32_t tile, const char *key)
{
    map_t *m = map_of(id);
    return m ? tile_prop(m, tile, key) : NULL;
}
