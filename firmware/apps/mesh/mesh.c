/*
 * mesh — the Meshtastic client (docs/meshtastic.md).
 *
 * Shows the conversation on the primary channel and direct messages (from the card's
 * log, os/mesh.c), sends texts to everyone or to one node, and lists the nodes heard.
 * The newest messages are at the bottom; the scroll bar and the up/down buttons move
 * back through older ones. Without the module it shows the saved messages read-only.
 */
#include "apps/mesh/mesh.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/air.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/mesh.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

#define SHOWN   40 /* messages kept from the end of the log */
#define LINE_W  220
#define MSG_TOP 50
#define MSG_H   146

enum { ID_STATUS = 1, ID_TO_L, ID_TO, ID_MSGS, ID_SCROLL, ID_TEXT, ID_SEND, ID_NODES };
enum { W_TO = 2, W_TEXT = 5, W_SEND = 6 };

typedef struct {
    uint32_t id, from, to;
    int64_t time;
    bool out;
    int8_t status; /* -1 unknown, else MESH_DELIVERED... */
    char name[24]; /* the other side's name when it was logged */
    char text[MESH_TEXT_MAX + 1];
} msg_t;

static msg_t *s_msgs;       /* SHOWN, in the app heap: a ring, s_msg_0 the oldest */
static int s_msg_0;
static int s_msg_n, s_skip; /* messages hidden below the view (scrolled back) */
static char s_status[64], s_to_text[48], s_text[MESH_TEXT_MAX + 1];
static const char *s_to_items[MESH_NODES + 1];
static char s_to_names[MESH_NODES + 1][24];
static uint32_t s_to_nums[MESH_NODES + 1];
static int s_to_sel;

static void msgs_draw(ui_widget_t *w);
static ui_gadget_t s_msgs_g = {msgs_draw, NULL};
static ui_field_t s_field = {.buf = s_text, .cap = sizeof(s_text), .editable = true};
static ui_scroll_t s_scroll = {0, 0, 0, 1};
static ui_list_t s_to_list = {s_to_items, 1, 0, 0, NULL};
static ui_widget_t s_w[] = {
    {ID_STATUS, UI_LABEL, 0, {6, 18, 228, 12}, s_status, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_TO_L, UI_LABEL, 0, {6, 32, 22, 14}, "To:", &ui_font_bold, 0, NULL},
    {ID_TO, UI_POPUP, 0, {30, 32, 204, 14}, s_to_text, NULL, 0, &s_to_list, UI_A_WIDE},
    {ID_MSGS, UI_GADGET, 0, {0, MSG_TOP, 228, MSG_H}, NULL, NULL, 0, &s_msgs_g, UI_A_WIDE | UI_A_TALL},
    {ID_SCROLL, UI_SCROLL, 0, {230, MSG_TOP, 8, MSG_H}, NULL, NULL, 0, &s_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_TEXT, UI_FIELD, 0, {6, 200, 182, 14}, NULL, NULL, 0, &s_field, UI_A_BOTTOM | UI_A_WIDE},
    {ID_SEND, UI_BUTTON, 0, {194, 199, 40, 16}, "Send", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_NODES, UI_BUTTON, 0, {6, 218, 54, 16}, "Nodes...", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Mesh", .widgets = s_w, .count = 8};

/* ---- Messages from the log ------------------------------------------------------------- */

/* Message i, 0 the oldest kept. */
static msg_t *msg_at(int i)
{
    return &s_msgs[(s_msg_0 + i) % SHOWN];
}

static msg_t *msg_add(void)
{
    if (s_msg_n == SHOWN) {
        s_msg_0 = (s_msg_0 + 1) % SHOWN;
        s_msg_n--;
    }
    msg_t *m = msg_at(s_msg_n++);
    memset(m, 0, sizeof(*m));
    m->status = -1;
    return m;
}

/* One log line: a message, or {"ack":id,"status":n} for a sent one. */
static void parse_line(const char *line, int len)
{
    json_t j;
    json_init(&j, line, (size_t)len);
    if (!json_obj_begin(&j)) {
        return;
    }
    char key[12], id[16];
    msg_t m = {.status = -1};
    int32_t v;
    uint32_t ack = 0;
    int status = -1;
    bool is_ack = false;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "text")) {
            json_get_str(&j, m.text, sizeof(m.text));
        } else if (!strcmp(key, "name")) {
            json_get_str(&j, m.name, sizeof(m.name));
        } else if (!strcmp(key, "out")) {
            json_get_bool(&j, &m.out);
        } else if (!strcmp(key, "id") || !strcmp(key, "from") || !strcmp(key, "to") ||
                   !strcmp(key, "ack")) {
            uint32_t n = 0;
            if (json_get_str(&j, id, sizeof(id)) && mesh_parse_id(id, &n)) {
                if (key[0] == 'i') {
                    m.id = n;
                } else if (key[0] == 'f') {
                    m.from = n;
                } else if (key[0] == 't') {
                    m.to = n;
                } else {
                    ack = n;
                    is_ack = true;
                }
            }
        } else if (!strcmp(key, "time") && json_get_int(&j, &v)) {
            m.time = v;
        } else if (!strcmp(key, "status") && json_get_int(&j, &v)) {
            status = v;
        } else {
            json_skip(&j);
        }
    }
    if (is_ack) {
        for (int i = s_msg_n - 1; i >= 0; i--) {
            if (msg_at(i)->out && msg_at(i)->id == ack) {
                msg_at(i)->status = (int8_t)status;
                break;
            }
        }
    } else if (m.text[0]) {
        *msg_add() = m;
    }
}

/* Only the end of the log is shown, so it is read from near the end: further back until
 * there are enough messages. A delivery comes after its message, so none is missed. */
static void load(void)
{
    s_msg_n = s_msg_0 = 0;
    hal_fs_entry_t st;
    fs_reader_t r;
    if (hal_fs_stat(MESH_LOG, &st) < 0 || fs_reader_open(&r, MESH_LOG) < 0) {
        return;
    }
    static char line[MESH_TEXT_MAX * 6 + 128];
    for (uint32_t back = 16 * 1024;; back *= 4) {
        uint32_t from = st.size > back ? st.size - back : 0;
        int n = 0;
        if (from && (!fs_reader_seek(&r, from) || fs_reader_line(&r, line, sizeof(line)) < 0)) {
            from = 0; /* (that was the rest of a line) */
        }
        if (!from) {
            fs_reader_seek(&r, 0);
        }
        s_msg_n = s_msg_0 = 0;
        while ((n = fs_reader_line(&r, line, sizeof(line))) >= 0) {
            parse_line(line, n);
        }
        if (s_msg_n == SHOWN || !from) {
            break;
        }
    }
    fs_reader_close(&r);
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void count_line(void *ctx, const char *s, int n)
{
    (void)s;
    (void)n;
    (void)ctx;
}

typedef struct {
    int y;
    ui_color_t c;
} draw_ctx_t;

static void draw_line(void *ctx, const char *s, int n)
{
    draw_ctx_t *d = ctx;
    char buf[MESH_TEXT_MAX + 1];
    memcpy(buf, s, (size_t)n);
    buf[n] = '\0';
    ui_text_draw(&ui_font_std, 10, d->y, buf, d->c);
    d->y += ui_font_std.line_height;
}

static void header(const msg_t *m, char *out, int cap)
{
    char a[40], b[40], when[12];
    mesh_name(m->out ? m->to : m->from, a, sizeof(a));
    if (a[0] == '!' && m->name[0]) { /* the node is not in today's list */
        snprintf(a, sizeof(a), "%s", m->name);
    }
    dt_t t;
    dt_from_secs(tz_local(m->time), &t);
    dt_format_time(t.hour, t.min, when, sizeof(when));
    if (m->out) {
        static const char *const st[] = {"delivered", "no reply", "failed"};
        snprintf(b, sizeof(b), "%s", m->status >= 0 && m->status <= 2 ? st[m->status] : "sent");
        snprintf(out, (size_t)cap, "Me to %.24s  %s, %s", a, when, b);
    } else {
        snprintf(out, (size_t)cap, "%.28s%s  %s", a, m->to == MESH_BROADCAST ? "" : " (to me)",
                 when);
    }
}

static int msg_height(const msg_t *m)
{
    int lines = ui_text_wrap(&ui_font_std, m->text, LINE_W - 10, count_line, NULL);
    return ui_font_small.line_height + lines * ui_font_std.line_height + 3;
}

static int max_skip(void);

static void draw_msg(const msg_t *m, int y, ui_color_t ink, ui_color_t accent)
{
    char head[96];
    header(m, head, sizeof(head));
    ui_text_draw_trunc(&ui_font_small, 8, y + 1, head, LINE_W - 4, m->out ? ink : accent);
    draw_ctx_t d = {y + 1 + ui_font_small.line_height, ink};
    ui_text_wrap(&ui_font_std, m->text, LINE_W - 10, draw_line, &d);
}

static void msgs_draw(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_theme_is_color() ? ui_role(UI_ROLE_ACCENT) : ink;
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);
    ui_fb_rect(w->r.x + 4, w->r.y, w->r.w - 4, w->r.h, ink);
    if (s_msg_n == 0) {
        ui_text_draw(&ui_font_std, 12, w->r.y + 6,
                     mesh_module_in() ? "No messages yet." : "No messages.", ink);
        return;
    }
    ui_fb_set_clip(&(ui_rect_t){w->r.x + 5, w->r.y + 1, w->r.w - 6, w->r.h - 2});
    if (s_skip > 0 && s_skip == max_skip()) {
        /* Scrolled all the way back: the oldest message at the top, whole. */
        int y = w->r.y + 1;
        for (int i = 0; i < s_msg_n && y < w->r.y + w->r.h; i++) {
            draw_msg(msg_at(i), y, ink, accent);
            y += msg_height(msg_at(i));
        }
    } else { /* the newest shown message at the bottom */
        int bottom = w->r.y + w->r.h - 2;
        for (int i = s_msg_n - 1 - s_skip; i >= 0 && bottom > w->r.y; i--) {
            bottom -= msg_height(msg_at(i));
            draw_msg(msg_at(i), bottom, ink, accent);
        }
    }
    ui_fb_set_clip(NULL);
}

/* ---- State ----------------------------------------------------------------------------- */

/* How far back the view goes: the fewest newer messages left out for the oldest ones to
 * fit; there the view is drawn from the top. */
static int max_skip(void)
{
    int sum = 0;
    for (int i = 0; i < s_msg_n; i++) {
        sum += msg_height(msg_at(i));
    }
    int skip = 0;
    while (skip < s_msg_n - 1 && sum > MSG_H - 2) {
        sum -= msg_height(msg_at(s_msg_n - 1 - skip));
        skip++;
    }
    return skip;
}

static void sync_to_list(void)
{
    uint32_t keep = s_to_nums[s_to_sel];
    int n = 0;
    s_to_nums[n] = MESH_BROADCAST;
    snprintf(s_to_names[n], sizeof(s_to_names[n]), "Everyone");
    n++;
    for (int i = 0; i < mesh_node_count() && n <= MESH_NODES; i++, n++) {
        s_to_nums[n] = mesh_node(i)->num;
        mesh_name(s_to_nums[n], s_to_names[n], sizeof(s_to_names[n]));
    }
    s_to_sel = 0;
    for (int i = 0; i < n; i++) {
        s_to_items[i] = s_to_names[i];
        if (s_to_nums[i] == keep) {
            s_to_sel = i;
        }
    }
    s_to_list.count = (int16_t)n;
    s_to_list.sel = (int16_t)s_to_sel;
    snprintf(s_to_text, sizeof(s_to_text), "%.23s", s_to_names[s_to_sel]);
    /* A pick points the trigger at the list item, which the next sync rewrites. */
    s_w[W_TO].text = s_to_text;
}

static void sync(void)
{
    const mesh_info_t *info = mesh_info();
    if (!mesh_module_in()) {
        snprintf(s_status, sizeof(s_status), "No radio. Plug in the Meshtastic module.");
    } else if (!info) {
        snprintf(s_status, sizeof(s_status), "%s",
                 air_on() ? "Airplane mode is on: no radio." : "Starting the radio...");
    } else {
        snprintf(s_status, sizeof(s_status), "%s on %.12s, %d node%s heard", info->short_name,
                 info->channel[0] ? info->channel : "LongFast", mesh_node_count(),
                 mesh_node_count() == 1 ? "" : "s");
    }
    sync_to_list();
    bool can = info != NULL && !mesh_sending();
    s_w[W_SEND].flags = can ? 0 : UI_F_DISABLED;
    int max = max_skip();
    if (s_skip > max) {
        s_skip = max;
    }
    s_scroll.min = 0;
    s_scroll.max = (int16_t)max;
    s_scroll.page = 3;
    s_scroll.value = (int16_t)(max - s_skip); /* the bottom = newest */
}

static void refresh(void)
{
    sync();
    ui_form_draw(&s_form);
}

/* ---- Nodes dialog ---------------------------------------------------------------------- */

static void draw_node(int i, ui_rect_t r, bool sel)
{
    const mesh_node_t *n = mesh_node(i);
    if (!n) {
        return;
    }
    ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    ui_text_draw(&ui_font_bold, r.x + 2, ty, n->short_name, c);
    char right[32] = "";
    if (n->last_heard) {
        int64_t ago = hal_rtc_get() - (int64_t)n->last_heard;
        ago = ago < 0 ? 0 : ago;
        if (ago < 3600) {
            snprintf(right, sizeof(right), "%dm", (int)(ago / 60));
        } else if (ago < 86400) {
            snprintf(right, sizeof(right), "%dh", (int)(ago / 3600));
        } else {
            snprintf(right, sizeof(right), "%dd", (int)(ago / 86400));
        }
    }
    if (n->hops != 0xFF) {
        size_t l = strlen(right);
        if (n->hops == 0) {
            snprintf(right + l, sizeof(right) - l, "%sdirect", l ? ", " : "");
        } else {
            snprintf(right + l, sizeof(right) - l, "%s%u hop%s", l ? ", " : "", n->hops,
                     n->hops == 1 ? "" : "s");
        }
    }
    int rw = ui_text_width(&ui_font_small, right);
    ui_text_draw(&ui_font_small, r.x + r.w - rw - 2, ui_text_center_y(&ui_font_small, r.y, r.h),
                 right, c);
    ui_text_draw_trunc(&ui_font_std, r.x + 40, ty, n->long_name, r.w - 44 - rw - 4, c);
}

static void nodes_dialog(void)
{
    static const char *items[MESH_NODES];
    static ui_list_t list = {items, 0, -1, 0, draw_node};
    static ui_widget_t w[] = {
        {1, UI_LIST, 0, {6, 20, 228, 190}, NULL, NULL, 0, &list, UI_A_WIDE | UI_A_TALL},
        {2, UI_BUTTON, 0, {6, 218, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
        {3, UI_BUTTON, 0, {52, 218, 54, 16}, "Refresh", NULL, 0, NULL, UI_A_BOTTOM},
    };
    static ui_form_t f = {.title = "Nodes", .widgets = w, .count = 3};
    for (int i = 0; i < MESH_NODES; i++) {
        items[i] = "";
    }
    list.count = (int16_t)mesh_node_count();
    list.sel = -1;
    list.top = 0;
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW || (part_news(&e) && e.ctl.id == MESH_EV_NODES)) {
            list.count = (int16_t)mesh_node_count();
            ui_form_draw(&f);
            continue;
        }
        if (part_event(&e, PDA_FEAT_MESH) == EXP_EV_REMOVED) {
            break;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == 2) {
            break;
        }
        if (e.type == EVT_CTL_SELECT && e.ctl.id == 3) {
            mesh_refresh();
        } else if (e.type == EVT_LST_SELECT) { /* write to that node */
            s_to_nums[0] = mesh_node(e.ctl.value)->num;
            s_to_sel = 0;
            break;
        } else if (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME) {
            break;
        }
    }
    evt_post_simple(EVT_REDRAW);
}

/* ---- App ------------------------------------------------------------------------------- */

static void send(void)
{
    if (!s_text[0]) {
        return;
    }
    if (!mesh_send(s_to_nums[s_to_sel], s_text)) {
        ui_alert(UI_ALERT_ERROR, "Mesh", "The radio is not ready. Try again in a moment.", "OK");
        return;
    }
    ui_field_set_text(&s_form, ID_TEXT, "");
    refresh();
}

static void app_start(void)
{
    s_msgs = os_app_alloc(SHOWN * sizeof(msg_t));
    s_msg_n = s_skip = 0;
    s_to_sel = 0;
    s_to_nums[0] = MESH_BROADCAST;
    s_text[0] = '\0';
    s_field.len = s_field.cursor = 0;
    s_form.track = -1;
    mesh_clear_unread();
    if (s_msgs) {
        load();
    }
    if (mesh_module_in() && !mesh_info()) {
        mesh_refresh();
    }
    sync();
    ui_form_set_focus(&s_form, ID_TEXT);
    ui_form_draw(&s_form);
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        refresh();
        return;
    }
    if (part_news(e)) {
        if (e->ctl.id == MESH_EV_TEXT || e->ctl.id == MESH_EV_SENT) {
            if (e->ctl.id == MESH_EV_SENT && e->ctl.value == 0) {
                ui_alert(UI_ALERT_ERROR, "Mesh", "The radio could not send that.", "OK");
            }
            if (s_msgs) {
                load();
            }
            s_skip = 0; /* show the newest */
        }
        mesh_clear_unread();
        refresh(); /* also: status, nodes, module in or out */
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_SEND) {
            send();
        } else if (e->ctl.id == ID_NODES) {
            nodes_dialog();
            refresh();
        }
        break;
    case EVT_POPUP_SELECT:
        s_to_sel = e->ctl.value;
        snprintf(s_to_text, sizeof(s_to_text), "%.23s", s_to_names[s_to_sel]);
        ui_form_draw_widget(&s_form, ID_TO);
        break;
    case EVT_SCL_CHANGED:
        s_skip = s_scroll.max - e->ctl.value;
        ui_form_draw_widget(&s_form, ID_MSGS);
        break;
    case EVT_CHAR:
        if (e->key.code == '\n') {
            send();
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP && s_skip < max_skip()) {
            s_skip++;
            refresh();
        } else if (e->key.code == KEY_DOWN && s_skip > 0) {
            s_skip--;
            refresh();
        }
        break;
    default:
        break;
    }
}

const os_app_t mesh_app = {
    .name = "mesh",
    .title = "Mesh",
    .start = app_start,
    .handle = app_handle,
    .draw_icon = icon_mesh,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_COMMUNICATION,
};
