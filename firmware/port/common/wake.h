/* wake.h — the lines that wake the device, as its parts gave them (drivers/drv.h). */
#ifndef PDA_WAKE_H
#define PDA_WAKE_H

#include <stdbool.h>

#define WAKE_MAX  12
#define OFF_HOOKS 8

typedef struct {
    int pin;
    bool high, clock;
    bool (*now)(void);
} wake_line_t;

int wake_lines(const wake_line_t **out);

#endif
