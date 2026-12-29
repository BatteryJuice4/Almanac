/*
 * addr_who.c — whose number is it? Read straight from contacts.vcf a line at a time, with no
 * database and no memory, because the question comes while any app is running (a call: os/call.h).
 * A private contact's number stays a number, as in Messages.
 */
#include "apps/address/address.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "os/alertsnd.h"
#include "os/sms_pdu.h"
#include "os/vtext.h"

bool address_who(const char *number, char *name, int cap)
{
    char line[256], fn[96], org[96], v[64];
    vt_reader_t r;
    bool found = false, match = false, open = true;
    name[0] = '\0';
    if (!number[0] || vt_open(&r, ADDR_FILE, line, sizeof(line)) < 0) {
        return false;
    }
    fn[0] = org[0] = '\0';
    while (!found && vt_next(&r)) {
        if (r.bad || r.truncated) {
            continue;
        }
        const char *dot = strrchr(r.name, '.'), *n = dot ? dot + 1 : r.name; /* "ITEM1.TEL" */
        if (vt_is_begin(&r, "VCARD")) {
            fn[0] = org[0] = '\0';
            match = false;
            open = true;
        } else if (vt_is_end(&r, "VCARD")) {
            found = match && open && (fn[0] || org[0]);
        } else if (!strcmp(n, "CLASS")) {
            open = !strcmp(r.value, "PUBLIC");
        } else if (!strcmp(n, "FN")) {
            vt_unescape(r.value, fn, sizeof(fn));
        } else if (!strcmp(n, "N") && !fn[0]) { /* until FN says it better */
            char last[40], first[40];
            vt_component(r.value, 0, last, sizeof(last));
            vt_component(r.value, 1, first, sizeof(first));
            snprintf(fn, sizeof(fn), "%s%s%s", first, first[0] && last[0] ? " " : "", last);
        } else if (!strcmp(n, "ORG")) {
            vt_component(r.value, 0, org, sizeof(org));
        } else if (!strcmp(n, "TEL") && !match) {
            char clean[SMS_NUM_MAX];
            if (vt_unescape(!strncmp(r.value, "tel:", 4) ? r.value + 4 : r.value, v, sizeof(v)) > 0) {
                sms_number_clean(v, clean, sizeof(clean));
                match = clean[0] && sms_number_same(clean, number);
            }
        }
    }
    vt_close(&r);
    if (found) {
        snprintf(name, (size_t)cap, "%.*s", cap - 1, fn[0] ? fn : org);
        int n = (int)strlen(name);
        if (n == cap - 1) { /* cut at a whole character */
            while (n > 0 && ((unsigned char)name[n - 1] & 0xC0) == 0x80) {
                n--;
            }
            if (n > 0 && ((unsigned char)name[n - 1] & 0x80)) {
                n--;
            }
            name[n] = '\0';
        }
    }
    return found;
}

bool address_tones(const char *number, char *ring, char *text, int cap)
{
    char line[256], v[64], r1[ALERTSND_SPEC], t1[ALERTSND_SPEC];
    vt_reader_t r;
    bool found = false, match = false;
    ring[0] = text[0] = '\0';
    if (!number[0] || vt_open(&r, ADDR_FILE, line, sizeof(line)) < 0) {
        return false;
    }
    r1[0] = t1[0] = '\0';
    while (!found && vt_next(&r)) {
        if (r.bad || r.truncated) {
            continue;
        }
        const char *dot = strrchr(r.name, '.'), *n = dot ? dot + 1 : r.name;
        if (vt_is_begin(&r, "VCARD")) {
            r1[0] = t1[0] = '\0';
            match = false;
        } else if (vt_is_end(&r, "VCARD")) {
            found = match;
        } else if (!strcmp(n, "X-ALMANAC-RINGTONE")) {
            vt_unescape(r.value, r1, sizeof(r1));
        } else if (!strcmp(n, "X-ALMANAC-TEXTTONE")) {
            vt_unescape(r.value, t1, sizeof(t1));
        } else if (!strcmp(n, "TEL") && !match) {
            char clean[SMS_NUM_MAX];
            if (vt_unescape(!strncmp(r.value, "tel:", 4) ? r.value + 4 : r.value, v, sizeof(v)) > 0) {
                sms_number_clean(v, clean, sizeof(clean));
                match = clean[0] && sms_number_same(clean, number);
            }
        }
    }
    vt_close(&r);
    if (found) {
        snprintf(ring, (size_t)cap, "%s", r1);
        snprintf(text, (size_t)cap, "%s", t1);
    }
    return found;
}
