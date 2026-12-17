/*
 * qr_act.c — acting on a scanned code (qr_act.h, docs/qr.md). Nothing happens without
 * a confirmation; passwords are never shown; links are shown, never followed.
 */
#include "os/qr_act.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "apps/apps.h"
#include "hal.h"
#include "os/net.h"
#include "os/open.h"
#include "os/os.h"
#include "os/pkg.h"
#include "ui/form.h"
#include "pda.h"

#define TAG     "qr"
#define TITLE   "Scan"
#define TARGETS 8
#define MAGIC   0x51524331u /* "QRC1" */

typedef struct {
    const char *name;
    const os_app_t *app;
    beam_store_fn store;
} target_t;

static target_t s_targets[TARGETS];

/* The handoff area (hal_handoff_area): the code on its way to (or read by) an app. */
typedef struct {
    uint32_t magic;
    char app[PKG_ID_MAX + 1]; /* the app it is for (os_app_t name) */
    bool for_pkg;             /* read by an installed app with pda_qr_body() */
    beam_store_fn store;      /* or stored by a built-in app between apps */
    char header[QR_HEADER_MAX];
    int header_n;
    int body_n;
    char body[]; /* body_n bytes and a NUL */
} handoff_t;

void qr_act_register(const char *name, const os_app_t *app, beam_store_fn store)
{
    for (int i = 0; i < TARGETS; i++) {
        if (!s_targets[i].name || !strcmp(s_targets[i].name, name)) {
            s_targets[i] = (target_t){name, app, store};
            return;
        }
    }
}

static const target_t *target(const char *name)
{
    for (int i = 0; i < TARGETS && s_targets[i].name; i++) {
        if (!strcmp(s_targets[i].name, name)) {
            return &s_targets[i];
        }
    }
    return NULL;
}

static handoff_t *area(void)
{
    size_t cap;
    handoff_t *h = hal_handoff_area(&cap);
    return cap >= sizeof(handoff_t) + QR_JOINED_MAX + 1 ? h : NULL;
}

/* ---- Showing a code's text ----------------------------------------------------------- */

/* Text for a confirmation: up to cap - 1 bytes, line breaks as spaces, anything the
 * fonts cannot show (non-ASCII, control bytes) as '?', "..." if it was cut. */
static void shown(const char *s, int n, char *out, int cap)
{
    int k = 0;
    for (int i = 0; i < n && k < cap - 1; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0x80) {
            while (i + 1 < n && ((unsigned char)s[i + 1] & 0xC0) == 0x80) {
                i++; /* one '?' per UTF-8 character */
            }
            c = '?';
        } else if (c == '\r' || c == '\n' || c == '\t') {
            c = ' ';
        } else if (c < 0x20 || c == 0x7F) {
            c = '?';
        }
        out[k++] = (char)c;
    }
    out[k] = '\0';
    if (k < n && cap > 4 && k >= cap - 1) {
        memcpy(out + cap - 4, "...", 4);
    }
}

/* A vCard/iCalendar property's value (the first one), unescaped, for the confirmation:
 * NAME: or NAME;params: at a line start. Empty if absent. */
static void prop(const char *s, int n, const char *name, char *out, int cap)
{
    out[0] = '\0';
    int l = (int)strlen(name);
    for (int i = 0; i < n; i++) {
        if (i > 0 && s[i - 1] != '\n') {
            continue;
        }
        if (i + l >= n || strncasecmp(s + i, name, (size_t)l) != 0 ||
            (s[i + l] != ':' && s[i + l] != ';')) {
            continue;
        }
        int j = i + l;
        while (j < n && s[j] != ':' && s[j] != '\n') {
            j++; /* past the parameters */
        }
        if (j >= n || s[j] != ':') {
            continue;
        }
        char raw[96];
        int k = 0;
        for (j++; j < n && s[j] != '\r' && s[j] != '\n' && k < (int)sizeof(raw) - 1; j++) {
            if (s[j] == '\\' && j + 1 < n && s[j + 1] != '\r' && s[j + 1] != '\n') {
                j++;
                raw[k++] = s[j] == 'n' || s[j] == 'N' ? ' ' : s[j];
            } else {
                raw[k++] = s[j];
            }
        }
        shown(raw, k, out, cap);
        return;
    }
}

/* ---- Doing it ------------------------------------------------------------------------ */

static void store_between(void)
{
    handoff_t *h = area();
    if (!h || h->magic != MAGIC || !h->store) {
        return;
    }
    beam_set_alert_title(TITLE);
    if (h->store(h->body, h->body_n)) {
        LOG_I(TAG, "stored %d bytes in %s", h->body_n, h->app);
    }
    beam_set_alert_title(NULL);
    h->magic = 0;
}

/* Keeps body (and the header, for installed apps) and opens app; built-in targets store
 * it as they open. prefix: written before the body (a memo's title line), or NULL. */
static bool hand_to(const os_app_t *app, beam_store_fn store, const qr_alm_t *hdr,
                    const char *prefix, const char *body, int n)
{
    handoff_t *h = area();
    if (!h) {
        ui_alert(UI_ALERT_ERROR, TITLE, "Not enough memory for this code.", "OK");
        return false;
    }
    if (store && !hal_fs_mounted("/sd")) {
        ui_alert(UI_ALERT_ERROR, TITLE, "Insert the memory card to keep it.", "OK");
        return false;
    }
    int p = prefix ? (int)strlen(prefix) : 0;
    if (p + n > QR_JOINED_MAX) {
        ui_alert(UI_ALERT_ERROR, TITLE, "This code holds too much to keep.", "OK");
        return false;
    }
    memset(h, 0, sizeof(*h));
    snprintf(h->app, sizeof(h->app), "%s", app->name);
    h->store = store;
    h->for_pkg = store == NULL;
    if (hdr) {
        memcpy(h->header, hdr->header, (size_t)hdr->header_n);
        h->header_n = hdr->header_n;
    }
    if (p) {
        memcpy(h->body, prefix, (size_t)p);
    }
    memcpy(h->body + p, body, (size_t)n);
    h->body_n = p + n;
    h->body[h->body_n] = '\0';
    h->magic = MAGIC;
    if (store) {
        os_switch_app_after(app, store_between);
    } else {
        os_switch_app(app);
    }
    return true;
}

/* To a registered built-in target (an alert if it is missing). */
static bool to_target(const char *name, const qr_alm_t *hdr, const char *prefix,
                      const char *body, int n)
{
    const target_t *t = target(name);
    if (!t) {
        ui_alert(UI_ALERT_ERROR, TITLE, "This device cannot keep that kind of code.", "OK");
        return false;
    }
    return hand_to(t->app, t->store, hdr, prefix, body, n);
}

static bool save_memo(const char *s, int n)
{
    return to_target("memo", NULL, NULL, s, n);
}

/* "Add X to App?" with Add / Memo / Cancel. 0 add, 1 memo, else cancel. */
static int ask_add(const char *what, const char *app_title)
{
    char msg[160];
    snprintf(msg, sizeof(msg), "Add %s to %s?", what, app_title);
    return ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Add|Memo|Cancel");
}

static const char *app_title(const char *target_name, const char *fallback)
{
    const target_t *t = target(target_name);
    return t ? t->app->title : fallback;
}

static bool offer_add(const char *target_name, const char *fallback_title, const char *what,
                      const char *s, int n, const char *record, int record_n)
{
    switch (ask_add(what, app_title(target_name, fallback_title))) {
    case 0: return to_target(target_name, NULL, NULL, record, record_n);
    case 1: return save_memo(s, n);
    default: return false;
    }
}

static bool offer_wifi(const char *s, int n)
{
    qr_wifi_t w;
    if (!qr_parse_wifi(s, n, &w)) {
        ui_alert(UI_ALERT_ERROR, TITLE, "This Wi-Fi code could not be read.", "OK");
        return false;
    }
    char name[40], msg[160];
    shown(w.ssid, (int)strlen(w.ssid), name, sizeof(name));
    if (!strcasecmp(w.sec, "WEP")) {
        snprintf(msg, sizeof(msg), "\"%s\" uses WEP, which this device does not support.", name);
        ui_alert(UI_ALERT_INFO, TITLE, msg, "OK");
        return false;
    }
    bool open = !strcasecmp(w.sec, "nopass") || !w.pass[0];
    snprintf(msg, sizeof(msg), "Join the Wi-Fi network \"%s\" (%s)? It will be remembered.", name,
             open ? "open" : !strcasecmp(w.sec, "SAE") ? "WPA3" : "WPA");
    if (ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Join|Cancel") != 0) {
        return false;
    }
    if (!net_enabled()) {
        net_set_enabled(true);
    }
    net_connect(w.ssid, open ? "" : w.pass);
    memset(&w, 0, sizeof(w)); /* the password does not linger on the stack */
    const os_app_t *wifi = apps_find("wifi");
    if (wifi) {
        os_switch_app(wifi); /* to see it connect */
    }
    return true;
}

static bool offer_contact(const char *s, int n, const char *vcard, int vn)
{
    char name[48], what[64];
    prop(vcard, vn, "FN", name, sizeof(name));
    snprintf(what, sizeof(what), "%s", name[0] ? name : "this contact");
    return offer_add("address", "Address", what, s, n, vcard, vn);
}

static bool offer_calendar(const char *s, int n, bool todo)
{
    char name[48], what[64];
    prop(s, n, "SUMMARY", name, sizeof(name));
    snprintf(what, sizeof(what), "\"%s\"", name[0] ? name : todo ? "this item" : "this event");
    return offer_add(todo ? "todo" : "datebook", todo ? "To Do" : "Date Book", what, s, n, s, n);
}

/* tel: and mailto: offer a contact too; SMSTO: and geo: only a memo. */
static bool offer_detail(const char *s, int n)
{
    bool tel = n > 4 && !strncasecmp(s, "tel:", 4);
    bool mail = n > 7 && !strncasecmp(s, "mailto:", 7);
    char show[64], msg[160];
    shown(s, n, show, sizeof(show));
    if (!tel && !mail) {
        snprintf(msg, sizeof(msg), "Save \"%s\" as a memo?", show);
        return ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Save|Cancel") == 0 && save_memo(s, n);
    }
    int skip = tel ? 4 : 7, vn = n - skip;
    for (int i = skip; i < n; i++) {
        if (s[i] == '?' || s[i] == '\r' || s[i] == '\n') { /* mailto:a@b?subject=... */
            vn = i - skip;
            break;
        }
    }
    char value[64], vcard[256], what[100];
    shown(s + skip, vn, value, sizeof(value)); /* printable ASCII, no line breaks */
    int len = snprintf(vcard, sizeof(vcard),
                       "BEGIN:VCARD\r\nVERSION:3.0\r\nN:;;;;\r\nFN:%s\r\n%s:%s\r\nEND:VCARD\r\n", value,
                       tel ? "TEL" : "EMAIL", value);
    snprintf(what, sizeof(what), "%s %.60s as a contact", tel ? "the number" : "the address", value);
    return offer_add("address", "Address", what, s, n, vcard, len);
}

/* ---- ALMANAC: ------------------------------------------------------------------------ */

static bool pkg_takes(const pkg_t *p, const char *kind)
{
    char kinds[PKG_QR_MAX * (PKG_QR_KIND_MAX + 1)];
    pkg_read_qr(p->info.id, kinds, sizeof(kinds));
    for (const char *k = kinds; *k;) {
        const char *e = strchr(k, '\n');
        size_t l = e ? (size_t)(e - k) : strlen(k);
        if ((l == 1 && *k == '*') || (kind[0] && l == strlen(kind) && !strncmp(k, kind, l))) {
            return true;
        }
        k += l + (e != NULL);
    }
    return false;
}

static bool has_heading(const char *s, int n)
{
    int i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\r' || s[i] == '\n')) {
        i++;
    }
    return i < n && s[i] == '#';
}

bool qr_act_offer_almanac(const qr_alm_t *a, const char *body, int n)
{
    char title[48], msg[200];
    shown(a->title, (int)strlen(a->title), title, sizeof(title));
    static const struct {
        const char *open, *fallback, *noun;
    } builtin[] = {{"memo", "Memo Pad", "this memo"},     {"todo", "To Do", "this item"},
                   {"address", "Address", "this contact"}, {"datebook", "Date Book", "this event"},
                   {"expense", "Expenses", "this expense"}};
    for (size_t i = 0; i < sizeof(builtin) / sizeof(builtin[0]); i++) {
        if (strcmp(a->open, builtin[i].open) != 0) {
            continue;
        }
        bool memo = i == 0;
        char what[64];
        if (title[0]) {
            snprintf(what, sizeof(what), "\"%s\"", title);
        } else {
            snprintf(what, sizeof(what), "%s", builtin[i].noun);
        }
        snprintf(msg, sizeof(msg), "%s %s to %s?", memo ? "Save" : "Add", what,
                 app_title(builtin[i].open, builtin[i].fallback));
        int b = ui_alert(UI_ALERT_CONFIRM, TITLE, msg, memo ? "Save|Cancel" : "Add|Memo|Cancel");
        if (b == 0) {
            char prefix[80] = "";
            if (memo && a->title[0] && !has_heading(body, n)) {
                snprintf(prefix, sizeof(prefix), "# %s\n\n", a->title);
            }
            return to_target(a->open, a, prefix, body, n);
        }
        return b == 1 && !memo && save_memo(body, n);
    }
    /* an installed app */
    const pkg_t *p = pkg_valid_id(a->open) ? pkg_find(a->open) : NULL;
    if (!p && pkg_valid_id(a->open)) { /* copied to the card since the list was read? */
        pkg_invalidate();
        pkg_refresh();
        p = pkg_find(a->open);
    }
    char open[48];
    shown(a->open, (int)strlen(a->open), open, sizeof(open));
    if (!p) {
        snprintf(msg, sizeof(msg), "This code is for the app %s, which is not installed.", open);
        ui_alert(UI_ALERT_INFO, TITLE, msg, "OK");
        return false;
    }
    if (!pkg_takes(p, a->kind)) {
        snprintf(msg, sizeof(msg), "%s cannot open this code.", p->info.name);
        ui_alert(UI_ALERT_INFO, TITLE, msg, "OK");
        return false;
    }
    if (title[0]) {
        snprintf(msg, sizeof(msg), "Open \"%s\" in %s?", title, p->info.name);
    } else {
        snprintf(msg, sizeof(msg), "Open this code in %s?", p->info.name);
    }
    if (ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Open|Cancel") != 0) {
        return false;
    }
    return hand_to(&p->app, NULL, a, NULL, body, n);
}

static bool offer(const char *s, int n);

bool qr_act_offer(const char *s, int n)
{
    size_t mark = os_app_heap_mark(); /* memory taken here is given back */
    bool done = offer(s, n);
    os_app_heap_release(mark);
    return done;
}

/* "otpauth://..." -> 7: the length of a link's scheme (a letter, then letters, digits, '+',
 * '-' or '.', up to 31, then ':'), or 0 when the text doesn't start with one. */
static int scheme_len(const char *s, int n)
{
    if (n < 2 || !((s[0] | 0x20) >= 'a' && (s[0] | 0x20) <= 'z')) {
        return 0;
    }
    for (int i = 1; i < n && i < 32; i++) {
        char c = s[i];
        if (c == ':') {
            return i;
        }
        if (!((c | 0x20) >= 'a' && (c | 0x20) <= 'z') && !(c >= '0' && c <= '9') && c != '+' && c != '-' &&
            c != '.') {
            return 0;
        }
    }
    return 0;
}

static bool offer(const char *s, int n)
{
    if (n <= 0) {
        return false;
    }
    if (n > QR_TEXT_MAX) {
        ui_alert(UI_ALERT_ERROR, TITLE, "This code holds too much to read.", "OK");
        return false;
    }
    char show[100], msg[200];
    switch (qr_classify(s, n)) {
    case QR_WIFI: return offer_wifi(s, n);
    case QR_VCARD: return offer_contact(s, n, s, n);
    case QR_MECARD: {
        int cap = QR_TEXT_MAX + 512; /* MECARD grows a little as a vCard */
        char *vcard = os_app_alloc((size_t)cap);
        int vn = vcard ? qr_mecard_to_vcard(s, n, vcard, cap) : -1;
        if (vn < 0) {
            ui_alert(UI_ALERT_ERROR, TITLE, "This contact code could not be read.", "OK");
            return false;
        }
        return offer_contact(s, n, vcard, vn);
    }
    case QR_EVENT: return offer_calendar(s, n, false);
    case QR_TODO: return offer_calendar(s, n, true);
    case QR_DETAIL: return offer_detail(s, n);
    case QR_ALMANAC: {
        qr_alm_t *a = os_app_alloc(sizeof(qr_alm_t));
        if (!a) {
            ui_alert(UI_ALERT_ERROR, TITLE, "Not enough memory for this code.", "OK");
            return false;
        }
        int rc = qr_parse_almanac(s, n, a);
        if (rc == QR_ENEWER) {
            ui_alert(UI_ALERT_INFO, TITLE, "This code is for a newer Almanac.", "OK");
            return false;
        }
        if (rc != QR_OK) {
            ui_alert(UI_ALERT_ERROR, TITLE, "This Almanac code could not be read.", "OK");
            return false;
        }
        if (a->parts > 1) {
            snprintf(msg, sizeof(msg), "This is part %d of %d. Scan all the parts in the Camera.",
                     a->part, a->parts);
            ui_alert(UI_ALERT_INFO, TITLE, msg, "OK");
            return false;
        }
        return qr_act_offer_almanac(a, a->body, a->body_n);
    }
    case QR_LINK:
        shown(s, n, show, sizeof(show));
        snprintf(msg, sizeof(msg), "Save this link as a memo? %s", show);
        return ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Save|Cancel") == 0 && save_memo(s, n);
    case QR_TEXT:
    default: {
        /* A link of a scheme an app opens ("otpauth:", "postcard:"): to that app, as pda_open. */
        int k = scheme_len(s, n);
        if (k > 0 && n < PDA_SHARE_MAX) {
            char *link = os_app_alloc((size_t)n + 1);
            if (link) {
                memcpy(link, s, (size_t)n);
                link[n] = '\0';
                int r = open_thing(link);
                if (r == 1 || r == 0) {
                    return r == 1; /* handed over, or the user cancelled the choice */
                }
            }
        }
        if (k == 7 && strncasecmp(s, "otpauth", 7) == 0) { /* a secret: never a plain memo */
            ui_alert(UI_ALERT_INFO, TITLE,
                     "This code holds the secret for two-step login codes. Install an "
                     "authenticator app to use it.",
                     "OK");
            return false;
        }
        shown(s, n, show, sizeof(show));
        snprintf(msg, sizeof(msg), "Save this text as a memo? \"%s\"", show);
        return ui_alert(UI_ALERT_CONFIRM, TITLE, msg, "Save|Cancel") == 0 && save_memo(s, n);
    }
    }
}

/* ---- An installed app reads its code (pda.h revision 5) ------------------------------- */

static handoff_t *app_code(void)
{
    handoff_t *h = area();
    const os_app_t *cur = os_current_app();
    if (!h || h->magic != MAGIC || !h->for_pkg || !cur || strcmp(cur->name, h->app) != 0) {
        return NULL;
    }
    return h;
}

int qr_act_app_body(char *out, int cap)
{
    handoff_t *h = app_code();
    if (!h) {
        return -1;
    }
    if (cap <= 0) {
        return h->body_n; /* just the length */
    }
    int k = h->body_n < cap - 1 ? h->body_n : cap - 1;
    memcpy(out, h->body, (size_t)k);
    out[k] = '\0';
    return h->body_n;
}

int qr_act_app_field(const char *key, char *out, int cap)
{
    handoff_t *h = app_code();
    if (!h || !key || !out || cap <= 0) {
        return -1;
    }
    qr_alm_t a; /* qr_alm_field reads only the header */
    memset(&a, 0, sizeof(a));
    memcpy(a.header, h->header, (size_t)h->header_n);
    a.header_n = h->header_n;
    return qr_alm_field(&a, key, out, cap);
}

void qr_act_app_stopped(const os_app_t *app)
{
    handoff_t *h = area();
    if (h && h->magic == MAGIC && h->for_pkg && app && !strcmp(app->name, h->app)) {
        h->magic = 0;
    }
}
