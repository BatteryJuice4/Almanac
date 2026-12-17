/*
 * applog.h — card apps' logs and crash reports on the card (pda.h revision 48).
 *
 * What a card app logs (pda_log, Lua pda.log) is kept in a ring and added to
 * PDA/logs/<id>.log when the app stops (over APPLOG_FILE_MAX, the file becomes <id>.old.log
 * and a new one starts). When an app is stopped by an error (a Lua error and its traceback,
 * a native app that cannot start, a Rust panic through pda_crash_report), the report goes to
 * PDA/logs/<id>.crash.txt at once: the app, its version, the time, the system's revision,
 * the reason and the last lines of its log. The app may read it once, at its next start
 * (pda_last_crash: the file is then renamed <id>.crash.old.txt). Almanac Desktop and Studio
 * read the same files. Plain text, UTF-8.
 */
#ifndef PDA_OS_APPLOG_H
#define PDA_OS_APPLOG_H

#include "os/fs.h"

#define APPLOG_DIR      FS_CARD_DIR "/logs"
#define APPLOG_RING     2048        /* bytes of log kept in memory while an app runs */
#define APPLOG_FILE_MAX (32 * 1024) /* a log file's size before it is rotated */
#define APPLOG_TAIL     1024        /* bytes of the log in a crash report, at most */

/* The runtime (pda_rt_begin / pda_rt_end): a card app starts and stops. */
void applog_begin(const char *id, const char *version);
void applog_end(void);

/* A line the running card app logged (no newline needed). */
void applog_line(const char *msg);

/* The running card app was stopped by an error: writes its crash report now (the device
 * may restart next). `reason` may run over several lines (a traceback). */
void applog_crash(const char *reason);

#endif /* PDA_OS_APPLOG_H */
