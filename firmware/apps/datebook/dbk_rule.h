/*
 * dbk_rule.h — general iCalendar repeat rules (RFC 5545 RRULE), for rules the Date Book's
 * own editor cannot make: BYDAY with several days or ordinals, BYMONTHDAY/BYMONTH lists,
 * BYYEARDAY, BYWEEKNO, BYSETPOS, WKST, and HOURLY/MINUTELY/SECONDLY.
 *
 * The device works in whole days: an event shows on each day that has an occurrence,
 * at DTSTART's time. BYHOUR, BYMINUTE and BYSECOND are accepted but do not add more
 * times in a day. UNTIL and COUNT are left to the caller (dbk_db.c), which knows the
 * event's time zone.
 */
#ifndef PDA_APP_DBK_RULE_H
#define PDA_APP_DBK_RULE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    DBK_R_SECONDLY,
    DBK_R_MINUTELY,
    DBK_R_HOURLY,
    DBK_R_DAILY,
    DBK_R_WEEKLY,
    DBK_R_MONTHLY,
    DBK_R_YEARLY
};

#define DBK_RULE_LIST 8 /* entries per BYxxx list with numbers */

typedef struct {
    uint8_t freq; /* DBK_R_* */
    uint8_t wkst; /* 0 = Sunday; default Monday */
    uint16_t interval;
    uint16_t bymonth; /* bit m, 1..12 */
    uint8_t wdays;    /* BYDAY without an ordinal: bit per weekday */
    uint8_t n_nth, n_yd, n_wn, n_sp;
    uint32_t mday_pos, mday_neg; /* BYMONTHDAY: bit d for d / -d (1..31) */
    struct {
        int8_t n;
        uint8_t wd;
    } nth[DBK_RULE_LIST];      /* BYDAY with an ordinal: "2TU", "-1FR" */
    int16_t yd[DBK_RULE_LIST]; /* BYYEARDAY */
    int8_t wn[DBK_RULE_LIST];  /* BYWEEKNO */
    int16_t sp[DBK_RULE_LIST]; /* BYSETPOS */
    int32_t count;             /* COUNT, 0 = none */
} dbk_rule_t;

/*
 * Parses an RRULE value. `until` gets the UNTIL value ("" if none) for the caller to
 * read in the event's zone. False if the rule is malformed or uses a list longer than
 * DBK_RULE_LIST.
 */
bool dbk_rule_parse(const char *rrule, dbk_rule_t *r, char *until, int until_cap);

/*
 * Whether the rule has an occurrence on `day`, for an event starting `start` days
 * (dt_days_from_civil) at `start_min` minutes (or < 0 for untimed). DTSTART itself is
 * not special here, and UNTIL/COUNT are not applied.
 */
bool dbk_rule_on(const dbk_rule_t *r, int32_t start, int start_min, int32_t day);

/* First day in [from, last] with an occurrence, or INT32_MIN. Skips periods the
 * INTERVAL leaves out, so long spans are cheap. */
int32_t dbk_rule_next(const dbk_rule_t *r, int32_t start, int start_min, int32_t from,
                      int32_t last);

/* Short description for the event form: "Custom: monthly", ... */
void dbk_rule_describe(const dbk_rule_t *r, char *out, int cap);

#endif /* PDA_APP_DBK_RULE_H */
