/*
 * bday.h — birthdays: how a contact's is written, read and typed, and the list of all of
 * them for Date Book and pda_agenda().
 *
 * A contact keeps it as ADDR_BDAY: "1990-05-21", or "--05-21" without a year; in the file
 * it is the vCard's BDAY. Text no one can read as a date ("spring") is kept as it is.
 */
#ifndef PDA_APP_BDAY_H
#define PDA_APP_BDAY_H

#include <stdbool.h>
#include <stdint.h>

/* Reads "1990-05-21", "19900521", "--05-21", "--0521", each also with a time after it.
 * *y = 0 without a year. */
bool bday_parse(const char *s, int *y, int *m, int *d);
/* Reads what people type: "5/21/1990", "5/21/90", "5/21", or the above. `year` (now)
 * decides the century of "90". */
bool bday_typed(const char *s, int year, int *y, int *m, int *d);
/* ADDR_BDAY's text. */
void bday_format(int y, int m, int d, char *out, int cap);
/* "5/21/1990", "5/21"; text that is no date as it is. */
void bday_show(const char *bday, char *out, int cap);

#define BDAY_NAME 48
#define BDAY_MAX  2000 /* birthdays in the list */

typedef struct {
    int32_t rec; /* the contact (addr_db.h) */
    int16_t y;   /* 0 = not known */
    int8_t m, d;
    bool priv;
    char name[BDAY_NAME]; /* "Ada Okafor" */
} bday_t;

/* Reads every contact's birthday from the address book's index onto the app heap, in order
 * of the year. Call before an app's database takes the rest of the heap. Returns how many. */
int bday_load(const bday_t **list);
/* The first one on this day, from index `from`, or -1. February 29 is on the 28th in other
 * years. */
int bday_on(const bday_t *list, int n, int32_t day, int from);
/* "Ada Okafor turns 36", "Ada Okafor's birthday". */
void bday_title(const bday_t *b, int32_t day, char *out, int cap);

#endif
