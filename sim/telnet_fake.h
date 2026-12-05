/*
 * telnet_fake.h — the simulator's Telnet server at bbs.test port 23 (telnet_fake.c): a
 * small bulletin board for testing the Terminal. Always on: connections to bbs.test never
 * reach the network.
 */
#ifndef PDA_SIM_TELNET_FAKE_H
#define PDA_SIM_TELNET_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "net_sim.h"

bool telnet_fake_match(const char *host, uint16_t port);
int telnet_fake_connect(int h); /* HAL_NET_OK */
void telnet_fake_recv(int h, const void *data, int len);
void telnet_fake_disconnect(int h);

#endif
