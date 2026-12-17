/*
 * rp2350.h — between the RP2350 port's own files. Everything else uses hal/port.h.
 */
#ifndef PDA_RP2350_H
#define PDA_RP2350_H

#include <stdbool.h>
#include <stdint.h>

/* port.c: from main(), on core 0, before anything else. i2c.c: its lock. */
void rp2350_port_init(void);
void i2c_lock_init(void);

/* pstate.c */
/* fwslot.c: the other firmware slot's address for a flash-update start; 0: none */
uint32_t fwslot_start_address(void);
void pstate_init(void);
/* Logs whether this start was a wake from Pstate and if retained SRAM survived. */
void pstate_report(void);
/* The console's `sleep <ms>`: Pstate for `ms`, then a restart. Returns only on failure. */
int pstate_sleep_ms(uint32_t ms);
void pstate_status(void); /* for `status` */

/* usb.c: the USB device (serial console + mass storage) and its task. */
void usb_start(void);

/* radio_wifi.c: creates the radio's task (the radio stays off). */
void wifi_pico_start(void);
/* radio_net.c: Wi-Fi is going off, so every connection ends. */
void net_pico_wifi_down(void);

/* main.c */
extern volatile uint32_t g_core_heartbeat[2];

#endif /* PDA_RP2350_H */
