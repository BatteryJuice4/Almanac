/*
 * mail_acct.c — Mail's accounts and preferences (mail_acct.h).
 */
#include "os/mail_acct.h"

#include <stdio.h>
#include <string.h>

#include "os/fs.h"
#include "os/json.h"

/* Hosts and ports from the providers' help pages: verify before shipping (docs/mail.md). */
const mail_preset_t mail_presets[] = {
    {"Gmail", "imap.gmail.com", 993, MAIL_SEC_TLS, "smtp.gmail.com", 465, MAIL_SEC_TLS, false,
     "Use an app password (Google Account > Security > 2-Step Verification > App passwords)."},
    {"Fastmail", "imap.fastmail.com", 993, MAIL_SEC_TLS, "smtp.fastmail.com", 465, MAIL_SEC_TLS,
     true, "Use an app password (Settings > Privacy & Security > App passwords)."},
    {"iCloud", "imap.mail.me.com", 993, MAIL_SEC_TLS, "smtp.mail.me.com", 587, MAIL_SEC_STARTTLS,
     true, "Use an app-specific password from your Apple Account's sign-in settings."},
    {"Yahoo", "imap.mail.yahoo.com", 993, MAIL_SEC_TLS, "smtp.mail.yahoo.com", 465, MAIL_SEC_TLS,
     true, "Use an app password (Account security > Generate app password)."},
    {"Other", "", 993, MAIL_SEC_TLS, "", 465, MAIL_SEC_TLS, true,
     "Enter the servers your mail provider gives for IMAP and SMTP."},
};
const int mail_preset_count = (int)(sizeof(mail_presets) / sizeof(mail_presets[0]));

static mail_acct_t s_acct[MAIL_ACCT_MAX];
static int s_count;
static mail_prefs_t s_prefs;

static const mail_prefs_t k_default_prefs = {30, MAIL_ALERT_SOUND, 50, 30, true, false};

static const char *const k_sec[] = {"tls", "starttls", "none"};

void mail_acct_clear(void)
{
    memset(s_acct, 0, sizeof(s_acct));
    s_count = 0;
    s_prefs = k_default_prefs;
}

static int sec_of(const char *s)
{
    for (int i = 0; i < 3; i++)
        if (!strcmp(s, k_sec[i]))
            return i;
    return MAIL_SEC_TLS;
}

static void read_acct(json_t *j, mail_acct_t *a)
{
    memset(a, 0, sizeof(*a));
    a->imap_port = 993;
    a->smtp_port = 465;
    a->sent_on_server = true;
    if (!json_obj_begin(j))
        return;
    char key[16], v[16];
    int32_t n;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "id"))
            json_get_str(j, a->id, sizeof(a->id));
        else if (!strcmp(key, "name"))
            json_get_str(j, a->name, sizeof(a->name));
        else if (!strcmp(key, "from"))
            json_get_str(j, a->from, sizeof(a->from));
        else if (!strcmp(key, "imap"))
            json_get_str(j, a->imap, sizeof(a->imap));
        else if (!strcmp(key, "smtp"))
            json_get_str(j, a->smtp, sizeof(a->smtp));
        else if (!strcmp(key, "user"))
            json_get_str(j, a->user, sizeof(a->user));
        else if (!strcmp(key, "pass"))
            json_get_str(j, a->pass, sizeof(a->pass));
        else if (!strcmp(key, "sig"))
            json_get_str(j, a->sig, sizeof(a->sig));
        else if (!strcmp(key, "imap_port") && json_get_int(j, &n))
            a->imap_port = (uint16_t)n;
        else if (!strcmp(key, "smtp_port") && json_get_int(j, &n))
            a->smtp_port = (uint16_t)n;
        else if (!strcmp(key, "imap_sec") && json_get_str(j, v, sizeof(v)))
            a->imap_sec = (uint8_t)sec_of(v);
        else if (!strcmp(key, "smtp_sec") && json_get_str(j, v, sizeof(v)))
            a->smtp_sec = (uint8_t)sec_of(v);
        else if (!strcmp(key, "sent_on_server"))
            json_get_bool(j, &a->sent_on_server);
        else
            json_skip(j);
    }
}

void mail_acct_load(char *text, int cap)
{
    mail_acct_clear();
    int len = fs_read_file(MAIL_ACCT_FILE, text, cap);
    if (len < 0)
        return;
    json_t j;
    json_init(&j, text, (size_t)len);
    if (!json_obj_begin(&j))
        goto bad;
    char key[16];
    int32_t n;
    bool b;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "accounts") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (s_count >= MAIL_ACCT_MAX) {
                    json_skip(&j);
                    continue;
                }
                read_acct(&j, &s_acct[s_count]);
                if (mstore_acct_id_ok(s_acct[s_count].id) && mail_acct_find(s_acct[s_count].id) < 0)
                    s_count++;
            }
        } else if (!strcmp(key, "check_min") && json_get_int(&j, &n)) {
            s_prefs.check_min = n;
        } else if (!strcmp(key, "alert") && json_get_int(&j, &n)) {
            s_prefs.alert = n;
        } else if (!strcmp(key, "max_kb") && json_get_int(&j, &n)) {
            s_prefs.max_kb = n;
        } else if (!strcmp(key, "keep_days") && json_get_int(&j, &n)) {
            s_prefs.keep_days = n;
        } else if (!strcmp(key, "auto_sync") && json_get_bool(&j, &b)) {
            s_prefs.auto_sync = b;
        } else if (!strcmp(key, "notify") && json_get_bool(&j, &b)) {
            s_prefs.notify = b;
        } else {
            json_skip(&j);
        }
    }
    if (!j.err)
        goto checked;
bad:
    mail_acct_clear();
    return;
checked:
    if (s_prefs.max_kb < 4 || s_prefs.max_kb > 1024)
        s_prefs.max_kb = k_default_prefs.max_kb;
    if (s_prefs.keep_days < 1 || s_prefs.keep_days > 365)
        s_prefs.keep_days = k_default_prefs.keep_days;
    if (s_prefs.check_min <= 0) { /* files before auto_sync: 0 meant "never" */
        if (s_prefs.check_min == 0)
            s_prefs.auto_sync = false;
        s_prefs.check_min = k_default_prefs.check_min;
    }
}

int mail_acct_save_all(void)
{
    fs_writer_t w;
    int rc = fs_writer_open(&w, MAIL_ACCT_FILE);
    if (rc < 0)
        return rc;
    fs_writer_puts(&w, "{\"accounts\":[");
    for (int i = 0; i < s_count; i++) {
        const mail_acct_t *a = &s_acct[i];
        fs_writer_puts(&w, i ? ",\n {\"id\":" : "\n {\"id\":");
        json_write_str(&w, a->id);
        fs_writer_puts(&w, ",\"name\":");
        json_write_str(&w, a->name);
        fs_writer_puts(&w, ",\"from\":");
        json_write_str(&w, a->from);
        fs_writer_puts(&w, ",\"imap\":");
        json_write_str(&w, a->imap);
        fs_writer_printf(&w, ",\"imap_port\":%u,\"imap_sec\":\"%s\",\"smtp\":", a->imap_port,
                         k_sec[a->imap_sec % 3]);
        json_write_str(&w, a->smtp);
        fs_writer_printf(&w, ",\"smtp_port\":%u,\"smtp_sec\":\"%s\",\"user\":", a->smtp_port,
                         k_sec[a->smtp_sec % 3]);
        json_write_str(&w, a->user);
        fs_writer_puts(&w, ",\"pass\":");
        json_write_str(&w, a->pass);
        fs_writer_printf(&w,
                         ",\"sent_on_server\":%s,\"sig\":", a->sent_on_server ? "true" : "false");
        json_write_str(&w, a->sig);
        fs_writer_puts(&w, "}");
    }
    fs_writer_printf(&w,
                     "],\n\"check_min\":%d,\"alert\":%d,\"max_kb\":%d,\"keep_days\":%d,"
                     "\"auto_sync\":%s,\"notify\":%s}\n",
                     s_prefs.check_min, s_prefs.alert, s_prefs.max_kb, s_prefs.keep_days,
                     s_prefs.auto_sync ? "true" : "false", s_prefs.notify ? "true" : "false");
    return fs_writer_commit(&w);
}

int mail_acct_count(void)
{
    return s_count;
}

const mail_acct_t *mail_acct_get(int i)
{
    return i >= 0 && i < s_count ? &s_acct[i] : NULL;
}

int mail_acct_find(const char *id)
{
    for (int i = 0; i < s_count; i++)
        if (!strcmp(s_acct[i].id, id))
            return i;
    return -1;
}

/* An id made from the name: lowercase letters and digits, unique among the accounts. */
static void make_id(const char *name, char *id)
{
    char base[MAIL_ACCT_ID_MAX];
    int n = 0;
    for (const char *c = name; *c && n < MAIL_ACCT_ID_MAX - 3; c++) {
        char ch = *c;
        if (ch >= 'A' && ch <= 'Z')
            ch = (char)(ch + 32);
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
            base[n++] = ch;
        else if ((ch == ' ' || ch == '-' || ch == '.') && n && base[n - 1] != '-')
            base[n++] = '-';
    }
    while (n && base[n - 1] == '-')
        n--;
    if (!n)
        n = snprintf(base, sizeof(base), "mail");
    base[n] = 0;
    memcpy(id, base, (size_t)n + 1); /* n <= MAIL_ACCT_ID_MAX - 3: room for two digits */
    for (int k = 2; mail_acct_find(id) >= 0 && k < 100; k++) {
        id[n] = (char)('0' + k / 10 % 10);
        id[n + 1] = (char)('0' + k % 10);
        id[n + 2] = 0;
        if (k < 10) {
            id[n] = (char)('0' + k);
            id[n + 1] = 0;
        }
    }
}

int mail_acct_put(int i, const mail_acct_t *a)
{
    mail_acct_t t = *a;
    if (i < 0) {
        if (s_count >= MAIL_ACCT_MAX)
            return -1;
        if (!t.id[0])
            make_id(t.name[0] ? t.name : t.from, t.id);
        if (!mstore_acct_id_ok(t.id) || mail_acct_find(t.id) >= 0)
            return -1;
        i = s_count++;
    } else if (i >= s_count) {
        return -1;
    } else {
        memcpy(t.id, s_acct[i].id, sizeof(t.id)); /* the folder name stays */
    }
    mail_acct_t old = s_acct[i];
    s_acct[i] = t;
    if (mail_acct_save_all() < 0) {
        if (i == s_count - 1 && !old.id[0])
            s_count--;
        else
            s_acct[i] = old;
        return -1;
    }
    return i;
}

int mail_acct_delete(int i)
{
    if (i < 0 || i >= s_count)
        return -1;
    memmove(&s_acct[i], &s_acct[i + 1], (size_t)(s_count - i - 1) * sizeof(s_acct[0]));
    s_count--;
    memset(&s_acct[s_count], 0, sizeof(s_acct[0]));
    return mail_acct_save_all() < 0 ? -1 : 0;
}

void mail_acct_from_preset(mail_acct_t *a, const mail_preset_t *p)
{
    memset(a, 0, sizeof(*a));
    snprintf(a->name, sizeof(a->name), "%s", strcmp(p->name, "Other") ? p->name : "Mail");
    snprintf(a->imap, sizeof(a->imap), "%s", p->imap);
    snprintf(a->smtp, sizeof(a->smtp), "%s", p->smtp);
    a->imap_port = p->imap_port;
    a->imap_sec = p->imap_sec;
    a->smtp_port = p->smtp_port;
    a->smtp_sec = p->smtp_sec;
    a->sent_on_server = p->sent_on_server;
}

const mail_prefs_t *mail_prefs(void)
{
    return &s_prefs;
}

int mail_prefs_set(const mail_prefs_t *p)
{
    s_prefs = *p;
    return mail_acct_save_all();
}
