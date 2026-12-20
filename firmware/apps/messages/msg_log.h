/*
 * msg_log.h — the texts' log, CELL_LOG (docs/cellular.md): reading a line, and taking texts out
 * of it into the trash and back (apps/trash), which needs the whole file written again.
 */
#ifndef PDA_APP_MSG_LOG_H
#define PDA_APP_MSG_LOG_H

#include <stdbool.h>
#include <stdint.h>

#include "os/sms_pdu.h"

#define MSG_LOG_LINE (2048 * 2 + 160) /* the longest line read */

typedef struct {
    char num[SMS_NUM_MAX];
    int64_t time;
    bool out, failed, unread;
    char *text; /* the caller's buffer, or NULL */
    int cap;
} msg_line_t;

/* One log line: {"num":..,"time":..,["unread":true,]["out":true,]["failed":true,]"text":..} */
bool msg_log_parse(const char *l, int len, msg_line_t *o);

/* Takes the conversation with `num` out of the log (at == MSG_LOG_ALL), or the one text whose line
 * starts at `at`, into a file of the trash (TRASH_TEXTS; trash_last_path()) unless !trash. `line`
 * holds MSG_LOG_LINE bytes. Returns how many texts went, or < 0 (the log is then as it was). */
#define MSG_LOG_ALL UINT32_MAX
int msg_log_remove(const char *num, uint32_t at, bool trash, char *line);

/* Puts the texts of a file (as msg_log_remove wrote it) back into the log, each in its place by
 * time. `a` and `b` hold MSG_LOG_LINE bytes each. Returns 0 or < 0. */
int msg_log_merge(const char *path, char *a, char *b);

#endif
