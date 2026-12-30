/*
 * lua_pda.c — the `pda` module: Lua bindings for sdk/include/pda.h (see sdk/README.md).
 *
 * Every function checks its arguments and calls pda.h; nothing here touches the UI or the
 * file system directly. Buffers the C API borrows (field text, list items) are Lua
 * objects kept alive in the registry table "pda.controls" until the control goes away.
 */
#include <string.h>

#include "lauxlib.h"
#include "lua.h"
#include "lua/lua_rt_internal.h"
#include "os/part.h"
#include "os/appnet.h"
#include "os/appset.h"
#include "os/pda_rt.h"
#include "pda.h"

#define CONTROLS "pda.controls"

/* ---- Helpers --------------------------------------------------------------------------- */

static int opt_int(lua_State *L, int idx, int def)
{
    lua_Integer v = luaL_optinteger(L, idx, def);
    return v < -100000 ? -100000 : v > 100000 ? 100000 : (int)v;
}

static int check_int(lua_State *L, int idx)
{
    lua_Integer v = luaL_checkinteger(L, idx);
    return v < -100000 ? -100000 : v > 100000 ? 100000 : (int)v;
}

/* A YYYYMMDD date (revision 62): past check_int's limit; anything else is refused later. */
static int check_ymd(lua_State *L, int idx)
{
    lua_Integer v = luaL_checkinteger(L, idx);
    return v < 0 || v > 99991231 ? 0 : (int)v;
}

static int field_ymd(lua_State *L, int t, const char *k, int def)
{
    lua_getfield(L, t, k);
    int v = lua_isnil(L, -1) ? def : check_ymd(L, -1);
    lua_pop(L, 1);
    return v;
}

/* Seconds for a duration or countdown (check_int stops at 100000); out of range stays
 * out of range, for the control to refuse. */
static int check_secs(lua_State *L, int idx)
{
    lua_Integer v = luaL_checkinteger(L, idx);
    return v < -1 ? -1 : v > 0x7FFFFFFF ? 0x7FFFFFFF : (int)v;
}

static pda_color_t opt_color(lua_State *L, int idx, pda_color_t def)
{
    if (lua_isnoneornil(L, idx)) {
        return def;
    }
    lua_Integer c = luaL_checkinteger(L, idx);
    luaL_argcheck(L, (c >= 0 && c <= 7) || (c >= PDA_ROLE_BG && c <= PDA_ROLE_TITLE_TEXT), idx,
                  "not a color");
    return (pda_color_t)c;
}

static pda_font_t opt_font(lua_State *L, int idx)
{
    static const char *const names[] = {"std", "bold", "large", "small", NULL};
    return (pda_font_t)luaL_checkoption(L, idx, "std", names);
}

static int fail_code(lua_State *L, int rc)
{
    static const char *const msgs[] = {
        "ok",           "storage error",    "no such file",  "already exists",
        "storage full", "invalid argument", "limit reached", "out of memory"};
    luaL_pushfail(L);
    lua_pushstring(L, rc <= 0 && rc >= -7 ? msgs[-rc] : "error");
    return 2;
}

/* Raises a Lua error for a failed control call. */
static void check_rc(lua_State *L, int rc, const char *what)
{
    if (rc == PDA_E_EXIST) {
        luaL_error(L, "%s: that id is already used", what);
    } else if (rc == PDA_E_LIMIT) {
        luaL_error(L, "%s: too many (at most %d)", what, PDA_MAX_CONTROLS);
    } else if (rc < 0) {
        luaL_error(L, "%s: invalid id or argument", what);
    }
}

/* ---- Drawing --------------------------------------------------------------------------- */

static int l_clear(lua_State *L)
{
    pda_clear(opt_color(L, 1, PDA_ROLE_BG));
    return 0;
}

static int l_pixel(lua_State *L)
{
    pda_pixel(check_int(L, 1), check_int(L, 2), opt_color(L, 3, PDA_ROLE_TEXT));
    return 0;
}

static int l_line(lua_State *L)
{
    pda_line(check_int(L, 1), check_int(L, 2), check_int(L, 3), check_int(L, 4),
             opt_color(L, 5, PDA_ROLE_TEXT));
    return 0;
}

static int l_rect(lua_State *L)
{
    pda_rect(check_int(L, 1), check_int(L, 2), check_int(L, 3), check_int(L, 4),
             opt_color(L, 5, PDA_ROLE_FRAME));
    return 0;
}

static int l_fill_rect(lua_State *L)
{
    pda_fill_rect(check_int(L, 1), check_int(L, 2), check_int(L, 3), check_int(L, 4),
                  opt_color(L, 5, PDA_ROLE_TEXT));
    return 0;
}

static int l_round_rect(lua_State *L)
{
    pda_round_rect(check_int(L, 1), check_int(L, 2), check_int(L, 3), check_int(L, 4),
                   opt_int(L, 5, 4), opt_color(L, 6, PDA_ROLE_FRAME));
    return 0;
}

static int l_fill_round_rect(lua_State *L)
{
    pda_fill_round_rect(check_int(L, 1), check_int(L, 2), check_int(L, 3), check_int(L, 4),
                        opt_int(L, 5, 4), opt_color(L, 6, PDA_ROLE_TEXT));
    return 0;
}

static int l_circle(lua_State *L)
{
    pda_fill_circle(check_int(L, 1), check_int(L, 2), check_int(L, 3),
                    opt_color(L, 4, PDA_ROLE_TEXT));
    return 0;
}

static int l_bitmap(lua_State *L)
{
    int w = check_int(L, 3), h = check_int(L, 4);
    size_t len;
    const char *bits = luaL_checklstring(L, 5, &len);
    luaL_argcheck(L, w > 0 && h > 0 && w <= 240 && h <= 240, 3, "bad size");
    luaL_argcheck(L, len >= (size_t)((w + 7) / 8 * h), 5, "too short for the size");
    pda_bitmap(check_int(L, 1), check_int(L, 2), w, h, (const uint8_t *)bits,
               opt_color(L, 6, PDA_ROLE_TEXT));
    return 0;
}

static int l_text(lua_State *L)
{
    int x = check_int(L, 1), y = check_int(L, 2);
    const char *s = luaL_checkstring(L, 3);
    lua_pushinteger(L, pda_text(opt_font(L, 4), x, y, s, opt_color(L, 5, PDA_ROLE_TEXT)));
    return 1;
}

static int l_text_width(lua_State *L)
{
    lua_pushinteger(L, pda_text_width(opt_font(L, 2), luaL_checkstring(L, 1)));
    return 1;
}

static int l_font_height(lua_State *L)
{
    lua_pushinteger(L, pda_font_height(opt_font(L, 1)));
    return 1;
}

static int l_title(lua_State *L)
{
    pda_title(luaL_optstring(L, 1, ""));
    return 0;
}

static int l_color_mode(lua_State *L)
{
    lua_pushboolean(L, pda_color_mode());
    return 1;
}

/* pda.screen() -> {width=, height=, pitch_um=, color=} (revision 1) */
static int l_screen(lua_State *L)
{
    pda_screen_t s;
    pda_screen(&s);
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, s.width);
    lua_setfield(L, -2, "width");
    lua_pushinteger(L, s.height);
    lua_setfield(L, -2, "height");
    lua_pushinteger(L, s.pitch_um);
    lua_setfield(L, -2, "pitch_um");
    lua_pushboolean(L, (s.flags & PDA_SCREEN_COLOR) != 0);
    lua_setfield(L, -2, "color");
    return 1;
}

/* ---- Controls -------------------------------------------------------------------------- */

/* Pushes registry.controls[id] (creating the controls table if needed). */
static void controls(lua_State *L)
{
    if (lua_getfield(L, LUA_REGISTRYINDEX, CONTROLS) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, CONTROLS);
    }
}

/* Record for control `id` (nil if unknown) on the stack. */
static int record(lua_State *L, int id)
{
    controls(L);
    int t = lua_rawgeti(L, -1, id);
    lua_remove(L, -2);
    return t;
}

static const char *kind_of(lua_State *L, int id)
{
    const char *k = NULL;
    if (record(L, id) == LUA_TTABLE) {
        lua_getfield(L, -1, "kind");
        k = lua_tostring(L, -1); /* interned and referenced by the record: stays valid */
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return k;
}

static int field_int(lua_State *L, int t, const char *k, int def)
{
    lua_getfield(L, t, k);
    int v = lua_isnil(L, -1) ? def : check_int(L, -1);
    lua_pop(L, 1);
    return v;
}

static const char *field_str(lua_State *L, int t, const char *k, const char *def)
{
    lua_getfield(L, t, k);
    const char *v = lua_isnil(L, -1) ? def : luaL_checkstring(L, -1);
    lua_pop(L, 1); /* strings stay alive while the spec table refers to them */
    return v;
}

static bool field_bool(lua_State *L, int t, const char *k, bool def)
{
    lua_getfield(L, t, k);
    bool v = lua_isnil(L, -1) ? def : lua_toboolean(L, -1);
    lua_pop(L, 1);
    return v;
}

/* Stores record {kind = kind} as controls[id] and leaves it on the stack. */
static int new_record(lua_State *L, int id, const char *kind)
{
    controls(L);
    lua_createtable(L, 0, 3);
    lua_pushstring(L, kind);
    lua_setfield(L, -2, "kind");
    lua_pushvalue(L, -1);
    lua_rawseti(L, -3, id);
    lua_remove(L, -2);
    return lua_gettop(L);
}

static void forget(lua_State *L, int id)
{
    controls(L);
    lua_pushnil(L);
    lua_rawseti(L, -2, id);
    lua_pop(L, 1);
}

/* Sets list/popup items from the Lua table at `t`, anchoring the strings in record `rec`. */
static void set_items(lua_State *L, int id, int t, int rec)
{
    luaL_checktype(L, t, LUA_TTABLE);
    lua_Integer n = luaL_len(L, t);
    luaL_argcheck(L, n >= 0 && n <= 1000, t, "too many items");
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)(n ? n : 1), 0);
    lua_setfield(L, rec, "arr");
    lua_createtable(L, (int)n, 0);
    lua_getfield(L, rec, "arr");
    arr = lua_touserdata(L, -1);
    lua_pop(L, 1);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, t, i);
        const char *s = luaL_tolstring(L, -1, NULL); /* any value shows as text */
        lua_rawseti(L, -3, i);                       /* keep the string */
        lua_pop(L, 1);
        lua_rawgeti(L, -1, i);
        arr[i - 1] = lua_tostring(L, -1);
        lua_pop(L, 1);
        (void)s;
    }
    lua_setfield(L, rec, "strings");
    check_rc(L, pda_ctl_set_items((uint16_t)id, arr, (int)n), "items");
}

static void opt_tab(lua_State *L, int id);
static void set_check(lua_State *L, int id, int t);
static void set_row_menu(lua_State *L, int id, int t, int rec);

/* A row menu from the Lua table at `t` (revision 15), its strings anchored in record `rec`
 * beside the items'. */
static void set_row_menu(lua_State *L, int id, int t, int rec)
{
    if (lua_isnil(L, t)) {
        check_rc(L, pda_ctl_set_row_menu((uint16_t)id, NULL, 0), "row_menu");
        return;
    }
    luaL_checktype(L, t, LUA_TTABLE);
    lua_Integer n = luaL_len(L, t);
    luaL_argcheck(L, n >= 0 && n <= 1000, t, "too many items");
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)(n ? n : 1), 0);
    lua_setfield(L, rec, "menu_arr");
    lua_createtable(L, (int)n, 0);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, t, i);
        luaL_tolstring(L, -1, NULL);
        arr[i - 1] = lua_tostring(L, -1);
        lua_rawseti(L, -3, i); /* keep the string */
        lua_pop(L, 1);
    }
    lua_setfield(L, rec, "menu_strings");
    check_rc(L, pda_ctl_set_row_menu((uint16_t)id, arr, (int)n), "row_menu");
}

bool lpda_is_table(lua_State *L, int id)
{
    const char *k = kind_of(L, id);
    return k && !strcmp(k, "table");
}

/* pda.row_menu(id, {items}) or pda.row_menu(id, nil): a menu on holding a row (rev. 15). */
static int l_row_menu(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && (!strcmp(k, "list") || !strcmp(k, "table")), 1, "not a list or table");
    lua_settop(L, 2);
    record(L, id);
    set_row_menu(L, id, 2, 3);
    return 0;
}

/* ---- Revision 8: styles ---- */

static const struct {
    const char *kind, *name;
    int value;
} k_styles[] = {
    {"button", "default", PDA_STYLE_BUTTON_DEFAULT},
    {"button", "square", PDA_STYLE_BUTTON_SQUARE},
    {"button", "small", PDA_STYLE_BUTTON_SMALL},
    {"button", "icon", PDA_STYLE_BUTTON_ICON},
    {"push", "segment", PDA_STYLE_PUSH_SEGMENT},
    {"check", "radio", PDA_STYLE_CHECK_RADIO},
    {"check", "switch", PDA_STYLE_CHECK_SWITCH},
    {"repeat", "up", PDA_STYLE_REPEAT_UP},
    {"repeat", "down", PDA_STYLE_REPEAT_DOWN},
    {"repeat", "left", PDA_STYLE_REPEAT_LEFT},
    {"repeat", "right", PDA_STYLE_REPEAT_RIGHT},
    {"field", "boxed", PDA_STYLE_FIELD_BOXED},
    {"list", "columns", PDA_STYLE_LIST_COLUMNS},
    {"list", "checks", PDA_STYLE_LIST_CHECKS},
    {"label", "wrap", PDA_STYLE_LABEL_WRAP},
    {"label", "heading", PDA_STYLE_LABEL_HEADING},
    {"label", "reversed", PDA_STYLE_LABEL_REVERSED},
    {"slider", "vertical", PDA_STYLE_SLIDER_VERTICAL},
    {"slider", "ticks", PDA_STYLE_SLIDER_TICKS},
    {"slider", "value", PDA_STYLE_SLIDER_VALUE},
    {"progress", "segment", PDA_STYLE_PROGRESS_SEGMENT},
    {"progress", "chomp", PDA_STYLE_PROGRESS_CHOMP},
    /* revision 9 */
    {"label", "badge", PDA_STYLE_LABEL_BADGE},
    {"label", "divider", PDA_STYLE_LABEL_RULE},
    {"label", "dotted", PDA_STYLE_LABEL_RULE_DOTTED},
    {"label", "group", PDA_STYLE_LABEL_GROUP},
    {"label", "digits", PDA_STYLE_LABEL_DIGITS},
    {"field", "search", PDA_STYLE_FIELD_SEARCH},
    {"list", "details", PDA_STYLE_LIST_DETAILS},
    {"chart", "line", PDA_STYLE_CHART_LINE},
    {"chart", "bar", PDA_STYLE_CHART_BAR},
    {"chart", "spark", PDA_STYLE_CHART_SPARK},
    {"chart", "dots", PDA_STYLE_CHART_DOTS},
    {"keypad", "digits", PDA_STYLE_KEYPAD_DIGITS},
    {"keypad", "phone", PDA_STYLE_KEYPAD_PHONE},
    {"keypad", "hex", PDA_STYLE_KEYPAD_HEX},
    /* revision 10 */
    {"button", "hold", PDA_STYLE_BUTTON_HOLD},
    {"progress", "gauge", PDA_STYLE_PROGRESS_GAUGE},
    {"progress", "dots", PDA_STYLE_PROGRESS_DOTS},
    {"slider", "stars", PDA_STYLE_SLIDER_STARS},
    {"list", "grid", PDA_STYLE_LIST_GRID},
    {"list", "outline", PDA_STYLE_LIST_OUTLINE},
    {"field", "combo", PDA_STYLE_FIELD_COMBO},
    {"sketch", "sign", PDA_STYLE_SKETCH_SIGN},
    {"pane", "frame", PDA_STYLE_PANE_FRAME},
    {"textview", "frame", PDA_STYLE_TEXTVIEW_FRAME}, /* revision 22 */
    {"qr", "low", PDA_STYLE_QR_LOW},                  /* revision 23 */
    {"qr", "quartile", PDA_STYLE_QR_QUARTILE},
    {"qr", "high", PDA_STYLE_QR_HIGH},
    {"picture", "plain", PDA_STYLE_PICTURE_PLAIN}, /* revision 24 */
    {"picture", "frame", PDA_STYLE_PICTURE_FRAME},
    /* revision 13 */
    {"label", "middle", PDA_STYLE_LABEL_MIDDLE},
    {"list", "icons", PDA_STYLE_LIST_ICONS},
    {"list", "reorder", PDA_STYLE_LIST_REORDER},
    {"popup", "button", PDA_STYLE_POPUP_BUTTON},
    {"field", "suggest", PDA_STYLE_FIELD_SUGGEST},
    {"field", "view", PDA_STYLE_FIELD_VIEW},
    {"stepper", "inline", PDA_STYLE_STEPPER_INLINE},
    {"stepper", "wheel", PDA_STYLE_STEPPER_WHEEL},
    {"stepper", "pages", PDA_STYLE_STEPPER_PAGES},
    {"progress", "meter", PDA_STYLE_PROGRESS_METER},
    {"progress", "busy", PDA_STYLE_PROGRESS_BUSY},
    {"slider", "hearts", PDA_STYLE_SLIDER_HEARTS},
    {"slider", "dots", PDA_STYLE_SLIDER_ROUND},
    {"tabs", "segment", PDA_STYLE_TABS_SEGMENT},
    {"tabs", "bottom", PDA_STYLE_TABS_BOTTOM},
    {"scroll", "arrows", PDA_STYLE_SCROLL_ARROWS},
    /* revision 25 */
    {"list", "multi", PDA_STYLE_LIST_MULTI},
    {"list", "tree", PDA_STYLE_LIST_OUTLINE | PDA_STYLE_LIST_ICONS},
    {"tabs", "path", PDA_STYLE_TABS_PATH},
    /* revision 26 */
    {"duration", "seconds", PDA_STYLE_DURATION_SECONDS},
    {"countdown", "up", PDA_STYLE_COUNTDOWN_UP},
    {"countdown", "digits", PDA_STYLE_COUNTDOWN_DIGITS},
    {"month", "week", PDA_STYLE_MONTH_WEEK},
    /* revision 27 */
    {"split", "one", PDA_STYLE_SPLIT_ONE},
    {"split", "both", PDA_STYLE_SPLIT_BOTH},
};

/* The system icons' names, in PDA_ICON_* order. */
static const char *const k_icons[] = {
    "alarm", "battery", "lock",   "star",  "mail", "warning", "signal", "wifi",
    "info",  "check",   "cross",  "heart", "home", "search",  "gear",   "calendar",
    "clock", "note",    "person", "trash", "plus", "minus",   "folder", "flag",
    "bulb",  "plug",    "thermometer", "blinds", "play", "fan", "door",   "power", /* rev 67 */
};

/* An icon given as a name or a number (at idx); -1 if it is neither. */
static int icon_arg(lua_State *L, int idx)
{
    if (lua_type(L, idx) == LUA_TNUMBER) {
        return (int)lua_tointeger(L, idx);
    }
    const char *s = lua_tostring(L, idx);
    for (int i = 0; s && i < (int)(sizeof(k_icons) / sizeof(k_icons[0])); i++) {
        if (!strcmp(s, k_icons[i])) {
            return i;
        }
    }
    return -1;
}

/* A chart's values from the Lua array at idx (numbers, at most 1024). */
static int chart_values(lua_State *L, int id, int idx)
{
    luaL_checktype(L, idx, LUA_TTABLE);
    lua_Integer n = luaL_len(L, idx);
    if (n > 1024) {
        return luaL_error(L, "chart: at most 1024 values");
    }
    int16_t *v = lua_newuserdatauv(L, sizeof(int16_t) * (size_t)(n ? n : 1), 0);
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, idx, i);
        lua_Integer x = luaL_checkinteger(L, -1);
        v[i - 1] = (int16_t)(x < -32768 ? -32768 : x > 32767 ? 32767 : x);
        lua_pop(L, 1);
    }
    int rc = pda_ctl_set_data((uint16_t)id, v, (int)n); /* copied */
    lua_pop(L, 1);
    return rc;
}

/* The spec's `style`: words for the kind ("radio"; "wrap reversed" for the kinds whose
 * styles combine; "classic" is 0), or a number. -1 if there is none. */
static int opt_style(lua_State *L, const char *kind)
{
    lua_getfield(L, 1, "style");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    if (lua_type(L, -1) == LUA_TNUMBER) {
        int v = check_int(L, -1);
        lua_pop(L, 1);
        return v;
    }
    const char *s = luaL_checkstring(L, -1);
    bool bits = !strcmp(kind, "label") || !strcmp(kind, "list") || !strcmp(kind, "slider");
    /* (a label takes one shape: "dotted divider" is the same as "dotted") */
    int style = 0, words = 0;
    while (*s) {
        size_t n = strcspn(s, " ,");
        if (n) {
            int v = -1;
            for (size_t i = 0; i < sizeof(k_styles) / sizeof(k_styles[0]); i++) {
                if (!strcmp(k_styles[i].kind, kind) && strlen(k_styles[i].name) == n &&
                    !strncmp(k_styles[i].name, s, n)) {
                    v = k_styles[i].value;
                }
            }
            if (v < 0 && !(n == 7 && !strncmp(s, "classic", 7))) {
                return luaL_error(L, "%s: unknown style '%s'", kind, s);
            }
            style |= v < 0 ? 0 : v;
            words++;
        }
        s += n;
        s += *s ? 1 : 0;
    }
    if (words > 1 && !bits) {
        return luaL_error(L, "%s: one style only", kind);
    }
    lua_pop(L, 1);
    return style;
}

/* Sets the style on a new control; on failure the control goes and the error is raised. */
static void new_style(lua_State *L, int id, int style)
{
    if (style >= 0) {
        int rs = pda_ctl_set_style((uint16_t)id, style);
        if (rs < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            check_rc(L, rs, "style");
        }
    }
}

/* An icon button's or an image's picture from the spec: bits, width, height. The record
 * at `rec` keeps the string. Returns an error message, or NULL. */
static const char *spec_bits(lua_State *L, int id, int rec, int w, int h)
{
    size_t len = 0;
    lua_getfield(L, 1, "bits");
    const char *bits = lua_isnil(L, -1) ? NULL : luaL_checklstring(L, -1, &len);
    int bw = field_int(L, 1, "width", w), bh = field_int(L, 1, "height", h);
    const char *err = NULL;
    if (bits) {
        lua_pushvalue(L, -1);
        lua_setfield(L, rec, "bits"); /* the record keeps the string alive */
        if (bw <= 0 || bh <= 0 || bw > 240 || bh > 240 || len < (size_t)((bw + 7) / 8 * bh)) {
            err = "bits too short for width x height";
        } else {
            pda_ctl_set_bitmap((uint16_t)id, bw, bh, (const uint8_t *)bits);
        }
    }
    lua_pop(L, 1);
    return err;
}

/* `pane = id` in a spec (revision 11): the control goes in that pane at x, y. */
static void in_pane(lua_State *L, int id, int pane, int x, int y)
{
    if (!pane) {
        return;
    }
    if (pda_ctl_set_pane((uint16_t)id, (uint16_t)pane, x, y) < 0) {
        pda_ctl_remove((uint16_t)id);
        forget(L, id);
        luaL_error(L, "pane %d: not a pane, or x/y out of range", pane);
    }
    record(L, id); /* so that removing the pane forgets it too */
    lua_pushinteger(L, pane);
    lua_setfield(L, -2, "pane");
    lua_pop(L, 1);
}

static int s_pane, s_pane_y; /* spec() to done(): the pane and the y in it */

static int add_control(lua_State *L, const char *kind)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    int id = field_int(L, 1, "id", 0);
    luaL_argcheck(L, id >= 1 && id <= 65535, 1, "id must be 1..65535");
    const char *text = field_str(L, 1, "text", "");
    int x = field_int(L, 1, "x", 0), y = field_int(L, 1, "y", 0);
    int pane = field_int(L, 1, "pane", 0), pane_y = y;
    if (pane) {
        y = 0; /* placed in the pane below: its height is not cut by the screen's */
    }
    pda_font_t font = PDA_FONT_STD;
    lua_getfield(L, 1, "font");
    font = opt_font(L, lua_gettop(L));
    lua_pop(L, 1);
    int style = opt_style(L, kind);
    int w = field_int(L, 1, "w", -1), h = field_int(L, 1, "h", -1);
    if (w < 0) {
        /* room for the frame, the check box (a switch is wider) or the popup arrow */
        int extra = !strcmp(kind, "label") ? 1 : !strcmp(kind, "check") ? 20 : 16;
        if (!strcmp(kind, "check") && style == PDA_STYLE_CHECK_SWITCH) {
            extra += 10;
        }
        w = pda_text_width(font, text) + extra;
    }
    if (h < 0) {
        h = pda_font_height(font) + (strcmp(kind, "label") ? 4 : 0);
    }
    unsigned flags = 0;
    const char *align = field_str(L, 1, "align", "left");
    if (!strcmp(align, "center")) {
        flags |= PDA_CTL_F_CENTER;
    } else if (!strcmp(align, "right")) {
        flags |= PDA_CTL_F_RIGHT;
    }
    if (!field_bool(L, 1, "frame", true)) {
        flags |= PDA_CTL_F_NOFRAME;
    }
    if (field_bool(L, 1, "multiline", false)) {
        flags |= PDA_CTL_F_MULTILINE;
    }
    if (field_bool(L, 1, "readonly", false)) {
        flags |= PDA_CTL_F_READONLY;
    }
    if (field_bool(L, 1, "password", false)) {
        flags |= PDA_CTL_F_PASSWORD;
    }
    if (field_bool(L, 1, "number", false)) {
        flags |= PDA_CTL_F_NUMBER;
    }
    if (field_bool(L, 1, "rich", false)) { /* revision 61 */
        flags |= PDA_CTL_F_RICH;
    }
    int rec = new_record(L, id, kind);
    int rc;
    if (!strcmp(kind, "field")) {
        int max = field_int(L, 1, "max", 100);
        luaL_argcheck(L, max >= 1 && max <= 8192, 1, "max must be 1..8192");
        char *buf = lua_newuserdatauv(L, (size_t)max + 1, 0);
        lua_setfield(L, rec, "buf");
        size_t len = strlen(text);
        if (len > (size_t)max) {
            len = (size_t)max;
        }
        memcpy(buf, text, len);
        buf[len] = '\0';
        rc = pda_ctl_field((uint16_t)id, x, y, w, h, buf, max + 1, flags);
    } else {
        static const char *const kinds[] = {"label", "button", "push", "check",
                                            "field", "list",   "popup"};
        int k = 0;
        while (strcmp(kinds[k], kind) != 0) {
            k++;
        }
        rc = pda_ctl_add((uint16_t)id, (pda_ctl_kind_t)k, x, y, w, h, text, flags);
    }
    if (rc < 0) {
        forget(L, id);
    }
    check_rc(L, rc, kind);
    in_pane(L, id, pane, x, pane_y);
    if (lua_getfield(L, 1, "font"), !lua_isnil(L, -1)) {
        pda_ctl_set_font((uint16_t)id, font);
    }
    lua_pop(L, 1);
    if (!strcmp(kind, "push") || !strcmp(kind, "check")) {
        pda_ctl_set_group((uint16_t)id, field_int(L, 1, "group", 0)); /* radios use it too */
    }
    new_style(L, id, style);
    if (!strcmp(kind, "button")) {
        const char *err = spec_bits(L, id, rec, 16, 16);
        if (err) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "button: %s", err);
        }
    }
    if (!strcmp(kind, "push") || !strcmp(kind, "check")) {
        pda_ctl_set_value((uint16_t)id, field_bool(L, 1, "on", false));
    }
    if (!strcmp(kind, "field")) { /* revision 25 */
        const char *hint = field_str(L, 1, "hint", NULL);
        if (hint) {
            pda_ctl_set_hint((uint16_t)id, hint);
        }
        pda_ctl_set_words((uint16_t)id, field_bool(L, 1, "words", true)); /* revision 34 */
        lua_getfield(L, 1, "check"); /* revision 60 */
        if (!lua_isnil(L, -1)) {
            set_check(L, id, lua_gettop(L));
        }
        lua_pop(L, 1);
    }
    if (!strcmp(kind, "list") || !strcmp(kind, "popup") || !strcmp(kind, "field")) {
        lua_getfield(L, 1, "items"); /* a field's: a combo field's choices (revision 10) */
        if (!lua_isnil(L, -1)) {
            set_items(L, id, lua_gettop(L), rec);
        }
        lua_pop(L, 1);
        int sel = field_int(L, 1, "sel", 0);
        if (sel > 0) {
            pda_ctl_set_value((uint16_t)id, sel - 1);
        }
    }
    if (!strcmp(kind, "list") || !strcmp(kind, "table")) {
        lua_getfield(L, 1, "row_menu"); /* revision 15 */
        if (!lua_isnil(L, -1)) {
            set_row_menu(L, id, lua_gettop(L), rec);
        }
        lua_pop(L, 1);
    }
    opt_tab(L, id);
    lua_pushinteger(L, id);
    return 1;
}

static int l_label(lua_State *L)
{
    return add_control(L, "label");
}
static int l_button(lua_State *L)
{
    return add_control(L, "button");
}
static int l_push(lua_State *L)
{
    return add_control(L, "push");
}
static int l_checkbox(lua_State *L)
{
    return add_control(L, "check");
}
static int l_field(lua_State *L)
{
    return add_control(L, "field");
}
static int l_list(lua_State *L)
{
    return add_control(L, "list");
}
static int l_popup(lua_State *L)
{
    return add_control(L, "popup");
}

/* ---- Revision 3 controls ---- */

static void opt_tab(lua_State *L, int id)
{
    int tabs = field_int(L, 1, "tabs", 0), tab = field_int(L, 1, "tab", 0);
    if (tabs == 0) { /* revision 58: `steps = id, step = n` says the same */
        tabs = field_int(L, 1, "steps", 0);
        tab = field_int(L, 1, "step", 0);
    }
    if (tabs == 0) { /* revision 59: `section = id` */
        tabs = field_int(L, 1, "section", 0);
        tab = tabs ? 1 : 0;
    }
    if (tabs > 0 && tab > 0) {
        check_rc(L, pda_ctl_set_tab((uint16_t)id, (uint16_t)tabs, tab - 1), "tab");
    }
    /* revision 27: `split = id, side = 1|2`, x and y from the side's corner */
    int split = field_int(L, 1, "split", 0);
    if (split > 0) {
        int side = field_int(L, 1, "side", 1);
        if (side < 1 || side > 2 ||
            pda_ctl_set_side((uint16_t)id, (uint16_t)split, side - 1, field_int(L, 1, "x", 0),
                             field_int(L, 1, "y", 0)) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            luaL_error(L, "split %d: not a split, or a bad side, x or y", split);
        }
    }
}

/* Common part: id, rect (with defaults), record. Leaves the record on the stack. */
static int spec(lua_State *L, const char *kind, int *id, int *x, int *y, int *w, int *h, int dw,
                int dh)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    *id = field_int(L, 1, "id", 0);
    luaL_argcheck(L, *id >= 1 && *id <= 65535, 1, "id must be 1..65535");
    *x = field_int(L, 1, "x", 0);
    *y = field_int(L, 1, "y", 0);
    s_pane = field_int(L, 1, "pane", 0);
    s_pane_y = *y;
    if (s_pane) {
        *y = 0; /* placed in the pane by done() */
    }
    *w = field_int(L, 1, "w", dw);
    *h = field_int(L, 1, "h", dh);
    return new_record(L, *id, kind);
}

static void done(lua_State *L, int id, int rc, const char *kind)
{
    if (rc < 0) {
        forget(L, id);
    }
    check_rc(L, rc, kind);
    int pane = s_pane;
    s_pane = 0;
    in_pane(L, id, pane, field_int(L, 1, "x", 0), s_pane_y);
    opt_tab(L, id);
    lua_pushinteger(L, id);
}

static int simple(lua_State *L, const char *kind, pda_ctl_kind_t k, int dw, int dh)
{
    int id, x, y, w, h;
    int style = opt_style(L, kind);
    if (k == PDA_CTL_PROGRESS && style == PDA_STYLE_PROGRESS_CHOMP) {
        dh = pda_font_height(PDA_FONT_STD) + 3; /* its characters need the font's height */
    }
    spec(L, kind, &id, &x, &y, &w, &h, dw, dh);
    const char *text = field_str(L, 1, "text", "");
    if (k == PDA_CTL_REPEAT && w == dw) {
        w = pda_text_width(PDA_FONT_STD, text) + 16;
    }
    unsigned flags = field_bool(L, 1, "none", false) ? PDA_CTL_F_NO_TIME : 0;
    if (k == PDA_CTL_COUNTDOWN) { /* revision 26: aligned like a label */
        const char *align = field_str(L, 1, "align", "left");
        flags |= !strcmp(align, "center") ? PDA_CTL_F_CENTER
                 : !strcmp(align, "right") ? PDA_CTL_F_RIGHT
                                           : 0;
    }
    int rc = pda_ctl_add((uint16_t)id, k, x, y, w, h, text, flags);
    if (rc >= 0 && (k == PDA_CTL_DURATION || k == PDA_CTL_COUNTDOWN)) {
        lua_getfield(L, 1, "font");
        if (!lua_isnil(L, -1)) {
            pda_ctl_set_font((uint16_t)id, opt_font(L, lua_gettop(L)));
        }
        lua_pop(L, 1);
    }
    if (rc >= 0 && (k == PDA_CTL_SLIDER || k == PDA_CTL_PROGRESS || k == PDA_CTL_STEPPER ||
                    k == PDA_CTL_SCROLL)) {
        int mn = field_int(L, 1, "min", 0),
            mx = field_int(L, 1, "max", k == PDA_CTL_SCROLL ? 0 : 100);
        int st = field_int(L, 1, k == PDA_CTL_SCROLL ? "page" : "step", 1);
        if (pda_ctl_set_range((uint16_t)id, mn, mx, st) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "%s: bad min, max or step", kind);
        }
        pda_ctl_set_value((uint16_t)id, field_int(L, 1, "value", mn));
    }
    if (rc >= 0 && k == PDA_CTL_DATE) {
        lua_getfield(L, 1, "year");
        bool given = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (given && pda_ctl_set_date((uint16_t)id, field_int(L, 1, "year", 2026),
                                      field_int(L, 1, "month", 1), field_int(L, 1, "day", 1)) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "datepicker: bad date");
        }
    }
    if (rc >= 0 && k == PDA_CTL_DATE_RANGE) { /* revision 62: first, last (YYYYMMDD), max */
        lua_getfield(L, 1, "first");
        bool given = !lua_isnil(L, -1);
        lua_pop(L, 1);
        int first = field_ymd(L, 1, "first", 0);
        int last = field_ymd(L, 1, "last", first), max = field_int(L, 1, "max", 0);
        if (!given) {
            pda_ctl_get_date_range((uint16_t)id, &first, &last);
            last = first;
        }
        if (pda_ctl_set_date_range((uint16_t)id, first, last, max) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "daterange: bad first, last or max (dates as YYYYMMDD)");
        }
    }
    if (rc >= 0 && k == PDA_CTL_TIME) {
        lua_getfield(L, 1, "minutes");
        if (!lua_isnil(L, -1)) {
            pda_ctl_set_value((uint16_t)id, check_int(L, -1));
        }
        lua_pop(L, 1);
    }
    if (rc >= 0 && k == PDA_CTL_TABS) {
        lua_getfield(L, 1, "items");
        if (!lua_isnil(L, -1)) {
            set_items(L, id, lua_gettop(L), lua_gettop(L) - 1);
        }
        lua_pop(L, 1);
        int sel = field_int(L, 1, "sel", 1);
        pda_ctl_set_value((uint16_t)id, sel - 1);
    }
    if (rc >= 0 && k == PDA_CTL_CHART) {
        int mn = field_int(L, 1, "min", 0), mx = field_int(L, 1, "max", 0);
        if (mn > mx || pda_ctl_set_range((uint16_t)id, mn, mx, 1) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "chart: bad min or max");
        }
        lua_getfield(L, 1, "values");
        if (!lua_isnil(L, -1)) {
            check_rc(L, chart_values(L, id, lua_gettop(L)), "chart");
        }
        lua_pop(L, 1);
    }
    if (rc >= 0 && k == PDA_CTL_ICON) {
        lua_getfield(L, 1, "icon");
        int n = lua_isnil(L, -1) ? 0 : icon_arg(L, -1);
        lua_pop(L, 1);
        if (pda_ctl_set_value((uint16_t)id, n) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "icon: unknown icon");
        }
    }
    if (rc >= 0 && k == PDA_CTL_MONTH) {
        lua_getfield(L, 1, "year");
        bool given = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (given && pda_ctl_set_date((uint16_t)id, field_int(L, 1, "year", 2026),
                                      field_int(L, 1, "month", 1), field_int(L, 1, "day", 1)) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "month: bad date");
        }
    }
    if (rc >= 0 && k == PDA_CTL_BITMAP) {
        const char *err = spec_bits(L, id, lua_gettop(L), w, h);
        if (err) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "image: %s", err);
        }
    }
    if (rc >= 0) {
        new_style(L, id, style);
    }
    if (rc >= 0 && (k == PDA_CTL_DURATION || k == PDA_CTL_COUNTDOWN)) {
        /* after the style: a duration without seconds rounds to whole minutes */
        lua_getfield(L, 1, "secs");
        int secs = lua_isnil(L, -1) ? 0 : check_secs(L, -1);
        lua_pop(L, 1);
        if (pda_ctl_set_value((uint16_t)id, secs) < 0) {
            pda_ctl_remove((uint16_t)id);
            forget(L, id);
            return luaL_error(L, "%s: secs must be 0..%d", kind, PDA_DURATION_MAX);
        }
    }
    if (rc >= 0 && k == PDA_CTL_COUNTDOWN && field_bool(L, 1, "run", false)) {
        pda_ctl_set_running((uint16_t)id, true);
    }
    done(L, id, rc, kind);
    return 1;
}

static int l_repeat(lua_State *L)
{
    return simple(L, "repeat", PDA_CTL_REPEAT, -1, 16);
}
static int l_scrollbar(lua_State *L)
{
    return simple(L, "scroll", PDA_CTL_SCROLL, 7, 100);
}
static int l_datepicker(lua_State *L)
{
    return simple(L, "date", PDA_CTL_DATE, 80, 16);
}
static int l_timepicker(lua_State *L)
{
    return simple(L, "time", PDA_CTL_TIME, 70, 16);
}
static int l_duration(lua_State *L) /* revision 26 */
{
    return simple(L, "duration", PDA_CTL_DURATION, 90, 16);
}
static int l_countdown(lua_State *L)
{
    return simple(L, "countdown", PDA_CTL_COUNTDOWN, 90, pda_font_height(PDA_FONT_STD));
}

/* pda.run(id, on): starts or stops a countdown. pda.running(id) -> true/false. */
static int l_run(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_set_running((uint16_t)id, lua_isnone(L, 2) || lua_toboolean(L, 2)),
             "run");
    return 0;
}
static int l_running(lua_State *L)
{
    int v = pda_ctl_get_running((uint16_t)check_int(L, 1));
    check_rc(L, v, "running");
    lua_pushboolean(L, v == 1);
    return 1;
}

/* pda.prompt_duration(title, secs, seconds) -> the seconds chosen, or nil. */
static int l_prompt_duration(lua_State *L)
{
    const char *title = luaL_optstring(L, 1, NULL);
    lua_Integer v = luaL_optinteger(L, 2, 0);
    int32_t secs = (int32_t)(v < 0 ? 0 : v > PDA_DURATION_MAX ? PDA_DURATION_MAX : v);
    lua_rt_watchdog_pause();
    int r = pda_prompt_duration(title, &secs, lua_toboolean(L, 3));
    lua_rt_watchdog_resume();
    if (r == 1) {
        lua_pushinteger(L, secs);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

/* ---- Network (revision 29) ---- */

static const char *net_error_name(int e)
{
    static const char *const names[] = {
        "offline",   "dns",          "connect", "timeout",  "tls",     "cert",      "cert_name",
        "cert_date", "cert_changed", "closed",  "protocol", "too_big", "redirects", "nomem"};
    int i = PDA_NET_E_OFFLINE - e;
    if (i >= 0 && i < (int)(sizeof(names) / sizeof(names[0]))) {
        return names[i];
    }
    switch (e) {
    case PDA_E_DENIED:
        return "denied";
    case PDA_E_LIMIT:
        return "limit";
    case PDA_E_NOMEM:
        return "nomem";
    default:
        return "invalid";
    }
}

/* nil and the error's name, for a failed call. */
static int net_fail(lua_State *L, int e)
{
    lua_pushnil(L);
    lua_pushstring(L, net_error_name(e));
    return 2;
}

static bool opt_bool(lua_State *L, int t, const char *k, bool def)
{
    lua_getfield(L, t, k);
    bool v = lua_isnil(L, -1) ? def : lua_toboolean(L, -1);
    lua_pop(L, 1);
    return v;
}

/* pda.fetch(url | {url=, method=, headers=, body=, max=, redirects=, cookies=, raw=})
 * -> id, or nil and why. The answer comes to fetched(id, answer). */
static int l_fetch(lua_State *L)
{
    pda_http_request_t r;
    memset(&r, 0, sizeof(r));
    char headers[PDA_HTTP_HEADERS_MAX + 1];
    if (lua_type(L, 1) == LUA_TSTRING) {
        r.url = lua_tostring(L, 1);
    } else {
        luaL_checktype(L, 1, LUA_TTABLE);
        lua_getfield(L, 1, "url");
        r.url = luaL_checkstring(L, -1);
        lua_getfield(L, 1, "method");
        r.method = luaL_optstring(L, -1, NULL);
        size_t blen = 0;
        lua_getfield(L, 1, "body");
        r.body = luaL_optlstring(L, -1, NULL, &blen);
        luaL_argcheck(L, blen <= PDA_HTTP_SEND_MAX, 1, "body too long");
        r.body_len = (int32_t)blen;
        lua_getfield(L, 1, "max");
        lua_Integer max = luaL_optinteger(L, -1, 0);
        luaL_argcheck(L, max >= 0 && max <= PDA_HTTP_BODY_MAX, 1, "max out of range");
        r.max_bytes = (int32_t)max;
        lua_getfield(L, 1, "headers");
        if (lua_type(L, -1) == LUA_TSTRING) {
            r.headers = lua_tostring(L, -1);
        } else if (lua_istable(L, -1)) {
            int o = 0;
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                luaL_argcheck(L, lua_type(L, -2) == LUA_TSTRING && lua_isstring(L, -1), 1,
                              "headers: names and values must be strings");
                int n = snprintf(headers + o, sizeof(headers) - (size_t)o, "%s: %s\n",
                                 lua_tostring(L, -2), lua_tostring(L, -1));
                luaL_argcheck(L, n > 0 && o + n < (int)sizeof(headers), 1, "headers too long");
                o += n;
                lua_pop(L, 1);
            }
            headers[o] = '\0';
            r.headers = headers;
        }
        r.flags = (opt_bool(L, 1, "redirects", true) ? 0 : PDA_HTTP_F_NO_REDIRECT) |
                  (opt_bool(L, 1, "cookies", true) ? 0 : PDA_HTTP_F_NO_COOKIES) |
                  (opt_bool(L, 1, "raw", false) ? PDA_HTTP_F_RAW : 0);
    }
    lua_rt_watchdog_pause(); /* the first time, the user is asked */
    int id = pda_http_request(&r);
    lua_rt_watchdog_resume();
    if (id < 0) {
        return net_fail(L, id);
    }
    lua_pushinteger(L, id);
    return 1;
}

int lpda_push_net(lua_State *L, const pda_event_t *e)
{
    if (e->key != PDA_NET_DONE) {
        static const char *const what[] = {"?", "done", "open", "data", "sent", "closed", "progress"};
        lua_pushstring(L, e->key < 7 ? what[e->key] : "?");
        if (e->key == PDA_NET_PROGRESS) { /* net(id, "progress", percent or nil) */
            if (e->value >= 0) {
                lua_pushinteger(L, e->value);
            } else {
                lua_pushnil(L);
            }
        } else if (e->value < 0) {
            lua_pushstring(L, net_error_name(e->value));
        } else {
            lua_pushnil(L);
        }
        return 2;
    }
    pda_http_answer_t a;
    lua_createtable(L, 0, 6);
    if (pda_http_answer(e->id, &a) < 0) {
        lua_pushstring(L, "closed");
        lua_setfield(L, -2, "error");
        return 1;
    }
    lua_pushinteger(L, a.status);
    lua_setfield(L, -2, "status");
    if (a.error) {
        lua_pushstring(L, net_error_name(a.error));
        lua_setfield(L, -2, "error");
    }
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)a.length);
    luaL_pushresultsize(&b, (size_t)pda_http_body(e->id, 0, p, a.length));
    lua_setfield(L, -2, "body");
    lua_pushstring(L, a.type);
    lua_setfield(L, -2, "type");
    char url[PDA_URL_MAX];
    pda_http_url(e->id, url, sizeof(url));
    lua_pushstring(L, url);
    lua_setfield(L, -2, "url");
    lua_newtable(L); /* headers, names in lower case; repeated ones joined with ", " */
    for (const char *l = appnet_answer_headers(e->id); *l;) {
        const char *colon = strchr(l, ':'), *end = strchr(l, '\n');
        if (!colon || !end || colon > end) {
            break;
        }
        char name[64];
        int nn = (int)(colon - l) < 63 ? (int)(colon - l) : 63;
        for (int i = 0; i < nn; i++) {
            name[i] = (char)(l[i] >= 'A' && l[i] <= 'Z' ? l[i] + 32 : l[i]);
        }
        name[nn] = '\0';
        const char *v = colon + (colon[1] == ' ' ? 2 : 1);
        lua_getfield(L, -1, name);
        if (lua_isstring(L, -1)) {
            lua_pushstring(L, ", ");
            lua_pushlstring(L, v, (size_t)(end - v));
            lua_concat(L, 3);
        } else {
            lua_pop(L, 1);
            lua_pushlstring(L, v, (size_t)(end - v));
        }
        lua_setfield(L, -2, name);
        l = end + 1;
    }
    lua_setfield(L, -2, "headers");
    return 1;
}

/* pda.cancel(id): a request or connection, stopped and forgotten. */
static int l_cancel(lua_State *L)
{
    int id = (int)luaL_checkinteger(L, 1);
    pda_http_close(id);
    pda_net_close(id);
    return 0;
}

static int l_clear_cookies(lua_State *L)
{
    pda_http_clear_cookies();
    return 0;
}

/* pda.connect(host, port, {tls=, tofu=}) -> id, or nil and why. News comes to
 * net(id, what, error). */
static int l_connect(lua_State *L)
{
    const char *host = luaL_checkstring(L, 1);
    lua_Integer port = luaL_checkinteger(L, 2);
    luaL_argcheck(L, port >= 1 && port <= 65535, 2, "port out of range");
    uint32_t flags = 0;
    if (lua_istable(L, 3)) {
        bool tofu = opt_bool(L, 3, "tofu", false);
        flags = (opt_bool(L, 3, "tls", tofu) ? PDA_NET_F_TLS : 0) | (tofu ? PDA_NET_F_TOFU : 0);
    }
    lua_rt_watchdog_pause();
    int id = pda_net_open(host, (uint16_t)port, flags);
    lua_rt_watchdog_resume();
    if (id < 0) {
        return net_fail(L, id);
    }
    lua_pushinteger(L, id);
    return 1;
}

/* pda.send(id, text) -> bytes taken, or nil and why */
static int l_send(lua_State *L)
{
    int id = (int)luaL_checkinteger(L, 1);
    size_t n;
    const char *s = luaL_checklstring(L, 2, &n);
    int r = pda_net_write(id, s, n > 0x7FFFFFFF ? 0x7FFFFFFF : (int)n);
    if (r < 0) {
        return net_fail(L, r);
    }
    lua_pushinteger(L, r);
    return 1;
}

/* pda.receive(id[, max]) -> what arrived ("" if nothing yet), or nil and "closed" */
static int l_receive(lua_State *L)
{
    int id = (int)luaL_checkinteger(L, 1);
    lua_Integer max = luaL_optinteger(L, 2, 65536);
    luaL_argcheck(L, max >= 1 && max <= 1048576, 2, "max out of range");
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)max);
    int n = pda_net_read(id, p, (int)max);
    if (n < 0) {
        luaL_pushresultsize(&b, 0);
        return net_fail(L, n);
    }
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

static int l_forget_cert(lua_State *L)
{
    const char *host = luaL_checkstring(L, 1);
    lua_Integer port = luaL_checkinteger(L, 2);
    luaL_argcheck(L, port >= 1 && port <= 65535, 2, "port out of range");
    lua_pushboolean(L, pda_net_forget_cert(host, (uint16_t)port) == 0);
    return 1;
}

/* pda.save_document(kind, title, text [, ext]) -> the file name, or nil and a message
 * (revision 30). kind "book": the card's PDA/books/ for Reader; ext ".md" (default) or
 * ".txt". */
static int l_save_document(lua_State *L)
{
    static const char *const kinds[] = {"book", NULL};
    int kind = luaL_checkoption(L, 1, NULL, kinds) + PDA_DOC_BOOK;
    const char *title = luaL_checkstring(L, 2);
    size_t len;
    const char *text = luaL_checklstring(L, 3, &len);
    const char *ext = luaL_optstring(L, 4, ".md");
    luaL_argcheck(L, len <= PDA_DOC_MAX, 3, "too long (at most 1 MB)");
    luaL_argcheck(L, !strcmp(ext, ".md") || !strcmp(ext, ".txt"), 4, "\".md\" or \".txt\"");
    char saved[PDA_DOC_TITLE_MAX + 16];
    int rc = pda_save_document(kind, title, ext, text, (int)len, saved, sizeof(saved));
    if (rc < 0) {
        if (rc == PDA_E_NOENT) {
            luaL_pushfail(L);
            lua_pushstring(L, "no card");
            return 2;
        }
        return fail_code(L, rc);
    }
    lua_pushstring(L, saved);
    return 1;
}

/* ---- Reading the card's documents (revision 32) ---- */

static int doc_kind(lua_State *L, int arg)
{
    static const char *const kinds[] = {"book", "map", "track", "music", "podcast", "audiobook", NULL};
    return luaL_checkoption(L, arg, NULL, kinds) + PDA_DOC_BOOK;
}

static int doc_fail(lua_State *L, int rc)
{
    luaL_pushfail(L);
    lua_pushstring(L, rc == PDA_E_DENIED  ? "not allowed"
                      : rc == PDA_E_NOENT ? "not found"
                                          : "the file can't be read");
    return 2;
}

/* pda.documents(kind) -> {name...} (kind "book", "map" or "track"), or nil + message */
static int l_documents(lua_State *L)
{
    int kind = doc_kind(L, 1);
    char name[128];
    lua_newtable(L);
    for (int i = 0;; i++) {
        int rc = pda_doc_list(kind, i, name, sizeof(name));
        if (rc < 0) {
            return doc_fail(L, rc);
        }
        if (rc == 0) {
            return 1;
        }
        lua_pushstring(L, name);
        lua_rawseti(L, -2, i + 1);
    }
}

/* pda.document_size(kind, name) -> bytes, or nil + message */
static int l_document_size(lua_State *L)
{
    int n = pda_doc_size(doc_kind(L, 1), luaL_checkstring(L, 2));
    if (n < 0) {
        return doc_fail(L, n);
    }
    lua_pushinteger(L, n);
    return 1;
}

/* Reads `len` bytes (default: to the end, at most 1 MB) from `offset` (from 0). */
static int read_part(lua_State *L, int kind, const char *name, int arg)
{
    lua_Integer off = luaL_optinteger(L, arg, 0);
    luaL_argcheck(L, off >= 0 && off <= 0x7FFFFFFF, arg, "offset out of range");
    int size = kind ? pda_doc_size(kind, name) : pda_file_size(name);
    if (size < 0) {
        return kind ? doc_fail(L, size) : fail_code(L, size);
    }
    lua_Integer left = off < size ? size - off : 0;
    lua_Integer len = luaL_optinteger(L, arg + 1, left < 1024 * 1024 ? left : 1024 * 1024);
    luaL_argcheck(L, len >= 0 && len <= 1024 * 1024, arg + 1, "length out of range (1 MB)");
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)len + 1);
    int n = kind ? pda_doc_read(kind, name, (uint32_t)off, p, (int)len)
                 : pda_file_read_at(name, (uint32_t)off, p, (int)len);
    if (n < 0) {
        return kind ? doc_fail(L, n) : fail_code(L, n);
    }
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

/* pda.read_document(kind, name [, offset [, length]]) -> bytes, or nil + message */
static int l_read_document(lua_State *L)
{
    int kind = doc_kind(L, 1);
    return read_part(L, kind, luaL_checkstring(L, 2), 3);
}

/* ---- The apps' records (revision 31) ---- */

static int rec_kind(lua_State *L, int arg)
{
    static const char *const kinds[] = {"event", "contact", "todo", "expense", NULL};
    return luaL_checkoption(L, arg, NULL, kinds) + PDA_REC_EVENT;
}

static int rec_fail(lua_State *L, int rc)
{
    const char *m = rc == PDA_E_DENIED   ? "not allowed"
                    : rc == PDA_E_FORMAT ? "the file can't be read"
                    : rc == PDA_E_NOENT  ? "not found"
                                         : NULL;
    if (!m) {
        return fail_code(L, rc);
    }
    luaL_pushfail(L);
    lua_pushstring(L, m);
    return 2;
}

/* pda.records(kind) -> {{id=, changed=, sum=, private=, locked=}...}, or nil + message */
static int l_records(lua_State *L)
{
    int kind = rec_kind(L, 1);
    int n = pda_records(kind, NULL, 0);
    if (n < 0) {
        return rec_fail(L, n);
    }
    pda_rec_info_t *r = lua_newuserdatauv(L, sizeof(*r) * (size_t)(n ? n : 1), 0);
    n = pda_records(kind, r, n);
    if (n < 0) {
        return rec_fail(L, n);
    }
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 5);
        lua_pushstring(L, r[i].id);
        lua_setfield(L, -2, "id");
        lua_pushinteger(L, (lua_Integer)r[i].changed);
        lua_setfield(L, -2, "changed");
        lua_pushinteger(L, (lua_Integer)r[i].sum);
        lua_setfield(L, -2, "sum");
        lua_pushboolean(L, r[i].flags & PDA_REC_F_PRIVATE);
        lua_setfield(L, -2, "private");
        lua_pushboolean(L, r[i].flags & PDA_REC_F_LOCKED);
        lua_setfield(L, -2, "locked");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.record(kind, id) -> text, or nil + message */
static int l_record(lua_State *L)
{
    int kind = rec_kind(L, 1);
    const char *id = luaL_checkstring(L, 2);
    int cap = 4096;
    for (;;) {
        char *buf = lua_newuserdatauv(L, (size_t)cap, 0);
        int rc = pda_record_get(kind, id, buf, cap);
        if (rc >= 0) {
            lua_pushlstring(L, buf, (size_t)rc);
            return 1;
        }
        if (rc != PDA_E_LIMIT || cap >= 256 * 1024) {
            return rec_fail(L, rc);
        }
        lua_pop(L, 1);
        cap *= 4;
    }
}

/* pda.put_record(kind, text) -> its id, or nil + message */
static int l_put_record(lua_State *L)
{
    int kind = rec_kind(L, 1);
    size_t len;
    const char *text = luaL_checklstring(L, 2, &len);
    char id[PDA_REC_ID_MAX];
    int rc = pda_record_put(kind, text, (int)len, id, sizeof(id));
    if (rc < 0) {
        return rec_fail(L, rc);
    }
    lua_pushstring(L, id);
    return 1;
}

/* pda.read_records(kind, [first]) -> the texts of every record from number `first` (1 by
 * default) on, in pda.records' order ("" for a locked one), or nil + message (revision 63) */
static int l_read_records(lua_State *L)
{
    int kind = rec_kind(L, 1);
    int first = (int)luaL_optinteger(L, 2, 1) - 1;
    luaL_argcheck(L, first >= 0, 2, "from 1");
    int cap = 64 * 1024;
    char *buf = lua_newuserdatauv(L, (size_t)cap, 0);
    lua_newtable(L);
    int n = 0;
    for (;;) {
        int rc = pda_records_read(kind, first + n, buf, cap);
        if (rc < 0) {
            return rec_fail(L, rc);
        }
        if (rc == 0) {
            break;
        }
        const char *p = buf;
        for (int i = 0; i < rc; i++) {
            size_t len = strlen(p);
            lua_pushlstring(L, p, len);
            lua_rawseti(L, -2, ++n);
            p += len + 1;
        }
    }
    return 1;
}

/* pda.delete_record(kind, id) -> true, or nil + message */
static int l_delete_record(lua_State *L)
{
    int kind = rec_kind(L, 1);
    int rc = pda_record_delete(kind, luaL_checkstring(L, 2));
    if (rc < 0) {
        return rec_fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.get_focus() -> the control with the keyboard focus, or nil (revision 28). */
static int l_get_focus(lua_State *L)
{
    int id = pda_ctl_get_focus();
    if (id > 0) {
        lua_pushinteger(L, id);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

/* revision 27: by default the app area under the title */
static int l_split(lua_State *L)
{
    pda_screen_t sc;
    pda_screen(&sc);
    lua_getfield(L, 1, "y");
    int y = lua_isnil(L, -1) ? 0 : (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    return simple(L, "split", PDA_CTL_SPLIT, sc.width, sc.height - y);
}

/* pda.side_size(id, side) -> w, h */
static int l_side_size(lua_State *L)
{
    int w = 0, h = 0;
    check_rc(L, pda_ctl_get_side((uint16_t)check_int(L, 1), check_int(L, 2) - 1, &w, &h),
             "side_size");
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
}

static int l_slider(lua_State *L)
{
    return simple(L, "slider", PDA_CTL_SLIDER, 120, 15);
}
static int l_progress(lua_State *L)
{
    return simple(L, "progress", PDA_CTL_PROGRESS, 120, 10);
}
static int l_stepper(lua_State *L)
{
    return simple(L, "stepper", PDA_CTL_STEPPER, 50, 18);
}
static int l_tabs(lua_State *L)
{
    return simple(L, "tabs", PDA_CTL_TABS, 228, 18);
}
static int l_image(lua_State *L)
{
    return simple(L, "image", PDA_CTL_BITMAP, 32, 32);
}
static void sketch_size(lua_State *L, int id, int *w, int *h);

/* Revision 10: an ink pad, a toolbar, swatches. */
/* Revision 11: a scroll pane. */
static int l_pane(lua_State *L)
{
    return simple(L, "pane", PDA_CTL_PANE, 232, 180);
}

/* Revision 22: pda.textview{id, x, y, w, h, text = "markup", style = "frame"}. */
static int l_textview(lua_State *L)
{
    simple(L, "textview", PDA_CTL_TEXTVIEW, 232, 180);
    int id = (int)lua_tointeger(L, -1);
    int rc = pda_ctl_set_long_text((uint16_t)id, field_str(L, 1, "text", ""));
    if (rc < 0) {
        pda_ctl_remove((uint16_t)id);
        forget(L, id);
        return luaL_error(L, "textview: out of memory");
    }
    return 1;
}

/* Revision 23: pda.qr{id, x, y, w, h, text = "...", style = "low|quartile|high"}. The text is
 * any bytes (a Lua string, zeros too: revision 70's pda_ctl_set_qr_bytes). */
static int l_qr(lua_State *L)
{
    simple(L, "qr", PDA_CTL_QR, 120, 120);
    int id = (int)lua_tointeger(L, -1);
    lua_getfield(L, 1, "text");
    size_t n = 0;
    const char *text = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : "";
    int rc = pda_ctl_set_qr_bytes((uint16_t)id, text, (int)n);
    lua_pop(L, 1);
    if (rc < 0) {
        pda_ctl_remove((uint16_t)id);
        forget(L, id);
        return luaL_error(L, "qr: out of memory");
    }
    return 1;
}

/* Revision 24: pda.picture{id, x, y, w, h, file = "name" or "pkg:path", style = "plain
 * frame"}. A picture that cannot be shown says why in its place. */
static int l_picture(lua_State *L)
{
    simple(L, "picture", PDA_CTL_PICTURE, 120, 120);
    int id = (int)lua_tointeger(L, -1);
    const char *file = field_str(L, 1, "file", "");
    if (*file) {
        pda_ctl_set_picture((uint16_t)id, file);
    }
    return 1;
}

/* pda.picture_size(name) -> w, h; or nil and a message */
static int l_picture_size(lua_State *L)
{
    int w, h;
    int rc = pda_picture_size(luaL_checkstring(L, 1), &w, &h);
    if (rc < 0) {
        lua_pushnil(L);
        lua_pushstring(L, rc == PDA_E_NOENT    ? "not found"
                          : rc == PDA_E_FORMAT ? "not a PNG or JPEG picture"
                          : rc == PDA_E_INVAL  ? "bad name"
                                               : "cannot read");
        return 2;
    }
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
}

/* pda.pick_symbol() -> the character tapped, or nil */
static int l_pick_symbol(lua_State *L)
{
    lua_rt_watchdog_pause();
    int c = pda_pick_symbol();
    lua_rt_watchdog_resume();
    if (c <= 0) {
        lua_pushnil(L);
    } else {
        char t[2] = {(char)c, 0};
        lua_pushstring(L, t);
    }
    return 1;
}

/* pda.find(id, text, [dir]) -> number, count (nil if none) */
static int l_find(lua_State *L)
{
    int id = check_int(L, 1);
    const char *t = luaL_checkstring(L, 2);
    int dir = (int)luaL_optinteger(L, 3, 0);
    int count = 0;
    int r = pda_ctl_find((uint16_t)id, t, dir, &count);
    if (r == PDA_E_INVAL) {
        return luaL_argerror(L, 1, "not a text view or field");
    }
    if (r == 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, r);
    }
    lua_pushinteger(L, count);
    return 2;
}

/* pda.find_nth(id, text, n) -> n, or nil if there are fewer matches (revision 76) */
static int l_find_nth(lua_State *L)
{
    int id = check_int(L, 1);
    const char *t = luaL_checkstring(L, 2);
    int n = check_int(L, 3);
    int r = pda_ctl_find_nth((uint16_t)id, t, n);
    if (r == PDA_E_INVAL) {
        return luaL_argerror(L, 1, "not a text view");
    }
    if (r <= 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, r);
    }
    return 1;
}

/* pda.find_bar(id) -> the match shown when it closed (nil: none) */
static int l_find_bar(lua_State *L)
{
    int id = check_int(L, 1);
    lua_rt_watchdog_pause();
    int r = pda_find_bar((uint16_t)id);
    lua_rt_watchdog_resume();
    if (r == PDA_E_INVAL) {
        return luaL_argerror(L, 1, "not a text view or field");
    }
    if (r <= 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, r);
    }
    return 1;
}

static int l_sketch(lua_State *L)
{
    simple(L, "sketch", PDA_CTL_SKETCH, 224, 80);
    int id = (int)lua_tointeger(L, -1);
    record(L, id); /* its ink's size: the inside of its frame */
    lua_pushinteger(L, field_int(L, 1, "w", 224) - 2);
    lua_setfield(L, -2, "iw");
    lua_pushinteger(L, field_int(L, 1, "h", 80) - 2);
    lua_setfield(L, -2, "ih");
    lua_pop(L, 1);
    return 1;
}
static int l_toolbar(lua_State *L)
{
    simple(L, "toolbar", PDA_CTL_TABS, 120, 22);
    int id = (int)lua_tointeger(L, -1);
    check_rc(L, pda_ctl_set_style((uint16_t)id, PDA_STYLE_TABS_TOOLBAR), "toolbar");
    return 1;
}
static int l_swatch(lua_State *L)
{
    simple(L, "swatch", PDA_CTL_TABS, 192, 22);
    int id = (int)lua_tointeger(L, -1);
    check_rc(L, pda_ctl_set_style((uint16_t)id, PDA_STYLE_TABS_SWATCH), "swatch");
    pda_ctl_set_value((uint16_t)id, field_int(L, 1, "value", 0));
    return 1;
}

/* pda.bits(id) -> the ink pad's ink as a string (rows of (w + 7) // 8 bytes), w, h. */
static int l_bits(lua_State *L)
{
    int id = check_int(L, 1);
    int need = pda_ctl_get_bitmap((uint16_t)id, NULL, 0);
    check_rc(L, need, "bits");
    luaL_Buffer b;
    uint8_t *p = (uint8_t *)luaL_buffinitsize(L, &b, (size_t)need);
    pda_ctl_get_bitmap((uint16_t)id, p, need);
    luaL_pushresultsize(&b, (size_t)need);
    int w = 0, h = 0;
    sketch_size(L, id, &w, &h);
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 3;
}

/* pda.save_png(name, w, h, bits): a black-and-white PNG in the app's folder. */
static int l_save_png(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    int w = check_int(L, 2), h = check_int(L, 3);
    size_t len;
    const char *bits = luaL_checklstring(L, 4, &len);
    luaL_argcheck(L, w > 0 && h > 0 && (lua_Integer)len >= (lua_Integer)((w + 7) / 8) * h, 4,
                  "bits too short");
    int rc = pda_bitmap_save_png(name, w, h, (const uint8_t *)bits);
    lua_pushboolean(L, rc >= 0);
    return 1;
}

static int l_chart(lua_State *L)
{
    return simple(L, "chart", PDA_CTL_CHART, 120, 60);
}
static int l_icon(lua_State *L)
{
    return simple(L, "icon", PDA_CTL_ICON, 16, 16);
}
static int l_month(lua_State *L)
{
    return simple(L, "month", PDA_CTL_MONTH, 224, 150);
}
static int l_keypad(lua_State *L)
{
    return simple(L, "keypad", PDA_CTL_KEYPAD, 120, 100);
}

/* Calls record.<fn>(args) for a gadget or a table cell. */
typedef struct {
    uint16_t id;
    const char *fn;
    int row, col, x, y, w, h;
    bool sel, cell;
} draw_call_t;

static int run_draw(lua_State *L)
{
    const draw_call_t *c = lua_touserdata(L, 1);
    if (record(L, c->id) != LUA_TTABLE) {
        return 0;
    }
    if (lua_getfield(L, -1, c->fn) != LUA_TFUNCTION) {
        return 0;
    }
    int n = 0;
    if (c->cell) {
        lua_pushinteger(L, c->row + 1);
        lua_pushinteger(L, c->col + 1);
        n = 2;
    } else {
        lua_pushinteger(L, c->id);
        n = 1;
    }
    lua_pushinteger(L, c->x);
    lua_pushinteger(L, c->y);
    lua_pushinteger(L, c->w);
    lua_pushinteger(L, c->h);
    n += 4;
    if (c->cell) {
        lua_pushboolean(L, c->sel);
        n++;
    }
    lua_call(L, n, 0);
    return 0;
}

static void gadget_cb(uint16_t id, int x, int y, int w, int h, void *ctx)
{
    (void)ctx;
    draw_call_t c = {.id = id, .fn = "draw", .x = x, .y = y, .w = w, .h = h};
    lua_rt_callback(run_draw, &c);
}

static void cell_cb(uint16_t id, int row, int col, int x, int y, int w, int h, bool sel, void *ctx)
{
    (void)ctx;
    draw_call_t c = {id, "cell", row, col, x, y, w, h, sel, true};
    lua_rt_callback(run_draw, &c);
}

static int l_gadget(lua_State *L)
{
    int id, x, y, w, h;
    int rec = spec(L, "gadget", &id, &x, &y, &w, &h, 60, 60);
    lua_getfield(L, 1, "draw");
    luaL_argcheck(L, lua_isnil(L, -1) || lua_isfunction(L, -1), 1, "draw must be a function");
    lua_setfield(L, rec, "draw");
    done(L, id, pda_ctl_gadget((uint16_t)id, x, y, w, h, gadget_cb, NULL), "gadget");
    return 1;
}

static void set_heads(lua_State *L, int id, int t, int rec);

/* pda.table{id, x, y, w, h, rows, cols, row_h, widths = {..}, cell = function(row, col, x,
 * y, w, h, selected)} */
static int l_table(lua_State *L)
{
    int id, x, y, w, h;
    int rec = spec(L, "table", &id, &x, &y, &w, &h, 228, 132);
    int cols = field_int(L, 1, "cols", 1), rows = field_int(L, 1, "rows", 0);
    luaL_argcheck(L, cols >= 1 && cols <= 32, 1, "cols must be 1..32");
    uint8_t *cw = NULL;
    lua_getfield(L, 1, "widths");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        cw = lua_newuserdatauv(L, (size_t)cols, 0);
        lua_setfield(L, rec, "widths");
        for (int i = 0; i < cols; i++) {
            lua_geti(L, -1, i + 1);
            lua_Integer v = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
            cw[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "cell");
    luaL_argcheck(L, lua_isnil(L, -1) || lua_isfunction(L, -1), 1, "cell must be a function");
    lua_setfield(L, rec, "cell");
    int rh = field_int(L, 1, "row_h", pda_font_height(PDA_FONT_STD) + 2);
    lua_pushinteger(L, cols);
    lua_setfield(L, rec, "cols");
    done(L, id, pda_ctl_table((uint16_t)id, x, y, w, h, rows, cols, rh, cw, cell_cb, NULL),
         "table");
    lua_pop(L, 1);               /* done's id; pushed again below */
    lua_getfield(L, 1, "heads"); /* revision 25 */
    if (!lua_isnil(L, -1)) {
        set_heads(L, id, lua_gettop(L), rec);
        int sort = field_int(L, 1, "sort", 0);
        if (sort > 0) {
            check_rc(L, pda_ctl_set_sort((uint16_t)id, sort - 1, field_bool(L, 1, "desc", false)),
                     "sort");
        }
    }
    lua_pop(L, 1);
    lua_pushinteger(L, id);
    lua_getfield(L, 1, "row_menu"); /* revision 15 */
    if (!lua_isnil(L, -1)) {
        set_row_menu(L, id, lua_gettop(L), rec);
    }
    lua_pop(L, 1);
    return 1;
}

/* ---- Revision 55: editable grids ---- */

/* pda.grid{id=, x=, y=, w=, h=, cols=, rows=, max_rows=, widths={}, heads={}, cells={{...}},
 * locked={columns}} */
static int l_grid(lua_State *L)
{
    int id, x, y, w, h;
    int rec = spec(L, "grid", &id, &x, &y, &w, &h, 228, 132);
    int cols = field_int(L, 1, "cols", 1), rows = field_int(L, 1, "rows", 0);
    int max_rows = field_int(L, 1, "max_rows", 0);
    luaL_argcheck(L, cols >= 1 && cols <= PDA_GRID_MAX_COLS, 1, "cols must be 1..16");
    uint8_t *cw = NULL;
    lua_getfield(L, 1, "widths");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        cw = lua_newuserdatauv(L, (size_t)cols, 0);
        lua_setfield(L, rec, "widths");
        for (int i = 0; i < cols; i++) {
            lua_geti(L, -1, i + 1);
            lua_Integer v = lua_isnil(L, -1) ? 0 : luaL_checkinteger(L, -1);
            cw[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "cells"); /* rows of texts; there are at least as many rows */
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        rows = n > rows ? n : rows;
    }
    lua_pop(L, 1);
    lua_pushinteger(L, cols);
    lua_setfield(L, rec, "cols");
    done(L, id, pda_ctl_grid((uint16_t)id, x, y, w, h, rows, cols, max_rows, cw), "grid");
    lua_pop(L, 1); /* done's id; pushed again below */
    lua_getfield(L, 1, "cells");
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        for (int r = 0; r < n; r++) {
            lua_geti(L, -1, r + 1);
            for (int c = 0; lua_istable(L, -1) && c < cols; c++) {
                lua_geti(L, -1, c + 1);
                if (!lua_isnil(L, -1)) {
                    pda_grid_set((uint16_t)id, r, c, luaL_tolstring(L, -1, NULL));
                    lua_pop(L, 1); /* tolstring's copy */
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "locked");
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        for (int i = 1; i <= n; i++) {
            lua_geti(L, -1, i);
            int c = (int)luaL_checkinteger(L, -1);
            luaL_argcheck(L, c >= 1 && c <= cols, 1, "locked: a column from 1");
            pda_grid_lock_column((uint16_t)id, c - 1, true);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "heads");
    if (!lua_isnil(L, -1)) {
        set_heads(L, id, lua_gettop(L), rec);
    }
    lua_pop(L, 1);
    lua_pushinteger(L, id);
    return 1;
}

static int grid_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "grid"), 1, "not a grid");
    return id;
}

/* pda.cell(id, row, col) -> text; pda.cell(id, row, col, text) sets it. Rows and columns
 * from 1. */
static int l_cell(lua_State *L)
{
    int id = grid_id(L);
    int row = check_int(L, 2) - 1, col = check_int(L, 3) - 1;
    if (lua_gettop(L) >= 4) {
        size_t n;
        const char *s = lua_isnil(L, 4) ? "" : luaL_tolstring(L, 4, &n);
        check_rc(L, pda_grid_set((uint16_t)id, row, col, s), "cell");
        return 0;
    }
    char buf[PDA_GRID_CELL_MAX + 1];
    check_rc(L, pda_grid_get((uint16_t)id, row, col, buf, sizeof(buf)), "cell");
    lua_pushstring(L, buf);
    return 1;
}

/* pda.grid_rows(id [, n]) -> rows */
static int l_grid_rows(lua_State *L)
{
    int id = grid_id(L);
    int rc = lua_isnoneornil(L, 2) ? pda_grid_rows((uint16_t)id)
                                   : pda_grid_set_rows((uint16_t)id, check_int(L, 2));
    check_rc(L, rc, "grid_rows");
    lua_pushinteger(L, rc);
    return 1;
}

/* pda.grid_insert(id, row) / pda.grid_delete(id, row) -> rows */
static int l_grid_insert(lua_State *L)
{
    int id = grid_id(L);
    int rc = pda_grid_insert_row((uint16_t)id, check_int(L, 2) - 1);
    check_rc(L, rc, "grid_insert");
    lua_pushinteger(L, rc);
    return 1;
}

static int l_grid_delete(lua_State *L)
{
    int id = grid_id(L);
    int rc = pda_grid_delete_row((uint16_t)id, check_int(L, 2) - 1);
    check_rc(L, rc, "grid_delete");
    lua_pushinteger(L, rc);
    return 1;
}

/* pda.grid_cursor(id) -> row, col (nil: none); pda.grid_cursor(id, row, col) moves it. */
static int l_grid_cursor(lua_State *L)
{
    int id = grid_id(L);
    if (lua_gettop(L) >= 2) {
        int row = lua_isnil(L, 2) ? -1 : check_int(L, 2) - 1;
        int col = lua_isnoneornil(L, 3) ? -1 : check_int(L, 3) - 1;
        check_rc(L, pda_grid_set_cursor((uint16_t)id, row, col), "grid_cursor");
        return 0;
    }
    int row, col;
    pda_grid_get_cursor((uint16_t)id, &row, &col);
    if (row < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, row + 1);
    lua_pushinteger(L, col + 1);
    return 2;
}

/* pda.grid_lock(id, col, locked) */
static int l_grid_lock(lua_State *L)
{
    int id = grid_id(L);
    check_rc(L, pda_grid_lock_column((uint16_t)id, check_int(L, 2) - 1, lua_toboolean(L, 3)),
             "grid_lock");
    return 0;
}

/* ---- Revision 67: tiles ---- */

/* A tile from the table at idx: {name=, state=, icon=, on=, dim=}. */
static void tile_from(lua_State *L, int idx, pda_ctl_tile_t *t)
{
    luaL_argcheck(L, lua_istable(L, idx), idx, "a tile is a table");
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%s", field_str(L, idx, "name", ""));
    snprintf(t->state, sizeof(t->state), "%s", field_str(L, idx, "state", ""));
    lua_getfield(L, idx, "icon");
    t->icon = (int8_t)(lua_isnil(L, -1) ? -1 : icon_arg(L, -1));
    lua_pop(L, 1);
    t->flags = (uint8_t)((field_bool(L, idx, "on", false) ? PDA_CTL_TILE_ON : 0) |
                         (field_bool(L, idx, "dim", false) ? PDA_CTL_TILE_DIM : 0));
}

static int tiles_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "tiles"), 1, "not tiles");
    return id;
}

static int tiles_put(lua_State *L, int id, int index, int idx)
{
    pda_ctl_tile_t t;
    tile_from(L, idx, &t);
    int rc = pda_tiles_set((uint16_t)id, index, &t);
    if (rc == PDA_E_LIMIT) {
        return luaL_error(L, "tiles: at most %d", PDA_CTL_TILES_MAX);
    }
    check_rc(L, rc, "tiles");
    return rc;
}

/* pda.tiles{id=, x=, y=, w=, h=, cols=2, tiles={{name=, state=, icon=, on=, dim=}, ...}} */
static int l_tiles(lua_State *L)
{
    int id, x, y, w, h;
    spec(L, "tiles", &id, &x, &y, &w, &h, 228, 200);
    int cols = field_int(L, 1, "cols", 2);
    luaL_argcheck(L, cols >= 1 && cols <= 4, 1, "cols must be 1..4");
    done(L, id, pda_ctl_tiles((uint16_t)id, x, y, w, h, cols), "tiles");
    lua_pop(L, 1);
    lua_getfield(L, 1, "tiles");
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        for (int i = 1; i <= n; i++) {
            lua_geti(L, -1, i);
            tiles_put(L, id, i - 1, lua_gettop(L));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_pushinteger(L, id);
    return 1;
}

/* pda.tiles_set(id, index, {name=, state=, icon=, on=, dim=}): index from 1; count + 1 adds. */
static int l_tiles_set(lua_State *L)
{
    int id = tiles_id(L);
    tiles_put(L, id, check_int(L, 2) - 1, 3);
    return 0;
}

/* pda.tile(id, index) -> {name=, state=, icon=, on=, dim=} or nil */
static int l_tile(lua_State *L)
{
    int id = tiles_id(L);
    pda_ctl_tile_t t;
    if (pda_tiles_get((uint16_t)id, check_int(L, 2) - 1, &t) < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 5);
    lua_pushstring(L, t.name);
    lua_setfield(L, -2, "name");
    lua_pushstring(L, t.state);
    lua_setfield(L, -2, "state");
    if (t.icon >= 0 && t.icon < (int)(sizeof(k_icons) / sizeof(k_icons[0]))) {
        lua_pushstring(L, k_icons[t.icon]);
        lua_setfield(L, -2, "icon");
    }
    lua_pushboolean(L, t.flags & PDA_CTL_TILE_ON);
    lua_setfield(L, -2, "on");
    lua_pushboolean(L, t.flags & PDA_CTL_TILE_DIM);
    lua_setfield(L, -2, "dim");
    return 1;
}

/* pda.tiles_remove(id [, index]): one, or all without an index. pda.tiles_count(id) -> n */
static int l_tiles_remove(lua_State *L)
{
    int id = tiles_id(L);
    int index = lua_isnoneornil(L, 2) ? 0 : check_int(L, 2);
    check_rc(L, pda_tiles_remove((uint16_t)id, index - 1), "tiles_remove");
    return 0;
}

static int l_tiles_count(lua_State *L)
{
    lua_pushinteger(L, pda_tiles_count((uint16_t)tiles_id(L)));
    return 1;
}

/* ---- Revision 68: scanning a code ---- */

/* pda.scan_code([title], [kinds]) -> text, kind ("qr", "ean13", "ean8"); or nil and why
 * ("cancelled", "no camera", "no memory"). kinds: "qr", "product" or "any" (the default). */
static int l_scan_code(lua_State *L)
{
    static const char *const kinds[] = {"any", "qr", "product", NULL};
    const char *title = luaL_optstring(L, 1, NULL);
    int k = luaL_checkoption(L, 2, "any", kinds);
    luaL_Buffer b;
    char *buf = luaL_buffinitsize(L, &b, 4097); /* on the Lua heap, not in SRAM */
    lua_rt_watchdog_pause();
    int r = pda_scan_code(title, k == 1 ? PDA_SCAN_QR : k == 2 ? PDA_SCAN_PRODUCT : 0, buf, 4097);
    lua_rt_watchdog_resume();
    if (r > 0) {
        luaL_pushresultsize(&b, strlen(buf));
        lua_pushstring(L, r == PDA_CODE_QR ? "qr" : r == PDA_CODE_EAN8 ? "ean8" : "ean13");
        return 2;
    }
    luaL_pushresultsize(&b, 0);
    lua_pop(L, 1);
    lua_pushnil(L);
    lua_pushstring(L, r == 0 ? "cancelled" : r == PDA_E_NOENT ? "no camera" : r == PDA_E_NOMEM ? "no memory" : "failed");
    return 2;
}

/* ---- Revision 56: day timelines ---- */

/* A time: minutes from midnight, or "H:MM" ("24:00" is the day's end). */
static int tl_minute(lua_State *L, int idx)
{
    if (lua_type(L, idx) == LUA_TSTRING) {
        const char *s = lua_tostring(L, idx);
        int h, m;
        char extra;
        luaL_argcheck(L, sscanf(s, "%d:%d%c", &h, &m, &extra) == 2 && h >= 0 && h <= 24 &&
                             m >= 0 && m < 60 && h * 60 + m <= 1440,
                      idx, "a time is minutes or \"H:MM\"");
        return h * 60 + m;
    }
    lua_Integer v = luaL_checkinteger(L, idx);
    luaL_argcheck(L, v >= 0 && v <= 1440, idx, "a time is 0..1440 minutes");
    return (int)v;
}

/* Item flags from an options table at idx ({mark=, fixed=}), or 0. */
static int tl_flags(lua_State *L, int idx)
{
    if (!lua_istable(L, idx)) {
        return 0;
    }
    return (field_bool(L, idx, "mark", false) ? PDA_TL_MARK : 0) |
           (field_bool(L, idx, "fixed", false) ? PDA_TL_FIXED : 0);
}

/* An item from the table at idx: {from=, to=, title=, mark=, fixed=}. */
static int tl_add_from(lua_State *L, int id, int idx)
{
    lua_getfield(L, idx, "from");
    int from = tl_minute(L, -1);
    lua_getfield(L, idx, "to");
    int to = tl_minute(L, -1);
    lua_pop(L, 2);
    luaL_argcheck(L, to > from, idx, "an item ends after it starts");
    const char *title = field_str(L, idx, "title", "");
    return pda_timeline_add((uint16_t)id, from, to, title, tl_flags(L, idx));
}

/* pda.timeline{id=, x=, y=, w=, h=, first=0, last=24, step=15, now=, move=,
 * items={{from=, to=, title=, mark=, fixed=}, ...}, scroll=} */
static int l_timeline(lua_State *L)
{
    int id, x, y, w, h;
    spec(L, "timeline", &id, &x, &y, &w, &h, 228, 200);
    int first = field_int(L, 1, "first", 0), last = field_int(L, 1, "last", 24);
    int step = field_int(L, 1, "step", 15);
    luaL_argcheck(L, first >= 0 && last <= 24 && first < last, 1, "first and last: hours 0..24");
    luaL_argcheck(L, step >= 1 && step <= 120, 1, "step must be 1..120 minutes");
    int flags = (field_bool(L, 1, "now", false) ? PDA_TL_NOW : 0) |
                (field_bool(L, 1, "move", false) ? PDA_TL_MOVE : 0);
    done(L, id, pda_ctl_timeline((uint16_t)id, x, y, w, h, first, last, step, flags),
         "timeline");
    lua_pop(L, 1);
    lua_getfield(L, 1, "items");
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        for (int i = 1; i <= n; i++) {
            lua_geti(L, -1, i);
            luaL_argcheck(L, lua_istable(L, -1), 1, "items: a table of items");
            check_rc(L, tl_add_from(L, id, lua_gettop(L)), "timeline");
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "scroll");
    if (!lua_isnil(L, -1)) {
        check_rc(L, pda_timeline_scroll((uint16_t)id, tl_minute(L, -1)), "timeline");
    }
    lua_pop(L, 1);
    lua_pushinteger(L, id);
    return 1;
}

static int timeline_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "timeline"), 1, "not a timeline");
    return id;
}

/* pda.timeline_add(id, from, to, title [, {mark=, fixed=}]) -> item (from 1) */
static int l_timeline_add(lua_State *L)
{
    int id = timeline_id(L);
    int from = tl_minute(L, 2), to = tl_minute(L, 3);
    luaL_argcheck(L, to > from, 3, "an item ends after it starts");
    int rc = pda_timeline_add((uint16_t)id, from, to, luaL_optstring(L, 4, ""), tl_flags(L, 5));
    if (rc == PDA_E_LIMIT) {
        return luaL_error(L, "timeline_add: at most %d items", PDA_TIMELINE_MAX);
    }
    check_rc(L, rc, "timeline_add");
    lua_pushinteger(L, rc + 1);
    return 1;
}

/* pda.timeline_set(id, item, from, to, title [, {mark=, fixed=}]) */
static int l_timeline_set(lua_State *L)
{
    int id = timeline_id(L);
    int from = tl_minute(L, 3), to = tl_minute(L, 4);
    luaL_argcheck(L, to > from, 4, "an item ends after it starts");
    check_rc(L, pda_timeline_set((uint16_t)id, check_int(L, 2) - 1, from, to,
                                 luaL_optstring(L, 5, ""), tl_flags(L, 6)),
             "timeline_set");
    return 0;
}

/* pda.timeline_item(id, item) -> from, to, title, {mark=, fixed=} (nil: no such item) */
static int l_timeline_item(lua_State *L)
{
    int id = timeline_id(L);
    int from, to;
    char title[PDA_TIMELINE_TITLE_MAX + 1];
    int fl = pda_timeline_get((uint16_t)id, check_int(L, 2) - 1, &from, &to, title,
                              (int)sizeof(title));
    if (fl < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, from);
    lua_pushinteger(L, to);
    lua_pushstring(L, title);
    lua_createtable(L, 0, 2);
    lua_pushboolean(L, (fl & PDA_TL_MARK) != 0);
    lua_setfield(L, -2, "mark");
    lua_pushboolean(L, (fl & PDA_TL_FIXED) != 0);
    lua_setfield(L, -2, "fixed");
    return 4;
}

/* pda.timeline_remove(id, item) / pda.timeline_clear(id) / pda.timeline_count(id) -> n */
static int l_timeline_remove(lua_State *L)
{
    int id = timeline_id(L);
    check_rc(L, pda_timeline_remove((uint16_t)id, check_int(L, 2) - 1), "timeline_remove");
    return 0;
}

static int l_timeline_clear(lua_State *L)
{
    check_rc(L, pda_timeline_clear((uint16_t)timeline_id(L)), "timeline_clear");
    return 0;
}

static int l_timeline_count(lua_State *L)
{
    lua_pushinteger(L, pda_timeline_count((uint16_t)timeline_id(L)));
    return 1;
}

/* pda.timeline_choose(id) -> item or nil; pda.timeline_choose(id, item|nil) chooses. */
static int l_timeline_choose(lua_State *L)
{
    int id = timeline_id(L);
    if (lua_gettop(L) >= 2) {
        int item = lua_isnil(L, 2) ? 0 : check_int(L, 2);
        check_rc(L, pda_timeline_choose((uint16_t)id, item - 1), "timeline_choose");
        return 0;
    }
    int c = pda_timeline_chosen((uint16_t)id);
    if (c < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, c + 1);
    }
    return 1;
}

/* pda.timeline_scroll(id, time) */
static int l_timeline_scroll(lua_State *L)
{
    int id = timeline_id(L);
    check_rc(L, pda_timeline_scroll((uint16_t)id, tl_minute(L, 2)), "timeline_scroll");
    return 0;
}

/* ---- Revision 57: token fields ---- */

/* pda.tokens{id=, x=, y=, w=, h=, tokens={...}, suggest={...}, hint=} */
static int l_tokens(lua_State *L)
{
    int id, x, y, w, h;
    int rec = spec(L, "tokens", &id, &x, &y, &w, &h, 228, pda_font_height(PDA_FONT_STD) * 2 + 14);
    done(L, id, pda_ctl_tokens((uint16_t)id, x, y, w, h), "tokens");
    lua_pop(L, 1);
    lua_getfield(L, 1, "tokens");
    if (lua_istable(L, -1)) {
        int n = (int)luaL_len(L, -1);
        for (int i = 1; i <= n; i++) {
            lua_geti(L, -1, i);
            int rc = pda_tokens_add((uint16_t)id, luaL_tolstring(L, -1, NULL));
            luaL_argcheck(L, rc >= 0 || rc == PDA_E_EXIST, 1, "tokens: at most 32, none empty");
            lua_pop(L, 2);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "suggest");
    if (lua_istable(L, -1)) {
        set_items(L, id, lua_gettop(L), rec);
    }
    lua_pop(L, 1);
    const char *hint = field_str(L, 1, "hint", NULL);
    if (hint) {
        pda_ctl_set_hint((uint16_t)id, hint);
    }
    lua_pushinteger(L, id);
    return 1;
}

static int tokens_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "tokens"), 1, "not a token field");
    return id;
}

/* pda.tokens_add(id, text) -> its index (from 1), or nil if it is there already or full */
static int l_tokens_add(lua_State *L)
{
    int id = tokens_id(L);
    int rc = pda_tokens_add((uint16_t)id, luaL_checkstring(L, 2));
    if (rc == PDA_E_EXIST || rc == PDA_E_LIMIT) {
        lua_pushnil(L);
        return 1;
    }
    check_rc(L, rc, "tokens_add");
    lua_pushinteger(L, rc + 1);
    return 1;
}

/* pda.tokens_get(id) -> {"a", "b", ...}; pda.tokens_get(id, i) -> token i (nil: none) */
static int l_tokens_get(lua_State *L)
{
    int id = tokens_id(L);
    char buf[PDA_TOKEN_MAX + 1];
    if (!lua_isnoneornil(L, 2)) {
        if (pda_tokens_get((uint16_t)id, check_int(L, 2) - 1, buf, sizeof(buf)) < 0) {
            lua_pushnil(L);
        } else {
            lua_pushstring(L, buf);
        }
        return 1;
    }
    int n = pda_tokens_count((uint16_t)id);
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n; i++) {
        pda_tokens_get((uint16_t)id, i, buf, sizeof(buf));
        lua_pushstring(L, buf);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.tokens_remove(id, i) / pda.tokens_clear(id) / pda.tokens_count(id) -> n */
static int l_tokens_remove(lua_State *L)
{
    int id = tokens_id(L);
    check_rc(L, pda_tokens_remove((uint16_t)id, check_int(L, 2) - 1), "tokens_remove");
    return 0;
}

static int l_tokens_clear(lua_State *L)
{
    check_rc(L, pda_tokens_clear((uint16_t)tokens_id(L)), "tokens_clear");
    return 0;
}

static int l_tokens_count(lua_State *L)
{
    lua_pushinteger(L, pda_tokens_count((uint16_t)tokens_id(L)));
    return 1;
}

/* ---- Revision 62: date ranges ---- */

static int l_daterange(lua_State *L)
{
    return simple(L, "daterange", PDA_CTL_DATE_RANGE, 140, 16);
}

/* pda.date_range(id) -> first, last (YYYYMMDD) */
static int l_date_range(lua_State *L)
{
    int first, last;
    check_rc(L, pda_ctl_get_date_range((uint16_t)check_int(L, 1), &first, &last), "date_range");
    lua_pushinteger(L, first);
    lua_pushinteger(L, last);
    return 2;
}

/* pda.set_date_range(id, first, last [, max]) */
static int l_set_date_range(lua_State *L)
{
    check_rc(L,
             pda_ctl_set_date_range((uint16_t)check_int(L, 1), check_ymd(L, 2), check_ymd(L, 3),
                                    (int)luaL_optinteger(L, 4, 0)),
             "set_date_range");
    return 0;
}

/* pda.prompt_date_range(title, first, last [, max]) -> first, last, or nil if cancelled */
static int l_prompt_date_range(lua_State *L)
{
    int first = check_ymd(L, 2), last = check_ymd(L, 3);
    int r = pda_prompt_date_range(luaL_optstring(L, 1, NULL), &first, &last,
                                  (int)luaL_optinteger(L, 4, 0));
    check_rc(L, r, "prompt_date_range");
    if (r == 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, first);
    lua_pushinteger(L, last);
    return 2;
}

/* pda.date_add(date, days) -> date; pda.days_between(a, b) -> b - a in days */
static int l_date_add(lua_State *L)
{
    int r = pda_date_add(check_ymd(L, 1), check_int(L, 2));
    check_rc(L, r, "date_add");
    lua_pushinteger(L, r);
    return 1;
}

static int l_days_between(lua_State *L)
{
    int a = check_ymd(L, 1), b = check_ymd(L, 2);
    if (pda_date_add(a, 0) < 0 || pda_date_add(b, 0) < 0) {
        return luaL_error(L, "days_between: not dates (YYYYMMDD)");
    }
    lua_pushinteger(L, pda_days_between(a, b));
    return 1;
}

/* ---- Revision 61: rich-text fields ---- */

static const char *const k_fmt_names[] = {"bold", "italic", "strike", "code",
                                          "heading", "list", "quote"};

/* pda.format_text(id, "bold"|"italic"|"strike"|"code"|"heading"|"list"|"quote") -> true, or false if
 * there was no room */
static int l_format_text(lua_State *L)
{
    int id = check_int(L, 1);
    int k = luaL_checkoption(L, 2, NULL, k_fmt_names);
    int rc = pda_field_format((uint16_t)id, 1u << k);
    if (rc == PDA_E_INVAL) {
        return luaL_error(L, "format_text: not a rich field (rich = true)");
    }
    lua_pushboolean(L, rc == PDA_OK);
    return 1;
}

/* pda.text_formats(id) -> {bold = true, ...}: what is at the cursor */
static int l_text_formats(lua_State *L)
{
    int f = pda_field_formats((uint16_t)check_int(L, 1));
    if (f < 0) {
        return luaL_error(L, "text_formats: not a rich field (rich = true)");
    }
    lua_createtable(L, 0, 2);
    for (int k = 0; k < 7; k++) {
        if (f & (1 << k)) {
            lua_pushboolean(L, 1);
            lua_setfield(L, -2, k_fmt_names[k]);
        }
    }
    return 1;
}

/* ---- Revision 60: field checks ---- */

/* The checks in the Lua table at `t` ({required=, number={min,max}, length={min,max}, email=})
 * given to field `id`; nil takes them away. */
static void set_check(lua_State *L, int id, int t)
{
    uint32_t flags = 0;
    lua_Integer mn = 0, mx = 0;
    if (!lua_isnil(L, t)) {
        luaL_checktype(L, t, LUA_TTABLE);
        if (field_bool(L, t, "required", false)) {
            flags |= PDA_CHECK_REQUIRED;
        }
        if (field_bool(L, t, "email", false)) {
            flags |= PDA_CHECK_EMAIL;
        }
        static const char *const ranges[] = {"number", "length"};
        for (int r = 0; r < 2; r++) {
            lua_getfield(L, t, ranges[r]);
            if (lua_istable(L, -1)) {
                lua_geti(L, -1, 1);
                lua_geti(L, -2, 2);
                mn = luaL_optinteger(L, -2, 0);
                mx = luaL_optinteger(L, -1, 0x7fffffff);
                lua_pop(L, 2);
                flags |= r == 0 ? PDA_CHECK_NUMBER : PDA_CHECK_LENGTH;
            } else if (!lua_isnil(L, -1)) {
                luaL_error(L, "check.%s: a table {min, max}", ranges[r]);
            }
            lua_pop(L, 1);
        }
    }
    if (pda_ctl_set_check((uint16_t)id, flags, (int32_t)mn, (int32_t)mx) < 0) {
        luaL_error(L, "check: not a field, number and length both, min over max, or too many");
    }
}

/* pda.check(id, {required=, number={min,max}, length={min,max}, email=}|nil) */
static int l_check(lua_State *L)
{
    set_check(L, check_int(L, 1), 2);
    return 0;
}

/* pda.problem(id, message|nil): the app's own message under the field */
static int l_problem(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_set_problem((uint16_t)id, luaL_optstring(L, 2, NULL)), "problem");
    return 0;
}

/* pda.get_problem(id) -> the message, or nil */
static int l_get_problem(lua_State *L)
{
    char msg[PDA_PROBLEM_MAX + 1];
    int r = pda_ctl_get_problem((uint16_t)check_int(L, 1), msg, sizeof(msg));
    if (r > 0) {
        lua_pushstring(L, msg);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

/* pda.check_form() -> how many fields have problems (shown, the cursor in the first) */
static int l_check_form(lua_State *L)
{
    lua_pushinteger(L, pda_form_check());
    return 1;
}

/* ---- Revision 59: folding sections ---- */

/* pda.section{id=, x=, y=, w=, h=, title=, open=, alone=, note=}: h is the heading plus the body,
 * by default the heading only */
static int l_section(lua_State *L)
{
    int id, x, y, w, h;
    pda_screen_t sc;
    pda_screen(&sc);
    int rec = spec(L, "section", &id, &x, &y, &w, &h, sc.width, pda_section_head_height());
    const char *title = field_str(L, 1, "title", "");
    lua_pushstring(L, title);
    lua_setfield(L, rec, "title_s");
    uint32_t flags = (field_bool(L, 1, "open", true) ? PDA_SECTION_OPEN : 0) |
                     (field_bool(L, 1, "alone", false) ? PDA_SECTION_ALONE : 0);
    done(L, id, pda_ctl_section((uint16_t)id, x, y, w, h, title, flags), "section");
    const char *note = field_str(L, 1, "note", NULL);
    if (note) {
        pda_section_set_note((uint16_t)id, note);
    }
    return 1;
}

static int section_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "section"), 1, "not a section");
    return id;
}

/* pda.section_open(id, open) / pda.section_is_open(id) -> true/false */
static int l_section_open(lua_State *L)
{
    int id = section_id(L);
    pda_section_open((uint16_t)id, lua_isnone(L, 2) || lua_toboolean(L, 2));
    return 0;
}

static int l_section_is_open(lua_State *L)
{
    lua_pushboolean(L, pda_section_is_open((uint16_t)section_id(L)) == 1);
    return 1;
}

/* pda.section_note(id, text|nil) */
static int l_section_note(lua_State *L)
{
    int id = section_id(L);
    pda_section_set_note((uint16_t)id, luaL_optstring(L, 2, ""));
    return 0;
}

static int l_section_head_height(lua_State *L)
{
    lua_pushinteger(L, pda_section_head_height());
    return 1;
}

/* ---- Revision 58: step-by-step pages ---- */

/* pda.steps{id=, x=, y=, w=, h=, titles={...}}: by default the app area under the title */
static int l_steps(lua_State *L)
{
    pda_screen_t sc;
    pda_screen(&sc);
    int sw = sc.width, sh = sc.height;
    int id, x, y, w, h;
    int rec = spec(L, "steps", &id, &x, &y, &w, &h, sw, sh);
    if (field_int(L, 1, "y", -1) < 0) {
        y = 18;
    }
    if (field_int(L, 1, "h", -1) < 0) {
        h = sh - y;
    }
    lua_getfield(L, 1, "titles");
    luaL_argcheck(L, lua_istable(L, -1), 1, "titles: a table of the steps' titles");
    int n = (int)luaL_len(L, -1);
    luaL_argcheck(L, n >= 1 && n <= PDA_STEPS_MAX, 1, "titles: 1 to 32 steps");
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)n, 0);
    lua_setfield(L, rec, "arr");
    lua_createtable(L, n, 0);
    for (int i = 1; i <= n; i++) {
        lua_geti(L, -2, i);
        luaL_tolstring(L, -1, NULL);
        arr[i - 1] = lua_tostring(L, -1);
        lua_rawseti(L, -3, i); /* keep the string */
        lua_pop(L, 1);
    }
    lua_setfield(L, rec, "strings");
    lua_pop(L, 1);
    done(L, id, pda_ctl_steps((uint16_t)id, x, y, w, h, arr, n), "steps");
    return 1;
}

static int steps_id(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && !strcmp(k, "steps"), 1, "not a steps control");
    return id;
}

/* pda.steps_go(id, step) / pda.steps_current(id) -> step (from 1) */
static int l_steps_go(lua_State *L)
{
    int id = steps_id(L);
    check_rc(L, pda_steps_go((uint16_t)id, check_int(L, 2) - 1), "steps_go");
    return 0;
}

static int l_steps_current(lua_State *L)
{
    lua_pushinteger(L, pda_steps_current((uint16_t)steps_id(L)) + 1);
    return 1;
}

/* pda.steps_ready(id, step, ready) */
static int l_steps_ready(lua_State *L)
{
    int id = steps_id(L);
    check_rc(L, pda_steps_set_ready((uint16_t)id, check_int(L, 2) - 1, lua_toboolean(L, 3)),
             "steps_ready");
    return 0;
}

/* pda.steps_body(id) -> x, y, w, h: where the steps' controls go */
static int l_steps_body(lua_State *L)
{
    int x, y, w, h;
    pda_steps_body((uint16_t)steps_id(L), &x, &y, &w, &h);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 4;
}

/* A table's column titles from the Lua table at `t` (revision 25), as many as its columns
 * (missing ones blank), the strings anchored in record `rec`. */
static void set_heads(lua_State *L, int id, int t, int rec)
{
    lua_getfield(L, rec, "cols");
    int cols = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (lua_isnil(L, t) || lua_toboolean(L, t) == 0 || cols < 1) {
        check_rc(L, pda_ctl_set_heads((uint16_t)id, NULL), "heads");
        return;
    }
    luaL_checktype(L, t, LUA_TTABLE);
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)cols, 0);
    lua_setfield(L, rec, "harr");
    lua_createtable(L, cols, 0);
    for (int i = 1; i <= cols; i++) {
        lua_geti(L, t, i);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_pushliteral(L, "");
        } else {
            luaL_tolstring(L, -1, NULL);
            lua_remove(L, -2);
        }
        arr[i - 1] = lua_tostring(L, -1);
        lua_rawseti(L, -2, i); /* keep the string */
    }
    lua_setfield(L, rec, "hstrings");
    check_rc(L, pda_ctl_set_heads((uint16_t)id, arr), "heads");
}

/* pda.heads(id, {titles}) or pda.heads(id, nil): a table's column titles. */
static int l_heads(lua_State *L)
{
    int id = check_int(L, 1);
    luaL_argcheck(L, lua_isnoneornil(L, 2) || lua_istable(L, 2), 2, "titles must be a table");
    lua_settop(L, 2);
    const char *k = kind_of(L, id);
    luaL_argcheck(L, k && (!strcmp(k, "table") || !strcmp(k, "grid")), 1, "not a table or grid");
    record(L, id);
    set_heads(L, id, 2, lua_gettop(L));
    pda_ctl_draw((uint16_t)id);
    return 0;
}

/* pda.sort(id) -> column (1-based, nil: none), descending; pda.sort(id, col, desc) shows
 * an order (col nil: none). */
static int l_sort(lua_State *L)
{
    int id = check_int(L, 1);
    if (lua_gettop(L) >= 2) {
        int col = lua_isnil(L, 2) ? -1 : check_int(L, 2) - 1;
        check_rc(L, pda_ctl_set_sort((uint16_t)id, col, lua_toboolean(L, 3)), "sort");
        pda_ctl_draw((uint16_t)id);
        return 0;
    }
    bool desc = false;
    int col = pda_ctl_get_sort((uint16_t)id, &desc);
    check_rc(L, col < -1 ? col : 0, "sort");
    if (col < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, col + 1);
    }
    lua_pushboolean(L, desc);
    return 2;
}

/* pda.words(id, on): word suggestions and spelling correction in a field (revision 34). */
static int l_words(lua_State *L)
{
    int id = check_int(L, 1);
    luaL_checktype(L, 2, LUA_TBOOLEAN);
    check_rc(L, pda_ctl_set_words((uint16_t)id, lua_toboolean(L, 2)), "words");
    return 0;
}

/* pda.hint(id, text): a field's grey hint while it is empty (nil: none). */
static int l_hint(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_set_hint((uint16_t)id, luaL_optstring(L, 2, NULL)), "hint");
    pda_ctl_draw((uint16_t)id);
    return 0;
}

static int l_range(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_set_range((uint16_t)id, check_int(L, 2), check_int(L, 3), opt_int(L, 4, 1)),
             "range");
    pda_ctl_draw((uint16_t)id);
    return 0;
}

static int l_rows(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_set_rows((uint16_t)id, check_int(L, 2)), "rows");
    pda_ctl_draw((uint16_t)id);
    return 0;
}

static int l_link(lua_State *L)
{
    check_rc(L, pda_ctl_link_scroll((uint16_t)check_int(L, 1), (uint16_t)check_int(L, 2)), "link");
    return 0;
}

static int l_ontab(lua_State *L)
{
    int id = check_int(L, 1);
    int tab = lua_isnoneornil(L, 3) ? 0 : check_int(L, 3);
    check_rc(L, pda_ctl_set_tab((uint16_t)id, (uint16_t)opt_int(L, 2, 0), tab - 1), "ontab");
    return 0;
}

static void push_date(lua_State *L, int id)
{
    int y, m, d;
    pda_ctl_get_date((uint16_t)id, &y, &m, &d);
    lua_createtable(L, 0, 3);
    lua_pushinteger(L, y);
    lua_setfield(L, -2, "year");
    lua_pushinteger(L, m);
    lua_setfield(L, -2, "month");
    lua_pushinteger(L, d);
    lua_setfield(L, -2, "day");
}

int lpda_push_control_extra(lua_State *L, int id, int x, int key)
{
    const char *k = kind_of(L, id);
    if (k && !strcmp(k, "daterange")) { /* control(id, first, last) */
        int first, last;
        pda_ctl_get_date_range((uint16_t)id, &first, &last);
        lua_pushinteger(L, last);
        return 1;
    }
    if (k && !strcmp(k, "table")) {
        lua_pushinteger(L, x + 1);
        return 1;
    }
    if (k && !strcmp(k, "steps")) { /* control(id, step, what) */
        static const char *const what[] = {"next", "back", "done"};
        lua_pushstring(L, what[key < 3 ? key : 0]);
        return 1;
    }
    if (k && !strcmp(k, "tokens")) { /* control(id, index, what, text) */
        static const char *const what[] = {"add", "remove", "choose"};
        lua_pushstring(L, what[key < 3 ? key : 0]);
        char buf[PDA_TOKEN_MAX + 1];
        if (key != PDA_TOK_REMOVED && pda_tokens_get((uint16_t)id, x, buf, sizeof(buf)) >= 0) {
            lua_pushstring(L, buf);
        } else {
            lua_pushnil(L);
        }
        return 2;
    }
    if (k && !strcmp(k, "timeline")) { /* control(id, item or nil, minute, what) */
        static const char *const what[] = {"tap", "choose", "move", "resize"};
        lua_pushinteger(L, x);
        lua_pushstring(L, what[key < 4 ? key : 0]);
        return 2;
    }
    if (k && !strcmp(k, "tiles")) { /* control(id, tile, "tap" or "hold") */
        lua_pushstring(L, key == PDA_CTL_TILE_HELD ? "hold" : "tap");
        return 1;
    }
    if (k && !strcmp(k, "grid")) { /* control(id, row, column, changed) */
        lua_pushinteger(L, x + 1);
        lua_pushboolean(L, key != 0);
        return 2;
    }
    return 0;
}

void lpda_push_control_value(lua_State *L, int id, int raw)
{
    const char *k = kind_of(L, id);
    if (!k || !strcmp(k, "button") || !strcmp(k, "repeat")) {
        lua_pushboolean(L, 1);
    } else if (!strcmp(k, "date")) {
        push_date(L, id);
    } else if (!strcmp(k, "daterange")) { /* the first day; the last comes after it */
        int first, last;
        pda_ctl_get_date_range((uint16_t)id, &first, &last);
        lua_pushinteger(L, first);
    } else if (!strcmp(k, "duration") || !strcmp(k, "countdown")) { /* seconds */
        lua_pushinteger(L, pda_ctl_get_value((uint16_t)id));
    } else if (!strcmp(k, "split")) { /* 1 the list, 2 the details, 3 side by side */
        lua_pushinteger(L, raw + 1);
    } else if (!strcmp(k, "month")) {
        push_date(L, id);
        if (raw == 0) { /* its arrows changed the month */
            lua_pushboolean(L, 1);
            lua_setfield(L, -2, "moved");
        }
    } else if (!strcmp(k, "icon")) {
        if (raw >= 0 && raw < (int)(sizeof(k_icons) / sizeof(k_icons[0]))) {
            lua_pushstring(L, k_icons[raw]);
        } else {
            lua_pushinteger(L, raw);
        }
    } else if (!strcmp(k, "grid")) {
        lua_pushinteger(L, raw + 1); /* the row, from 1 */
    } else if (!strcmp(k, "tokens") || !strcmp(k, "steps") || !strcmp(k, "tiles")) {
        lua_pushinteger(L, raw + 1); /* the token or the step, from 1 */
    } else if (!strcmp(k, "section")) {
        lua_pushboolean(L, raw != 0); /* open */
    } else if (!strcmp(k, "timeline")) { /* the item from 1, nil: an empty time */
        if (raw < 0) {
            lua_pushnil(L);
        } else {
            lua_pushinteger(L, raw + 1);
        }
    } else if (!strcmp(k, "time") || !strcmp(k, "table")) {
        if (raw < 0) {
            lua_pushnil(L);
        } else {
            lua_pushinteger(L, raw + (k[1] == 'a' ? 1 : 0)); /* table rows are 1-based */
        }
    } else if (!strcmp(k, "check") || !strcmp(k, "push")) {
        lua_pushboolean(L, raw != 0);
    } else if (!strcmp(k, "list") || !strcmp(k, "popup") || !strcmp(k, "tabs") ||
               !strcmp(k, "toolbar")) {
        lua_pushinteger(L, raw + 1);
    } else if (!strcmp(k, "textview")) { /* a tapped link: its target */
        char t[256];
        if (pda_ctl_get_link((uint16_t)id, raw, t, sizeof(t)) < 0) {
            t[0] = '\0';
        }
        lua_pushstring(L, t);
    } else if (!strcmp(k, "field")) {
        record(L, id);
        lua_getfield(L, -1, "buf");
        lua_pushstring(L, (const char *)lua_touserdata(L, -1));
        lua_replace(L, -3);
        lua_pop(L, 1);
    } else {
        lua_pushinteger(L, raw);
    }
}

static int l_get(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    if (!k) {
        return luaL_error(L, "no control with id %d", id);
    }
    int v = pda_ctl_get_value((uint16_t)id);
    if (!strcmp(k, "month")) {
        push_date(L, id);
    } else if (!strcmp(k, "textview")) {
        lua_pushinteger(L, v); /* how far it is scrolled */
    } else if (!strcmp(k, "list") || !strcmp(k, "popup") || !strcmp(k, "table")) {
        if (v < 0) {
            lua_pushnil(L);
        } else {
            lua_pushinteger(L, v + 1);
        }
    } else {
        lpda_push_control_value(L, id, v);
    }
    return 1;
}

/* An ink pad's ink size, kept in its record. */
static void sketch_size(lua_State *L, int id, int *w, int *h)
{
    record(L, id);
    lua_getfield(L, -1, "iw");
    *w = (int)lua_tointeger(L, -1);
    lua_getfield(L, -2, "ih");
    *h = (int)lua_tointeger(L, -1);
    lua_pop(L, 3);
}

static int l_set(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    if (!k) {
        return luaL_error(L, "no control with id %d", id);
    }
    int rc;
    if (!strcmp(k, "check") || !strcmp(k, "push")) {
        rc = pda_ctl_set_value((uint16_t)id, lua_toboolean(L, 2));
    } else if (!strcmp(k, "list") || !strcmp(k, "popup")) {
        rc = pda_ctl_set_value((uint16_t)id, lua_isnil(L, 2) ? -1 : check_int(L, 2) - 1);
    } else if (!strcmp(k, "field")) {
        size_t len;
        const char *s = luaL_checklstring(L, 2, &len);
        rc = pda_ctl_set_text((uint16_t)id, s); /* the field truncates to its size */
    } else if (!strcmp(k, "tabs")) {
        rc = pda_ctl_set_value((uint16_t)id, check_int(L, 2) - 1);
        if (rc >= 0) {
            pda_form_draw(); /* controls on the tabs come and go */
            return 0;
        }
    } else if (!strcmp(k, "table")) {
        rc = pda_ctl_set_value((uint16_t)id, lua_isnil(L, 2) ? -1 : check_int(L, 2) - 1);
    } else if (!strcmp(k, "time")) {
        rc = pda_ctl_set_value((uint16_t)id, lua_isnil(L, 2) ? -1 : check_int(L, 2));
    } else if (!strcmp(k, "icon")) {
        rc = pda_ctl_set_value((uint16_t)id, icon_arg(L, 2));
    } else if (!strcmp(k, "chart")) {
        rc = chart_values(L, id, 2);
    } else if (!strcmp(k, "keypad") || !strcmp(k, "toolbar")) {
        rc = PDA_OK;
    } else if (!strcmp(k, "swatch")) {
        rc = pda_ctl_set_value((uint16_t)id, check_int(L, 2));
        pda_ctl_draw((uint16_t)id);
        return 0;
    } else if (!strcmp(k, "sketch")) { /* a string of bits, or nil to clear */
        size_t len = 0;
        const char *b = lua_isnil(L, 2) ? NULL : luaL_checklstring(L, 2, &len);
        int need = pda_ctl_get_bitmap((uint16_t)id, NULL, 0);
        if (b && (int)len < need) {
            return luaL_error(L, "set: the ink needs %d bytes", need);
        }
        int iw = 0, ih = 0;
        if (b) { /* the pad's own size */
            sketch_size(L, id, &iw, &ih);
        }
        rc = pda_ctl_set_bitmap((uint16_t)id, iw, ih, (const uint8_t *)b);
    } else if (!strcmp(k, "date") || !strcmp(k, "month")) {
        luaL_checktype(L, 2, LUA_TTABLE);
        lua_getfield(L, 2, "year");
        lua_getfield(L, 2, "month");
        lua_getfield(L, 2, "day");
        rc = pda_ctl_set_date((uint16_t)id, check_int(L, -3), check_int(L, -2), check_int(L, -1));
        lua_pop(L, 3);
    } else if (!strcmp(k, "slider") || !strcmp(k, "progress") || !strcmp(k, "stepper") ||
               !strcmp(k, "scroll") || !strcmp(k, "pane")) {
        rc = pda_ctl_set_value((uint16_t)id, check_int(L, 2));
    } else if (!strcmp(k, "duration") || !strcmp(k, "countdown")) { /* seconds */
        rc = pda_ctl_set_value((uint16_t)id, check_secs(L, 2));
    } else if (!strcmp(k, "split")) {
        rc = pda_ctl_set_value((uint16_t)id, check_int(L, 2) - 1);
    } else if (!strcmp(k, "qr")) { /* any bytes */
        size_t n = 0;
        const char *b = luaL_checklstring(L, 2, &n);
        rc = pda_ctl_set_qr_bytes((uint16_t)id, b, (int)n);
    } else if (!strcmp(k, "picture")) { /* a number zooms; a name loads (nil empties) */
        if (lua_type(L, 2) == LUA_TNUMBER) {
            rc = pda_ctl_set_value((uint16_t)id, check_int(L, 2));
        } else {
            rc = pda_ctl_set_picture((uint16_t)id, luaL_optstring(L, 2, NULL));
            pda_ctl_draw((uint16_t)id);
            lua_pushboolean(L, rc == PDA_OK); /* false: it says why in its place */
            return 1;
        }
    } else if (!strcmp(k, "textview")) { /* a number scrolls, text replaces the text */
        rc = lua_type(L, 2) == LUA_TNUMBER
                 ? pda_ctl_set_value((uint16_t)id, check_int(L, 2))
                 : pda_ctl_set_long_text((uint16_t)id, luaL_checkstring(L, 2));
    } else if (!strcmp(k, "gadget") || !strcmp(k, "image")) {
        rc = PDA_OK; /* nothing to set: just redraw */
    } else {
        rc = pda_ctl_set_text((uint16_t)id, luaL_checkstring(L, 2));
    }
    check_rc(L, rc, "set");
    pda_ctl_draw((uint16_t)id);
    return 0;
}

static int l_items(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    luaL_argcheck(L,
                  k && (!strcmp(k, "list") || !strcmp(k, "popup") || !strcmp(k, "tabs") ||
                        !strcmp(k, "toolbar") || !strcmp(k, "field") || !strcmp(k, "tokens")),
                  1, "not a list, popup, tabs, toolbar, field or token field");
    record(L, id);
    set_items(L, id, 2, lua_gettop(L));
    lua_pop(L, 1);
    pda_ctl_draw((uint16_t)id);
    return 0;
}

/* pda.checked(id, row) -> true/false; pda.checked(id, row, on) sets it (rows from 1).
 * Revision 25: pda.checked(id) -> the marked rows, {2, 5, ...}; pda.checked(id, true|false)
 * marks every row or none. */
static int l_checked(lua_State *L)
{
    int id = check_int(L, 1);
    if (lua_gettop(L) == 1) {
        int n = pda_ctl_get_checked((uint16_t)id, -1);
        check_rc(L, n, "checked");
        lua_createtable(L, n, 0);
        for (int r = 0, k = 0; k < n; r++) {
            int v = pda_ctl_get_checked((uint16_t)id, r);
            if (v < 0) {
                break;
            }
            if (v) {
                lua_pushinteger(L, r + 1);
                lua_rawseti(L, -2, ++k);
            }
        }
        return 1;
    }
    if (lua_isboolean(L, 2)) {
        check_rc(L, pda_ctl_set_checked((uint16_t)id, -1, lua_toboolean(L, 2)), "checked");
        pda_ctl_draw((uint16_t)id);
        return 0;
    }
    int row = check_int(L, 2) - 1;
    if (lua_gettop(L) >= 3) {
        check_rc(L, pda_ctl_set_checked((uint16_t)id, row, lua_toboolean(L, 3)), "checked");
        pda_ctl_draw((uint16_t)id);
        return 0;
    }
    int v = pda_ctl_get_checked((uint16_t)id, row);
    check_rc(L, v, "checked");
    lua_pushboolean(L, v == 1);
    return 1;
}

/* pda.style(id, style): changes a control's style ("radio", "wrap heading", a number). */
static int l_style(lua_State *L)
{
    int id = check_int(L, 1);
    const char *k = kind_of(L, id);
    if (!k) {
        return luaL_error(L, "no control with id %d", id);
    }
    lua_settop(L, 2);
    lua_createtable(L, 0, 1); /* opt_style reads spec.style from argument 1 */
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, "style");
    lua_replace(L, 1);
    int style = opt_style(L, k);
    check_rc(L, pda_ctl_set_style((uint16_t)id, style < 0 ? 0 : style), "style");
    pda_ctl_draw((uint16_t)id);
    return 0;
}

static int l_show(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_show((uint16_t)id, lua_isnone(L, 2) || lua_toboolean(L, 2)), "show");
    return 0;
}

static int l_focus(lua_State *L)
{
    check_rc(L, pda_ctl_focus((uint16_t)check_int(L, 1)), "focus");
    return 0;
}

static int l_remove(lua_State *L)
{
    int id = check_int(L, 1);
    check_rc(L, pda_ctl_remove((uint16_t)id), "remove");
    forget(L, id);
    controls(L); /* the controls in a pane went with it */
    lua_pushnil(L);
    while (lua_next(L, -2)) { /* key, record */
        bool in = false;
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "pane");
            in = lua_tointeger(L, -1) == id;
            lua_pop(L, 1);
        }
        lua_pop(L, 1); /* the record; the key stays for lua_next */
        if (in) {
            lua_pushvalue(L, -1);
            lua_pushnil(L);
            lua_rawset(L, -4); /* clearing a field during lua_next is allowed */
        }
    }
    lua_pop(L, 1);
    return 0;
}

static int l_clear_controls(lua_State *L)
{
    pda_ctl_clear();
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, CONTROLS);
    return 0;
}

static int l_draw_controls(lua_State *L)
{
    (void)L;
    pda_form_draw();
    return 0;
}

/* ---- Menus, dialogs, timer ------------------------------------------------------------- */

/* pda.menu{ {"Options", {1, "Reset", "R"}, {2, "About"}}, ... } or pda.menu(nil) */
static int l_menu(lua_State *L)
{
    pda_menu_clear();
    if (lua_isnoneornil(L, 1)) {
        return 0;
    }
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer nm = luaL_len(L, 1);
    for (lua_Integer m = 1; m <= nm; m++) {
        lua_geti(L, 1, m);
        int mt = lua_gettop(L);
        luaL_checktype(L, mt, LUA_TTABLE);
        lua_geti(L, mt, 1);
        const char *title = luaL_checkstring(L, -1);
        lua_Integer ni = luaL_len(L, mt);
        for (lua_Integer i = 2; i <= ni; i++) {
            lua_geti(L, mt, i);
            int it = lua_gettop(L);
            luaL_checktype(L, it, LUA_TTABLE);
            lua_geti(L, it, 1);
            lua_geti(L, it, 2);
            lua_geti(L, it, 3);
            int id = check_int(L, -3);
            const char *label = luaL_checkstring(L, -2);
            const char *sc = luaL_optstring(L, -1, "");
            int rc = pda_menu_add(title, (uint16_t)id, label, sc[0]);
            if (rc == PDA_E_LIMIT) {
                return luaL_error(L, "menu: at most %d menus of %d items", PDA_MAX_MENUS,
                                  PDA_MAX_MENU_ITEMS);
            }
            check_rc(L, rc, "menu");
            lua_settop(L, it - 1);
        }
        lua_settop(L, mt - 1);
    }
    return 0;
}

/* pda.prompt(title, label, text, "password" | "number", max) -> the text, or nil. */
static int l_prompt(lua_State *L)
{
    static const char *const kinds[] = {"text", "password", "number", NULL};
    const char *title = luaL_checkstring(L, 1);
    const char *label = luaL_optstring(L, 2, NULL);
    const char *text = luaL_optstring(L, 3, "");
    int kind = luaL_checkoption(L, 4, "text", kinds);
    int max = (int)luaL_optinteger(L, 5, kind == 1 ? 63 : 100);
    luaL_argcheck(L, max >= 1 && max <= (kind == 1 ? 63 : 255), 5, "max out of range");
    char buf[256];
    snprintf(buf, (size_t)max + 1, "%s", text);
    lua_rt_watchdog_pause();
    int r = pda_prompt(title, label && *label ? label : NULL, buf, max + 1,
                       kind == 1   ? PDA_CTL_F_PASSWORD
                       : kind == 2 ? PDA_CTL_F_NUMBER
                                   : 0);
    lua_rt_watchdog_resume();
    if (r == 1) {
        lua_pushstring(L, buf);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

/* pda.prompt_number(title, label, value, min, max) -> the number, or nil (revision 13). */
static int l_prompt_number(lua_State *L)
{
    const char *title = luaL_checkstring(L, 1);
    const char *label = luaL_optstring(L, 2, NULL);
    lua_Integer v = luaL_optinteger(L, 3, 0);
    lua_Integer lo = luaL_optinteger(L, 4, -2147483647);
    lua_Integer hi = luaL_optinteger(L, 5, 2147483647);
    luaL_argcheck(L, lo >= -2147483647 && lo <= 2147483647, 4, "min out of range");
    luaL_argcheck(L, hi >= -2147483647 && hi <= 2147483647, 5, "max out of range");
    int32_t value = (int32_t)(v < lo ? lo : v > hi ? hi : v);
    lua_rt_watchdog_pause();
    int r =
        pda_prompt_number(title, label && *label ? label : NULL, &value, (int32_t)lo, (int32_t)hi);
    lua_rt_watchdog_resume();
    if (r == 1) {
        lua_pushinteger(L, value);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

/* pda.choose(title, items, sel) -> the item's number, or nil. */
static int l_choose(lua_State *L)
{
    const char *title = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_Integer n = luaL_len(L, 2);
    luaL_argcheck(L, n >= 1 && n <= 1000, 2, "1 to 1000 items");
    int sel = (int)luaL_optinteger(L, 3, 0) - 1;
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)n, 0);
    lua_createtable(L, (int)n, 0); /* the items as strings, kept during the dialog */
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, 2, i);
        luaL_tolstring(L, -1, NULL);
        arr[i - 1] = lua_tostring(L, -1);
        lua_rawseti(L, -3, i);
        lua_pop(L, 1);
    }
    lua_rt_watchdog_pause();
    int r = pda_choose(title, arr, (int)n, sel);
    lua_rt_watchdog_resume();
    if (r < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, r + 1);
    }
    return 1;
}

/* pda.choose_find(title, items, {hint =, other =}) (revision 39) -> number, what was typed;
 * "other", what was typed; or nil. */
static int l_choose_find(lua_State *L)
{
    const char *title = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_Integer n = luaL_len(L, 2);
    luaL_argcheck(L, n >= 0 && n <= 5000, 2, "at most 5000 items");
    const char *hint = NULL, *other = NULL;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        lua_getfield(L, 3, "hint"); /* both stay on the stack during the dialog */
        hint = luaL_optstring(L, -1, NULL);
        lua_getfield(L, 3, "other");
        other = luaL_optstring(L, -1, NULL);
    }
    const char **arr = lua_newuserdatauv(L, sizeof(char *) * (size_t)(n ? n : 1), 0);
    lua_createtable(L, (int)n, 0); /* the items as strings, kept during the dialog */
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, 2, i);
        luaL_tolstring(L, -1, NULL);
        arr[i - 1] = lua_tostring(L, -1);
        lua_rawseti(L, -3, i);
        lua_pop(L, 1);
    }
    char typed[128];
    lua_rt_watchdog_pause();
    int r = pda_choose_find(title, hint, arr, (int)n, other, typed, sizeof(typed));
    lua_rt_watchdog_resume();
    if (r == PDA_CHOSE_NONE) {
        lua_pushnil(L);
        return 1;
    }
    if (r == PDA_CHOSE_OTHER) {
        lua_pushstring(L, "other");
    } else {
        lua_pushinteger(L, r + 1);
    }
    lua_pushstring(L, typed);
    return 2;
}

static int l_progress_open(lua_State *L)
{
    const char *title = luaL_checkstring(L, 1);
    const char *msg = luaL_optstring(L, 2, "");
    lua_pushboolean(L, pda_progress_open(title, msg) == 1);
    return 1;
}

/* pda.progress_set(percent, message) -> false once Cancel was tapped. Each call is a sign
 * of life: a long job that calls it every few seconds is not stopped as not responding. */
static int l_progress_set(lua_State *L)
{
    int pct = check_int(L, 1);
    const char *msg = luaL_optstring(L, 2, NULL);
    lua_rt_watchdog_kick();
    lua_pushboolean(L, pda_progress_set(pct, msg) == 1);
    return 1;
}

static int l_progress_close(lua_State *L)
{
    (void)L;
    pda_progress_close();
    return 0;
}

/* pda.body_font() -> "std", or "large" with Large text on (revision 17). */
static int l_body_font(lua_State *L)
{
    lua_pushstring(L, pda_body_font() == PDA_FONT_LARGE ? "large" : "std");
    return 1;
}

/* pda.notify(title, [text], [sound]): a notification in the system's list (revision 18),
 * with one of the app's sounds by name, "none", or its default when sound is given as ""
 * (revision 71: pda_notify_sound). Without sound it is quiet, as before. */
static int l_notify(lua_State *L)
{
    const char *title = luaL_checkstring(L, 1);
    const char *text = luaL_optstring(L, 2, "");
    luaL_argcheck(L, title[0], 1, "empty title");
    if (lua_isnoneornil(L, 3)) {
        pda_notify(title, text);
    } else {
        pda_notify_sound(title, text, luaL_checkstring(L, 3));
    }
    return 0;
}

/* pda.setting(key) -> the value on the app's settings page (revision 19): a boolean for a
 * switch, a number, a string for text, and for a choice its number from 1 and its name. */
static int l_setting(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    const appset_item_t *it = appset_find(pda_rt_id(), key);
    if (!it || it->kind == APPSET_HEADING) {
        lua_pushnil(L);
        return 1;
    }
    switch (it->kind) {
    case APPSET_SWITCH:
        lua_pushboolean(L, it->value != 0);
        return 1;
    case APPSET_CHOICE:
        lua_pushinteger(L, it->value + 1);
        lua_pushstring(L, it->items[it->value]);
        return 2;
    case APPSET_TEXT:
        lua_pushstring(L, it->text);
        return 1;
    default:
        lua_pushinteger(L, it->value);
        return 1;
    }
}

/* pda.set_setting(key, value) -> true, or false if the page doesn't allow it (revision
 * 19). A choice takes its number from 1 or its name. */
static int l_set_setting(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    const appset_item_t *it = appset_find(pda_rt_id(), key);
    int r = PDA_E_INVAL;
    if (it && it->kind == APPSET_SWITCH) {
        r = pda_setting_set_int(key, lua_toboolean(L, 2) ? 1 : 0);
    } else if (it && it->kind == APPSET_CHOICE && lua_type(L, 2) == LUA_TSTRING) {
        const char *name = lua_tostring(L, 2);
        for (int i = 0; i < it->nitems; i++) {
            if (!strcmp(it->items[i], name)) {
                r = pda_setting_set_int(key, i);
            }
        }
    } else if (it && it->kind == APPSET_CHOICE && lua_isinteger(L, 2)) {
        r = pda_setting_set_int(key, (int32_t)lua_tointeger(L, 2) - 1);
    } else if (it && it->kind == APPSET_NUMBER && lua_isinteger(L, 2)) {
        r = pda_setting_set_int(key, (int32_t)lua_tointeger(L, 2));
    } else if (it && it->kind == APPSET_TEXT && lua_type(L, 2) == LUA_TSTRING) {
        r = pda_setting_set_text(key, lua_tostring(L, 2));
    }
    lua_pushboolean(L, r == PDA_OK);
    return 1;
}

/* ---- Summaries (revision 20) ---- */

static void set_int(lua_State *L, const char *k, lua_Integer v)
{
    lua_pushinteger(L, v);
    lua_setfield(L, -2, k);
}

static void set_str(lua_State *L, const char *k, const char *v)
{
    lua_pushstring(L, v);
    lua_setfield(L, -2, k);
}

static void set_bool(lua_State *L, const char *k, bool v)
{
    lua_pushboolean(L, v);
    lua_setfield(L, -2, k);
}

/* tenths of a degree (or a %) to a number; nil when the service gave none */
static void set_tenths(lua_State *L, const char *k, int16_t v)
{
    if (v != PDA_WX_NONE) {
        lua_pushnumber(L, v / 10.0);
        lua_setfield(L, -2, k);
    }
}

static const char *const s_wx_names[] = {"unknown", "clear",  "partly", "cloudy",  "fog",
                                         "drizzle", "rain",   "heavy_rain", "showers",
                                         "sleet",   "snow",   "thunder", "wind"};

static const char *wx_name(int c)
{
    return c >= 0 && c < (int)(sizeof(s_wx_names) / sizeof(s_wx_names[0])) ? s_wx_names[c]
                                                                             : "unknown";
}

/* pda.agenda([days [, from]]) -> Date Book's events on `days` days (1, up to 31) from the
 * day of `from` (pda.now()): {start=, minutes= (nil all day), all_day=, alarm=, title=}. */
static int l_agenda(lua_State *L)
{
    int days = (int)luaL_optinteger(L, 1, 1);
    int64_t from = (int64_t)luaL_optinteger(L, 2, pda_time());
    luaL_argcheck(L, days >= 1 && days <= 31, 1, "1 to 31 days");
    enum { MAX = 200 };
    pda_agenda_item_t *a = lua_newuserdatauv(L, MAX * sizeof(*a), 0);
    int n = pda_agenda(from, days, a, MAX);
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 5);
        set_int(L, "start", a[i].start);
        if (a[i].minutes >= 0) {
            set_int(L, "minutes", a[i].minutes);
        }
        set_bool(L, "all_day", a[i].minutes < 0);
        set_bool(L, "alarm", a[i].alarm);
        set_str(L, "title", a[i].title);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.todos([by [, undated]]) -> unfinished to-dos due by the day of `by` (pda.now()),
 * and undated ones unless undated is false: {text=, priority=, due= (nil: no date)}. */
static int l_todos(lua_State *L)
{
    int64_t by = (int64_t)luaL_optinteger(L, 1, pda_time());
    bool undated = lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2);
    enum { MAX = 200 };
    pda_todo_item_t *t = lua_newuserdatauv(L, MAX * sizeof(*t), 0);
    int n = pda_todos(by, undated, t, MAX);
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 3);
        set_str(L, "text", t[i].text);
        set_int(L, "priority", t[i].priority);
        if (t[i].due >= 0) {
            set_int(L, "due", t[i].due);
        }
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.unread() -> {mail=, texts=, mesh=, notifications=} */
static int l_unread(lua_State *L)
{
    pda_unread_t u;
    pda_unread(&u);
    lua_createtable(L, 0, 4);
    set_int(L, "mail", u.mail);
    set_int(L, "texts", u.texts);
    set_int(L, "mesh", u.mesh);
    set_int(L, "notifications", u.notifications);
    return 1;
}

/* pda.forecast() -> Weather's last forecast or nil: {fetched=, place=, text=, temp= (°C),
 * humidity=, cond= ("clear", "rain"...), night=, fahrenheit=, alerts=, alert=, severity=,
 * days = {{date=, hi=, lo=, pop=, cond=}, ...}}; values a service did not give are nil. */
static int l_forecast(lua_State *L)
{
    pda_forecast_t *f = lua_newuserdatauv(L, sizeof(*f), 0);
    if (!pda_forecast(f)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 12);
    set_int(L, "fetched", f->fetched);
    set_str(L, "place", f->place);
    set_str(L, "text", f->text);
    set_tenths(L, "temp", f->temp);
    if (f->humidity != PDA_WX_NONE) {
        set_int(L, "humidity", f->humidity);
    }
    set_str(L, "cond", wx_name(f->cond));
    set_bool(L, "night", f->night);
    set_bool(L, "fahrenheit", f->fahrenheit);
    set_int(L, "alerts", f->nalerts);
    if (f->nalerts) {
        set_str(L, "alert", f->alert);
        set_int(L, "severity", f->severity);
    }
    lua_createtable(L, f->ndays, 0);
    for (int i = 0; i < f->ndays; i++) {
        const pda_wx_day_t *d = &f->days[i];
        lua_createtable(L, 0, 5);
        set_int(L, "date", d->date);
        set_tenths(L, "hi", d->hi);
        set_tenths(L, "lo", d->lo);
        if (d->pop != PDA_WX_NONE) {
            set_int(L, "pop", d->pop);
        }
        set_str(L, "cond", wx_name(d->cond));
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "days");
    return 1;
}

/* pda.power_history([max]) -> the newest max (200, up to 1024) power events, oldest
 * first: {time=, kind= ("start", "on", "alarm", "background", "off", "plug", "unplug",
 * "sample"), percent=, mv=} (nil when unknown). */
static int l_power_history(lua_State *L)
{
    static const char *const kinds[] = {"",    "start", "on",     "alarm", "background",
                                        "off", "plug",  "unplug", "sample"};
    int max = (int)luaL_optinteger(L, 1, 200);
    luaL_argcheck(L, max >= 1 && max <= 1024, 1, "1 to 1024");
    pda_power_event_t *e = lua_newuserdatauv(L, (size_t)max * sizeof(*e), 0);
    int n = pda_power_history(e, max);
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 4);
        set_int(L, "time", e[i].time);
        set_str(L, "kind", e[i].kind < sizeof(kinds) / sizeof(kinds[0]) ? kinds[e[i].kind] : "");
        if (e[i].percent >= 0) {
            set_int(L, "percent", e[i].percent);
        }
        if (e[i].mv) {
            set_int(L, "mv", e[i].mv);
        }
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.power_source() -> {usb=, pad=, charging=, full=, fault=} (all false on battery) */
static int l_power_source(lua_State *L)
{
    unsigned p = pda_power_source();
    lua_createtable(L, 0, 5);
    set_bool(L, "usb", p & PDA_POWER_USB);
    set_bool(L, "pad", p & PDA_POWER_PAD);
    set_bool(L, "charging", p & PDA_POWER_CHARGING);
    set_bool(L, "full", p & PDA_POWER_FULL);
    set_bool(L, "fault", p & PDA_POWER_FAULT);
    return 1;
}

/* pda.home() -> {lat=, lon= (degrees), city=, zone=} or nil (no position: UTC) */
static int l_home(lua_State *L)
{
    pda_place_t p;
    if (!pda_home_place(&p)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, p.lat / 10000.0);
    lua_setfield(L, -2, "lat");
    lua_pushnumber(L, p.lon / 10000.0);
    lua_setfield(L, -2, "lon");
    set_str(L, "city", p.city);
    set_str(L, "zone", p.zone);
    return 1;
}

/* ---- Cryptography (revision 21) ------------------------------------------------------ */

/* pda.random_bytes(n) -> a string of n random bytes (1..4096) */
static int l_random_bytes(lua_State *L)
{
    lua_Integer n = luaL_checkinteger(L, 1);
    luaL_argcheck(L, n >= 1 && n <= PDA_RANDOM_MAX, 1, "1 to 4096 bytes");
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)n);
    pda_random_bytes(p, (size_t)n);
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

/* pda.app_key() -> the app's 32-byte key on this device, or nil + message (revision 64) */
static int l_app_key(lua_State *L)
{
    uint8_t key[32];
    int rc = pda_app_key(key);
    if (rc < 0) {
        lua_pushnil(L);
        lua_pushstring(L, "the key can't be read");
        return 2;
    }
    lua_pushlstring(L, (const char *)key, sizeof(key));
    pda_wipe(key, sizeof(key));
    return 1;
}

/* pda.sha256(s) -> 32 bytes */
static int l_sha256(lua_State *L)
{
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    uint8_t out[32];
    pda_sha256(s, len, out);
    lua_pushlstring(L, (const char *)out, 32);
    return 1;
}

/* pda.hmac(key, s) -> 32 bytes (HMAC-SHA-256) */
static int l_hmac(lua_State *L)
{
    size_t klen, len;
    const char *k = luaL_checklstring(L, 1, &klen);
    const char *s = luaL_checklstring(L, 2, &len);
    uint8_t out[32];
    pda_hmac_sha256(k, klen, s, len, out);
    lua_pushlstring(L, (const char *)out, 32);
    return 1;
}

/* pda.pbkdf2(password, salt, iterations, [bytes = 32]) -> a key. The time it takes does
 * not count against the watchdog. */
static int l_pbkdf2(lua_State *L)
{
    size_t plen, slen;
    const char *pw = luaL_checklstring(L, 1, &plen);
    const char *salt = luaL_checklstring(L, 2, &slen);
    lua_Integer it = luaL_checkinteger(L, 3);
    lua_Integer n = luaL_optinteger(L, 4, 32);
    luaL_argcheck(L, it >= 1 && it <= PDA_PBKDF2_MAX_ITERATIONS, 3, "1 to 2000000");
    luaL_argcheck(L, n >= 1 && n <= 1024, 4, "1 to 1024 bytes");
    uint8_t out[1024];
    lua_rt_watchdog_pause();
    pda_pbkdf2_sha256(pw, plen, salt, slen, (uint32_t)it, out, (size_t)n);
    lua_rt_watchdog_resume();
    lua_pushlstring(L, (const char *)out, (size_t)n);
    pda_wipe(out, sizeof out);
    return 1;
}

static const uint8_t *check_key(lua_State *L, int arg)
{
    size_t len;
    const char *k = luaL_checklstring(L, arg, &len);
    luaL_argcheck(L, len == 32, arg, "a key is 32 bytes");
    return (const uint8_t *)k;
}

/* pda.encrypt(key, text, [aad]) -> IV (12) .. ciphertext .. tag (16), with a new random IV
 * (AES-256-GCM). */
static int l_encrypt(lua_State *L)
{
    const uint8_t *key = check_key(L, 1);
    size_t len, alen = 0;
    const char *in = luaL_checklstring(L, 2, &len);
    const char *aad = luaL_optlstring(L, 3, NULL, &alen);
    luaL_Buffer b;
    uint8_t *p = (uint8_t *)luaL_buffinitsize(L, &b, len + 28);
    pda_random_bytes(p, 12);
    pda_aes_gcm_seal(key, p, aad, alen, in, len, p + 12, p + 12 + len);
    luaL_pushresultsize(&b, len + 28);
    return 1;
}

/* pda.decrypt(key, box, [aad]) -> the text, or nil and "changed or wrong key" */
static int l_decrypt(lua_State *L)
{
    const uint8_t *key = check_key(L, 1);
    size_t blen, alen = 0;
    const uint8_t *box = (const uint8_t *)luaL_checklstring(L, 2, &blen);
    const char *aad = luaL_optlstring(L, 3, NULL, &alen);
    if (blen < 28) {
        lua_pushnil(L);
        lua_pushliteral(L, "too short");
        return 2;
    }
    size_t len = blen - 28;
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, len ? len : 1);
    if (pda_aes_gcm_open(key, box, aad, alen, box + 12, len, p, box + 12 + len) != 0) {
        luaL_pushresultsize(&b, 0);
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_pushliteral(L, "changed or wrong key");
        return 2;
    }
    luaL_pushresultsize(&b, len);
    return 1;
}

/* pda.hex(s) -> lowercase hex; pda.unhex(h) -> the bytes, or nil if h is not hex */
static int l_hex(lua_State *L)
{
    size_t len;
    const uint8_t *s = (const uint8_t *)luaL_checklstring(L, 1, &len);
    static const char D[] = "0123456789abcdef";
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, len * 2 + 1);
    for (size_t i = 0; i < len; i++) {
        p[2 * i] = D[s[i] >> 4];
        p[2 * i + 1] = D[s[i] & 15];
    }
    luaL_pushresultsize(&b, len * 2);
    return 1;
}

static int hexval(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

static int l_unhex(lua_State *L)
{
    size_t len;
    const char *h = luaL_checklstring(L, 1, &len);
    if (len % 2) {
        lua_pushnil(L);
        return 1;
    }
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, len / 2 + 1);
    for (size_t i = 0; i < len; i += 2) {
        int hi = hexval(h[i]), lo = hexval(h[i + 1]);
        if (hi < 0 || lo < 0) {
            luaL_pushresultsize(&b, 0);
            lua_pop(L, 1);
            lua_pushnil(L);
            return 1;
        }
        p[i / 2] = (char)(hi << 4 | lo);
    }
    luaL_pushresultsize(&b, len / 2);
    return 1;
}

/* pda.settings_page() -> true if the user changed something (revision 19). */
static int l_settings_page(lua_State *L)
{
    lua_pushboolean(L, pda_settings_open());
    return 1;
}

/* pda.clipboard() -> its text; pda.clipboard(text) sets it (revision 14). */
static int l_clipboard(lua_State *L)
{
    if (lua_gettop(L) >= 1) {
        size_t n;
        const char *t = luaL_checklstring(L, 1, &n);
        pda_clipboard_set(t, (int)n);
        return 0;
    }
    int n = pda_clipboard_get(NULL, 0);
    luaL_Buffer b;
    char *t = luaL_buffinitsize(L, &b, (size_t)n + 1);
    pda_clipboard_get(t, n + 1);
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

/* pda.language(i) -> the user's i-th language (from 1; "en"...), or nil past the end. With
 * no argument: the list as a table. */
static int l_language(lua_State *L)
{
    char tag[PDA_LANG_TAG_MAX + 1];
    if (lua_isnoneornil(L, 1)) {
        lua_newtable(L);
        for (int i = 0; pda_language(i, tag, sizeof(tag)) > 0; i++) {
            lua_pushstring(L, tag);
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }
    lua_Integer i = luaL_checkinteger(L, 1);
    if (i < 1 || i > 64 || pda_language((int)i - 1, tag, sizeof(tag)) == 0) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, tag);
    }
    return 1;
}

/* pda.app_language() -> the language this app shows. */
static int l_app_language(lua_State *L)
{
    char tag[PDA_LANG_TAG_MAX + 1];
    pda_app_language(tag, sizeof(tag));
    lua_pushstring(L, tag);
    return 1;
}

/* pda.tr(key, ...) -> key's text in the app's language; the arguments fill {1}..{9}
 * (numbers too; a whole number first picks the plural form). */
static int l_tr(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    int n = lua_gettop(L) - 1;
    n = n > 9 ? 9 : n;
    const char *args[10];
    for (int i = 0; i < n; i++) {
        args[i] = luaL_tolstring(L, i + 2, NULL); /* left on the stack until we return */
    }
    args[n] = NULL;
    luaL_Buffer b;
    char *out = luaL_buffinitsize(L, &b, 1024);
    int len = pda_tr(key, out, 1024, args);
    luaL_pushresultsize(&b, (size_t)len);
    return 1;
}

/* pda.status(message, ms) or pda.status(nil). */
static int l_status(lua_State *L)
{
    pda_status(luaL_optstring(L, 1, NULL), (int)luaL_optinteger(L, 2, 0));
    return 0;
}

static int l_alert(lua_State *L)
{
    static const char *const kinds[] = {"info", "confirm", "warning", "error", NULL};
    const char *title = luaL_checkstring(L, 1);
    const char *msg = luaL_optstring(L, 2, "");
    const char *buttons = luaL_optstring(L, 3, "OK");
    int kind = luaL_checkoption(L, 4, "info", kinds);
    lua_rt_watchdog_pause();
    int r = pda_alert((pda_alert_kind_t)kind, title, msg, buttons);
    lua_rt_watchdog_resume();
    if (r < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, r + 1);
    }
    return 1;
}

static int l_timer(lua_State *L)
{
    lua_Integer ms = luaL_optinteger(L, 1, -1);
    pda_set_timer(ms < 0 ? -1 : ms > 86400000 ? 86400000 : (int32_t)ms);
    return 0;
}

static int l_exit(lua_State *L)
{
    (void)L;
    pda_exit();
    return 0;
}

/* ---- Time ------------------------------------------------------------------------------ */

static int l_now(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)pda_time());
    return 1;
}

static int l_millis(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)pda_millis());
    return 1;
}

static int l_date(lua_State *L)
{
    lua_Integer t = luaL_optinteger(L, 1, (lua_Integer)pda_time());
    pda_datetime_t d;
    pda_datetime((int64_t)t, &d);
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, d.year);
    lua_setfield(L, -2, "year");
    lua_pushinteger(L, d.month);
    lua_setfield(L, -2, "month");
    lua_pushinteger(L, d.day);
    lua_setfield(L, -2, "day");
    lua_pushinteger(L, d.hour);
    lua_setfield(L, -2, "hour");
    lua_pushinteger(L, d.min);
    lua_setfield(L, -2, "min");
    lua_pushinteger(L, d.sec);
    lua_setfield(L, -2, "sec");
    lua_pushinteger(L, d.wday + 1); /* 1 = Sunday, as in os.date("*t") */
    lua_setfield(L, -2, "wday");
    return 1;
}

/* ---- Files ----------------------------------------------------------------------------- */

static int l_read(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    if (!lua_isnoneornil(L, 2)) { /* revision 32: a part */
        return read_part(L, 0, name, 2);
    }
    int size = pda_file_size(name);
    if (size < 0) {
        return fail_code(L, size);
    }
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)size + 1);
    int n = pda_file_read(name, p, size);
    if (n < 0) {
        return fail_code(L, n);
    }
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

static int l_write(lua_State *L)
{
    size_t len;
    const char *name = luaL_checkstring(L, 1);
    const char *data = luaL_checklstring(L, 2, &len);
    luaL_argcheck(L, len <= 1024 * 1024, 2, "larger than 1 MB");
    int rc = pda_file_write(name, data, (int)len);
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.append(name, data) -> true, or nil + message (revision 36) */
static int l_append(lua_State *L)
{
    size_t len;
    const char *name = luaL_checkstring(L, 1);
    const char *data = luaL_checklstring(L, 2, &len);
    luaL_argcheck(L, len <= 1024 * 1024, 2, "larger than 1 MB");
    int rc = pda_file_append(name, data, (int)len);
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.write_at(name, offset, data) -> true, or nil + message (revision 36) */
static int l_write_at(lua_State *L)
{
    size_t len;
    const char *name = luaL_checkstring(L, 1);
    lua_Integer off = luaL_checkinteger(L, 2);
    luaL_argcheck(L, off >= 0 && off <= 0x7FFFFFFF, 2, "offset out of range");
    const char *data = luaL_checklstring(L, 3, &len);
    luaL_argcheck(L, len <= 1024 * 1024, 3, "larger than 1 MB");
    int rc = pda_file_write_at(name, (uint32_t)off, data, (int)len);
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.rename(from, to) -> true, or nil + message (revision 36) */
static int l_rename(lua_State *L)
{
    int rc = pda_file_rename(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_remove_file(lua_State *L)
{
    int rc = pda_file_remove(luaL_checkstring(L, 1));
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_files(lua_State *L)
{
    lua_newtable(L);
    char name[PDA_FILE_NAME_MAX + 1];
    for (int i = 0; i < 1000 && pda_file_list(i, name, sizeof(name)) == 1; i++) {
        lua_pushstring(L, name);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* ---- System ---------------------------------------------------------------------------- */

static int l_log(lua_State *L)
{
    int n = lua_gettop(L); /* before luaL_buffinit, which may push a box */
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; i++) {
        if (i > 1) {
            luaL_addchar(&b, ' ');
        }
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    pda_log(lua_tostring(L, -1));
    return 0;
}

static int l_beep(lua_State *L)
{
    pda_beep(opt_int(L, 1, 2000), opt_int(L, 2, 100));
    return 0;
}

/* pda.sound("key" | "message" | "alarm" | "none") (revision 38): the system's sounds. */
static int l_sound(lua_State *L)
{
    static const char *const names[] = {"none", "key", "message", "alarm", NULL};
    pda_sound(luaL_checkoption(L, 1, NULL, names)); /* in the order of PDA_SOUND_* */
    return 0;
}

/* Revision 39. pda.stay_awake(on): Auto-off waits. */
/* pda.format(what, [t]): t (default now) as the user writes it (revision 40). */
static int l_format(lua_State *L)
{
    static const char *const what[] = {"time", "tight", "hour", "date", "weekday", "long", "day",
                                       NULL}; /* PDA_FMT_* */
    char buf[PDA_FMT_MAX];
    int w = luaL_checkoption(L, 1, NULL, what);
    lua_Integer t = luaL_optinteger(L, 2, (lua_Integer)pda_time());
    luaL_argcheck(L, pda_format_time(buf, sizeof(buf), w, t) >= 0, 2, "not a date");
    lua_pushstring(L, buf);
    return 1;
}

/* pda.time_style() -> {h24 = true/false, order = "mdy"/"dmy"/"dots"/"iso", week = 1..7}: the
 * week's first day, 1 = Sunday as in pda.date. */
static int l_time_style(lua_State *L)
{
    static const char *const order[] = {"mdy", "dmy", "dots", "iso"};
    lua_createtable(L, 0, 3);
    lua_pushboolean(L, pda_time_style(PDA_TS_24H));
    lua_setfield(L, -2, "h24");
    lua_pushstring(L, order[pda_time_style(PDA_TS_ORDER) & 3]);
    lua_setfield(L, -2, "order");
    lua_pushinteger(L, pda_time_style(PDA_TS_WEEK_START) + 1);
    lua_setfield(L, -2, "week");
    return 1;
}

/* pda.find_target() -> file, position, text when the app was opened from Find (revision 41),
 * or nil. The position counts from 1, for string.sub. */
static int l_find_target(lua_State *L)
{
    pda_find_target_t t;
    if (pda_find_target(&t) != 1) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, t.file);
    lua_pushinteger(L, (lua_Integer)t.offset + 1);
    lua_pushstring(L, t.text);
    return 3;
}

/* pda.title_icon(id, {bits = 32 bytes or 64 hex digits, label = "", text = "", on = false})
 * -> true if it may show (revision 42); pda.title_icon(id, nil) takes it away;
 * pda.title_icon_tapped() -> the id whose tap started the app, or nil. */
static int l_title_icon(lua_State *L)
{
    int id = (int)luaL_checkinteger(L, 1);
    if (lua_isnoneornil(L, 2)) {
        lua_pushboolean(L, pda_title_icon_clear(id) == 1);
        return 1;
    }
    luaL_checktype(L, 2, LUA_TTABLE);
    pda_title_icon_t ic;
    memset(&ic, 0, sizeof(ic));
    size_t n = 0;
    lua_getfield(L, 2, "bits");
    const char *b = luaL_checklstring(L, -1, &n);
    if (n == 64) {
        for (int i = 0; i < 32; i++) {
            int hi = hexval(b[2 * i]), lo = hexval(b[2 * i + 1]);
            if (hi < 0 || lo < 0) {
                return luaL_error(L, "bits: 32 bytes or 64 hex digits");
            }
            ic.bits[i] = (uint8_t)(hi << 4 | lo);
        }
    } else if (n == 32) {
        memcpy(ic.bits, b, 32);
    } else {
        return luaL_error(L, "bits: 32 bytes or 64 hex digits");
    }
    lua_pop(L, 1);
    lua_getfield(L, 2, "label");
    snprintf(ic.label, sizeof(ic.label), "%s", luaL_optstring(L, -1, ""));
    lua_getfield(L, 2, "text");
    snprintf(ic.text, sizeof(ic.text), "%s", luaL_optstring(L, -1, ""));
    lua_getfield(L, 2, "on");
    ic.on = lua_toboolean(L, -1) ? 1 : 0;
    lua_pop(L, 3);
    int rc = pda_title_icon_set(id, &ic);
    if (rc < 0) {
        return luaL_error(L, "title_icon: id 0-3");
    }
    lua_pushboolean(L, rc == 1);
    return 1;
}

static int l_title_icon_tapped(lua_State *L)
{
    int id = pda_title_icon_tapped();
    if (id < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, id);
    }
    return 1;
}

/* Revision 44. pda.remind(slot, time, text): true, or nil and why; pda.remind(slot) clears it.
 * pda.reminder(slot): the time set, or nil. pda.background(minutes): true, or nil and why.
 * pda.launch_reason(): "normal" or "background". */
static int l_remind(lua_State *L)
{
    int slot = (int)luaL_checkinteger(L, 1);
    int64_t when = (int64_t)luaL_optinteger(L, 2, 0);
    int rc = pda_reminder_set(slot, when, luaL_optstring(L, 3, ""));
    if (rc == PDA_OK) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, rc == PDA_E_LIMIT ? "too many reminders" : rc == PDA_E_INVAL ? "out of range or past" : "not allowed");
    return 2;
}

static int l_reminder(lua_State *L)
{
    int64_t t = pda_reminder_get((int)luaL_checkinteger(L, 1));
    if (t < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, (lua_Integer)t);
    }
    return 1;
}

static int l_background(lua_State *L)
{
    int rc = pda_background_every((int32_t)luaL_checkinteger(L, 1));
    if (rc == PDA_OK) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, rc == PDA_E_LIMIT ? "too many apps" : "not allowed");
    return 2;
}

static int l_launch_reason(lua_State *L)
{
    int r = pda_launch_reason();
    lua_pushstring(L, r == PDA_LAUNCH_BACKGROUND ? "background"
                      : r == PDA_LAUNCH_OPEN     ? "open"
                      : r == PDA_LAUNCH_SHARE    ? "share"
                                                 : "normal");
    return 1;
}

/* Revision 45. pda.open(link or file) and pda.share(text): true (an app was chosen), false
 * (cancelled), or nil and why. pda.launch_text(): what the app was opened with, or nil. */
static int open_result(lua_State *L, int rc)
{
    if (rc >= 0) {
        lua_pushboolean(L, rc == 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, rc == PDA_E_NOENT ? "no app opens it" : rc == PDA_E_DENIED ? "not now" : "bad argument");
    return 2;
}

static int l_open(lua_State *L)
{
    return open_result(L, pda_open(luaL_checkstring(L, 1)));
}

static int l_share(lua_State *L)
{
    return open_result(L, pda_share(luaL_checkstring(L, 1)));
}

/* Revision 46: pda.memory() -> {total, used, peak, largest} in bytes (the Lua heap). */
static int l_memory(lua_State *L)
{
    pda_memory_t m;
    pda_memory(&m);
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, m.total);
    lua_setfield(L, -2, "total");
    lua_pushinteger(L, m.used);
    lua_setfield(L, -2, "used");
    lua_pushinteger(L, m.peak);
    lua_setfield(L, -2, "peak");
    lua_pushinteger(L, m.largest);
    lua_setfield(L, -2, "largest");
    return 1;
}

/* Revision 47. pda.decode_picture(name, box_w, box_h) -> w, h, grey bytes (a string of
 * w * h, 0 black .. 255 white), or nil and why. pda.gray(x, y, w, h, bytes) draws them. */
static int l_decode_picture(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_Integer bw = luaL_checkinteger(L, 2), bh = luaL_checkinteger(L, 3);
    luaL_argcheck(L, bw >= 1 && bw <= 1000, 2, "width 1..1000");
    luaL_argcheck(L, bh >= 1 && bh <= 1000, 3, "height 1..1000");
    uint8_t *buf = lua_newuserdatauv(L, (size_t)(bw * bh), 0);
    int w = 0, h = 0;
    int rc = pda_picture_decode(name, (int)bw, (int)bh, buf, (int)(bw * bh), &w, &h);
    if (rc < 0) {
        return fail_code(L, rc);
    }
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    lua_pushlstring(L, (const char *)buf, (size_t)w * (size_t)h);
    return 3;
}

static int l_gray(lua_State *L)
{
    lua_Integer x = luaL_checkinteger(L, 1), y = luaL_checkinteger(L, 2);
    lua_Integer w = luaL_checkinteger(L, 3), h = luaL_checkinteger(L, 4);
    size_t len;
    const char *g = luaL_checklstring(L, 5, &len);
    luaL_argcheck(L, w >= 1 && h >= 1 && w <= 1000 && h <= 1000, 3, "size 1..1000");
    luaL_argcheck(L, len >= (size_t)(w * h), 5, "fewer than w * h bytes");
    pda_gray((int)x, (int)y, (int)w, (int)h, (const uint8_t *)g);
    return 0;
}

/* Revision 48: pda.last_crash() -> the app's last crash report (once), or nil. */
static int l_last_crash(lua_State *L)
{
    char *buf = lua_newuserdatauv(L, PDA_CRASH_MAX, 0);
    int n = pda_last_crash(buf, PDA_CRASH_MAX);
    if (n < 0) {
        lua_pushnil(L);
    } else {
        lua_pushlstring(L, buf, (size_t)n);
    }
    return 1;
}

/* Revision 49: why playing failed or stopped. */
void lpda_push_play_error(lua_State *L, int err)
{
    bool none = err == PDA_E_NOENT && pda_feature(PDA_FEAT_SPEAKER) == PDA_HERE_NO;
    lua_pushstring(L, none                  ? "no speaker"
                      : err == PDA_E_NOENT  ? "not found"
                      : err == PDA_E_FORMAT ? "not a sound"
                      : err == PDA_E_BUSY   ? "microphone on"
                      : err == PDA_E_NOMEM  ? "out of memory"
                      : err == PDA_E_DENIED ? "not now"
                      : err == PDA_E_INVAL  ? "bad name"
                                            : "speaker error");
}

/* ---- Music and podcasts (revision 53) ---- */

/* "music", "podcast", "audiobook" or "app" (the app's own files) */
static int media_kind(lua_State *L, int arg)
{
    static const char *const kinds[] = {"app", "music", "podcast", "audiobook", NULL};
    static const int vals[] = {0, PDA_DOC_MUSIC, PDA_DOC_PODCAST, PDA_DOC_AUDIOBOOK};
    return vals[luaL_checkoption(L, arg, NULL, kinds)];
}

static const char *media_state_name(int s)
{
    return s == PDA_MEDIA_PLAYING ? "playing" : s == PDA_MEDIA_PAUSED ? "paused" : "stopped";
}

static void push_tags(lua_State *L, const pda_media_tags_t *t)
{
    static const char *const fmts[] = {"", "mp3", "opus", "wav"};
    set_str(L, "title", t->title);
    set_str(L, "artist", t->artist);
    set_str(L, "album", t->album);
    set_int(L, "track", t->track);
    set_int(L, "length", t->length_ms);
    set_str(L, "format", (unsigned)t->format < 4 ? fmts[t->format] : "");
}

static int media_fail(lua_State *L, int rc)
{
    luaL_pushfail(L);
    lua_pushstring(L, rc == PDA_E_NOENT    ? "not found"
                      : rc == PDA_E_FORMAT ? "can't be played"
                      : rc == PDA_E_DENIED ? "not now"
                                           : "bad name");
    return 2;
}

/* pda.media_play(kind, {name...} [, index from 1 [, from_ms]]) -> true, or nil + why */
static int l_media_play(lua_State *L)
{
    int kind = media_kind(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_Integer n = (lua_Integer)lua_rawlen(L, 2);
    luaL_argcheck(L, n >= 1 && n <= PDA_MEDIA_QUEUE_MAX, 2, "1 to 1000 names");
    lua_Integer index = luaL_optinteger(L, 3, 1);
    luaL_argcheck(L, index >= 1 && index <= n, 3, "index out of range");
    lua_Integer from = luaL_optinteger(L, 4, 0);
    luaL_argcheck(L, from >= 0 && from <= 0x7FFFFFFF, 4, "from out of range");
    const char **names = lua_newuserdatauv(L, sizeof(char *) * (size_t)n, 0);
    for (lua_Integer i = 0; i < n; i++) {
        lua_rawgeti(L, 2, i + 1);
        names[i] = luaL_checkstring(L, -1); /* kept by the table while we run */
        lua_pop(L, 1);
    }
    int rc = pda_media_play(kind, names, (int)n, (int)index - 1, (int32_t)from);
    if (rc < 0) {
        return media_fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_media_pause(lua_State *L)
{
    (void)L;
    pda_media_pause();
    return 0;
}

static int l_media_resume(lua_State *L)
{
    lua_pushboolean(L, pda_media_resume() == PDA_OK);
    return 1;
}

static int l_media_stop(lua_State *L)
{
    (void)L;
    pda_media_stop();
    return 0;
}

static int l_media_skip(lua_State *L)
{
    lua_pushboolean(L, pda_media_skip((int)luaL_optinteger(L, 1, 1)) == PDA_OK);
    return 1;
}

/* pda.media_speed([percent]) -> the speed now (revision 74): 50 to 200 sets it */
static int l_media_speed(lua_State *L)
{
    lua_Integer p = luaL_optinteger(L, 1, 0);
    luaL_argcheck(L, p == 0 || (p >= 50 && p <= 200), 1, "50 to 200");
    lua_pushinteger(L, pda_media_speed((int)p));
    return 1;
}

static int l_media_seek(lua_State *L)
{
    lua_Integer ms = luaL_checkinteger(L, 1);
    luaL_argcheck(L, ms >= 0 && ms <= 0x7FFFFFFF, 1, "out of range");
    lua_pushboolean(L, pda_media_seek((int32_t)ms) == PDA_OK);
    return 1;
}

/* pda.media_status() -> {state=, index=, count=, position=, length=, kind=, name=, owner=,
 * title=, artist=, album=, track=, format=} */
static int l_media_status(lua_State *L)
{
    pda_media_status_t st;
    pda_media_status(&st);
    static const char *const kinds[] = {"app", "", "", "", "music", "podcast", "audiobook"};
    lua_createtable(L, 0, 14);
    set_str(L, "state", media_state_name(st.state));
    if (st.state != PDA_MEDIA_STOPPED) {
        set_int(L, "index", st.index + 1);
        set_int(L, "count", st.count);
        set_int(L, "position", st.position_ms);
        set_int(L, "length", st.length_ms);
        set_str(L, "kind", (unsigned)st.kind < 6 ? kinds[st.kind] : "");
        set_str(L, "name", st.name);
        set_str(L, "owner", st.owner);
        push_tags(L, &st.tags);
    }
    return 1;
}

/* pda.media_tags(kind, name) -> {title=, artist=, album=, track=, length=, format=}, or nil + why */
static int l_media_tags(lua_State *L)
{
    pda_media_tags_t t;
    int rc = pda_media_tags(media_kind(L, 1), luaL_checkstring(L, 2), &t);
    if (rc < 0) {
        return media_fail(L, rc);
    }
    lua_createtable(L, 0, 6);
    push_tags(L, &t);
    return 1;
}

/* pda.media_saved(kind, name) -> ms, "finished", or nil (never played) */
static int l_media_saved(lua_State *L)
{
    int rc = pda_media_saved_position(media_kind(L, 1), luaL_checkstring(L, 2));
    if (rc == PDA_MEDIA_FINISHED) {
        lua_pushstring(L, "finished");
    } else if (rc < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, rc);
    }
    return 1;
}

/* pda.download{url=, kind=, name=, resume=, headers=} -> id; net(id, "progress", pct) then
 * fetched(id, answer) without a body. */
static int l_download(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    pda_http_request_t r;
    memset(&r, 0, sizeof(r));
    lua_getfield(L, 1, "url");
    r.url = luaL_checkstring(L, -1);
    lua_getfield(L, 1, "kind");
    int kind = lua_isnil(L, -1) ? 0 : media_kind(L, lua_gettop(L));
    lua_getfield(L, 1, "name");
    const char *name = luaL_checkstring(L, -1);
    lua_getfield(L, 1, "headers");
    r.headers = luaL_optstring(L, -1, NULL);
    uint32_t flags = opt_bool(L, 1, "resume", false) ? PDA_DOWNLOAD_F_RESUME : 0;
    lua_rt_watchdog_pause(); /* the first time, the user is asked */
    int id = pda_http_download(&r, kind, name, flags);
    lua_rt_watchdog_resume();
    if (id < 0) {
        return net_fail(L, id);
    }
    lua_pushinteger(L, id);
    return 1;
}

/* pda.download_progress(id) -> bytes so far, bytes in all (nil if not known) */
static int l_download_progress(lua_State *L)
{
    int32_t done = 0, total = -1;
    if (pda_http_progress((int)luaL_checkinteger(L, 1), &done, &total) < 0) {
        luaL_pushfail(L);
        return 1;
    }
    lua_pushinteger(L, done);
    if (total >= 0) {
        lua_pushinteger(L, total);
    } else {
        lua_pushnil(L);
    }
    return 2;
}

/* pda.remove_document("podcast", name) -> true, or nil + why */
static int l_remove_document(lua_State *L)
{
    int rc = pda_doc_remove(doc_kind(L, 1), luaL_checkstring(L, 2));
    if (rc < 0) {
        return doc_fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* ---- Radio (revision 69) ---- */

static const char *const k_radio_bands[] = {"fm", "am", "sw", "lw", NULL};

static int radio_band_arg(lua_State *L, int arg)
{
    return 1 + luaL_checkoption(L, arg, NULL, k_radio_bands);
}

static const char *radio_band_str(int band)
{
    return band >= PDA_RADIO_FM && band <= PDA_RADIO_LW ? k_radio_bands[band - 1] : "";
}

static int radio_result(lua_State *L, int rc)
{
    if (rc >= 0) {
        lua_pushboolean(L, 1);
        return 1;
    }
    luaL_pushfail(L);
    lua_pushstring(L, rc == PDA_E_NOENT ? "no radio" : rc == PDA_E_NOMEM ? "full" : rc == PDA_E_IO ? "no card"
                                                                                                       : "bad frequency");
    return 2;
}

/* pda.radio_play(band [, khz]) -> true, or nil + why ("no radio", "bad frequency") */
static int l_radio_play(lua_State *L)
{
    int band = radio_band_arg(L, 1);
    return radio_result(L, pda_radio_play(band, (uint32_t)luaL_optinteger(L, 2, 0)));
}

/* pda.radio_tune(khz), pda.radio_seek(+1/-1), pda.radio_step(+1/-1) -> true, or nil + why */
static int l_radio_tune(lua_State *L)
{
    return radio_result(L, pda_radio_tune((uint32_t)luaL_checkinteger(L, 1)));
}

static int l_radio_seek(lua_State *L)
{
    return radio_result(L, pda_radio_seek(luaL_optinteger(L, 1, 1) < 0 ? -1 : 1));
}

static int l_radio_step(lua_State *L)
{
    return radio_result(L, pda_radio_step(luaL_optinteger(L, 1, 1) < 0 ? -1 : 1));
}

static int l_radio_stop(lua_State *L)
{
    (void)L;
    pda_radio_stop();
    return 0;
}

/* ---- Text read aloud (revision 75) ---- */

/* pda.speech_voices() -> {"en-US", "de-DE", ...}: the voices on the card */
static int l_speech_voices(lua_State *L)
{
    lua_newtable(L);
    char tag[16];
    for (int i = 0; pda_speech_voice(i, tag, sizeof(tag)) == PDA_OK; i++) {
        lua_pushstring(L, tag);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.speech_open([tag]) -> true, or nil and why */
static int l_speech_open(lua_State *L)
{
    int rc = pda_speech_open(luaL_optstring(L, 1, NULL));
    if (rc == PDA_OK) {
        lua_pushboolean(L, 1);
        return 1;
    }
    luaL_pushfail(L);
    lua_pushstring(L, rc == PDA_E_NOENT    ? "no voice"
                      : rc == PDA_E_NOMEM  ? "out of memory"
                      : rc == PDA_E_DENIED ? "not now"
                                           : "damaged voice");
    return 2;
}

/* pda.speech_say(text, tag) -> true, or nil and "busy" / "not open" */
static int l_speech_say(lua_State *L)
{
    size_t len;
    const char *t = luaL_checklstring(L, 1, &len);
    lua_Integer tag = luaL_optinteger(L, 2, 0);
    luaL_argcheck(L, tag >= 0 && tag <= 32767, 2, "0 to 32767");
    int rc = pda_speech_say(t, (int)(len > PDA_SPEECH_PART ? PDA_SPEECH_PART : len), (int)tag);
    if (rc == PDA_OK) {
        lua_pushboolean(L, 1);
        return 1;
    }
    luaL_pushfail(L);
    lua_pushstring(L, rc == PDA_E_BUSY ? "busy" : "not open");
    return 2;
}

static int l_speech_stop(lua_State *L)
{
    (void)L;
    pda_speech_stop();
    return 0;
}

static int l_speech_close(lua_State *L)
{
    (void)L;
    pda_speech_close();
    return 0;
}

static int l_speech_queued(lua_State *L)
{
    lua_pushinteger(L, pda_speech_queued());
    return 1;
}

/* pda.say_mode() -> "off", "on" or "touch" (revision 77) */
static int l_say_mode(lua_State *L)
{
    static const char *const k[] = {"off", "on", "touch"};
    int m = pda_say_mode();
    lua_pushstring(L, k[m >= 0 && m <= 2 ? m : 0]);
    return 1;
}

/* pda.say(text), pda.say_more(text): the screen reader says it (revision 77) */
static int l_say(lua_State *L)
{
    pda_say(luaL_checkstring(L, 1));
    return 0;
}

static int l_say_more(lua_State *L)
{
    pda_say_more(luaL_checkstring(L, 1));
    return 0;
}

/* pda.say_describe(on): describe(x, y) in touch to hear (revision 77) */
static int l_say_describe(lua_State *L)
{
    pda_say_describe(lua_toboolean(L, 1));
    return 0;
}

/* pda.speech_words(on): speech("word", tag) as each word is reached (revision 76) */
static int l_speech_words(lua_State *L)
{
    pda_speech_words(lua_toboolean(L, 1));
    return 0;
}

/* pda.speech_word() -> tag, first, last: the word heard now, as string.sub's places in the
 * part's text; nil between parts */
static int l_speech_word(lua_State *L)
{
    int at = 0, len = 0;
    int tag = pda_speech_word(&at, &len);
    if (tag < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, tag);
    lua_pushinteger(L, at + 1);
    lua_pushinteger(L, at + len);
    return 3;
}

/* pda.speech_speed([percent]) -> the speed now (50 to 200 sets it) */
static int l_speech_speed(lua_State *L)
{
    lua_Integer p = luaL_optinteger(L, 1, 0);
    luaL_argcheck(L, p == 0 || (p >= 50 && p <= 200), 1, "50 to 200");
    lua_pushinteger(L, pda_speech_speed((int)p));
    return 1;
}

static const char *radio_state_name(int s)
{
    static const char *const names[] = {"off", "starting", "tuning", "seeking", "playing"};
    return s >= 0 && s <= PDA_RADIO_PLAYING ? names[s] : "off";
}

/* pda.radio_status() -> {state=, band=, khz=, rssi=, snr=, station=, stereo=, muted=, sleep=,
 * pty=, pi=, name=, text=, owner=} */
static int l_radio_status(lua_State *L)
{
    pda_radio_status_t st;
    pda_radio_status(&st);
    lua_createtable(L, 0, 14);
    set_str(L, "state", radio_state_name(st.state));
    set_str(L, "band", radio_band_str(st.band));
    set_int(L, "khz", st.khz);
    set_int(L, "rssi", st.rssi);
    set_int(L, "snr", st.snr);
    set_bool(L, "station", st.valid != 0);
    set_bool(L, "stereo", st.stereo != 0);
    set_bool(L, "muted", st.muted != 0);
    if (st.sleep_s >= 0) {
        set_int(L, "sleep", st.sleep_s);
    }
    set_int(L, "pty", st.pty);
    set_int(L, "pi", st.pi);
    set_str(L, "name", st.name);
    set_str(L, "text", st.text);
    set_str(L, "owner", st.owner);
    return 1;
}

/* pda.radio_band(band) -> lo, hi, step (kHz, in the user's region) */
static int l_radio_band(lua_State *L)
{
    uint32_t lo, hi, step;
    if (pda_radio_band(radio_band_arg(L, 1), &lo, &hi, &step) != PDA_OK) {
        return 0;
    }
    lua_pushinteger(L, lo);
    lua_pushinteger(L, hi);
    lua_pushinteger(L, step);
    return 3;
}

/* pda.radio_presets() -> {{band=, khz=, name=}, ...} */
static int l_radio_presets(lua_State *L)
{
    int n = pda_radio_preset_count();
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n; i++) {
        pda_radio_preset_t p;
        if (pda_radio_preset(i, &p) != PDA_OK) {
            break;
        }
        lua_createtable(L, 0, 3);
        set_str(L, "band", radio_band_str(p.band));
        set_int(L, "khz", p.khz);
        set_str(L, "name", p.name);
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* pda.radio_add_preset(band, khz [, name]) -> its place from 1, or nil + why */
static int l_radio_add_preset(lua_State *L)
{
    int rc = pda_radio_preset_add(radio_band_arg(L, 1), (uint32_t)luaL_checkinteger(L, 2), luaL_optstring(L, 3, ""));
    if (rc < 0) {
        return radio_result(L, rc);
    }
    lua_pushinteger(L, rc + 1);
    return 1;
}

/* The radio(changed) callback's argument: {state=true, tuned=true, ...} for the bits set. */
int lpda_push_radio(lua_State *L, int key)
{
    static const char *const names[] = {"state", "tuned", "signal", "name", "text", "error"};
    lua_createtable(L, 0, 6);
    for (int i = 0; i < 6; i++) {
        if (key & (1 << i)) {
            set_bool(L, names[i], true);
        }
    }
    return 1;
}

/* The media(what, value) callback's arguments. */
int lpda_push_media(lua_State *L, int key, int value)
{
    switch (key) {
    case PDA_MEDIA_EV_STATE:
        lua_pushstring(L, "state");
        lua_pushstring(L, media_state_name(value));
        return 2;
    case PDA_MEDIA_EV_TRACK:
        lua_pushstring(L, "track");
        lua_pushinteger(L, value + 1);
        return 2;
    case PDA_MEDIA_EV_ENDED:
        lua_pushstring(L, "ended");
        return 1;
    case PDA_MEDIA_EV_ERROR:
        lua_pushstring(L, "error");
        lua_pushinteger(L, value + 1);
        return 2;
    default:
        return -1;
    }
}

/* pda.play(name [, volume]) -> true, or nil and why; played(nil | why) when it ends. */
static int l_play(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_Integer vol = luaL_optinteger(L, 2, -1);
    luaL_argcheck(L, vol >= -1 && vol <= 100, 2, "volume 0..100");
    int r = pda_play(name, (int)vol);
    if (r < 0) {
        lua_pushnil(L);
        lpda_push_play_error(L, r);
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.key_spots({{x, y, w, h [, cols=, rows=, edges="udlr"]}, ...}) -> true if this device is
 * worked with keys: the places the app draws (revision 65). */
static int l_key_spots(lua_State *L)
{
    pda_key_spot_t s[PDA_KEY_SPOTS_MAX];
    luaL_checktype(L, 1, LUA_TTABLE);
    int n = (int)luaL_len(L, 1);
    luaL_argcheck(L, n <= PDA_KEY_SPOTS_MAX, 1, "at most 64 places");
    for (int i = 0; i < n; i++) {
        lua_geti(L, 1, i + 1);
        luaL_argcheck(L, lua_istable(L, -1), 1, "each place is a table");
        int v[6], t = lua_gettop(L);
        for (int k = 0; k < 4; k++) {
            lua_geti(L, t, k + 1);
            v[k] = check_int(L, -1);
            lua_pop(L, 1);
        }
        static const char *const names[] = {"cols", "rows"};
        for (int k = 0; k < 2; k++) {
            lua_getfield(L, t, names[k]);
            v[4 + k] = lua_isnil(L, -1) ? 1 : check_int(L, -1);
            lua_pop(L, 1);
        }
        luaL_argcheck(L, v[2] > 0 && v[3] > 0 && v[4] > 0 && v[5] > 0 && v[4] <= v[2] && v[5] <= v[3],
                      1, "a place needs a width and height, and cells of a pixel or more");
        lua_getfield(L, t, "edges");
        unsigned flags = 0;
        for (const char *c = luaL_optstring(L, -1, ""); *c; c++) {
            flags |= *c == 'u'   ? PDA_SPOT_F_UP
                     : *c == 'd' ? PDA_SPOT_F_DOWN
                     : *c == 'l' ? PDA_SPOT_F_LEFT
                     : *c == 'r' ? PDA_SPOT_F_RIGHT
                                 : 0u;
        }
        lua_pop(L, 2);
        s[i] = (pda_key_spot_t){(int16_t)v[0], (int16_t)v[1], (int16_t)v[2],    (int16_t)v[3],
                                (uint16_t)v[4], (uint16_t)v[5], (uint16_t)flags};
    }
    int rc = pda_key_spots(s, n);
    check_rc(L, rc, "key_spots");
    lua_pushboolean(L, rc > 0);
    return 1;
}

/* pda.key_spot() -> place, cell (from 1), or nil: on a control; pda.key_spot(place [, cell]) puts
 * the frame there. */
static int l_key_spot(lua_State *L)
{
    if (!lua_isnoneornil(L, 1)) {
        int rc = pda_key_spot_go(check_int(L, 1) - 1, lua_isnoneornil(L, 2) ? 0 : check_int(L, 2) - 1);
        lua_pushboolean(L, rc == PDA_OK);
        return 1;
    }
    int cell, at = pda_key_spot_get(&cell);
    if (at < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, at + 1);
    lua_pushinteger(L, cell + 1);
    return 2;
}

/* pda.toast(message [, action [, ms]]) -> id: a short message; toast(id, used) follows. */
static int l_toast(lua_State *L)
{
    const char *msg = luaL_checkstring(L, 1);
    const char *action = luaL_optstring(L, 2, NULL);
    lua_Integer ms = luaL_optinteger(L, 3, 0);
    luaL_argcheck(L, ms >= 0 && ms <= 10000, 3, "0..10000 ms");
    lua_pushinteger(L, pda_toast(msg, action, (int)ms));
    return 1;
}

static int l_play_stop(lua_State *L)
{
    (void)L;
    pda_play_stop();
    return 0;
}

/* pda.play_position() -> ms played, or nil when nothing plays. */
static int l_play_position(lua_State *L)
{
    int ms = pda_play_position();
    if (ms < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, ms);
    }
    return 1;
}

/* ---- Revision 50: Bluetooth LE ----------------------------------------------------------- */

static enum { BLE_NONE, BLE_READ, BLE_WRITE, BLE_SUBSCRIBE } s_ble_op; /* what DONE answers */

static void push_ble_error(lua_State *L, int err)
{
    lua_pushstring(L, err == PDA_E_NOENT    ? "not found"
                      : err == PDA_E_DENIED ? "not allowed"
                      : err == PDA_E_BUSY   ? "busy"
                      : err == PDA_E_INVAL  ? "bad uuid"
                      : err == PDA_E_LIMIT  ? "too long"
                                            : "failed");
}

static int ble_result(lua_State *L, int rc)
{
    if (rc < 0) {
        lua_pushnil(L);
        push_ble_error(L, rc);
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.ble_scan([service]) -> true, or nil and why; ble("scanned", n) comes. */
static int l_ble_scan(lua_State *L)
{
    const char *svc = luaL_optstring(L, 1, NULL);
    lua_rt_watchdog_pause(); /* the user may be asked */
    int rc = pda_ble_scan(svc);
    lua_rt_watchdog_resume();
    return ble_result(L, rc);
}

/* pda.ble_devices() -> {{addr =, name =, rssi =}, ...}, strongest first. */
static int l_ble_devices(lua_State *L)
{
    pda_ble_device_t d[16];
    int n = pda_ble_devices(d, 16);
    lua_createtable(L, n > 0 ? n : 0, 0);
    for (int i = 0; i < n && i < 16; i++) {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, d[i].addr);
        lua_setfield(L, -2, "addr");
        lua_pushstring(L, d[i].name);
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, d[i].rssi);
        lua_setfield(L, -2, "rssi");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

/* Revision 51: pda.glance(text) sets the app's glance card (nil or "" takes it away);
 * pda.glances() lists all apps' cards, newest first, or nil, "off" when the user turned them off. */
static int l_glance(lua_State *L)
{
    const char *t = luaL_optstring(L, 1, NULL);
    int rc = pda_glance_set(t);
    if (rc == PDA_E_LIMIT) {
        return luaL_error(L, "glance: more than %d bytes", PDA_GLANCE_MAX);
    }
    lua_pushboolean(L, rc == PDA_OK);
    return 1;
}

static int l_glances(lua_State *L)
{
    enum { CAP = 32 };
    pda_glance_t *g = lua_newuserdatauv(L, CAP * sizeof(*g), 0); /* not on the C stack */
    int n = pda_glances(g, CAP);
    if (n < 0) {
        lua_pushnil(L);
        lua_pushstring(L, "off");
        return 2;
    }
    n = n < CAP ? n : CAP;
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) {
        lua_createtable(L, 0, 4);
        lua_pushstring(L, g[i].app);
        lua_setfield(L, -2, "app");
        lua_pushstring(L, g[i].name);
        lua_setfield(L, -2, "name");
        lua_pushstring(L, g[i].text);
        lua_setfield(L, -2, "text");
        lua_pushinteger(L, (lua_Integer)g[i].changed);
        lua_setfield(L, -2, "changed");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

static int l_ble_connect(lua_State *L)
{
    lua_rt_watchdog_pause();
    int rc = pda_ble_connect(luaL_checkstring(L, 1));
    lua_rt_watchdog_resume();
    return ble_result(L, rc);
}

static int l_ble_disconnect(lua_State *L)
{
    (void)L;
    pda_ble_disconnect();
    s_ble_op = BLE_NONE;
    return 0;
}

static int l_ble_read(lua_State *L)
{
    int rc = pda_ble_read(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    if (rc >= 0) {
        s_ble_op = BLE_READ;
    }
    return ble_result(L, rc);
}

/* pda.ble_write(service, characteristic, bytes [, "no response"]) */
static int l_ble_write(lua_State *L)
{
    size_t len;
    const char *data = luaL_checklstring(L, 3, &len);
    const char *how = luaL_optstring(L, 4, "");
    luaL_argcheck(L, len <= PDA_BLE_MAX, 3, "longer than 244 bytes");
    int rc = pda_ble_write(luaL_checkstring(L, 1), luaL_checkstring(L, 2), data, (int)len,
                           !strcmp(how, "no response") ? PDA_BLE_NO_RESPONSE : 0);
    if (rc >= 0) {
        s_ble_op = BLE_WRITE;
    }
    return ble_result(L, rc);
}

static int l_ble_subscribe(lua_State *L)
{
    int on = lua_isnoneornil(L, 3) ? 1 : lua_toboolean(L, 3);
    int rc = pda_ble_subscribe(luaL_checkstring(L, 1), luaL_checkstring(L, 2), on);
    if (rc >= 0) {
        s_ble_op = BLE_SUBSCRIBE;
    }
    return ble_result(L, rc);
}

/* The ble(what, ...) callback's arguments for a PDA_EVT_BLE: how many were pushed. */
int lpda_push_ble(lua_State *L, int key, int value)
{
    char chr[PDA_BLE_UUID_MAX];
    uint8_t buf[PDA_BLE_MAX];
    switch (key) {
    case PDA_BLE_SCANNED: /* ble("scanned", n) or ("scanned", nil, why) */
        lua_pushstring(L, "scanned");
        if (value >= 0) {
            lua_pushinteger(L, value);
            return 2;
        }
        lua_pushnil(L);
        push_ble_error(L, value);
        return 3;
    case PDA_BLE_CONNECTED: /* ble("connected") or ("connected", why) */
        lua_pushstring(L, "connected");
        if (value >= 0) {
            return 1;
        }
        push_ble_error(L, value);
        return 2;
    case PDA_BLE_DONE: {
        int op = s_ble_op;
        s_ble_op = BLE_NONE;
        if (op == BLE_READ && value >= 0) { /* ble("read", bytes, characteristic) */
            int n = pda_ble_value(buf, sizeof(buf), chr);
            lua_pushstring(L, "read");
            lua_pushlstring(L, (const char *)buf, n > 0 ? (size_t)n : 0);
            lua_pushstring(L, n >= 0 ? chr : "");
            return 3;
        }
        /* ("read", nil, why), ("written" [, why]), ("subscribed" [, why]) */
        lua_pushstring(L, op == BLE_READ ? "read" : op == BLE_WRITE ? "written" : "subscribed");
        if (value >= 0) {
            return 1;
        }
        if (op == BLE_READ) {
            lua_pushnil(L);
            push_ble_error(L, value);
            return 3;
        }
        push_ble_error(L, value);
        return 2;
    }
    case PDA_BLE_VALUE: { /* ble("value", bytes, characteristic) */
        int n = pda_ble_value(buf, sizeof(buf), chr);
        if (n < 0) {
            return -1; /* taken already */
        }
        lua_pushstring(L, "value");
        lua_pushlstring(L, (const char *)buf, (size_t)n);
        lua_pushstring(L, chr);
        return 3;
    }
    case PDA_BLE_GONE:
        s_ble_op = BLE_NONE;
        lua_pushstring(L, "gone");
        return 1;
    default:
        return -1;
    }
}

static int l_launch_text(lua_State *L)
{
    char *buf = lua_newuserdatauv(L, PDA_SHARE_MAX, 0);
    int n = pda_launch_text(buf, PDA_SHARE_MAX);
    if (n < 0) {
        lua_pushnil(L);
    } else {
        lua_pushlstring(L, buf, (size_t)n);
    }
    return 1;
}

static int l_stay_awake(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TBOOLEAN);
    pda_stay_awake(lua_toboolean(L, 1));
    return 0;
}

void lpda_push_mic_error(lua_State *L, int err)
{
    lua_pushstring(L, err == PDA_E_DENIED  ? "not allowed"
                      : err == PDA_E_NOENT ? "no microphone"
                      : err == PDA_E_NOMEM ? "out of memory"
                                           : "microphone error");
}

/* pda.mic_open() -> true, or nil and why; the sound comes to the app's mic(n). */
static int l_mic_open(lua_State *L)
{
    lua_rt_watchdog_pause(); /* the user may be asked */
    int r = pda_mic_open();
    lua_rt_watchdog_resume();
    if (r < 0) {
        lua_pushnil(L);
        lpda_push_mic_error(L, r);
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

static int l_mic_close(lua_State *L)
{
    (void)L;
    pda_mic_close();
    return 0;
}

/* pda.mic_read([max]) -> a string, two bytes a sample (string.unpack "<i2"). */
static int l_mic_read(lua_State *L)
{
    lua_Integer max = luaL_optinteger(L, 1, 8192);
    luaL_argcheck(L, max >= 0 && max <= 8192, 1, "0 to 8192 samples");
    luaL_Buffer b;
    int16_t *p = (int16_t *)luaL_buffinitsize(L, &b, ((size_t)max + 1) * 2); /* aligned: a box */
    int n = pda_mic_read(p, (int)max);
    luaL_pushresultsize(&b, n > 0 ? (size_t)n * 2 : 0);
    return 1;
}

static int l_mic_level(lua_State *L)
{
    lua_pushinteger(L, pda_mic_level());
    return 1;
}

/* pda.qr_body(), pda.qr_field(key): the scanned code the app was opened with
 * (revision 5, docs/qr.md), or nil. */
static int l_qr_body(lua_State *L)
{
    int n = pda_qr_body(NULL, 0);
    if (n < 0) {
        lua_pushnil(L);
        return 1;
    }
    luaL_Buffer b;
    char *p = luaL_buffinitsize(L, &b, (size_t)n + 1);
    pda_qr_body(p, n + 1);
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

/* Where a feature is: "built-in", "module" or nil. */
void lpda_push_here(lua_State *L, int here)
{
    if (here == PDA_HERE_NO) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, here == PDA_HERE_MODULE ? "module" : "built-in");
    }
}

/* pda.feature("location") (revision 37): "built-in", "module", or nil when it is not here
 * (or this system has no such feature). */
static int l_feature(lua_State *L)
{
    lpda_push_here(L, pda_feature(part_by_name(luaL_checkstring(L, 1))));
    return 1;
}

/* pda.location(): a table {lat, lon, alt, speed, course, accuracy, sats, time, fix = "2d" |
 * "3d"} with a current fix (revision 6, docs/gps.md); false and the satellites heard while
 * searching; nil without a GPS module. Degrees, metres, m/s; alt and course may be nil. */
static int l_location(lua_State *L)
{
    pda_location_t loc;
    int r = pda_location(&loc);
    if (r < 0) {
        lua_pushnil(L);
        return 1;
    }
    if (r == 0) {
        lua_pushboolean(L, 0);
        lua_pushinteger(L, loc.sats);
        return 2;
    }
    lua_createtable(L, 0, 9);
    lua_pushnumber(L, loc.lat_e7 / 1e7);
    lua_setfield(L, -2, "lat");
    lua_pushnumber(L, loc.lon_e7 / 1e7);
    lua_setfield(L, -2, "lon");
    if (loc.flags & PDA_LOC_ALT) {
        lua_pushnumber(L, loc.alt_cm / 100.0);
        lua_setfield(L, -2, "alt");
    }
    lua_pushnumber(L, loc.speed_cms / 100.0);
    lua_setfield(L, -2, "speed");
    if (loc.flags & PDA_LOC_COURSE) {
        lua_pushnumber(L, loc.course_cdeg / 100.0);
        lua_setfield(L, -2, "course");
    }
    if (loc.accuracy_dm) {
        lua_pushnumber(L, loc.accuracy_dm / 10.0);
        lua_setfield(L, -2, "accuracy");
    }
    lua_pushinteger(L, loc.sats);
    lua_setfield(L, -2, "sats");
    lua_pushinteger(L, (lua_Integer)loc.time);
    lua_setfield(L, -2, "time");
    lua_pushstring(L, (loc.flags & PDA_LOC_3D) ? "3d" : "2d");
    lua_setfield(L, -2, "fix");
    return 1;
}

/* ---- Expansion modules (revision 7, docs/maker.md) ---- */

/* nil and a message for a PDA_E_* code (the Lua way to fail). */
static int module_fail(lua_State *L, int rc)
{
    lua_pushnil(L);
    lua_pushstring(L, rc == PDA_E_NOENT   ? "no module"
                      : rc == PDA_E_BUSY  ? "busy"
                      : rc == PDA_E_INVAL ? "invalid"
                                          : "no answer");
    return 2;
}

/* pda.module(): {vendor, product, revision, flags, max_ma, baud, app, name, powered}, or
 * nil without a module. */
static int l_module(lua_State *L)
{
    pda_module_t m;
    if (pda_module_info(&m) != 1) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 9);
    lua_pushinteger(L, m.vendor);
    lua_setfield(L, -2, "vendor");
    lua_pushinteger(L, m.product);
    lua_setfield(L, -2, "product");
    lua_pushinteger(L, m.revision);
    lua_setfield(L, -2, "revision");
    lua_pushinteger(L, m.flags);
    lua_setfield(L, -2, "flags");
    lua_pushinteger(L, m.max_ma);
    lua_setfield(L, -2, "max_ma");
    lua_pushinteger(L, (lua_Integer)m.baud);
    lua_setfield(L, -2, "baud");
    lua_pushstring(L, m.app);
    lua_setfield(L, -2, "app");
    lua_pushstring(L, m.name);
    lua_setfield(L, -2, "name");
    lua_pushboolean(L, m.powered);
    lua_setfield(L, -2, "powered");
    return 1;
}

/* pda.module_data(): the module-specific bytes of its ID as a string, or nil. */
static int l_module_data(lua_State *L)
{
    char d[PDA_MODULE_DATA_SIZE];
    int n = pda_module_data(d, sizeof(d));
    if (n < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, d, (size_t)n);
    return 1;
}

/* pda.uart_open([baud]): true, or nil and a message. */
static int l_uart_open(lua_State *L)
{
    lua_Integer baud = luaL_optinteger(L, 1, 0);
    int rc = baud < 0 || baud > 0xFFFFFFFF ? PDA_E_INVAL : pda_module_uart_open((uint32_t)baud);
    if (rc < 0) {
        return module_fail(L, rc);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* pda.uart_write(s): the bytes taken, or nil and a message. */
static int l_uart_write(lua_State *L)
{
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    int n = pda_module_uart_write(s, (int)(len > 65536 ? 65536 : len));
    if (n < 0) {
        return module_fail(L, n);
    }
    lua_pushinteger(L, n);
    return 1;
}

/* pda.uart_read([max]): what arrived ("" for nothing; up to max bytes, 1024 by default),
 * or nil and a message. */
static int l_uart_read(lua_State *L)
{
    lua_Integer max = luaL_optinteger(L, 1, 1024);
    luaL_argcheck(L, max > 0 && max <= 4096, 1, "1..4096 bytes");
    luaL_Buffer b; /* in Lua's memory, not on the UI task's stack */
    char *buf = luaL_buffinitsize(L, &b, (size_t)max);
    int n = pda_module_uart_read(buf, (int)max);
    if (n < 0) {
        return module_fail(L, n);
    }
    luaL_pushresultsize(&b, (size_t)n);
    return 1;
}

/* pda.i2c(addr, tx [, nrx]): writes the string tx (may be ""), then reads nrx bytes;
 * returns them as a string ("" when nrx is 0), or nil and a message. */
static int l_i2c(lua_State *L)
{
    lua_Integer addr = luaL_checkinteger(L, 1);
    size_t ntx;
    const char *tx = luaL_checklstring(L, 2, &ntx);
    lua_Integer nrx = luaL_optinteger(L, 3, 0);
    luaL_argcheck(L, ntx <= 256, 2, "256 bytes at most");
    luaL_argcheck(L, nrx >= 0 && nrx <= 256, 3, "0..256 bytes");
    if (addr < 0 || addr > 0x7F) {
        return module_fail(L, PDA_E_INVAL);
    }
    uint8_t rx[256];
    int rc = pda_module_i2c((uint8_t)addr, tx, (int)ntx, rx, (int)nrx);
    if (rc < 0) {
        return module_fail(L, rc);
    }
    lua_pushlstring(L, (const char *)rx, (size_t)nrx);
    return 1;
}

static int l_qr_field(lua_State *L)
{
    char v[512];
    int n = pda_qr_field(luaL_checkstring(L, 1), v, sizeof(v));
    if (n < 0) {
        lua_pushnil(L);
    } else {
        lua_pushlstring(L, v, (size_t)(n < (int)sizeof(v) - 1 ? n : (int)sizeof(v) - 1));
    }
    return 1;
}

static int l_battery(lua_State *L)
{
    int p = pda_battery_percent();
    if (p < 0) {
        lua_pushnil(L);
    } else {
        lua_pushinteger(L, p);
    }
    return 1;
}

int luaopen_pda(lua_State *L)
{
    static const luaL_Reg fns[] = {
        {"clear", l_clear},
        {"pixel", l_pixel},
        {"line", l_line},
        {"rect", l_rect},
        {"fill_rect", l_fill_rect},
        {"round_rect", l_round_rect},
        {"fill_round_rect", l_fill_round_rect},
        {"circle", l_circle},
        {"bitmap", l_bitmap},
        {"text", l_text},
        {"text_width", l_text_width},
        {"font_height", l_font_height},
        {"body_font", l_body_font},
        {"notify", l_notify},
        {"setting", l_setting},
        {"set_setting", l_set_setting},
        {"settings_page", l_settings_page},
        {"agenda", l_agenda},
        {"todos", l_todos},
        {"unread", l_unread},
        {"forecast", l_forecast},
        {"power_history", l_power_history},
        {"power_source", l_power_source},
        {"home", l_home},
        {"random_bytes", l_random_bytes},
        {"app_key", l_app_key}, /* revision 64 */
        {"sha256", l_sha256},
        {"hmac", l_hmac},
        {"pbkdf2", l_pbkdf2},
        {"encrypt", l_encrypt},
        {"decrypt", l_decrypt},
        {"hex", l_hex},
        {"unhex", l_unhex},
        {"title", l_title},
        {"color_mode", l_color_mode},
        {"screen", l_screen},
        {"label", l_label},
        {"button", l_button},
        {"push", l_push},
        {"checkbox", l_checkbox},
        {"field", l_field},
        {"list", l_list},
        {"popup", l_popup},
        {"repeatbutton", l_repeat},
        {"scrollbar", l_scrollbar},
        {"table", l_table},
        {"grid", l_grid},             /* revision 55 */
        {"cell", l_cell},
        {"grid_rows", l_grid_rows},
        {"grid_insert", l_grid_insert},
        {"grid_delete", l_grid_delete},
        {"grid_cursor", l_grid_cursor},
        {"grid_lock", l_grid_lock},
        {"tiles", l_tiles}, /* revision 67 */
        {"tiles_set", l_tiles_set},
        {"tile", l_tile},
        {"tiles_remove", l_tiles_remove},
        {"tiles_count", l_tiles_count},
        {"scan_code", l_scan_code},
        {"timeline", l_timeline}, /* revision 56 */
        {"timeline_add", l_timeline_add},
        {"timeline_set", l_timeline_set},
        {"timeline_item", l_timeline_item},
        {"timeline_remove", l_timeline_remove},
        {"timeline_clear", l_timeline_clear},
        {"timeline_count", l_timeline_count},
        {"timeline_choose", l_timeline_choose},
        {"timeline_scroll", l_timeline_scroll},
        {"tokens", l_tokens}, /* revision 57 */
        {"tokens_add", l_tokens_add},
        {"tokens_get", l_tokens_get},
        {"tokens_remove", l_tokens_remove},
        {"tokens_clear", l_tokens_clear},
        {"tokens_count", l_tokens_count},
        {"steps", l_steps}, /* revision 58 */
        {"section", l_section}, /* revision 59 */
        {"check", l_check}, /* revision 60 */
        {"format_text", l_format_text}, /* revision 61 */
        {"daterange", l_daterange}, /* revision 62 */
        {"date_range", l_date_range},
        {"set_date_range", l_set_date_range},
        {"prompt_date_range", l_prompt_date_range},
        {"date_add", l_date_add},
        {"days_between", l_days_between},
        {"text_formats", l_text_formats},
        {"problem", l_problem},
        {"get_problem", l_get_problem},
        {"check_form", l_check_form},
        {"section_open", l_section_open},
        {"section_is_open", l_section_is_open},
        {"section_note", l_section_note},
        {"section_head_height", l_section_head_height},
        {"steps_go", l_steps_go},
        {"steps_current", l_steps_current},
        {"steps_ready", l_steps_ready},
        {"steps_body", l_steps_body},
        {"gadget", l_gadget},
        {"datepicker", l_datepicker},
        {"timepicker", l_timepicker},
        {"slider", l_slider},
        {"progress", l_progress},
        {"stepper", l_stepper},
        {"tabs", l_tabs},
        {"image", l_image},
        {"chart", l_chart},
        {"sketch", l_sketch},
        {"pane", l_pane},
        {"textview", l_textview},
        {"qr", l_qr},
        {"picture", l_picture},
        {"picture_size", l_picture_size},
        {"pick_symbol", l_pick_symbol},
        {"find", l_find},
        {"find_nth", l_find_nth},
        {"find_bar", l_find_bar},
        {"toolbar", l_toolbar},
        {"swatch", l_swatch},
        {"bits", l_bits},
        {"save_png", l_save_png},
        {"icon", l_icon},
        {"month", l_month},
        {"keypad", l_keypad},
        {"range", l_range},
        {"rows", l_rows},
        {"link", l_link},
        {"ontab", l_ontab},
        {"get", l_get},
        {"set", l_set},
        {"items", l_items},
        {"checked", l_checked},
        {"fetch", l_fetch}, /* revision 29 */
        {"cancel", l_cancel},
        {"clear_cookies", l_clear_cookies},
        {"connect", l_connect},
        {"send", l_send},
        {"receive", l_receive},
        {"disconnect", l_cancel},
        {"forget_cert", l_forget_cert},
        /* revision 30 */
        {"save_document", l_save_document},
        {"records", l_records},
        {"documents", l_documents},
        {"document_size", l_document_size},
        {"read_document", l_read_document},
        {"record", l_record},
        {"put_record", l_put_record},
        {"delete_record", l_delete_record},
        {"read_records", l_read_records}, /* revision 63 */
        {"get_focus", l_get_focus}, /* revision 28 */
        {"language", l_language}, /* revision 33 */
        {"app_language", l_app_language},
        {"tr", l_tr},
        {"split", l_split},         /* revision 27 */
        {"side_size", l_side_size},
        {"duration", l_duration}, /* revision 26 */
        {"countdown", l_countdown},
        {"run", l_run},
        {"running", l_running},
        {"prompt_duration", l_prompt_duration},
        {"heads", l_heads}, /* revision 25 */
        {"sort", l_sort},
        {"hint", l_hint},
        {"words", l_words},
        {"style", l_style},
        {"prompt", l_prompt},
        {"choose", l_choose},
        {"prompt_number", l_prompt_number},
        {"progress_open", l_progress_open},
        {"progress_set", l_progress_set},
        {"progress_close", l_progress_close},
        {"status", l_status},
        {"clipboard", l_clipboard},
        {"row_menu", l_row_menu},
        {"show", l_show},
        {"focus", l_focus},
        {"remove", l_remove},
        {"clear_controls", l_clear_controls},
        {"draw_controls", l_draw_controls},
        {"menu", l_menu},
        {"alert", l_alert},
        {"timer", l_timer},
        {"exit", l_exit},
        {"now", l_now},
        {"millis", l_millis},
        {"date", l_date},
        {"read", l_read},
        {"write", l_write},
        {"append", l_append},
        {"write_at", l_write_at},
        {"rename", l_rename},
        {"delete", l_remove_file},
        {"files", l_files},
        {"log", l_log},
        {"beep", l_beep},
        {"sound", l_sound},
        {"choose_find", l_choose_find}, /* revision 39 */
        {"stay_awake", l_stay_awake},
        {"format", l_format},
        {"time_style", l_time_style},
        {"find_target", l_find_target}, /* revision 41 */
        {"title_icon", l_title_icon},       /* revision 42 */
        {"title_icon_tapped", l_title_icon_tapped},
        {"remind", l_remind}, /* revision 44 */
        {"reminder", l_reminder},
        {"background", l_background},
        {"launch_reason", l_launch_reason},
        {"open", l_open}, /* revision 45 */
        {"share", l_share},
        {"launch_text", l_launch_text},
        {"memory", l_memory}, /* revision 46 */
        {"decode_picture", l_decode_picture}, /* revision 47 */
        {"gray", l_gray},
        {"last_crash", l_last_crash}, /* revision 48 */
        {"play", l_play},             /* revision 49 */
        {"media_play", l_media_play}, /* revision 53 */
        {"media_pause", l_media_pause},
        {"media_resume", l_media_resume},
        {"media_stop", l_media_stop},
        {"media_skip", l_media_skip},
        {"media_seek", l_media_seek},
        {"media_speed", l_media_speed},
        {"media_status", l_media_status},
        {"media_tags", l_media_tags},
        {"media_saved", l_media_saved},
        {"radio_play", l_radio_play}, /* revision 69 */
        {"radio_tune", l_radio_tune},
        {"radio_seek", l_radio_seek},
        {"radio_step", l_radio_step},
        {"radio_stop", l_radio_stop},
        {"speech_voices", l_speech_voices},
        {"speech_open", l_speech_open},
        {"speech_say", l_speech_say},
        {"speech_stop", l_speech_stop},
        {"speech_close", l_speech_close},
        {"speech_queued", l_speech_queued},
        {"speech_words", l_speech_words},
        {"speech_word", l_speech_word},
        {"say_mode", l_say_mode},
        {"say", l_say},
        {"say_more", l_say_more},
        {"say_describe", l_say_describe},
        {"speech_speed", l_speech_speed},
        {"radio_status", l_radio_status},
        {"radio_band", l_radio_band},
        {"radio_presets", l_radio_presets},
        {"radio_add_preset", l_radio_add_preset},
        {"download", l_download},
        {"download_progress", l_download_progress},
        {"remove_document", l_remove_document},
        {"play_stop", l_play_stop},
        {"toast", l_toast},           /* revision 54 */
        {"key_spots", l_key_spots},   /* revision 65 */
        {"key_spot", l_key_spot},
        {"play_position", l_play_position},
        {"ble_scan", l_ble_scan}, /* revision 50 */
        {"ble_devices", l_ble_devices},
        {"ble_connect", l_ble_connect},
        {"ble_disconnect", l_ble_disconnect},
        {"ble_read", l_ble_read},
        {"ble_write", l_ble_write},
        {"ble_subscribe", l_ble_subscribe},
        {"glance", l_glance}, /* revision 51 */
        {"glances", l_glances},
        {"mic_open", l_mic_open},
        {"mic_close", l_mic_close},
        {"mic_read", l_mic_read},
        {"mic_level", l_mic_level},
        {"battery", l_battery},
        {"qr_body", l_qr_body},
        {"qr_field", l_qr_field},
        {"location", l_location},
        {"feature", l_feature},
        {"module", l_module},
        {"module_data", l_module_data},
        {"uart_open", l_uart_open},
        {"uart_write", l_uart_write},
        {"uart_read", l_uart_read},
        {"i2c", l_i2c},
        {NULL, NULL},
    };
    luaL_newlib(L, fns);
    lpda_game_open(L); /* revision 66: lua_game.c */
    static const struct {
        const char *name;
        int value;
    } consts[] = {
        {"BLACK", PDA_BLACK},
        {"BLUE", PDA_BLUE},
        {"GREEN", PDA_GREEN},
        {"CYAN", PDA_CYAN},
        {"RED", PDA_RED},
        {"MAGENTA", PDA_MAGENTA},
        {"YELLOW", PDA_YELLOW},
        {"WHITE", PDA_WHITE},
        {"BG", PDA_ROLE_BG},
        {"TEXT", PDA_ROLE_TEXT},
        {"FRAME", PDA_ROLE_FRAME},
        {"ACCENT", PDA_ROLE_ACCENT},
        {"SELECT_BG", PDA_ROLE_SELECT_BG},
        {"SELECT_TEXT", PDA_ROLE_SELECT_TEXT},
        {"FIELD_LINE", PDA_ROLE_FIELD_LINE},
        {"INK", PDA_ROLE_INK},
        {"TITLE_BG", PDA_ROLE_TITLE_BG},
        {"TITLE_TEXT", PDA_ROLE_TITLE_TEXT},
        {"SCREEN_W", PDA_SCREEN_W},
        {"SCREEN_H", PDA_SCREEN_H},
        {"API_VERSION", PDA_API_VERSION},
        {"API_REVISION", PDA_API_REVISION},
        {"FLIP_X", (int)0x80000000u}, /* revision 66: Tiled's flips on a tile */
        {"FLIP_Y", 0x40000000},
        {"TURN", 0x20000000},
    };
    for (size_t i = 0; i < sizeof(consts) / sizeof(consts[0]); i++) {
        lua_pushinteger(L, consts[i].value);
        lua_setfield(L, -2, consts[i].name);
    }
    return 1;
}
