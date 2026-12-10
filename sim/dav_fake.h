/*
 * dav_fake.h — the simulator's CalDAV / CardDAV server, dav.test (dav_fake.c), reached
 * through the fake web servers (web_fake.c).
 */
#ifndef PDA_SIM_DAV_FAKE_H
#define PDA_SIM_DAV_FAKE_H

#include <stdbool.h>

/* Answers one request on dav.test (`req` holds the request line and headers). */
void dav_fake_serve(int h, const char *method, const char *path, const char *req, const char *body,
                    int body_len);
void dav_fake_reset(void);
/* Script commands `dav ...` (sim/README.md); false with *why on a failed check. */
bool dav_fake_command(int argc, char **argv, const char **why);

#endif
