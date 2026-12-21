/*
 * cell.h — the cellular module (docs/cellular.md): a SIMCom A7670 LTE Cat-1 modem on the
 * expansion UART, spoken to with its AT commands (no MCU on the module). Text messages
 * only: this service turns the modem on and off (Messages ▸ Options, `cell.on`), asks
 * for the SIM's PIN, follows the network and the signal, receives texts (joining long
 * ones) and sends them. Texts are saved on the card, one JSON line each, in
 * CELL_LOG; the Messages app (apps/messages) shows them.
 *
 * While Cellular is on the modem stays on, also while the device is off: a text pulls
 * the module INT (the modem's RI line) and wakes the device. Texts arrive on the SIM
 * first and are deleted from it only once saved, so nothing is lost while the PDA
 * restarts or the card is out. Voice calls, on a phone, are os/call.h's.
 *
 * News comes as EVT_EXP events with these ids, for the app; never used up by the OS.
 */
#ifndef PDA_OS_CELL_H
#define PDA_OS_CELL_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/os.h"
#include "os/sms_pdu.h"

#define CELL_DIR      "/sd/PDA/sms"
#define CELL_LOG      CELL_DIR "/messages.jsonl"
/* Messages' list of conversations, an index of CELL_LOG (os/dbindex.h): a text added here
 * keeps it good. A new layout needs a new version. */
#define CELL_LOG_IDX "texts"
#define CELL_LOG_TAG DBX_TAG(1, 0)
#define CELL_TEXT_MAX 1024 /* bytes of UTF-8 a text sent from here may have */
#define CELL_LONG_MAX 3500 /* bytes of a message sent as several numbered texts (cell_send_long) */
#define CELL_OPER_MAX 24

enum {
    CELL_EV_STATUS = 140, /* state, network, signal or operator changed: ask again */
    CELL_EV_TEXT,         /* a text arrived and was saved (CELL_LOG) */
    CELL_EV_SENT,         /* the text being sent went (ctl.value 1) or failed (0); saved */
    CELL_EV_PIN,          /* the PIN given was right (ctl.value 1) or wrong (0) */
};

typedef enum {
    CELL_NONE,      /* no cellular module plugged in */
    CELL_OFF,       /* Cellular is off (Settings) */
    CELL_STARTING,  /* powered, waiting for the modem to answer and set up */
    CELL_NO_SIM,    /* no SIM card in the module */
    CELL_PIN,       /* the SIM wants its PIN: cell_enter_pin() */
    CELL_PUK,       /* the SIM is blocked (wrong PIN too often): unblock it in a phone */
    CELL_SEARCHING, /* looking for a network */
    CELL_DENIED,    /* the network refused the SIM */
    CELL_READY,     /* on a network: texts come and go */
    CELL_FAILED,    /* the modem does not answer */
} cell_state_t;

void cell_set_app(const os_app_t *app); /* the Messages app (no alerts while it is open) */
/* At boot, before exp_init(): a modem left on while the device was off stays on. */
void cell_init(void);
bool cell_handle(const evt_t *e);
int32_t cell_wait_ms(void); /* until the next timeout; -1 for none */
void cell_tick(void);

bool cell_present(void); /* the module is plugged in */
bool cell_on(void);      /* Settings: Cellular on */
void cell_set_on(bool on);
/* Settings: an alert for each text that arrives while Messages is closed (on by
 * default; the count of unread texts is kept either way). */
bool cell_alerts(void);
void cell_set_alerts(bool on);
cell_state_t cell_state(void);
/* The network's name ("" until known), bars 0..4 (-1 unknown), roaming. */
const char *cell_operator(void);
int cell_bars(void);
bool cell_roaming(void);
/* VoLTE (IMS registration, which voice calls need where 2G and 3G are gone; docs/phone.md
 * "Battery life"): 1 registered, 0 not, -1 not known (not ready, or the modem won't say). */
int cell_volte(void);
/* One line for a status bar: "Almanac Mobile", "No SIM card", "Cellular is off"... */
const char *cell_state_text(void);

bool cell_enter_pin(const char *pin);

/* Sends a text (UTF-8, up to CELL_TEXT_MAX bytes and SMS_PARTS_MAX parts) to number.
 * False if not ready, already sending, or the text cannot be sent. CELL_EV_SENT follows;
 * the text is saved (as failed if it did not go). */
bool cell_send(const char *number, const char *text);
/* The texts a message needs: 1 if cell_send() takes it, more for cell_send_long(), 0 if too long
 * (over CELL_LONG_MAX bytes or SMS_PIECES_MAX texts) or not valid UTF-8. */
int cell_texts_needed(const char *text);
/* A message too long for one text, sent as cell_texts_needed() texts one after another, each
 * numbered "(1/3) " (sms_piece). Each is saved as it goes; CELL_EV_SENT follows each. If one
 * fails, it and the rest are saved as failed. False as for cell_send(). */
bool cell_send_long(const char *number, const char *text);
/* Where the new-text alert finds a contact's name for a number (Address Book's address_who). */
void cell_set_names(bool (*fn)(const char *number, char *name, int cap));
bool cell_sending(void);
const char *cell_sending_to(void); /* "" if not sending */

/* Texts that arrived while Messages was closed. */
int cell_unread(void);
void cell_clear_unread(void);
/* While Messages is open: the signal is asked for every CELL_WATCH_MS. */
#define CELL_WATCH_MS 30000
void cell_watch(bool on);

/* For os/call.c: a command for the modem, sent when it is free; call_at_done() hears of it. Works
 * without a SIM too (emergency calls). */
void cell_at(const char *cmd);

/* Pure helpers (tested on their own): the AT answers' numbers. */
int cell_bars_of_csq(int rssi); /* AT+CSQ rssi 0..31, 99 -> bars 0..4, -1 */

#endif
