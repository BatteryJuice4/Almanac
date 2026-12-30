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

    /* Text input (handwriting strokes, on-screen keyboard): key.code is the character.
     * '\b' = backspace, '\n' = return, EVT_CH_TAB / EVT_CH_BACKTAB (a keyboard's Tab and
     * Shift+Tab: forms move the keyboard focus with them). ASCII for now. */
    EVT_CHAR,

    /* Posted by the UI toolkit (ctl.id = widget id). */
    EVT_CTL_SELECT,   /* button/push button/checkbox tapped; ctl.value = new state */
    EVT_CTL_REPEAT,   /* repeating control held (scroll arrows); ctl.value = step */
    EVT_LST_SELECT,   /* list row chosen; ctl.value = row */
    EVT_POPUP_SELECT, /* popup trigger's list choice; ctl.value = item */
    EVT_SCL_CHANGED,  /* scroll bar moved; ctl.value = new position */
    EVT_TBL_SELECT,   /* table cell tapped; ctl.value = row, ctl.col = column */
    EVT_FLD_CHANGED,  /* text field contents changed */
    EVT_MENU,         /* menu command chosen; ctl.id = command id */
    EVT_REDRAW,       /* theme changed: redraw the whole screen */
    EVT_USB,          /* USB host state changed; ctl.value = HAL_USB_* */
    EVT_IR,           /* infrared code received while learning; ctl.value = its length */
    EVT_WIFI,         /* Wi-Fi news; ctl.id = HAL_WIFI_EV_*, ctl.value per hal.h */
    EVT_BT,           /* Bluetooth news; ctl.id = HAL_BT_EV_*, ctl.value per hal.h */
    EVT_EXP,          /* expansion module news; ctl.id = HAL_EXP_EV_* or EXP_EV_* (os/exp.h) */
    EVT_NFC,          /* NFC news; ctl.id = HAL_NFC_EV_* (hal.h) */
    EVT_POWER,        /* power source or battery level changed; ctl.value = HAL_PWR_* flags */
    EVT_WHEEL,        /* brightness wheel moved; ctl.value = its level 0..100 (hal.h) */
    EVT_IRDA,         /* IrDA bytes arrived (hal_irda_read; os/irbeam.c) */
    EVT_NET,          /* network connection news; ctl.id = HAL_NET_EV_* | handle << 8 (hal.h) */
    EVT_MAIL,         /* Mail service news for the Mail app; ctl.id = MAIL_EV_* (os/mail.h) */
    EVT_COMMAND,      /* a command letter (command stroke + letter, Ctrl+letter): key.code */
    EVT_ROW_HOLD,     /* the pen held on a row of a UI_F_HOLD list or table: ctl.id, ctl.value
                         = row, ctl.col = column (tables) */
    EVT_ROW_MOVED,    /* a UI_S_LIST_REORDER row dragged by its grip: ctl.id, ctl.value = the
                         row it was, ctl.col = the row it should be (the app moves it) */
    EVT_NOTIFY,       /* the notification list changed (os/notify.h) */
    EVT_TBL_SORT,     /* a table's column title tapped: ctl.id, ctl.value = the column now
                         sorted by, ctl.col = 1 if from the end (descending) */
    EVT_MACRO,        /* the macro player's turn (os/macro.c); never reaches an app */
    EVT_APPNET,       /* a card app's request or connection (os/appnet.c): ctl.id = its id,
                         ctl.col = PDA_NET_*, ctl.value = status or PDA_NET_E_* */
    EVT_PART,         /* a built-in part's news, as EVT_EXP is a module's: ctl.id = the same
                         ids, ctl.value = its index (os/part.h) */
    EVT_FEATURE,      /* a feature came, went or moved: ctl.id = PDA_FEAT_*, ctl.value =
                         PDA_HERE_* (os/part.h) */
    EVT_REMINDER,     /* a card app's reminder rang (os/remind.h): ctl.id = its slot */
    EVT_AOUT,         /* sound output news (hal.h): ctl.id = HAL_AOUT_EV_*, ctl.value per hal.h;
                         os/aout.c also posts its own (AOUT_EV_*, os/aout.h) */
    EVT_QUICKNOTE,    /* the pen held still in the writing area: a quick note (os/quicknote.h) */
    EVT_FLD_LINK,     /* a [[link]] tapped in a field with marks: ctl.id, ctl.value = where its
                         name starts (ui/fieldmarks.h) */
    EVT_TOAST,        /* a short message ended (ui/toast.h): ctl.id = its id, ctl.value = 1 if
                         its action was tapped, 0 if it went unused */
    EVT_LINKNET,      /* PDA Link over Wi-Fi's news (os/linknet.h): ctl.id = LINKNET_EV_* */
    EVT_RADIO,        /* the radio changed (os/radio.h): radio_take_changes() says what */
    EVT_SPEECH,       /* text read aloud (os/speech.h): ctl.id = SPEECH_EV_*, ctl.value = a tag */
    EVT_DESCRIBE,     /* the screen reader's touch to hear asks the card app what is at pen.x,
                         pen.y (ui/say.h; pda.h revision 77's PDA_EVT_DESCRIBE) */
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
    /* A phone's keys (hal_keypad() HAL_KEYPAD_PHONE; docs/phone.md). Apps see few of them:
     * os/keypad.h turns the rest into letters, Return and the events above. */
    KEY_SOFT1, /* left soft key, named on the screen above it */
    KEY_SOFT2,
    KEY_OK, /* in the middle of the arrows */
    KEY_CALL,
    KEY_END,
    KEY_BACK, /* Back / Clear; from keypad.h: leave this screen */
    KEY_VOL_UP,
    KEY_VOL_DOWN,
    KEY_0,
    KEY_9 = KEY_0 + 9,
    KEY_STAR,
    KEY_HASH,
    KEY_LID, /* down: the phone was closed, up: opened */
    KEY_HW_COUNT, /* keys below this are physical buttons */

    /* Silkscreen soft buttons, drawn by the OS below the app area. */
    KEY_HOME = KEY_HW_COUNT, /* app launcher */
    KEY_MENU,
    KEY_CALC,
    KEY_FIND,
    KEY_COUNT,

    /* From keypad.c to the field being typed into: words on number keys (ui/wordkeys.h). */
    KEY_WORDS = 0x200,           /* + 0..9: the key */
    KEY_WORDS_HELD = 0x210,      /* + 0..9: it was held: its digit */
    KEY_WORDS_STAR = 0x220,
    KEY_WORDS_HASH,
    KEY_WORDS_BACK
} evt_key_t;

/* EVT_CHAR codes for a keyboard's Tab and Shift+Tab (2026-12-09). */
#define EVT_CH_TAB     '\t'
#define EVT_CH_BACKTAB 0x19

typedef struct {
    uint16_t type; /* evt_type_t */
    uint16_t pad; /* EVT_COOKED, or 0 */
    uint32_t time_ms; /* low 32 bits of hal_time_ms() when posted */
    union {
        struct {
            int16_t x, y;
        } pen;
        struct {
            uint16_t code; /* evt_key_t, or a character for EVT_CHAR */
        } key;
        struct {
            uint16_t id;   /* widget or menu command id */
            int16_t value; /* see the event type */
            int16_t col;   /* EVT_TBL_SELECT column */
        } ctl;
    };
} evt_t;

#define EVT_COOKED 1 /* pad: made by keypad.c, not a raw key */

#define EVT_QUEUE_LEN 64 /* must be a power of two */

void evt_init(void);

/* Returns false (and counts an overflow) if the queue is full. Interrupt-safe. */
bool evt_post(const evt_t *e);

/* Convenience wrappers; time_ms is filled in automatically. */
bool evt_post_pen(evt_type_t type, int x, int y);
bool evt_post_key(evt_type_t type, evt_key_t code);
/* Down and up as keypad.c makes them: not a phone's raw key again. */
void evt_post_key_cooked(evt_key_t code);
bool evt_post_simple(evt_type_t type);
/* The hardware buttons down now (bit 1 << key), from the KEY_DOWN / KEY_UP posted so far.
 * Kept by evt_post_key, also before evt_init (a button held while the device starts). */
unsigned evt_keys_held(void);
/* A new device (the simulator's next run): no button is held. */
void evt_keys_forget(void);
bool evt_post_ctl(evt_type_t type, unsigned id, int value);
bool evt_post_char(unsigned ch);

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
