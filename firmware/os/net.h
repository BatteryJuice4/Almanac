/*
 * net.h — the user's Wi-Fi: the On/Off choice and the remembered networks.
 *
 * "wifi.on" (OS settings) is the user's choice and the only thing that turns the radio on
 * or off in normal use; leaving a screen never does. At start (cold boot, or waking from
 * deep sleep, which restarts the OS) net_init() powers the radio if the choice is On.
 * Each time the radio comes up the OS scans and joins the strongest remembered network in
 * range; if that fails (a changed password, say) it tries the next one.
 *
 * Up to NET_SAVED_MAX networks are remembered in NET_FILE on internal flash, never on the
 * card, most recently joined by the user first. A network joined with net_connect()
 * becomes the first; when the list is full the last one is dropped. Joining by itself
 * does not reorder the list (no flash write each time the radio comes up).
 */
#ifndef PDA_OS_NET_H
#define PDA_OS_NET_H

#include <stdbool.h>

#include "hal.h"
#include "os/evt.h"

#define NET_SAVED_MAX 8
#define NET_FILE      "/flash/wifi.json"

typedef struct {
    char ssid[HAL_WIFI_SSID_MAX + 1];
    char pass[HAL_WIFI_PASS_MAX + 1]; /* "" for an open network */
} net_saved_t;

void net_init(void);
bool net_enabled(void);
void net_set_enabled(bool on); /* saves the choice and powers the radio on or off */
/* A join the user asked for: remembered (first in the list) if it works. */
void net_connect(const char *ssid, const char *password);
void net_disconnect(void);
/* The remembered networks into out (up to max), most recently joined first. */
int net_saved_list(net_saved_t *out, int max);
/* A remembered network's password into out; false if it is not remembered. */
bool net_saved_password(const char *ssid, char *out, int cap);
/* Forgets a remembered network and its password (and leaves it if joined). */
void net_forget(const char *ssid);
/* The OS passes every EVT_WIFI here before the app sees it. */
void net_handle(const evt_t *e);

/* The list's rules, for tests: puts (ssid, pass) first, removing an older entry of the
 * same name and dropping the last one if the list was full. Returns the new count. */
int net_list_add(net_saved_t *list, int n, const char *ssid, const char *pass);
/* Removes ssid; returns the new count. */
int net_list_remove(net_saved_t *list, int n, const char *ssid);

#endif /* PDA_OS_NET_H */
