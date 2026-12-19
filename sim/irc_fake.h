/*
 * irc_fake.h — the simulator's IRC server at irc.test (irc_fake.c): port 6667 plain and 6697
 * with TLS (a trusted certificate), for testing chat apps without a network. Always on:
 * connections to irc.test never reach the network.
 */
#ifndef PDA_SIM_IRC_FAKE_H
#define PDA_SIM_IRC_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "net_sim.h"

bool irc_fake_match(const char *host, uint16_t port);
/* HAL_NET_OK, or why not (the wrong port for TLS or not); the certificate for TLS. */
int irc_fake_connect(int h, uint16_t port, unsigned flags, uint8_t cert[32], bool *trusted);
void irc_fake_recv(int h, const void *data, int len);
void irc_fake_disconnect(int h);
/* Script `irc ...`: false with why when it is not one. */
bool irc_fake_command(int argc, char **argv, const char **why);
void irc_fake_reset(void);

#endif
