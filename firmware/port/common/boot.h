/*
 * boot.h — what a port's main() calls (docs/porting.md): first its own chip set-up, then
 * boot_start(), then the kernel's scheduler.
 */
#ifndef PDA_BOOT_H
#define PDA_BOOT_H

#include "port.h"

/* The OS's task and the console's. After the port's own set-up: locks, signals and tasks
 * can be made (port_sem_new, port_task). */
void boot_start(void);

/* Inside boot_start(). */
void hal_common_init(void);
void console_start(void);
/* Given once the OS has started (its files mounted): the console then looks for a bring-up
 * run on the card (bringup.h). Made in boot_start(). */
extern port_sem_t g_boot_os_up;

#endif
