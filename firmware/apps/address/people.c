/* people.c — see people.h. */
#include "apps/address/people.h"

#include <stdio.h>
#include <string.h>

#include "os/tr.h"
#include "ui/utf8.h"

int people_count(const char *list)
{
    int n = 0;
    for (const char *p = list; (p = strchr(p, '\n')) != NULL; p++) {
        n++;
    }
    return n;
}

/* The start of person i, or NULL. */
static const char *at(const char *list, int i)
{
    while (i-- > 0 && list) {
        list = strchr(list, '\n');
        list = list ? list + 1 : NULL;
    }
    return list && strchr(list, '\n') ? list : NULL;
}

bool people_get(const char *list, int i, char uid[RECID_MAX], char name[PERSON_NAME])
{
    const char *p = i >= 0 ? at(list, i) : NULL;
    const char *tab = p ? strchr(p, '\t') : NULL;
    if (!tab) {
        uid[0] = name[0] = '\0';
        return false;
    }
    snprintf(uid, RECID_MAX, "%.*s", (int)(tab - p), p);
    snprintf(name, PERSON_NAME, "%.*s", (int)strcspn(tab + 1, "\n"), tab + 1);
    return true;
}

bool people_add(char *list, int cap, const char *uid, const char *name)
{
    char clean[PERSON_NAME], u[RECID_MAX], n[PERSON_NAME];
    int k = 0;
    size_t len = strlen(name);
    int fits = len < sizeof(clean) ? (int)len : utf8_clip(name, (int)sizeof(clean) - 1);
    for (int i = 0; i < fits; i++) {
        clean[k++] = (unsigned char)name[i] < ' ' ? ' ' : name[i];
    }
    while (k > 0 && clean[k - 1] == ' ') {
        k--;
    }
    clean[k] = '\0';
    const char *s = clean + strspn(clean, " ");
    if (!*s || strlen(uid) >= RECID_MAX || strpbrk(uid, "\"\t\n\r")) {
        return false;
    }
    for (int i = 0; people_get(list, i, u, n); i++) {
        if (uid[0] ? !strcmp(u, uid) : !u[0] && !strcmp(n, s)) {
            return true;
        }
    }
    size_t have = strlen(list);
    if (have + strlen(uid) + strlen(s) + 3 > (size_t)cap) {
        return false;
    }
    snprintf(list + have, (size_t)cap - have, "%s\t%s\n", uid, s);
    return true;
}

void people_remove(char *list, int i)
{
    char *p = list + (at(list, i) ? at(list, i) - list : (long)strlen(list));
    char *e = strchr(p, '\n');
    if (e) {
        memmove(p, e + 1, strlen(e + 1) + 1);
    }
}

void people_label(const char *list, char *out, int cap)
{
    char uid[RECID_MAX], name[PERSON_NAME];
    int n = people_count(list);
    if (!people_get(list, 0, uid, name)) {
        snprintf(out, (size_t)cap, "%s", tr("Nobody"));
        return;
    }
    int fits = strlen(name) > 24 ? utf8_clip(name, 22) : (int)strlen(name);
    const char *dots = name[fits] ? "..." : "";
    if (n > 1) {
        snprintf(out, (size_t)cap, "%.*s%s +%d", fits, name, dots, n - 1);
    } else {
        snprintf(out, (size_t)cap, "%.*s%s", fits, name, dots);
    }
}
