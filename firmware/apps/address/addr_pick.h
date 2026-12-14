/*
 * addr_pick.h — choosing a person from Address Book in another app (Messages' New, Mail's
 * Lookup): a list with a search line, so everybody can be reached however big the book is.
 * Private contacts are never offered.
 */
#ifndef PDA_APP_ADDR_PICK_H
#define PDA_APP_ADDR_PICK_H

typedef enum {
    ADDR_PICK_PHONE,
    ADDR_PICK_EMAIL,
    ADDR_PICK_PERSON, /* anybody: value is the contact's stable ID (people.h) */
} addr_pick_t;

#define ADDR_PICK_CANCEL (-1) /* also when the app is being stopped */
#define ADDR_PICK_NONE   (-2) /* nobody has one (or no address book): nothing was shown */
#define ADDR_PICK_OTHER  (-3) /* the `other` button; value = what was typed */

/* 0: value (cap bytes) is the phone or e-mail as written in Address Book, name (ncap bytes)
 * "First Last". Uses the app heap while it is open, and gives it back. */
int addr_pick(const char *title, addr_pick_t what, const char *other, char *name, int ncap,
              char *value, int cap);

#endif
