/*
 * game_img.c — pictures kept whole and sprite sheets for games (pda.h revision 66,
 * docs/games.md). A PNG is read once (os/png.c's rows) into one byte a pixel: the panel colour
 * by an ordered dither, black or white for a mono screen, and whether it is drawn at all.
 * Sprite sheets are Tiled tilesets (.tsj) or a PNG cut into frames. Memory from pda_malloc.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/game.h"
#include "os/json.h"
#include "os/pda_rt.h"
#include "os/png.h"
#include "ui/color.h"
#include "ui/fb.h"

/* ---- Properties (shared with maps) ------------------------------------------------------- */

const game_prop_t *game_prop_find(const game_prop_t *list, int32_t owner, const char *key)
{
    for (const game_prop_t *p = list; p && key; p = p->next) {
        if (p->owner == owner && !strcmp(p->key, key)) {
            return p;
        }
    }
    return NULL;
}

int32_t game_prop_int(const game_prop_t *p)
{
    return !p ? 0 : p->text ? (int32_t)strtol(p->text, NULL, 10) : p->iv;
}

int game_prop_text(const game_prop_t *p, char *out, int cap)
{
    if (!p) {
        return PDA_E_NOENT;
    }
    char num[16];
    const char *t = p->text;
    if (!t) {
        snprintf(num, sizeof(num), "%ld", (long)p->iv);
        t = num;
    }
    int n = (int)strlen(t);
    if (out && cap > 0) {
        snprintf(out, (size_t)cap, "%s", t);
    }
    return n;
}

static game_prop_t *prop_add(game_prop_t **list, int32_t owner, const char *key)
{
    game_prop_t *p = pda_malloc(sizeof(*p));
    if (p) {
        memset(p, 0, sizeof(*p));
        p->owner = owner;
        snprintf(p->key, sizeof(p->key), "%s", key);
        p->next = *list;
        *list = p;
    }
    return p;
}

static void prop_text(game_prop_t *p, const char *text)
{
    size_t n = strlen(text);
    p->text = pda_malloc(n + 1);
    if (p->text) {
        memcpy(p->text, text, n + 1);
    }
}

/* One {"name": ..., "type": ..., "value": ...}; the value may come before the name. */
static bool prop_one(json_t *j, game_prop_t **list, int32_t owner)
{
    char key[24] = "", k[16], text[256] = "";
    bool has_text = false, b = false, is_bool = false;
    int32_t iv = 0;
    if (!json_obj_begin(j)) {
        return false;
    }
    while (json_obj_key(j, k, sizeof(k))) {
        if (!strcmp(k, "name")) {
            json_get_str(j, key, sizeof(key));
        } else if (!strcmp(k, "value")) {
            switch (json_peek(j)) {
            case JSON_STR:
                json_get_str(j, text, sizeof(text));
                has_text = true;
                break;
            case JSON_BOOL:
                json_get_bool(j, &b);
                iv = b;
                is_bool = true;
                break;
            case JSON_NUM:
                json_get_dec(j, 0, &iv);
                break;
            default: /* a class's members: not read */
                json_skip(j);
                break;
            }
        } else {
            json_skip(j);
        }
    }
    if (j->err || !key[0]) {
        return !j->err;
    }
    game_prop_t *p = prop_add(list, owner, key);
    if (!p) {
        return false;
    }
    p->iv = iv;
    p->kind = has_text ? GAME_P_TEXT : is_bool ? GAME_P_BOOL : GAME_P_INT;
    if (has_text) {
        prop_text(p, text);
    }
    return true;
}

bool game_props_read(json_t *j, game_prop_t **list, int32_t owner)
{
    if (!json_arr_begin(j)) {
        return false;
    }
    while (json_arr_next(j)) {
        if (!prop_one(j, list, owner)) {
            return false;
        }
    }
    return !j->err;
}

/* ---- Pictures ---------------------------------------------------------------------------- */

static game_img_t s_img[PDA_IMAGES_MAX];

static const uint8_t k_bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static void img_row(void *ctx, int y, const uint8_t *rgba, int w)
{
    game_img_t *im = ctx;
    uint8_t *o = im->px + (size_t)y * (size_t)im->w;
    for (int x = 0; x < w; x++, rgba += 4) {
        if (rgba[3] < 128) {
            o[x] = GAME_PX_CLEAR;
            continue;
        }
        int t = k_bayer[y & 3][x & 3] * 16 + 8;
        int grey = (rgba[0] * 77 + rgba[1] * 150 + rgba[2] * 29) >> 8;
        o[x] = (uint8_t)((rgba[0] > t ? 4 : 0) | (rgba[1] > t ? 2 : 0) | (rgba[2] > t ? 1 : 0) |
                         (grey > t ? GAME_PX_WHITE : 0));
    }
}

void game_dirname(const char *path, char *out, int cap)
{
    const char *slash = strrchr(path, '/');
    int n = slash ? (int)(slash - path) : 0;
    snprintf(out, (size_t)cap, "%.*s", n, path);
}

int game_img_load_path(const char *path)
{
    int id = 0;
    for (int i = 0; i < PDA_IMAGES_MAX && !id; i++) {
        if (!s_img[i].px) {
            id = i + 1;
        }
    }
    if (!id) {
        return PDA_E_LIMIT;
    }
    int w, h, rc = png_size(path, &w, &h);
    if (rc == PNG_EOPEN) {
        return PDA_E_NOENT;
    }
    if (rc != PNG_OK) {
        return rc == PNG_EMEM ? PDA_E_NOMEM : PDA_E_FORMAT;
    }
    if (w > 4096 || h > 4096) {
        return PDA_E_FORMAT;
    }
    game_img_t *im = &s_img[id - 1];
    im->px = pda_malloc((size_t)w * (size_t)h);
    if (!im->px) {
        return PDA_E_NOMEM;
    }
    im->w = (int16_t)w;
    im->h = (int16_t)h;
    rc = png_decode_rows(path, img_row, im, NULL, NULL);
    if (rc != PNG_OK) {
        pda_free(im->px);
        im->px = NULL;
        return rc == PNG_EMEM ? PDA_E_NOMEM : rc == PNG_EOPEN ? PDA_E_NOENT : PDA_E_FORMAT;
    }
    return id;
}

const game_img_t *game_img(int image)
{
    return image >= 1 && image <= PDA_IMAGES_MAX && s_img[image - 1].px ? &s_img[image - 1] : NULL;
}

int pda_image_load(const char *name)
{
    char p[HAL_FS_PATH_MAX];
    if (!pda_rt_image_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    return game_img_load_path(p);
}

int pda_image_size(int image, int *w, int *h)
{
    const game_img_t *im = game_img(image);
    if (!im) {
        return PDA_E_INVAL;
    }
    if (w) {
        *w = im->w;
    }
    if (h) {
        *h = im->h;
    }
    return PDA_OK;
}

void pda_image_free(int image)
{
    if (game_img(image)) {
        pda_free(s_img[image - 1].px);
        s_img[image - 1].px = NULL;
    }
}

/* Draws a part of the picture, pixel runs at a time (clipped by the framebuffer). */
void game_img_blit(const game_img_t *im, int sx, int sy, int w, int h, int x, int y, uint32_t flags)
{
    if (!im) {
        return;
    }
    { /* keep inside the picture */
        int x0 = sx < 0 ? 0 : sx, y0 = sy < 0 ? 0 : sy;
        int x1 = sx + w > im->w ? im->w : sx + w, y1 = sy + h > im->h ? im->h : sy + h;
        if (x1 <= x0 || y1 <= y0) {
            return;
        }
        x += x0 - sx;
        y += y0 - sy;
        sx = x0;
        sy = y0;
        w = x1 - x0;
        h = y1 - y0;
    }
    bool turn = flags & PDA_DRAW_TURN;
    int dw = turn ? h : w, dh = turn ? w : h; /* the size on the screen */
    ui_rect_t clip = ui_fb_get_clip();
    if (x >= clip.x + clip.w || y >= clip.y + clip.h || x + dw <= clip.x || y + dh <= clip.y) {
        return;
    }
    bool color = ui_color_mode();
    uint8_t row[512];
    int u0 = clip.x > x ? clip.x - x : 0, u1 = x + dw > clip.x + clip.w ? clip.x + clip.w - x : dw;
    int v0 = clip.y > y ? clip.y - y : 0, v1 = y + dh > clip.y + clip.h ? clip.y + clip.h - y : dh;
    for (int v = v0; v < v1; v++) {
        int run = -1; /* where the run of drawn pixels began, in u */
        int n = 0;
        for (int u = u0; u <= u1; u++) {
            uint8_t px = GAME_PX_CLEAR;
            if (u < u1) {
                int a = flags & PDA_DRAW_FLIP_X ? dw - 1 - u : u;
                int b = flags & PDA_DRAW_FLIP_Y ? dh - 1 - v : v;
                int cx = turn ? b : a, cy = turn ? a : b;
                px = im->px[(size_t)(sy + cy) * (size_t)im->w + (size_t)(sx + cx)];
            }
            if (!(px & GAME_PX_CLEAR) && n < (int)sizeof(row)) {
                if (run < 0) {
                    run = u;
                }
                row[n++] = color ? (px & GAME_PX_COLOR) : (px & GAME_PX_WHITE ? UI_WHITE : UI_BLACK);
            } else if (run >= 0) {
                ui_fb_pixels_row(x + run, y + v, n, row);
                run = -1;
                n = 0;
                if (!(px & GAME_PX_CLEAR)) { /* the row buffer was full */
                    run = u;
                    row[n++] = color ? (px & GAME_PX_COLOR) : (px & GAME_PX_WHITE ? UI_WHITE : UI_BLACK);
                }
            }
        }
    }
}

void pda_image_draw(int image, int sx, int sy, int w, int h, int x, int y, uint32_t flags)
{
    const game_img_t *im = game_img(image);
    if (!im) {
        return;
    }
    pda_rt_clip_begin();
    game_img_blit(im, sx, sy, w, h, x, y, flags);
    pda_rt_clip_end();
}

/* ---- Sprite sheets ----------------------------------------------------------------------- */

typedef struct {
    uint16_t tile, ms;
} sframe_t;

typedef struct {
    uint16_t tile;  /* the tile that has it */
    uint16_t first; /* into frames */
    uint16_t count;
    uint32_t total;
} sanim_t;

typedef struct {
    bool used;
    int16_t image;
    int16_t tw, th, margin, spacing, cols;
    uint16_t count;
    sframe_t *frames;
    int nframes;
    sanim_t *anims;
    int nanims;
    int16_t (*boxes)[4]; /* per tile: x, y, w, h; w 0: none */
    uint8_t *flags;      /* per tile: GAME_T_* */
    int16_t *anim_of;    /* per tile: its animation, or -1 */
    game_prop_t *props;
} sheet_t;

static sheet_t s_sheet[PDA_SHEETS_MAX];

void game_img_reset(void)
{
    memset(s_img, 0, sizeof(s_img)); /* the app heap went */
    memset(s_sheet, 0, sizeof(s_sheet));
}

static sheet_t *sheet(int id)
{
    return id >= 1 && id <= PDA_SHEETS_MAX && s_sheet[id - 1].used ? &s_sheet[id - 1] : NULL;
}

static int sheet_new(void)
{
    for (int i = 0; i < PDA_SHEETS_MAX; i++) {
        if (!s_sheet[i].used) {
            memset(&s_sheet[i], 0, sizeof(s_sheet[i]));
            return i + 1;
        }
    }
    return PDA_E_LIMIT;
}

/* After the picture and frame size are known: the per-tile tables. */
static bool sheet_tables(sheet_t *sh)
{
    const game_img_t *im = game_img(sh->image);
    if (!im || sh->tw < 1 || sh->th < 1) {
        return false;
    }
    if (sh->cols < 1) {
        sh->cols = (int16_t)((im->w - 2 * sh->margin + sh->spacing) / (sh->tw + sh->spacing));
    }
    if (sh->count < 1) {
        int rows = (im->h - 2 * sh->margin + sh->spacing) / (sh->th + sh->spacing);
        sh->count = (uint16_t)(sh->cols * rows);
    }
    if (sh->cols < 1 || sh->count < 1) {
        return false;
    }
    sh->boxes = pda_malloc(sizeof(*sh->boxes) * sh->count);
    sh->flags = pda_malloc(sh->count);
    sh->anim_of = pda_malloc(sizeof(int16_t) * sh->count);
    if (!sh->boxes || !sh->flags || !sh->anim_of) {
        return false;
    }
    memset(sh->boxes, 0, sizeof(*sh->boxes) * sh->count);
    memset(sh->flags, 0, sh->count);
    for (int i = 0; i < sh->count; i++) {
        sh->anim_of[i] = -1;
    }
    return true;
}

static void sheet_drop(int id)
{
    sheet_t *sh = &s_sheet[id - 1];
    for (game_prop_t *p = sh->props, *n; p; p = n) {
        n = p->next;
        pda_free(p->text);
        pda_free(p);
    }
    pda_free(sh->frames);
    pda_free(sh->anims);
    pda_free(sh->boxes);
    pda_free(sh->flags);
    pda_free(sh->anim_of);
    pda_image_free(sh->image);
    memset(sh, 0, sizeof(*sh));
}

char *game_read_file(const char *path, int *len)
{
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) != 0 || st.is_dir) {
        return NULL;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return NULL;
    }
    int32_t size = (int32_t)st.size;
    char *buf = size >= 0 && size < 4 * 1024 * 1024 ? pda_malloc((size_t)size + 1) : NULL;
    if (buf && hal_fs_read(fd, buf, size) != size) {
        pda_free(buf);
        buf = NULL;
    }
    hal_fs_close(fd);
    if (buf) {
        buf[size] = '\0';
        *len = size;
    }
    return buf;
}

/* One entry of "tiles": its animation, collision box, class and properties. */
typedef struct {
    sframe_t frames[64];
    int nframes;
} anim_tmp_t;

static bool tile_entry(json_t *j, sheet_t *sh, sframe_t **frames, int *nframes, int *cap_frames)
{
    char k[16];
    int32_t id = -1;
    anim_tmp_t a = {0};
    int16_t box[4] = {0};
    bool has_box = false;
    game_prop_t *props = NULL;
    char cls[32] = "";
    if (!json_obj_begin(j)) {
        return false;
    }
    while (json_obj_key(j, k, sizeof(k))) {
        if (!strcmp(k, "id")) {
            json_get_int(j, &id);
        } else if (!strcmp(k, "animation") && json_arr_begin(j)) {
            while (json_arr_next(j)) {
                int32_t t = 0, d = 100;
                char f[16];
                if (!json_obj_begin(j)) {
                    return false;
                }
                while (json_obj_key(j, f, sizeof(f))) {
                    if (!strcmp(f, "tileid")) {
                        json_get_int(j, &t);
                    } else if (!strcmp(f, "duration")) {
                        json_get_int(j, &d);
                    } else {
                        json_skip(j);
                    }
                }
                if (a.nframes < 64) {
                    a.frames[a.nframes].tile = (uint16_t)t;
                    a.frames[a.nframes++].ms = (uint16_t)(d < 1 ? 1 : d > 65535 ? 65535 : d);
                }
            }
        } else if (!strcmp(k, "objectgroup") && json_obj_begin(j)) {
            char g[16];
            while (json_obj_key(j, g, sizeof(g))) {
                if (strcmp(g, "objects") || !json_arr_begin(j)) {
                    json_skip(j);
                    continue;
                }
                while (json_arr_next(j)) {
                    int32_t v[4] = {0};
                    char f[16];
                    if (!json_obj_begin(j)) {
                        return false;
                    }
                    while (json_obj_key(j, f, sizeof(f))) {
                        int which = !strcmp(f, "x") ? 0 : !strcmp(f, "y") ? 1 : !strcmp(f, "width") ? 2
                                                                    : !strcmp(f, "height")    ? 3
                                                                                              : -1;
                        if (which >= 0) {
                            json_get_dec(j, 0, &v[which]);
                        } else {
                            json_skip(j);
                        }
                    }
                    if (!has_box && v[2] > 0 && v[3] > 0) {
                        for (int i = 0; i < 4; i++) {
                            box[i] = (int16_t)v[i];
                        }
                        has_box = true;
                    }
                }
            }
        } else if (!strcmp(k, "properties")) {
            if (!game_props_read(j, &props, 0)) {
                return false;
            }
        } else if (!strcmp(k, "class") || !strcmp(k, "type")) {
            json_get_str(j, cls, sizeof(cls));
        } else {
            json_skip(j);
        }
    }
    if (j->err) {
        return false;
    }
    if (id < 0 || id >= sh->count) {
        for (game_prop_t *p = props, *n; p; p = n) { /* a tile past the picture: ignored */
            n = p->next;
            pda_free(p->text);
            pda_free(p);
        }
        return true;
    }
    for (game_prop_t *p = props, *n; p; p = n) { /* onto the sheet's list, owned by the tile */
        n = p->next;
        p->owner = id;
        p->next = sh->props;
        sh->props = p;
    }
    if (cls[0] && !game_prop_find(sh->props, id, "class")) {
        game_prop_t *p = prop_add(&sh->props, id, "class");
        if (p) {
            p->kind = GAME_P_TEXT;
            prop_text(p, cls);
        }
    }
    if (has_box) {
        memcpy(sh->boxes[id], box, sizeof(box));
    }
    const game_prop_t *solid = game_prop_find(sh->props, id, "solid");
    if (solid) {
        sh->flags[id] |= game_prop_int(solid) ? GAME_T_SOLID : GAME_T_NOT_SOLID;
    }
    if (game_prop_int(game_prop_find(sh->props, id, "platform"))) {
        sh->flags[id] |= GAME_T_PLATFORM;
    }
    if (a.nframes) {
        if (*nframes + a.nframes > *cap_frames) {
            int cap = (*cap_frames ? *cap_frames * 2 : 64) + a.nframes;
            sframe_t *nf = pda_realloc(*frames, sizeof(sframe_t) * (size_t)cap);
            if (!nf) {
                return false;
            }
            *frames = nf;
            *cap_frames = cap;
        }
        sanim_t *na = pda_realloc(sh->anims, sizeof(sanim_t) * (size_t)(sh->nanims + 1));
        if (!na) {
            return false;
        }
        sh->anims = na;
        sanim_t *an = &sh->anims[sh->nanims];
        an->tile = (uint16_t)id;
        an->first = (uint16_t)*nframes;
        an->count = (uint16_t)a.nframes;
        an->total = 0;
        for (int i = 0; i < a.nframes; i++) {
            (*frames)[*nframes + i] = a.frames[i];
            an->total += a.frames[i].ms;
        }
        *nframes += a.nframes;
        sh->anim_of[id] = (int16_t)sh->nanims++;
    }
    return true;
}

/* A tileset: the header's fields first (pictures and sizes), then "tiles" (which may come before
 * them in the file: read in a second pass). */
int game_sheet_from_json(const char *text, int len, const char *dir)
{
    int id = sheet_new();
    if (id < 0) {
        return id;
    }
    sheet_t *sh = &s_sheet[id - 1];
    sh->used = true;
    json_t j;
    char k[16], image[128] = "";
    int32_t tw = 0, th = 0, margin = 0, spacing = 0, cols = 0, count = 0;
    json_init(&j, text, (size_t)len);
    if (!json_obj_begin(&j)) {
        sheet_drop(id);
        return PDA_E_FORMAT;
    }
    while (json_obj_key(&j, k, sizeof(k))) {
        if (!strcmp(k, "image")) {
            json_get_str(&j, image, sizeof(image));
        } else if (!strcmp(k, "tilewidth")) {
            json_get_int(&j, &tw);
        } else if (!strcmp(k, "tileheight")) {
            json_get_int(&j, &th);
        } else if (!strcmp(k, "margin")) {
            json_get_int(&j, &margin);
        } else if (!strcmp(k, "spacing")) {
            json_get_int(&j, &spacing);
        } else if (!strcmp(k, "columns")) {
            json_get_int(&j, &cols);
        } else if (!strcmp(k, "tilecount")) {
            json_get_int(&j, &count);
        } else {
            json_skip(&j);
        }
    }
    if (j.err || !image[0] || tw < 1 || th < 1 || strstr(image, "..")) {
        sheet_drop(id);
        return PDA_E_FORMAT; /* also an image collection (no "image") */
    }
    char path[HAL_FS_PATH_MAX];
    if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, image) >= sizeof(path)) {
        sheet_drop(id);
        return PDA_E_INVAL;
    }
    int img = game_img_load_path(path);
    if (img < 0) {
        sheet_drop(id);
        return img;
    }
    sh->image = (int16_t)img;
    sh->tw = (int16_t)tw;
    sh->th = (int16_t)th;
    sh->margin = (int16_t)margin;
    sh->spacing = (int16_t)spacing;
    sh->cols = (int16_t)cols;
    sh->count = (uint16_t)(count > 0 && count < 65536 ? count : 0);
    if (!sheet_tables(sh)) {
        sheet_drop(id);
        return PDA_E_NOMEM;
    }
    /* the second pass: tiles and the tileset's own properties (owner -1) */
    int cap_frames = 0;
    json_init(&j, text, (size_t)len);
    json_obj_begin(&j);
    while (json_obj_key(&j, k, sizeof(k))) {
        if (!strcmp(k, "tiles") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (!tile_entry(&j, sh, &sh->frames, &sh->nframes, &cap_frames)) {
                    sheet_drop(id);
                    return j.err ? PDA_E_FORMAT : PDA_E_NOMEM;
                }
            }
        } else if (!strcmp(k, "properties")) {
            if (!game_props_read(&j, &sh->props, -1)) {
                sheet_drop(id);
                return PDA_E_FORMAT;
            }
        } else {
            json_skip(&j);
        }
    }
    if (j.err) {
        sheet_drop(id);
        return PDA_E_FORMAT;
    }
    return id;
}

int game_sheet_load_path(const char *path)
{
    int len = 0;
    char *text = game_read_file(path, &len);
    if (!text) {
        return PDA_E_NOENT;
    }
    char dir[HAL_FS_PATH_MAX];
    game_dirname(path, dir, sizeof(dir));
    int id = game_sheet_from_json(text, len, dir);
    pda_free(text);
    return id;
}

int pda_sheet_load(const char *name, int frame_w, int frame_h)
{
    char p[HAL_FS_PATH_MAX];
    if (!pda_rt_image_path(name, p, sizeof(p))) {
        return PDA_E_INVAL;
    }
    size_t n = strlen(p);
    if (n > 4 && (!strcmp(p + n - 4, ".tsj") || !strcmp(p + n - 5, ".json"))) {
        return game_sheet_load_path(p);
    }
    if (frame_w < 1 || frame_h < 1) {
        return PDA_E_INVAL;
    }
    int id = sheet_new();
    if (id < 0) {
        return id;
    }
    sheet_t *sh = &s_sheet[id - 1];
    sh->used = true;
    int img = game_img_load_path(p);
    if (img < 0) {
        sheet_drop(id);
        return img;
    }
    sh->image = (int16_t)img;
    sh->tw = (int16_t)frame_w;
    sh->th = (int16_t)frame_h;
    if (!sheet_tables(sh)) {
        sheet_drop(id);
        return PDA_E_NOMEM;
    }
    return id;
}

int pda_sheet_info(int id, pda_sheet_info_t *out)
{
    sheet_t *sh = sheet(id);
    if (!sh || !out) {
        return PDA_E_INVAL;
    }
    out->frame_w = sh->tw;
    out->frame_h = sh->th;
    out->frames = sh->count;
    out->cols = (uint16_t)sh->cols;
    out->anims = (uint16_t)sh->nanims;
    out->image = sh->image;
    return PDA_OK;
}

int game_sheet_tiles(int id)
{
    sheet_t *sh = sheet(id);
    return sh ? sh->count : 0;
}

uint8_t game_sheet_flags(int id, int frame)
{
    sheet_t *sh = sheet(id);
    return sh && frame >= 0 && frame < sh->count ? sh->flags[frame] : 0;
}

static void sheet_blit(sheet_t *sh, int frame, int x, int y, uint32_t flags)
{
    if (frame < 0 || frame >= sh->count) {
        return;
    }
    int sx = sh->margin + (frame % sh->cols) * (sh->tw + sh->spacing);
    int sy = sh->margin + (frame / sh->cols) * (sh->th + sh->spacing);
    game_img_blit(game_img(sh->image), sx, sy, sh->tw, sh->th, x, y, flags);
}

/* For maps: a tile, already inside a clip. */
void game_sheet_blit(int id, int frame, int x, int y, uint32_t flags)
{
    sheet_t *sh = sheet(id);
    if (sh) {
        sheet_blit(sh, frame, x, y, flags);
    }
}

void game_sheet_size(int id, int *w, int *h)
{
    sheet_t *sh = sheet(id);
    *w = sh ? sh->tw : 0;
    *h = sh ? sh->th : 0;
}

const game_prop_t *game_sheet_props(int id)
{
    sheet_t *sh = sheet(id);
    return sh ? sh->props : NULL;
}

void pda_sheet_draw(int id, int frame, int x, int y, uint32_t flags)
{
    sheet_t *sh = sheet(id);
    if (!sh) {
        return;
    }
    pda_rt_clip_begin();
    sheet_blit(sh, frame, x, y, flags);
    pda_rt_clip_end();
}

int pda_sheet_anim(int id, const char *name)
{
    sheet_t *sh = sheet(id);
    if (!sh || !name) {
        return PDA_E_INVAL;
    }
    for (int i = 0; i < sh->nanims; i++) {
        char n[48];
        if (game_prop_text(game_prop_find(sh->props, sh->anims[i].tile, "name"), n, sizeof(n)) >= 0 &&
            !strcmp(n, name)) {
            return i;
        }
    }
    return PDA_E_NOENT;
}

static int anim_frame(const sheet_t *sh, const sanim_t *an, uint32_t ms, bool loop)
{
    if (!an->total) {
        return sh->frames[an->first].tile;
    }
    if (loop) {
        ms %= an->total;
    } else if (ms >= an->total) {
        return sh->frames[an->first + an->count - 1].tile;
    }
    for (int i = 0; i < an->count; i++) {
        const sframe_t *f = &sh->frames[an->first + i];
        if (ms < f->ms) {
            return f->tile;
        }
        ms -= f->ms;
    }
    return sh->frames[an->first + an->count - 1].tile;
}

int pda_sheet_anim_frame(int id, int anim, uint32_t ms, bool loop)
{
    sheet_t *sh = sheet(id);
    if (!sh || anim < 0 || anim >= sh->nanims) {
        return PDA_E_INVAL;
    }
    return anim_frame(sh, &sh->anims[anim], ms, loop);
}

int game_sheet_now(int id, int frame, uint32_t ms)
{
    sheet_t *sh = sheet(id);
    if (!sh || frame < 0 || frame >= sh->count || sh->anim_of[frame] < 0) {
        return frame;
    }
    return anim_frame(sh, &sh->anims[sh->anim_of[frame]], ms, true);
}

int32_t pda_sheet_anim_ms(int id, int anim)
{
    sheet_t *sh = sheet(id);
    return sh && anim >= 0 && anim < sh->nanims ? (int32_t)sh->anims[anim].total : PDA_E_INVAL;
}

int pda_sheet_box(int id, int frame, pda_box_t *out)
{
    sheet_t *sh = sheet(id);
    if (!sh || !out || frame < 0 || frame >= sh->count) {
        return PDA_E_INVAL;
    }
    const int16_t *b = sh->boxes[frame];
    if (b[2] > 0) {
        out->x = b[0];
        out->y = b[1];
        out->w = b[2];
        out->h = b[3];
    } else {
        out->x = out->y = 0;
        out->w = sh->tw;
        out->h = sh->th;
    }
    return PDA_OK;
}

int32_t pda_sheet_int(int id, int frame, const char *key)
{
    sheet_t *sh = sheet(id);
    return sh ? game_prop_int(game_prop_find(sh->props, frame, key)) : 0;
}

int pda_sheet_text(int id, int frame, const char *key, char *out, int cap)
{
    sheet_t *sh = sheet(id);
    if (!sh) {
        return PDA_E_INVAL;
    }
    return game_prop_text(game_prop_find(sh->props, frame, key), out, cap);
}

/* For maps: a box of a tile (whole when it has none). */
void game_sheet_box(int id, int frame, int16_t out[4])
{
    sheet_t *sh = sheet(id);
    memset(out, 0, sizeof(int16_t) * 4);
    if (sh && frame >= 0 && frame < sh->count) {
        memcpy(out, sh->boxes[frame], sizeof(int16_t) * 4);
    }
}

const game_prop_t *game_sheet_prop(int id, int frame, const char *key)
{
    sheet_t *sh = sheet(id);
    return sh ? game_prop_find(sh->props, frame, key) : NULL;
}
