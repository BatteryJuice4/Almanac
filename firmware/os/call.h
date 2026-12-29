/*
 * call.h — voice calls on a phone's modem (docs/phone.md "Calls", docs/cellular.md). os/cell.c owns
 * the modem and its AT commands; this is the call itself: ringing, answering, hanging up, tones,
 * mute, the speakerphone, voicemail, and the list of calls (CALL_LOG).
 *
 * The voice goes between the modem's own codec and the phone's earpiece, speaker and microphone: no
 * sound passes through the processor. So calls need a device whose modem is wired that way: a phone
 * (call_can()), not a cellular module on a handheld.
 *
 * One call at a time. Somebody else who rings meanwhile hears it ring, and is a missed call in the
 * list (or rings here once the first call ends).
 *
 * An incoming call rings and opens the call screen (apps/calls/call_screen.c) over whatever is
 * showing. Opening the lid answers it; closing the lid hangs up (user, 2026-12-19).
 */
#ifndef PDA_OS_CALL_H
#define PDA_OS_CALL_H

#include <stdbool.h>
#include <stdint.h>

#include "os/sms_pdu.h"

#define CALL_DIR      "/sd/PDA/calls"
#define CALL_LOG      CALL_DIR "/calls.jsonl"
#define CALL_LOG_MAX  (64 * 1024) /* bytes; longer: the older half goes */
#define CALL_NAME_MAX 40
#define CALL_VOL_MAX  5 /* AT+CLVL */

typedef enum {
    CALL_NONE,
    CALL_DIALING,  /* the number is on its way to the network */
    CALL_ALERTING, /* it rings at the other end */
    CALL_INCOMING, /* it rings here */
    CALL_ACTIVE,
    CALL_ENDED, /* over: the screen says why for CALL_ENDED_MS */
} call_state_t;

#define CALL_ENDED_MS 1500

void call_init(void); /* at start, before cell_init() */

bool call_can(void); /* this device can make calls */
call_state_t call_state(void);
bool call_busy(void);    /* dialling, ringing or talking */
bool call_ringing(void); /* somebody is calling */
const char *call_number(void);
const char *call_who(void); /* the name in Address Book, else the number, else "Unknown number" */
const char *call_status(void); /* "Calling...", "1:05", "Busy": for the screen */
int call_secs(void);
const char *call_waiting(void); /* somebody else ringing meanwhile, or NULL */
int call_volume(void);          /* 0..CALL_VOL_MAX: the volume keys during a call */
void call_set_volume(int level); /* saved, and the modem told during a call (os/volume.h) */

/* NULL: it is dialling. Otherwise why not, in English (tr() it). Emergency numbers are dialled
 * without a SIM or its PIN, and turn Cellular on. */
const char *call_dial(const char *number);
bool call_is_emergency(const char *number);
void call_answer(void);
void call_hangup(void);  /* ends it, stops dialling, or turns the caller down */
void call_silence(void); /* it goes on ringing for the caller only */
void call_tone(char c);  /* 0-9 * # during a call */
bool call_speaker(void);
void call_set_speaker(bool on);
bool call_muted(void);
void call_set_muted(bool on);

/* Voicemail is the network's: it says how many wait, and they are heard by calling it. */
int call_vm_waiting(void);
void call_vm_number(char *out, int cap); /* the user's setting, else the SIM's; "" if neither */
void call_set_vm_number(const char *number);

/* ---- The list of calls: one JSON line each in CALL_LOG ---- */
enum { CALL_K_OUT, CALL_K_IN, CALL_K_MISSED, CALL_K_DECLINED };
typedef struct {
    char num[SMS_NUM_MAX]; /* "" = withheld */
    char name[CALL_NAME_MAX];
    int64_t time; /* UTC */
    int32_t secs; /* talked; 0 = not answered */
    uint8_t kind; /* CALL_K_* */
} call_rec_t;
int call_log_read(call_rec_t *out, int cap); /* the newest first */
void call_log_remove(const call_rec_t *r);   /* NULL: all of them */
uint32_t call_log_version(void);             /* changes when the list does */

/* ---- For the apps ---- */
/* The call screen: runs until the call is over, or is put away (true: put away). */
void call_set_screen(bool (*fn)(void));
/* The name of a number's owner; false if not known. */
void call_set_names(bool (*fn)(const char *number, char *name, int cap));
/* The app in front says which number the Call key means now (a contact, a conversation). Forgotten
 * when the app stops. False: there is none (the key opens Calls); true with "": it was dealt with. */
void call_set_here(bool (*fn)(char *number, int cap));

/* ---- For the OS ---- */
bool call_key(uint16_t code); /* Call and the volume keys: true if a call used it */
void call_lid(bool closed);
void call_tick(void);
int32_t call_wait_ms(void); /* -1: nothing due */
void call_show(void);       /* opens the call screen if it is wanted */

/* ---- From os/cell.c ---- */
bool call_line(const char *line); /* a line from the modem about a call */
void call_at_done(const char *cmd, bool ok);
void call_modem_gone(void); /* it was turned off, taken out, or started again */
void call_voicemail(int count);
void call_sim_vm_number(const char *number);

#endif /* PDA_OS_CALL_H */
