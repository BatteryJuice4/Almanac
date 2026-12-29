/*
 * lua_game.c — Lua's games calls (pda.h revision 66, docs/games.md): pictures, sprite sheets,
 * Tiled maps, collisions, paths, the camera, frames and buttons, tunes, saves, scores and
 * particles, added to the `pda` table by lua_pda.c. Positions (x, y, columns, rows) count from 0
 * as pixels do; frames are Tiled's tile numbers (from 0); layers and objects count from 1, as
 * Lua's lists do. The app's frame(dt, n) is called for each frame (lua_rt.c).
 */
#include <string.h>

#include "lauxlib.h"
#include "lua.h"
#include "os/game.h"
#include "pda.h"

static int ci(lua_State *L, int idx)
{
    lua_Integer v = luaL_checkinteger(L, idx);
    return v < -1000000 ? -1000000 : v > 1000000 ? 1000000 : (int)v;
}

static int oi(lua_State *L, int idx, int def)
{
    return lua_isnoneornil(L, idx) ? def : ci(L, idx);
}

static int fail(lua_State *L, int rc)
{
    static const char *const msgs[] = {"ok",           "storage error",   "no such file",
                                       "already exists", "storage full",  "invalid argument",
                                       "limit reached",  "out of memory", "busy",
                                       "wrong key",      "not a file this reads"};
    luaL_pushfail(L);
    lua_pushstring(L, rc <= 0 && rc >= -10 ? msgs[-rc] : "error");
    return 2;
}

static int id_or_fail(lua_State *L, int rc)
{
    if (rc < 0) {
        return fail(L, rc);
    }
    lua_pushinteger(L, rc);
    return 1;
}

/* "x", "y", "t" (or "xy"...) as PDA_DRAW_* */
static uint32_t flips(lua_State *L, int idx)
{
    uint32_t f = 0;
    if (lua_type(L, idx) == LUA_TNUMBER) { /* a tile with Tiled's flip bits */
        uint32_t t = (uint32_t)lua_tointeger(L, idx);
        return (t & 0x80000000u ? PDA_DRAW_FLIP_X : 0) | (t & 0x40000000u ? PDA_DRAW_FLIP_Y : 0) |
               (t & 0x20000000u ? PDA_DRAW_TURN : 0);
    }
    for (const char *c = luaL_optstring(L, idx, ""); *c; c++) {
        f |= *c == 'x' ? PDA_DRAW_FLIP_X : *c == 'y' ? PDA_DRAW_FLIP_Y : *c == 't' ? PDA_DRAW_TURN : 0u;
    }
    return f;
}

static void push_prop(lua_State *L, const game_prop_t *p)
{
    if (!p) {
        lua_pushnil(L);
    } else if (p->kind == GAME_P_TEXT) {
        lua_pushstring(L, p->text ? p->text : "");
    } else if (p->kind == GAME_P_BOOL) {
        lua_pushboolean(L, p->iv != 0);
    } else {
        lua_pushinteger(L, p->iv);
    }
}

/* ---- Pictures and sheets ----------------------------------------------------------------- */

static int l_image(lua_State *L)
{
    return id_or_fail(L, pda_image_load(luaL_checkstring(L, 1)));
}

static int l_image_size(lua_State *L)
{
    int w, h;
    if (pda_image_size(ci(L, 1), &w, &h) != PDA_OK) {
        return 0;
    }
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
}

/* pda.draw_image(id, x, y [, sx, sy, w, h [, flip]]) */
static int l_draw_image(lua_State *L)
{
    int id = ci(L, 1), w = 0, h = 0;
    pda_image_size(id, &w, &h);
    pda_image_draw(id, oi(L, 4, 0), oi(L, 5, 0), oi(L, 6, w), oi(L, 7, h), ci(L, 2), ci(L, 3), flips(L, 8));
    return 0;
}

static int l_free_image(lua_State *L)
{
    pda_image_free(ci(L, 1));
    return 0;
}

static int l_sheet(lua_State *L)
{
    return id_or_fail(L, pda_sheet_load(luaL_checkstring(L, 1), oi(L, 2, 0), oi(L, 3, 0)));
}

static int l_sheet_info(lua_State *L)
{
    pda_sheet_info_t si;
    if (pda_sheet_info(ci(L, 1), &si) != PDA_OK) {
        return 0;
    }
    lua_createtable(L, 0, 6);
    lua_pushinteger(L, si.frame_w);
    lua_setfield(L, -2, "frame_w");
    lua_pushinteger(L, si.frame_h);
    lua_setfield(L, -2, "frame_h");
    lua_pushinteger(L, si.frames);
    lua_setfield(L, -2, "frames");
    lua_pushinteger(L, si.cols);
    lua_setfield(L, -2, "cols");
    lua_pushinteger(L, si.anims);
    lua_setfield(L, -2, "anims");
    lua_pushinteger(L, si.image);
    lua_setfield(L, -2, "image");
    return 1;
}

/* pda.draw_frame(sheet, frame, x, y [, flip]) */
static int l_draw_frame(lua_State *L)
{
    pda_sheet_draw(ci(L, 1), ci(L, 2), ci(L, 3), ci(L, 4), flips(L, 5));
    return 0;
}

static int l_anim(lua_State *L)
{
    int rc = pda_sheet_anim(ci(L, 1), luaL_checkstring(L, 2));
    if (rc < 0) {
        return 0;
    }
    lua_pushinteger(L, rc + 1);
    return 1;
}

/* pda.anim_frame(sheet, anim, ms [, loop]) -> frame */
static int l_anim_frame(lua_State *L)
{
    lua_Integer ms = luaL_checkinteger(L, 3);
    bool loop = lua_isnoneornil(L, 4) || lua_toboolean(L, 4);
    int rc = pda_sheet_anim_frame(ci(L, 1), ci(L, 2) - 1, (uint32_t)(ms < 0 ? 0 : ms), loop);
    luaL_argcheck(L, rc >= 0, 2, "no such animation");
    lua_pushinteger(L, rc);
    return 1;
}

static int l_anim_ms(lua_State *L)
{
    int32_t ms = pda_sheet_anim_ms(ci(L, 1), ci(L, 2) - 1);
    luaL_argcheck(L, ms >= 0, 2, "no such animation");
    lua_pushinteger(L, ms);
    return 1;
}

static int l_frame_box(lua_State *L)
{
    pda_box_t b;
    if (pda_sheet_box(ci(L, 1), ci(L, 2), &b) != PDA_OK) {
        return 0;
    }
    lua_pushinteger(L, b.x);
    lua_pushinteger(L, b.y);
    lua_pushinteger(L, b.w);
    lua_pushinteger(L, b.h);
    return 4;
}

static int l_frame_prop(lua_State *L)
{
    push_prop(L, game_sheet_prop(ci(L, 1), ci(L, 2), luaL_checkstring(L, 3)));
    return 1;
}

/* ---- Maps -------------------------------------------------------------------------------- */

static int l_map(lua_State *L)
{
    return id_or_fail(L, pda_map_load(luaL_checkstring(L, 1)));
}

static void set_int(lua_State *L, const char *k, lua_Integer v)
{
    lua_pushinteger(L, v);
    lua_setfield(L, -2, k);
}

static int l_map_info(lua_State *L)
{
    pda_map_info_t mi;
    if (pda_map_info(ci(L, 1), &mi) != PDA_OK) {
        return 0;
    }
    lua_createtable(L, 0, 8);
    set_int(L, "cols", mi.cols);
    set_int(L, "rows", mi.rows);
    set_int(L, "tile_w", mi.tile_w);
    set_int(L, "tile_h", mi.tile_h);
    set_int(L, "w", mi.w);
    set_int(L, "h", mi.h);
    set_int(L, "layers", mi.layers);
    set_int(L, "objects", mi.objects);
    return 1;
}

static int l_free_map(lua_State *L)
{
    pda_map_free(ci(L, 1));
    return 0;
}

/* A layer argument: a number (from 1) or a name. */
static int layer_arg(lua_State *L, int map, int idx)
{
    if (lua_type(L, idx) == LUA_TSTRING) {
        int rc = pda_map_layer(map, lua_tostring(L, idx));
        luaL_argcheck(L, rc >= 0, idx, "no layer by that name");
        return rc;
    }
    return ci(L, idx) - 1;
}

static int l_map_layer(lua_State *L)
{
    int rc = pda_map_layer(ci(L, 1), luaL_checkstring(L, 2));
    if (rc < 0) {
        return 0;
    }
    lua_pushinteger(L, rc + 1);
    return 1;
}

static int l_show_layer(lua_State *L)
{
    int map = ci(L, 1);
    pda_map_layer_show(map, layer_arg(L, map, 2), lua_isnoneornil(L, 3) || lua_toboolean(L, 3));
    return 0;
}

/* pda.draw_map(map, cam_x, cam_y [, which [, x, y, w, h]]): which "below" (the default),
 * "above", or a layer. */
static int l_draw_map(lua_State *L)
{
    int map = ci(L, 1), which = PDA_MAP_BELOW;
    if (lua_type(L, 4) == LUA_TSTRING && !strcmp(lua_tostring(L, 4), "above")) {
        which = PDA_MAP_ABOVE;
    } else if (lua_type(L, 4) == LUA_TSTRING && !strcmp(lua_tostring(L, 4), "below")) {
        which = PDA_MAP_BELOW;
    } else if (!lua_isnoneornil(L, 4)) {
        which = layer_arg(L, map, 4);
    }
    pda_screen_t sc;
    pda_screen(&sc);
    pda_map_draw(map, which, ci(L, 2), ci(L, 3), oi(L, 5, 0), oi(L, 6, 0), oi(L, 7, sc.width),
                 oi(L, 8, sc.height));
    return 0;
}

static int l_tile(lua_State *L)
{
    int map = ci(L, 1);
    lua_pushinteger(L, (lua_Integer)pda_map_tile(map, layer_arg(L, map, 2), ci(L, 3), ci(L, 4)));
    return 1;
}

static int l_set_tile(lua_State *L)
{
    int map = ci(L, 1);
    lua_Integer t = luaL_checkinteger(L, 5);
    luaL_argcheck(L, pda_map_set_tile(map, layer_arg(L, map, 2), ci(L, 3), ci(L, 4), (uint32_t)t) == PDA_OK,
                  3, "outside the layer");
    return 0;
}

static int l_tile_prop(lua_State *L)
{
    push_prop(L, game_map_tile_prop(ci(L, 1), (uint32_t)luaL_checkinteger(L, 2), luaL_checkstring(L, 3)));
    return 1;
}

static int l_map_prop(lua_State *L)
{
    push_prop(L, game_map_prop(ci(L, 1), -1, luaL_checkstring(L, 2)));
    return 1;
}

static int l_object_prop(lua_State *L)
{
    push_prop(L, game_map_prop(ci(L, 1), ci(L, 2) - 1, luaL_checkstring(L, 3)));
    return 1;
}

static void push_object(lua_State *L, const pda_map_object_t *o, int index)
{
    lua_createtable(L, 0, 11);
    lua_pushstring(L, o->name);
    lua_setfield(L, -2, "name");
    lua_pushstring(L, o->type);
    lua_setfield(L, -2, "type");
    set_int(L, "x", o->x);
    set_int(L, "y", o->y);
    set_int(L, "w", o->w);
    set_int(L, "h", o->h);
    set_int(L, "tile", (lua_Integer)o->tile);
    set_int(L, "id", o->id);
    set_int(L, "layer", o->layer + 1);
    lua_pushboolean(L, o->visible);
    lua_setfield(L, -2, "visible");
    set_int(L, "index", index + 1);
}

/* pda.objects(map [, what]) -> a list of tables; with `what`, those whose name or class it is. */
static int l_objects(lua_State *L)
{
    int map = ci(L, 1);
    const char *what = luaL_optstring(L, 2, NULL);
    pda_map_object_t o;
    lua_newtable(L);
    int n = 0;
    for (int i = 0; pda_map_object(map, i, &o) == PDA_OK; i++) {
        if (!what || !strcmp(o.name, what) || !strcmp(o.type, what)) {
            push_object(L, &o, i);
            lua_rawseti(L, -2, ++n);
        }
    }
    return 1;
}

/* pda.set_object(map, index, x, y [, visible]) */
static int l_set_object(lua_State *L)
{
    pda_map_object_set(ci(L, 1), ci(L, 2) - 1, ci(L, 3), ci(L, 4), lua_isnoneornil(L, 5) || lua_toboolean(L, 5));
    return 0;
}

static int l_solid(lua_State *L)
{
    lua_pushboolean(L, pda_map_solid(ci(L, 1), ci(L, 2), ci(L, 3)));
    return 1;
}

static int32_t field(lua_State *L, int t, const char *k)
{
    lua_getfield(L, t, k);
    int32_t v = (int32_t)luaL_optinteger(L, -1, 0);
    lua_pop(L, 1);
    return v;
}

/* pda.move(map, box, dx, dy) -> hit: box {x=, y=, w=, h=} is moved in place; hit has left,
 * right, top and bottom true for the sides that met a solid tile. */
static int l_move(lua_State *L)
{
    int map = ci(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    pda_box_t b = {field(L, 2, "x"), field(L, 2, "y"), field(L, 2, "w"), field(L, 2, "h")};
    int hit = pda_map_move(map, &b, ci(L, 3), ci(L, 4));
    lua_pushinteger(L, b.x);
    lua_setfield(L, 2, "x");
    lua_pushinteger(L, b.y);
    lua_setfield(L, 2, "y");
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, hit & PDA_HIT_LEFT);
    lua_setfield(L, -2, "left");
    lua_pushboolean(L, hit & PDA_HIT_RIGHT);
    lua_setfield(L, -2, "right");
    lua_pushboolean(L, hit & PDA_HIT_TOP);
    lua_setfield(L, -2, "top");
    lua_pushboolean(L, hit & PDA_HIT_BOTTOM);
    lua_setfield(L, -2, "bottom");
    return 1;
}

/* pda.path(map, from_col, from_row, to_col, to_row [, diagonal]) -> {{col, row}, ...} or nil */
static int l_path(lua_State *L)
{
    int16_t steps[256 * 2];
    int n = pda_map_path(ci(L, 1), ci(L, 2), ci(L, 3), ci(L, 4), ci(L, 5), steps, 256,
                         lua_toboolean(L, 6) ? PDA_PATH_DIAGONAL : 0);
    if (n < 0) {
        return fail(L, n);
    }
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 2, 0);
        lua_pushinteger(L, steps[i * 2]);
        lua_rawseti(L, -2, 1);
        lua_pushinteger(L, steps[i * 2 + 1]);
        lua_rawseti(L, -2, 2);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.camera(map, x, y, cam_x, cam_y [, view_w, view_h]) -> cam_x, cam_y (map nil: no limits) */
static int l_camera(lua_State *L)
{
    pda_screen_t sc;
    pda_screen(&sc);
    int32_t cx = ci(L, 4), cy = ci(L, 5);
    pda_camera_follow(oi(L, 1, 0), ci(L, 2), ci(L, 3), oi(L, 6, sc.width), oi(L, 7, sc.height), &cx, &cy);
    lua_pushinteger(L, cx);
    lua_pushinteger(L, cy);
    return 2;
}

/* ---- Frames, buttons, tunes -------------------------------------------------------------- */

static int l_frames(lua_State *L)
{
    int fps = oi(L, 1, 30);
    luaL_argcheck(L, fps >= 0 && fps <= 60, 1, "0 to 60 frames a second");
    pda_game_frames(fps);
    return 0;
}

static const struct {
    const char *name;
    uint32_t bit;
} k_pad[] = {{"up", PDA_PAD_UP},     {"down", PDA_PAD_DOWN}, {"left", PDA_PAD_LEFT}, {"right", PDA_PAD_RIGHT},
             {"a", PDA_PAD_A},       {"b", PDA_PAD_B},       {"start", PDA_PAD_START}};

static int l_pad(lua_State *L)
{
    uint32_t pad = pda_game_pad();
    lua_createtable(L, 0, 7);
    for (size_t i = 0; i < sizeof(k_pad) / sizeof(k_pad[0]); i++) {
        lua_pushboolean(L, (pad & k_pad[i].bit) != 0);
        lua_setfield(L, -2, k_pad[i].name);
    }
    return 1;
}

static int l_held(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    for (size_t i = 0; i < sizeof(k_pad) / sizeof(k_pad[0]); i++) {
        if (!strcmp(name, k_pad[i].name)) {
            lua_pushboolean(L, (pda_game_pad() & k_pad[i].bit) != 0);
            return 1;
        }
    }
    return luaL_argerror(L, 1, "up, down, left, right, a, b or start");
}

/* Keys by name (revision 73): PDA_KEY_* codes 0 .. 27. */
static const char *const k_keys[] = {"?",     "up",    "down",  "left", "right", "menu", "find",
                                     "app1",  "app2",  "app3",  "app4", "soft1", "soft2", "?",
                                     "?",     "?",     "0",     "1",    "2",     "3",     "4",
                                     "5",     "6",     "7",     "8",    "9",     "*",     "#"};
#define KEYS_N ((int)(sizeof(k_keys) / sizeof(k_keys[0])))

const char *lpda_key_name(int k)
{
    return k >= 0 && k < KEYS_N ? k_keys[k] : "?";
}

/* "app", "soft", "numbers", or one key's name: its PDA_KEY_BIT()s, 0 for none. */
static uint32_t key_bits(const char *name)
{
    if (!strcmp(name, "app")) {
        return PDA_KEYS_APP;
    }
    if (!strcmp(name, "soft")) {
        return PDA_KEYS_SOFT;
    }
    if (!strcmp(name, "numbers")) {
        return PDA_KEYS_NUMBERS;
    }
    for (int k = PDA_KEY_APP1; k < KEYS_N; k++) {
        if (!strcmp(name, k_keys[k]) && strcmp(k_keys[k], "?")) {
            return PDA_KEY_BIT(k);
        }
    }
    return 0;
}

static void push_keys(lua_State *L, uint32_t bits)
{
    lua_newtable(L);
    int n = 0;
    for (int k = 1; k < KEYS_N; k++) {
        if ((bits >> k) & 1u) {
            lua_pushstring(L, k_keys[k]);
            lua_rawseti(L, -2, ++n);
        }
    }
}

/* pda.borrow_keys(name, ...) or pda.borrow_keys{...}: "app", "soft", "numbers" or key names;
 * none gives them back. Returns the list of keys lent. */
static int l_borrow_keys(lua_State *L)
{
    uint32_t bits = 0;
    int top = lua_gettop(L);
    if (top == 1 && lua_istable(L, 1)) {
        int n = (int)lua_rawlen(L, 1);
        for (int i = 1; i <= n; i++) {
            lua_rawgeti(L, 1, i);
            const char *s = luaL_checkstring(L, -1);
            uint32_t b = key_bits(s);
            luaL_argcheck(L, b, 1, "app, soft, numbers or a key's name (app1, soft1, 5, *...)");
            bits |= b;
            lua_pop(L, 1);
        }
    } else {
        for (int i = 1; i <= top; i++) {
            uint32_t b = key_bits(luaL_checkstring(L, i));
            luaL_argcheck(L, b, i, "app, soft, numbers or a key's name (app1, soft1, 5, *...)");
            bits |= b;
        }
    }
    push_keys(L, pda_keys_borrow(bits));
    return 1;
}

/* pda.keys_held(): {name = true, ...} for the arrows and the borrowed keys held now. */
static int l_keys_held(lua_State *L)
{
    uint32_t bits = pda_keys_held();
    lua_newtable(L);
    for (int k = 1; k < KEYS_N; k++) {
        if ((bits >> k) & 1u) {
            lua_pushboolean(L, 1);
            lua_setfield(L, -2, k_keys[k]);
        }
    }
    return 1;
}

static int l_pen(lua_State *L)
{
    int x, y;
    if (!pda_game_pen(&x, &y)) {
        return 0;
    }
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    return 2;
}

/* pda.tune(voice, notes [, loop]) -> true, or nil and why */
static int l_tune(lua_State *L)
{
    int rc = pda_tune_play(ci(L, 1), luaL_checkstring(L, 2), lua_toboolean(L, 3));
    if (rc == PDA_E_INVAL) {
        return luaL_error(L, "tune: a mistake in the notes, or no voice %d (0-2)", ci(L, 1));
    }
    if (rc < 0) {
        return fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_tune_stop(lua_State *L)
{
    pda_tune_stop(oi(L, 1, -1));
    return 0;
}

static int l_tune_playing(lua_State *L)
{
    lua_pushboolean(L, pda_tune_playing(oi(L, 1, 0)));
    return 1;
}

/* ---- Saves and scores -------------------------------------------------------------------- */

/* pda.save_game(slot, text) -> true, or nil and why; text nil deletes */
static int l_save_game(lua_State *L)
{
    size_t len = 0;
    const char *s = luaL_optlstring(L, 2, NULL, &len);
    int rc = pda_game_save(ci(L, 1), s, s ? (int)len : 0);
    if (rc < 0) {
        return fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_load_game(lua_State *L)
{
    luaL_Buffer b;
    char *buf = luaL_buffinitsize(L, &b, PDA_SAVE_MAX); /* not on the C stack */
    int n = pda_game_load(ci(L, 1), buf, PDA_SAVE_MAX);
    if (n < 0) {
        return 0;
    }
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

static int l_saved(lua_State *L)
{
    uint32_t t = pda_game_saved(ci(L, 1));
    if (!t) {
        return 0;
    }
    lua_pushinteger(L, t);
    return 1;
}

/* pda.add_score(table, name, score [, lower_is_better]) -> place (1-10) or nil */
static int l_add_score(lua_State *L)
{
    int rc = pda_scores_add(luaL_checkstring(L, 1), luaL_checkstring(L, 2), ci(L, 3),
                            lua_toboolean(L, 4) ? PDA_SCORES_LOW : 0);
    luaL_argcheck(L, rc != PDA_E_INVAL, 1, "a table's name is letters, digits, - and _");
    if (rc <= 0) {
        return 0;
    }
    lua_pushinteger(L, rc);
    return 1;
}

static int l_scores(lua_State *L)
{
    pda_score_t s[PDA_SCORES_MAX];
    int n = pda_scores_get(luaL_checkstring(L, 1), s, PDA_SCORES_MAX, 0);
    luaL_argcheck(L, n >= 0, 1, "a table's name is letters, digits, - and _");
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, s[i].name);
        lua_setfield(L, -2, "name");
        set_int(L, "score", s[i].score);
        set_int(L, "when", s[i].when);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* ---- Particles --------------------------------------------------------------------------- */

/* pda.particles(x, y, count, {speed=, angle=, spread=, gravity=, life=, size=, color=}) */
static int l_particles(lua_State *L)
{
    luaL_checktype(L, 4, LUA_TTABLE);
    pda_particle_style_t st;
    st.speed = (int16_t)field(L, 4, "speed");
    st.angle = (int16_t)field(L, 4, "angle");
    lua_getfield(L, 4, "spread");
    st.spread = (int16_t)luaL_optinteger(L, -1, 180);
    lua_pop(L, 1);
    st.gravity = (int16_t)field(L, 4, "gravity");
    lua_getfield(L, 4, "life");
    st.life_ms = (int16_t)luaL_optinteger(L, -1, 500);
    lua_pop(L, 1);
    lua_getfield(L, 4, "size");
    st.size = (uint8_t)luaL_optinteger(L, -1, 1);
    lua_pop(L, 1);
    lua_getfield(L, 4, "color");
    st.color = (uint8_t)luaL_optinteger(L, -1, PDA_ROLE_TEXT);
    lua_pop(L, 1);
    pda_particles_emit(ci(L, 1), ci(L, 2), ci(L, 3), &st);
    return 0;
}

static int l_step_particles(lua_State *L)
{
    pda_particles_step(ci(L, 1));
    lua_pushinteger(L, pda_particles_count());
    return 1;
}

static int l_draw_particles(lua_State *L)
{
    pda_particles_draw(oi(L, 1, 0), oi(L, 2, 0));
    return 0;
}

static int l_clear_particles(lua_State *L)
{
    (void)L;
    pda_particles_clear();
    return 0;
}

void lpda_game_open(lua_State *L)
{
    static const luaL_Reg fns[] = {
        {"load_image", l_image},
        {"image_size", l_image_size},
        {"draw_image", l_draw_image},
        {"free_image", l_free_image},
        {"load_sheet", l_sheet},
        {"sheet_info", l_sheet_info},
        {"draw_frame", l_draw_frame},
        {"anim", l_anim},
        {"anim_frame", l_anim_frame},
        {"anim_ms", l_anim_ms},
        {"frame_box", l_frame_box},
        {"frame_prop", l_frame_prop},
        {"load_map", l_map},
        {"map_info", l_map_info},
        {"free_map", l_free_map},
        {"map_layer", l_map_layer},
        {"show_layer", l_show_layer},
        {"draw_map", l_draw_map},
        {"tile", l_tile},
        {"set_tile", l_set_tile},
        {"tile_prop", l_tile_prop},
        {"map_prop", l_map_prop},
        {"object_prop", l_object_prop},
        {"objects", l_objects},
        {"set_object", l_set_object},
        {"solid", l_solid},
        {"move", l_move},
        {"path", l_path},
        {"camera", l_camera},
        {"frames", l_frames},
        {"pad", l_pad},
        {"held", l_held},
        {"pen", l_pen},
        {"borrow_keys", l_borrow_keys},
        {"keys_held", l_keys_held},
        {"tune", l_tune},
        {"tune_stop", l_tune_stop},
        {"tune_playing", l_tune_playing},
        {"save_game", l_save_game},
        {"load_game", l_load_game},
        {"saved", l_saved},
        {"add_score", l_add_score},
        {"scores", l_scores},
        {"particles", l_particles},
        {"step_particles", l_step_particles},
        {"draw_particles", l_draw_particles},
        {"clear_particles", l_clear_particles},
        {NULL, NULL},
    };
    luaL_setfuncs(L, fns, 0);
}
