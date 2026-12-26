/*
 * port_fake.h — hal/port.h on a PC, with a simulated board: pins, an I2C bus with chips on
 * it, an SD card, a serial port, flash in memory. So the parts (firmware/drivers/) and the
 * common code (firmware/port/common/) run in a test just as they do on a device.
 */
#ifndef PDA_PORT_FAKE_H
#define PDA_PORT_FAKE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What something outside does to a pin: it wins over the pin's own pull. */
typedef enum { FAKE_OPEN, FAKE_LOW, FAKE_HIGH } fake_drive_t;
void fake_pin_drive(int pin, fake_drive_t d);
bool fake_pin_is(int pin); /* its level now */
bool fake_pin_is_output(int pin);

/* The chips on the board. */
void fake_pen(bool down, int x, int y); /* the touch panel's raw readings, 0-4095 */
void fake_rtc_time(int hour, int min, int sec);
uint8_t fake_rtc_reg(int reg);
void fake_key(uint8_t event); /* into the TCA8418's queue: key number, +0x80 pressed */
void fake_tca_input(int pin, bool high);
bool fake_tca_output(int pin);
void fake_adc(int pin, int mv);

void fake_uart_rx(int unit, const char *s); /* bytes arrive */
size_t fake_uart_tx(int unit, char *out, size_t cap); /* what was sent since */

/* A test's own chips: what is written to an SPI block other than the card's, and one more
 * address on the I2C bus. */
extern void (*g_fake_spi)(int unit, const uint8_t *tx, size_t n);
extern int (*g_fake_i2c)(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx);
extern uint8_t g_fake_i2c_addr;

extern unsigned g_fake_pwm_duty;
extern const char *g_fake_wake_note; /* port_wake_note()'s line; NULL: a cold start */
extern unsigned g_fake_sout_bytes;
/* The last frame the display's bus sent while SCS was high. Sending takes g_fake_sout_us
 * a piece, in the background as on a device. */
extern uint8_t g_fake_sout[32768];
extern size_t g_fake_sout_n;
extern unsigned g_fake_sout_us;
extern int g_fake_off_calls, g_fake_off_lines, g_fake_off_pins[8];

void fake_type(const char *s); /* at the console */

void fake_card_format(void); /* a card bought formatted (before the start) */
void fake_board_start(void);

/* I2S out: plays `halves` halves of the ring (calling the part's callback for each); how many
 * it played (0 while closed). */
int fake_i2s_run(int halves);
extern uint32_t g_fake_i2s_rate;
extern uint64_t g_fake_i2s_sum;

#endif
