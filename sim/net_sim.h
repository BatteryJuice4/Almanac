/*
 * net_sim.h — the simulator's hal_net_* (hal.h): connections go to the fake mail server
 * (mail_fake.h) while it is on, otherwise to the real network (POSIX sockets, OpenSSL for
 * TLS) when built with PDA_SIM_REAL_NET; without it they fail with HAL_NET_E_CONNECT.
 */
#ifndef PDA_SIM_NET_SIM_H
#define PDA_SIM_NET_SIM_H

/* The fake server's side of a connection: bytes for the device, and closing it. */
void net_sim_deliver(int h, const void *data, int len);
void net_sim_closed(int h, int err);

/* Closes every connection (simulator reset). */
void net_sim_reset(void);

#endif /* PDA_SIM_NET_SIM_H */
