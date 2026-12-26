/*
 * bringup.h — the bring-up kit's device half (docs/bringup.md): the console's `bringup`.
 * It goes through the device's parts one at a time, then holds the device in one power
 * state after another for a set time, so the current can be measured in each, and says all
 * of it in lines a program can read. tools/bringup.py drives it over USB serial, reads a
 * Power Profiler Kit II (or asks for its reading) during each state, and writes the report
 * and docs/power-log.md's rows.
 *
 * The lines, one per thing found (fields split by '|'):
 *   @bringup 1|<device>|<chip>|<big memory MB>     first
 *   @part <name>|<present, MISSING...>|<note>      each part of the device's table
 *   @check <what>|<ok, -, FAILED>|<detail>         the port check (os/portcheck.h)
 *   @test <what>|<ok, -, FAILED>|<detail>          what it does to the parts itself
 *   @state <id>|<seconds>|<what the device is doing>
 *   @state-end <id>                                after each state but the last sleep
 *   @done <ok>|<absent>|<failed>                   last (not after a Pstate sleep: it reboots)
 * A card run's log (bringup_from_card) has each line after its time in ms since the start, and
 *   @card 1|<what>|<seconds>|<sleep>|<countdown s>  first
 *   @woke                                          after a Pstate, the next start's line on it
 * "-" is a part this device doesn't have. Everything else it prints is for people.
 */
#ifndef PDA_BRINGUP_H
#define PDA_BRINGUP_H

#include <stdbool.h>

typedef enum {
    BRINGUP_PARTS = 1, /* parts, the port check and the tests */
    BRINGUP_POWER = 2, /* the power states */
    BRINGUP_ALL = 3,
} bringup_what_t;

/* Prints the lines with printf. `hold_s`: seconds in each power state (0: hardly any, for
 * tests); `sleep`: end with Pstate (the board restarts after it, and USB goes away). */
void bringup_run(bringup_what_t what, int hold_s, bool sleep);

/*
 * The same without USB (docs/bringup.md, "No USB at all"): at the start, if the card has
 * PDA/bringup/run.txt (one line, as the console's arguments: "power 20 sleep", and
 * "wait=45" for a longer countdown than 30 s), it is renamed run.done (so it runs once), a
 * beep says "unplug USB now", another after the countdown, then the run, with every line in
 * PDA/bringup/log.txt after its time since the start. A run that ends in Pstate leaves
 * sleep.pending; the next start adds how the sleep went. false: nothing to run.
 */
bool bringup_from_card(void);

#endif
