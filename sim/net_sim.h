/*
 * net_sim.h — the simulator's hal_net_* (hal.h): connections go to the fake mail server
 * (mail_fake.h) while it is on, otherwise to the real network (POSIX sockets, OpenSSL for
 * TLS) when built with PDA_SIM_REAL_NET; without it they fail with HAL_NET_E_CONNECT.
 */
#ifndef PDA_SIM_NET_SIM_H
#define PDA_SIM_NET_SIM_H

#include <stdbool.h>
#include <stdint.h>

/* The fake server's side of a connection: bytes for the device, and closing it. */
void net_sim_deliver(int h, const void *data, int len);
void net_sim_closed(int h, int err);

/* Listening (PDA Link over Wi-Fi): a real port on 127.0.0.1 too while the device listens
 * (--link-port, for Almanac Desktop); whether it listens and the name it announces; and the
 * fake computer coming in (linkpc_fake.c): its handle, or HAL_NET_E_*. */
void net_sim_listen_real(int port);
bool net_sim_listening(uint16_t *port, char *name, int cap);
int net_sim_accept_fake(void);

/* Closes every connection (simulator reset). */
void net_sim_reset(void);

#endif /* PDA_SIM_NET_SIM_H */
