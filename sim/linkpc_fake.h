/*
 * linkpc_fake.h — a fake computer syncing over Wi-Fi (os/linknet.c, docs/link.md "Over Wi-Fi"),
 * for screen tests: it connects to the device's listening port inside the simulator and runs the
 * client's side of pairing and sessions with the same os/linksec.c as Almanac Desktop.
 *
 * Script commands (sim/README.md): desktop connect | pair [NAME] | confirm | session |
 * send OP [key=value]... [body WORDS] | got WORDS | is STATE | code same | close | new-id.
 */
#ifndef PDA_SIM_LINKPC_FAKE_H
#define PDA_SIM_LINKPC_FAKE_H

#include <stdbool.h>

/* The device's side of the connection: bytes it wrote, and its closing. */
void linkpc_fake_recv(int h, const void *data, int len);
void linkpc_fake_disconnect(int h);

bool linkpc_fake_command(int argc, char **argv, const char **why);

#endif
