/*
 * serial_fake.c — a device on the Maker module's serial port (docs/terminal.md), so the
 * Terminal's Serial connection can be tried and tested: scripts plug the module in with
 * `exp insert maker`. It behaves like a small router's console: it repeats what it gets
 * (as such consoles do), and on Enter answers a few commands and shows its prompt.
 * `serial send TEXT` makes it send anything (escape sequences too) for screenshot tests.
 */
#include <stdio.h>
#include <string.h>

#include "sim.h"

static bool s_on;
static char s_line[80];
static int s_n;

static void send_str(const char *s)
{
    sim_exp_uart_feed((const uint8_t *)s, (int)strlen(s));
}

void sim_serial_plugged(bool on)
{
    s_on = on;
    s_n = 0;
}

bool sim_serial_on(void)
{
    return s_on;
}

void sim_serial_send(const uint8_t *data, int len)
{
    sim_exp_uart_feed(data, len);
}

static void command(void)
{
    s_line[s_n] = 0;
    send_str("\r\n");
    if (!strcmp(s_line, "help") || !strcmp(s_line, "?")) {
        send_str("Commands: help, show version, show ip, show log\r\n");
    } else if (!strcmp(s_line, "show version")) {
        send_str("TestRouter firmware 2.1 (simulated), up 3 days\r\n");
    } else if (!strcmp(s_line, "show ip")) {
        send_str("eth0   192.168.1.1/24   up\r\nwlan0  10.0.0.1/24      down\r\n");
    } else if (!strcmp(s_line, "show log")) {
        send_str("\033[1m12:00:01\033[0m link up\r\n\033[1m12:00:05\033[0m \033[7m"
                 "DHCP lease 192.168.1.20\033[0m\r\n");
    } else if (s_n) {
        char b[120];
        snprintf(b, sizeof(b), "%% Unknown command: %s\r\n", s_line);
        send_str(b);
    }
    send_str("router> ");
    s_n = 0;
}

void sim_serial_from_pda(const uint8_t *data, int len)
{
    if (!s_on)
        return;
    for (int i = 0; i < len; i++) {
        uint8_t c = data[i];
        if (c == '\r' || c == '\n') {
            if (c == '\n' && i > 0 && data[i - 1] == '\r')
                continue; /* CR LF: one Enter */
            command();
        } else if (c == 0x7F || c == 0x08) {
            if (s_n > 0) {
                s_n--;
                send_str("\b \b");
            }
        } else if (c >= 0x20 && c < 0x7F && s_n < (int)sizeof(s_line) - 1) {
            s_line[s_n++] = (char)c;
            sim_exp_uart_feed(&c, 1);
        }
    }
}
