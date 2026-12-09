/*
 * web_fake.h — the simulator's web servers and Gemini capsule for card apps' network
 * calls (web_fake.c; pda.h revision 29, docs/network.md). Hosts under ".test" (a name
 * that never exists on the real network) always go here.
 */
#ifndef PDA_SIM_WEB_FAKE_H
#define PDA_SIM_WEB_FAKE_H

#include <stdbool.h>
#include <stdint.h>

bool web_fake_match(const char *host, uint16_t port);
/* HAL_NET_OK or HAL_NET_E_*; the certificate's hash and trust for TLS (hal_net_cert). */
int web_fake_connect(int h, const char *host, uint16_t port, unsigned flags, uint8_t cert[32],
                     bool *trusted);
void web_fake_recv(int h, const void *data, int len);
void web_fake_disconnect(int h);
void web_fake_reset(void);
/* Script commands `web ...` (sim/README.md); false with *why on a failed check. */
bool web_fake_command(int argc, char **argv, const char **why);

#endif
