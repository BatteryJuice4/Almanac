/*
 * people.h — the people an event or a to-do is with: links to contacts of Address Book.
 *
 * A link is the contact's stable ID (its vCard UID) and the name it had, so that it can
 * still be read, and found again by name, where that contact is not (a beamed event, a
 * calendar from a computer, a deleted contact). A list of them is one string,
 * "<uid>\t<name>\n" for each, which the two stores keep with the record:
 *   datebook.ics   CONTACT;X-ALMANAC-UID="<uid>":Ada Okafor     (RFC 5545 3.8.4.2)
 *   todo.json      "contact": {"id": "<uid>", "name": "Ada Okafor"}
 */
#ifndef PDA_APP_PEOPLE_H
#define PDA_APP_PEOPLE_H

#include <stdbool.h>

#include "os/recid.h"

#define PERSON_NAME 48
#define PERSON_TEXT (RECID_MAX + PERSON_NAME) /* one person in a list */
#define PEOPLE_MAX  4                         /* an event's */
#define PEOPLE_TEXT (PEOPLE_MAX * PERSON_TEXT + 1)

/* people.c: the list (no memory, no files). */
int people_count(const char *list);
/* Person i's ID ("" = only the name is known) and name. False past the end. */
bool people_get(const char *list, int i, char uid[RECID_MAX], char name[PERSON_NAME]);
/* Adds one at the end. False (nothing changed) if the list is full, the name is empty, or
 * the ID cannot be kept. A person already there is not added twice (true). */
bool people_add(char *list, int cap, const char *uid, const char *name);
void people_remove(char *list, int i);
/* "Ada Okafor +2", or "Nobody". */
void people_label(const char *list, char *out, int cap);

/* people_ui.c: */
/* The dialogs: choosing a person, then what to do with one (open the contact, text, write
 * mail, take off the list). Keeps at most `max` people. True if the list changed. Uses the
 * app heap while open, and needs the part of it that a database leaves free (about 200 KB):
 * an app whose database takes it all gives it up first (Date Book). */
bool people_edit(char *list, int cap, int max);
/* The contact of a link in the open address book (addr_db.h), or -1: by its ID, or by its
 * name if exactly one contact has it. */
int people_find(const char *uid, const char *name);

#endif
