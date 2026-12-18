/*
 * linknet.h — PDA Link over Wi-Fi: Almanac Desktop syncing on the local network
 * (docs/link.md "Over Wi-Fi", docs/decisions.md 2026-12-18).
 *
 * While "Sync over Wi-Fi" is on and Wi-Fi is connected, the device listens on TCP port
 * LINKNET_PORT and announces itself by multicast DNS as "_almanac-link._tcp". A computer pairs
 * once (Settings ▸ Desktop Sync ▸ Pair Computer...: a 6-digit code on both screens, os/linksec.c),
 * then each connection is sealed with keys from that pairing and carries the same requests as
 * Bluetooth (os/link.c), with messages of up to LINKNET_MAX bytes. One computer at a time;
 * up to LINKNET_PCS remembered.
 */
#ifndef PDA_OS_LINKNET_H
#define PDA_OS_LINKNET_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/linksec.h"

#define LINKNET_PORT    4744
#define LINKNET_SERVICE "_almanac-link._tcp"
#define LINKNET_MAX     (24 * 1024)
#define LINKNET_PCS     4
#define LINKNET_NAME    32

/* EVT_LINKNET's ctl.id */
enum {
    LINKNET_EV_CODE = 1, /* a computer is pairing: linknet_pairing_code() has the code to show */
    LINKNET_EV_PAIRED,   /* it paired (ctl.value 1) or stopped (0) */
    LINKNET_EV_GONE,     /* the connection ended (a session's sync screen closes) */
    LINKNET_EV_STATE,    /* listening started or stopped, or a computer connected */
};

/* Reads the setting and the paired computers; starts listening when it can. */
void linknet_init(void);
/* The OS passes EVT_NET and EVT_WIFI here; true if it was this module's. */
bool linknet_handle(const evt_t *e);

/* "Sync over Wi-Fi" (setting wifisync.on, off at first). */
bool linknet_enabled(void);
void linknet_set_enabled(bool on);
/* Listening now (on, and Wi-Fi connected). */
bool linknet_listening(void);
/* A computer is connected (pairing or syncing); its name. */
bool linknet_connected(char *name, int cap);

/* The Pair Computer dialog: pairing is accepted only while it is open. */
void linknet_pairing(bool open);
/* The code to show and the computer's name, after LINKNET_EV_CODE; false before. */
bool linknet_pairing_code(uint32_t *code, char *name, int cap);
/* The user's answer on the device: the codes match (Pair) or not (Cancel). */
void linknet_pairing_answer(bool match);

/* Remembered computers. */
typedef struct {
    char id[2 * LINKSEC_ID + 1];
    char name[LINKNET_NAME];
} linknet_pc_t;
int linknet_pcs(linknet_pc_t *out, int max);
void linknet_forget(const char *id);

#endif
