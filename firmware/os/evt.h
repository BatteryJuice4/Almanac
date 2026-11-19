/*
 * evt.h — the single system event queue.
 *
 * Producers (interrupt handlers, drivers, the simulator) call evt_post(). The UI loop calls
 * evt_get(), which idles via hal_wait_for_event() when the queue is empty. Fixed-size ring,
 * no dynamic allocation, safe to post from interrupts.
 */
#ifndef PDA_OS_EVT_H
#define PDA_OS_EVT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    EVT_NIL = 0,  /* timeout with nothing to do */
    EVT_PEN_DOWN, /* pen.x / pen.y in screen pixels (0..239, 0..399) */
    EVT_PEN_MOVE,
    EVT_PEN_UP,
    EVT_KEY_DOWN, /* key.code is an evt_key_t */
    EVT_KEY_UP,
    EVT_APP_STOP, /* current app must save state and return */
    EVT_COUNT
} evt_type_t;

/*
 * Hardware buttons. Rev 0 has 9 buttons on the TCA8418.
 * PROVISIONAL: final button set and names are decided with the enclosure design.
 */
typedef enum {
    KEY_NONE = 0,
    KEY_POWER,
    KEY_APP1, /* Date Book */
    KEY_APP2, /* Address Book */
    KEY_APP3, /* To Do List */
    KEY_APP4, /* Memo Pad */
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_COUNT
} evt_key_t;

typedef struct {
    uint16_t type; /* evt_type_t */
    uint16_t pad;
    uint32_t time_ms; /* low 32 bits of hal_time_ms() when posted */
    union {
        struct {
            int16_t x, y;
        } pen;
        struct {
            uint16_t code; /* evt_key_t */
        } key;
    };
} evt_t;

#define EVT_QUEUE_LEN 64 /* must be a power of two */

void evt_init(void);

/* Returns false (and counts an overflow) if the queue is full. Interrupt-safe. */
bool evt_post(const evt_t *e);

/* Convenience wrappers; time_ms is filled in automatically. */
bool evt_post_pen(evt_type_t type, int x, int y);
bool evt_post_key(evt_type_t type, evt_key_t code);
bool evt_post_simple(evt_type_t type);

/* Non-blocking: returns false if empty. */
bool evt_poll(evt_t *out);

/*
 * Blocking: waits up to timeout_ms (< 0 = forever). On timeout returns an EVT_NIL event.
 */
void evt_get(evt_t *out, int32_t timeout_ms);

unsigned evt_pending(void);
unsigned evt_overflows(void);

const char *evt_type_name(evt_type_t t);
const char *evt_key_name(evt_key_t k);
/* Returns KEY_NONE if the name is unknown. Case-insensitive. */
evt_key_t evt_key_from_name(const char *name);

#endif /* PDA_OS_EVT_H */
