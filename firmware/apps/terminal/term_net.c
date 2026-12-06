/*
 * term_net.c — the Terminal's remote sessions over Wi-Fi (docs/terminal.md): Telnet
 * (os/telnet.c) on hal_net_*, and the connection for SSH (term_ssh.c).
 *
 * One session at a time. When it ends, Enter connects to the same host again.
 */
#include <stdio.h>
#include <string.h>

#include "apps/terminal/term_int.h"
#include "hal.h"
#include "os/mail.h"
#include "os/os.h"
#include "os/telnet.h"

#define PENDING_MAX 1024

static term_host_t s_host;
static bool s_have_host;
static int s_h = -1;
static bool s_open;
static telnet_t s_tn;
static uint8_t *s_pending; /* PENDING_MAX bytes the connection did not take yet (app heap) */
static int s_pending_n;

static void write_raw(const void *d, int n)
{
    if (s_h < 0 || !s_open || n <= 0)
        return;
    const uint8_t *p = d;
    if (s_pending_n == 0) {
        int w = hal_net_write(s_h, p, n);
        if (w < 0)
            return;
        p += w;
        n -= w;
    }
    if (!s_pending)
        return;
    if (n > PENDING_MAX - s_pending_n)
        n = PENDING_MAX - s_pending_n; /* typing far ahead of a stuck connection */
    memcpy(s_pending + s_pending_n, p, (size_t)n);
    s_pending_n += n;
}

static void tn_send(void *ctx, const void *d, int n)
{
    (void)ctx;
    write_raw(d, n);
}

void tnet_end(const char *why)
{
    tssh_end();
    if (s_h >= 0)
        hal_net_close(s_h);
    s_h = -1;
    s_open = false;
    s_pending_n = 0;
    char t[160];
    snprintf(t, sizeof(t), "[%.100s. Press Enter to connect again.]", why);
    term_say(t);
    term_flush();
}

void tnet_start(void)
{
    tssh_start();
    s_pending = os_app_alloc(PENDING_MAX);
    s_pending_n = 0;
    s_h = -1;
    s_open = false;
    s_have_host = false;
}

void tnet_connect(const term_host_t *h)
{
    tnet_close();
    s_host = *h;
    s_have_host = true;
    term_remote_title(h->name[0] ? h->name : h->host);
    if (h->type == TH_SSH && !tssh_available()) {
        term_say("[SSH is not in this build.]");
        term_flush();
        return;
    }
    char t[120];
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        term_say("[Wi-Fi is not connected: turn it on in Settings > Wi-Fi.]");
        term_flush();
        return;
    }
    s_h = hal_net_open(h->host, h->port, 0);
    if (s_h < 0) {
        snprintf(t, sizeof(t), "Could not connect: %s", mail_net_error_text(s_h));
        s_h = -1;
        tnet_end(t);
        return;
    }
    snprintf(t, sizeof(t), "[Connecting to %s, port %u...]", h->host, h->port);
    term_say(t);
    term_flush();
}

bool tnet_active(void)
{
    return s_h >= 0;
}

void tnet_close(void)
{
    tssh_end();
    if (s_h >= 0)
        hal_net_close(s_h);
    s_h = -1;
    s_open = false;
    s_pending_n = 0;
}

static void receive(void)
{
    uint8_t in[256], out[256];
    int n;
    while ((n = hal_net_read(s_h, in, sizeof(in))) > 0) {
        int k = telnet_rx(&s_tn, in, n, out);
        term_put(out, k);
    }
}

void tnet_event(const evt_t *e)
{
    if (e->type != EVT_NET || s_h < 0 || HAL_NET_HANDLE(e->ctl.id) != s_h)
        return;
    char t[120];
    switch (HAL_NET_EV(e->ctl.id)) {
    case HAL_NET_EV_OPEN:
        if (e->ctl.value != HAL_NET_OK) {
            snprintf(t, sizeof(t), "Could not connect: %s", mail_net_error_text(e->ctl.value));
            tnet_end(t);
            return;
        }
        s_open = true;
        if (s_host.type == TH_SSH) {
            if (tssh_begin(s_h, &s_host) < 0)
                tnet_end("SSH could not start (out of memory)");
            return;
        }
        term_say("[Connected.]");
        telnet_init(&s_tn, "VT100", term_cols(), term_rows(), tn_send, NULL);
        receive(); /* anything that came with the connection */
        break;
    case HAL_NET_EV_DATA:
        if (s_open && s_host.type == TH_SSH)
            tssh_pump();
        else if (s_open) /* else it waits for the OPEN event */
            receive();
        break;
    case HAL_NET_EV_SENT:
        if (s_host.type == TH_SSH)
            tssh_pump();
        else if (s_pending_n) { /* send what waited, in place */
            int w = hal_net_write(s_h, s_pending, s_pending_n);
            if (w > 0) {
                memmove(s_pending, s_pending + w, (size_t)(s_pending_n - w));
                s_pending_n -= w;
            }
        }
        break;
    case HAL_NET_EV_CLOSED:
        if (s_open && s_host.type == TH_SSH)
            tssh_pump(); /* what came before the end; the session may end itself */
        else if (s_open)
            receive();
        if (s_h < 0)
            return;
        tnet_end(e->ctl.value ? mail_net_error_text(e->ctl.value) : "The connection was closed");
        return;
    default: break;
    }
    term_flush();
}

void tnet_send(const char *s, int n)
{
    if (s_h < 0) {
        if (s_have_host && n == 1 && s[0] == '\r')
            tnet_connect(&s_host);
        return;
    }
    if (!s_open)
        return;
    if (s_host.type == TH_SSH) {
        tssh_send(s, n);
        return;
    }
    uint8_t out[64];
    while (n > 0) {
        int k = n > 32 ? 32 : n;
        int m = telnet_tx((const uint8_t *)s, k, out);
        write_raw(out, m);
        if (!s_tn.remote_echo) { /* the server does not echo: show it here */
            for (int i = 0; i < k; i++) {
                if (s[i] == 0x7F)
                    term_put("\b \b", 3);
                else if (s[i] == '\r')
                    term_put("\r\n", 2);
                else
                    term_put(s + i, 1);
            }
        }
        s += k;
        n -= k;
    }
}

void tnet_reply(const char *s, int n)
{
    if (s_open && s_host.type == TH_SSH) {
        tssh_send(s, n);
    } else if (s_open) {
        uint8_t out[64];
        if (n > 32)
            n = 32;
        write_raw(out, telnet_tx((const uint8_t *)s, n, out));
    }
}

void tnet_tick(void)
{
    if (s_open && s_host.type == TH_SSH)
        tssh_tick();
}

void tnet_resize(int cols, int rows)
{
    if (s_open && s_host.type == TH_SSH)
        tssh_resize(cols, rows);
    else if (s_open)
        telnet_resize(&s_tn, cols, rows);
}
