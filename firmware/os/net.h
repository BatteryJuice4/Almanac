/*
 * net.h — the user's Wi-Fi: the On/Off choice and the remembered network.
 *
 * "wifi.on" (OS settings) is the user's choice and the only thing that turns the radio on
 * or off in normal use; leaving a screen never does. At start (cold boot, or waking from
 * deep sleep, which restarts the OS) net_init() powers the radio if the choice is On.
 * Each time the radio comes up the OS scans, and joins the remembered network
 * ("wifi.ssid" / "wifi.pass", internal flash) if it is in range. A network joined with
 * net_connect() becomes the remembered one.
 */
#ifndef PDA_OS_NET_H
#define PDA_OS_NET_H

#include <stdbool.h>

#include "os/evt.h"

void net_init(void);
bool net_enabled(void);
void net_set_enabled(bool on); /* saves the choice and powers the radio on or off */
/* A join the user asked for: remembered if it works. */
void net_connect(const char *ssid, const char *password);
void net_disconnect(void);
const char *net_saved_ssid(void); /* "" when none */
const char *net_saved_password(void);
void net_forget(void); /* forgets the remembered network (and leaves it) */
/* The OS passes every EVT_WIFI here before the app sees it. */
void net_handle(const evt_t *e);

#endif /* PDA_OS_NET_H */
