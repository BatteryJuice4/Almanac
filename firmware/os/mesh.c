#include "os/mesh.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/part.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/notify.h"
#include "os/sounds.h"
#include "pda.h"
#include "ui/form.h"

#define TAG  "mesh"
#define SEEN 32 /* packet ids remembered against repeats */

static const os_app_t *s_app;
static mesh_rx_t s_rx;
static uint8_t s_frame[MESH_FRAME_MAX];
static uint8_t s_seq;
static mesh_info_t s_info;
static bool s_have_info;
static mesh_node_t s_nodes[MESH_NODES];
static int s_node_n;
static uint32_t s_seen[SEEN];
static int s_seen_at;
static int s_unread;
/* The text waiting for ACCEPTED */
static bool s_pending;
static uint8_t s_pending_seq;
static uint32_t s_pending_to;
static char s_pending_text[MESH_TEXT_MAX + 1];

void mesh_set_app(const os_app_t *app)
{
    s_app = app;
}

static bool is_mesh_module(void)
{
    return part_src(PDA_FEAT_MESH) != PDA_HERE_NO;
}

bool mesh_module_in(void)
{
    return is_mesh_module();
}

const mesh_info_t *mesh_info(void)
{
    return is_mesh_module() && s_have_info ? &s_info : NULL;
}

int mesh_node_count(void)
{
    return is_mesh_module() ? s_node_n : 0;
}

const mesh_node_t *mesh_node(int i)
{
    return i >= 0 && i < s_node_n ? &s_nodes[i] : NULL;
}

void mesh_name(uint32_t num, char *out, int cap)
{
    if (num == MESH_BROADCAST) {
        snprintf(out, (size_t)cap, "Everyone");
        return;
    }
    if (s_have_info && num == s_info.num) {
        snprintf(out, (size_t)cap, "Me");
        return;
    }
    for (int i = 0; i < s_node_n; i++) {
        if (s_nodes[i].num == num) {
            snprintf(out, (size_t)cap, "%s",
                     s_nodes[i].long_name[0] ? s_nodes[i].long_name : s_nodes[i].short_name);
            if (out[0]) {
                return;
            }
        }
    }
    char id[12];
    mesh_node_id(num, id);
    snprintf(out, (size_t)cap, "%s", id);
}

int mesh_unread(void)
{
    return s_unread;
}

void mesh_clear_unread(void)
{
    s_unread = 0;
}

bool mesh_sending(void)
{
    return s_pending;
}

static void tell_app(int id, int value)
{
    evt_post_ctl(EVT_EXP, (unsigned)id, value);
}

static bool send_frame(uint8_t type, const uint8_t *payload, int len, uint8_t *seq_out)
{
    uint8_t seq = ++s_seq;
    int n = mesh_frame(type, seq, payload, len, s_frame);
    if (n < 0 || part_uart_write(PDA_FEAT_MESH, s_frame, n) != n) {
        LOG_W(TAG, "UART full; frame 0x%02x not sent", type);
        return false;
    }
    if (seq_out) {
        *seq_out = seq;
    }
    return true;
}

void mesh_refresh(void)
{
    if (!is_mesh_module()) {
        return;
    }
    uint8_t v = MESH_PROTO_VERSION;
    send_frame(MESH_HELLO, &v, 1, NULL);
    send_frame(MESH_GET_NODES, NULL, 0, NULL);
}

bool mesh_send(uint32_t to, const char *text)
{
    if (!is_mesh_module() || s_pending || !text[0]) {
        return false;
    }
    uint8_t p[6 + MESH_TEXT_MAX];
    int n = mesh_pack_send(to, 0, to != MESH_BROADCAST, text, p);
    if (!send_frame(MESH_SEND_TEXT, p, n, &s_pending_seq)) {
        return false;
    }
    s_pending = true;
    s_pending_to = to;
    snprintf(s_pending_text, sizeof(s_pending_text), "%s", text);
    return true;
}

/* ---- The log ---------------------------------------------------------------------------- */

void mesh_node_id(uint32_t num, char out[12])
{
    if (num == MESH_BROADCAST) {
        snprintf(out, 12, "^all");
    } else {
        snprintf(out, 12, "!%08lx", (unsigned long)num);
    }
}

bool mesh_parse_id(const char *s, uint32_t *out)
{
    if (!strcmp(s, "^all")) {
        *out = MESH_BROADCAST;
        return true;
    }
    if (*s == '!') {
        s++;
    }
    uint32_t v = 0;
    int n = 0;
    for (; *s; s++, n++) {
        int d = (*s >= '0' && *s <= '9')   ? *s - '0'
                : (*s >= 'a' && *s <= 'f') ? *s - 'a' + 10
                : (*s >= 'A' && *s <= 'F') ? *s - 'A' + 10
                                           : -1;
        if (d < 0 || n >= 8) {
            return false;
        }
        v = v << 4 | (uint32_t)d;
    }
    *out = v;
    return n > 0;
}

static void log_append(const char *line)
{
    fs_mkdirs(MESH_DIR);
    int fd = hal_fs_open(MESH_LOG, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        LOG_W(TAG, "log: %d", fd);
        return;
    }
    hal_fs_write(fd, line, (int)strlen(line));
    hal_fs_close(fd);
}

/* A JSON line for a message (`out`: sent from here). */
static void log_text(uint32_t id, uint32_t from, uint32_t to, int ch, int64_t time,
                     const char *text, bool out)
{
    char line[64 + MESH_TEXT_MAX * 6];
    fs_writer_t w;
    fs_writer_open_mem(&w, line, (int)sizeof(line) - 1);
    char f[12], t[12];
    mesh_node_id(from, f);
    mesh_node_id(to, t);
    fs_writer_printf(&w, "{\"id\":\"%08lx\",\"from\":\"%s\",\"to\":\"%s\",\"ch\":%d,\"time\":%lld,",
                     (unsigned long)id, f, t, ch, (long long)time);
    if (out) {
        fs_writer_puts(&w, "\"out\":true,");
    }
    /* The other side's name as it is now, so the log reads well without the module */
    uint32_t other = out ? to : from;
    if (other != MESH_BROADCAST) {
        char name[48];
        mesh_name(other, name, sizeof(name));
        if (name[0] != '!') {
            fs_writer_puts(&w, "\"name\":");
            json_write_str(&w, name);
            fs_writer_puts(&w, ",");
        }
    }
    fs_writer_puts(&w, "\"text\":");
    json_write_str(&w, text);
    fs_writer_puts(&w, "}\n");
    int n = fs_writer_mem_end(&w);
    if (n > 0) {
        line[n] = '\0';
        log_append(line);
    }
}

/* ---- From the module -------------------------------------------------------------------- */

static void node_put(const mesh_node_t *n)
{
    int i = 0;
    while (i < s_node_n && s_nodes[i].num != n->num) {
        i++;
    }
    if (i == s_node_n) {
        if (s_node_n < MESH_NODES) {
            s_node_n++;
        } else {
            i = s_node_n - 1; /* full: the least recently heard goes */
        }
    }
    s_nodes[i] = *n;
    /* Most recently heard first (unknown last) */
    while (i > 0 && n->last_heard > s_nodes[i - 1].last_heard) {
        s_nodes[i] = s_nodes[i - 1];
        s_nodes[--i] = *n;
    }
    while (i + 1 < s_node_n && s_nodes[i + 1].last_heard > n->last_heard) {
        s_nodes[i] = s_nodes[i + 1];
        s_nodes[++i] = *n;
    }
}

static void got_text(const mesh_text_t *t)
{
    uint8_t p[4];
    bool seen = false;
    for (int i = 0; i < SEEN; i++) {
        seen |= s_seen[i] == t->id && t->id != 0;
    }
    if (!seen) {
        int64_t when = t->time ? (int64_t)t->time : hal_rtc_get();
        log_text(t->id, t->from, t->to, t->channel, when, t->text, false);
        s_seen[s_seen_at] = t->id;
        s_seen_at = (s_seen_at + 1) % SEEN;
    }
    mesh_pack_u32(t->id, p);
    send_frame(MESH_GOT, p, 4, NULL); /* saved (or already had it): the module forgets it */
    if (seen) {
        return;
    }
    char from[48];
    mesh_name(t->from, from, sizeof(from));
    LOG_I(TAG, "text from %s", from);
    if (s_app && os_current_app() == s_app) {
        tell_app(MESH_EV_TEXT, 0);
        return;
    }
    s_unread++;
    char title[64], msg[200];
    snprintf(title, sizeof(title), "%s%.40s", t->to == MESH_BROADCAST ? "Mesh: " : "", from);
    snprintf(msg, sizeof(msg), "%.150s", t->text);
    notify_post(s_app ? s_app->name : "", title, msg); /* until the Mesh app is opened */
    snd_notify(s_app ? s_app->name : "mesh", NULL);
    ui_alert(UI_ALERT_INFO, title, msg, "OK");
}

static void dispatch(void)
{
    switch (s_rx.type) {
    case MESH_INFO:
        if (mesh_unpack_info(s_rx.payload, s_rx.len, &s_info)) {
            s_have_info = true;
            LOG_I(TAG, "module is %s (%s), firmware %s", s_info.long_name, s_info.short_name,
                  s_info.firmware);
            tell_app(MESH_EV_STATUS, 1);
        }
        break;
    case MESH_NODE:
    case MESH_NODE_UPDATE: {
        mesh_node_t n;
        if (mesh_unpack_node(s_rx.payload, s_rx.len, &n) && !(s_have_info && n.num == s_info.num)) {
            node_put(&n);
            if (s_rx.type == MESH_NODE_UPDATE) {
                tell_app(MESH_EV_NODES, s_node_n);
            }
        }
        break;
    }
    case MESH_NODES_END:
        tell_app(MESH_EV_NODES, s_node_n);
        break;
    case MESH_ACCEPTED:
        if (s_pending && s_rx.seq == s_pending_seq && s_rx.len >= 4) {
            s_pending = false;
            uint32_t id = mesh_get_u32(s_rx.payload);
            log_text(id, s_have_info ? s_info.num : 0, s_pending_to, 0, hal_rtc_get(),
                     s_pending_text, true);
            tell_app(MESH_EV_SENT, 1);
        }
        break;
    case MESH_DELIVERY:
        if (s_rx.len >= 5) {
            char line[64];
            snprintf(line, sizeof(line), "{\"ack\":\"%08lx\",\"status\":%u}\n",
                     (unsigned long)mesh_get_u32(s_rx.payload), s_rx.payload[4]);
            log_append(line);
            tell_app(MESH_EV_TEXT, 0);
        }
        break;
    case MESH_TEXT: {
        mesh_text_t t;
        if (mesh_unpack_text(s_rx.payload, s_rx.len, &t)) {
            got_text(&t);
        }
        break;
    }
    case MESH_ERROR:
        LOG_W(TAG, "module error %u for seq %u", s_rx.len ? s_rx.payload[0] : 0, s_rx.seq);
        if (s_pending && s_rx.seq == s_pending_seq) {
            s_pending = false;
            tell_app(MESH_EV_SENT, 0);
        }
        break;
    default:
        break; /* from a newer module: ignored */
    }
}

static void read_uart(void)
{
    uint8_t buf[128];
    int n;
    while ((n = part_uart_read(PDA_FEAT_MESH, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            if (mesh_rx_byte(&s_rx, buf[i])) {
                dispatch();
            }
        }
    }
}

bool mesh_handle(const evt_t *e)
{
    if (!part_news(e) || !is_mesh_module()) {
        if (part_event(e, PDA_FEAT_MESH) == EXP_EV_REMOVED) {
            s_have_info = false; /* the module that went was ours, or none */
            s_node_n = 0;
            s_pending = false;
        }
        return false;
    }
    switch (part_event(e, PDA_FEAT_MESH)) {
    case EXP_EV_READY:
        mesh_rx_init(&s_rx);
        s_have_info = false;
        s_node_n = 0;
        s_pending = false;
        mesh_refresh();
        return false; /* the app may want it too */
    case HAL_EXP_EV_UART:
    case HAL_EXP_EV_INT: /* texts waiting: they come over the UART */
        read_uart();
        return true;
    default:
        return false;
    }
}
