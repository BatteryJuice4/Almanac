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

static int add_control(lua_State *L, const char *kind)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    int id = field_int(L, 1, "id", 0);
    luaL_argcheck(L, id >= 1 && id <= 65535, 1, "id must be 1..65535");
    const char *text = field_str(L, 1, "text", "");
    int x = field_int(L, 1, "x", 0), y = field_int(L, 1, "y", 0);
    pda_font_t font = PDA_FONT_STD;
    lua_getfield(L, 1, "font");
    font = opt_font(L, lua_gettop(L));
    lua_pop(L, 1);
    int w = field_int(L, 1, "w", -1), h = field_int(L, 1, "h", -1);
    if (w < 0) {
        /* room for the frame, the check box or the popup arrow */
        int extra = !strcmp(kind, "label") ? 1 : !strcmp(kind, "check") ? 20 : 16;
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
    if (lua_getfield(L, 1, "font"), !lua_isnil(L, -1)) {
        pda_ctl_set_font((uint16_t)id, font);
    }
    lua_pop(L, 1);
    if (!strcmp(kind, "push")) {
        pda_ctl_set_group((uint16_t)id, field_int(L, 1, "group", 0));
    }
    if (!strcmp(kind, "push") || !strcmp(kind, "check")) {
        pda_ctl_set_value((uint16_t)id, field_bool(L, 1, "on", false));
    }
    if (!strcmp(kind, "list") || !strcmp(kind, "popup")) {
        lua_getfield(L, 1, "items");
        if (!lua_isnil(L, -1)) {
            set_items(L, id, lua_gettop(L), rec);
        }
        lua_pop(L, 1);
        int sel = field_int(L, 1, "sel", 0);
        if (sel > 0) {
            pda_ctl_set_value((uint16_t)id, sel - 1);
        }
    }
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

void lpda_push_control_value(lua_State *L, int id, int raw)
{
    const char *k = kind_of(L, id);
    if (!k || !strcmp(k, "button")) {
        lua_pushboolean(L, 1);
    } else if (!strcmp(k, "check") || !strcmp(k, "push")) {
        lua_pushboolean(L, raw != 0);
    } else if (!strcmp(k, "list") || !strcmp(k, "popup")) {
        lua_pushinteger(L, raw + 1);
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
    if (!strcmp(k, "list") || !strcmp(k, "popup")) {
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
    luaL_argcheck(L, k && (!strcmp(k, "list") || !strcmp(k, "popup")), 1, "not a list or popup");
    record(L, id);
    set_items(L, id, 2, lua_gettop(L));
    lua_pop(L, 1);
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
        {"get", l_get},
        {"set", l_set},
        {"items", l_items},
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
        {"delete", l_remove_file},
        {"files", l_files},
        {"log", l_log},
        {"beep", l_beep},
        {"battery", l_battery},
        {NULL, NULL},
    };
    luaL_newlib(L, fns);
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
    };
    for (size_t i = 0; i < sizeof(consts) / sizeof(consts[0]); i++) {
        lua_pushinteger(L, consts[i].value);
        lua_setfield(L, -2, consts[i].name);
    }
    return 1;
}
