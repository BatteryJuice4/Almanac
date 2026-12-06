/*
 * main.c — the keyboard sled's firmware on a WCH CH32V003 (docs/keyboard.md), built
 * with ch32fun (MIT, github.com/cnlohr/ch32fun; see the Makefile). Everything the sled
 * decides is in ../src/sled.c and ../src/keymap.c (tested on the PC by
 * tests/unit/test_kbd.c and run by the simulator); this file is only the pins, the UART,
 * the clock and sleeping.
 *
 * UNTESTED ON HARDWARE. It compiles without warnings with xPack GCC 15.2.0 (riscv-none-elf) and
 * ch32fun 544a62e (2026-12-06) (4,100 B flash, 288 B RAM), and the vector table holds
 * SysTick_Handler (12) and USART1_IRQHandler (32). The pins, the EXTI port codes and the standby
 * sequence (as in ch32fun's standby_btn example) are still to check on a chip.
 *
 * Pins (TSSOP-20 / QFN-20; all 16 free GPIOs, PD1 stays SWIO for programming):
 *   COL0..7  PA1 PA2 PD0 PD2 PD3 PD4 PC6 PC7  outputs: the column being read is low,
 *                                             the others high-Z (open drain)
 *   ROW0..4  PC0 PC1 PC2 PC3 PC4              inputs, pull-up; EXTI lines 0..4 wake it
 *   INT      PC5                              open drain, low for INT_PULSE_US to wake
 *                                             the PDA (the PDA has the pull-up)
 *   TX / RX  PD5 / PD6                        USART1, 115200 8N1; RX on EXTI line 6
 *   CAPS LED PD7                              only if the option bytes make NRST a GPIO
 *                                             (SLED_CAPS_LED=1); else no light
 * Switches with diodes, anode at the row: a pressed key pulls its row low while its
 * column is low.
 *
 * Power: while the PDA is awake the core runs at 24 MHz (HSI, no PLL) and sleeps (WFI)
 * between 1 ms ticks, scanning every SCAN_MS. After KBD_SLEEP, once no key is held and
 * nothing is waiting to be sent, it drives every column low and enters standby: a key
 * (a row going low) or the PDA's first byte (RX going low) wakes it.
 */
#include "ch32fun.h"

#include <stdint.h>

#include "../src/keymap.h"
#include "../src/sled.h"

#ifndef SLED_CAPS_LED
#define SLED_CAPS_LED 0
#endif

#define BAUD         115200
#define SCAN_MS      5   /* a matrix scan this often while awake */
#define DEBOUNCE     2   /* scans a change must last (10 ms) */
#define INT_PULSE_US 200 /* long enough for the PDA's edge interrupt */
#define SETTLE_US    3   /* after driving a column, before reading the rows */

static const uint32_t s_cols[KEYMAP_COLS] = {PA1, PA2, PD0, PD2, PD3, PD4, PC6, PC7};
static const uint32_t s_rows[KEYMAP_ROWS] = {PC0, PC1, PC2, PC3, PC4};
#define PIN_INT PC5
#define PIN_TX  PD5
#define PIN_RX  PD6
#define PIN_LED PD7

static sled_t s_sled;
static volatile uint32_t s_ms;

/* ---- Time ---------------------------------------------------------------------------- */

void SysTick_Handler(void) __attribute__((interrupt));
void SysTick_Handler(void)
{
    SysTick->CMP += FUNCONF_SYSTEM_CORE_CLOCK / 1000;
    SysTick->SR = 0;
    s_ms++;
}

static void tick_start(void)
{
    SysTick->CTLR = 0;
    SysTick->CMP = FUNCONF_SYSTEM_CORE_CLOCK / 1000 - 1;
    SysTick->CNT = 0;
    SysTick->CTLR = SYSTICK_CTLR_STE | SYSTICK_CTLR_STIE | SYSTICK_CTLR_STCLK;
    NVIC_EnableIRQ(SysTick_IRQn);
}

/* ---- UART ---------------------------------------------------------------------------- */

#define RXBUF 64
static volatile uint8_t s_rx[RXBUF];
static volatile uint8_t s_rx_head, s_rx_tail;

void USART1_IRQHandler(void) __attribute__((interrupt));
void USART1_IRQHandler(void)
{
    if (USART1->STATR & USART_STATR_RXNE) {
        uint8_t b = (uint8_t)USART1->DATAR;
        uint8_t next = (uint8_t)((s_rx_head + 1) % RXBUF);
        if (next != s_rx_tail) { /* full: the byte is lost (the PDA's frames are short) */
            s_rx[s_rx_head] = b;
            s_rx_head = next;
        }
    }
}

static void uart_start(void)
{
    RCC->APB2PCENR |= RCC_APB2Periph_USART1;
    funPinMode(PIN_TX, GPIO_CFGLR_OUT_10Mhz_AF_PP);
    funPinMode(PIN_RX, GPIO_CNF_IN_PUPD);
    funDigitalWrite(PIN_RX, FUN_HIGH); /* pull-up: an unpowered or idle line reads high */
    USART1->BRR = (FUNCONF_SYSTEM_CORE_CLOCK + BAUD / 2) / BAUD;
    USART1->CTLR1 = USART_CTLR1_TE | USART_CTLR1_RE | USART_CTLR1_RXNEIE | USART_CTLR1_UE;
    NVIC_EnableIRQ(USART1_IRQn);
}

static void hw_send(void *ctx, const uint8_t *data, int len)
{
    (void)ctx;
    for (int i = 0; i < len; i++) {
        while (!(USART1->STATR & USART_STATR_TXE)) {
        }
        USART1->DATAR = data[i];
    }
}

static void uart_drain(void)
{
    while (!(USART1->STATR & USART_STATR_TC)) {
    }
}

/* ---- INT and the light --------------------------------------------------------------- */

static void hw_wake(void *ctx)
{
    (void)ctx;
    funDigitalWrite(PIN_INT, FUN_LOW);
    Delay_Us(INT_PULSE_US);
    funDigitalWrite(PIN_INT, FUN_HIGH); /* released: open drain */
}

static void hw_leds(void *ctx, uint8_t bits)
{
    (void)ctx;
#if SLED_CAPS_LED
    funDigitalWrite(PIN_LED, (bits & KBD_LED_CAPS) ? FUN_HIGH : FUN_LOW);
#else
    (void)bits;
#endif
}

/* ---- The matrix ---------------------------------------------------------------------- */

static void matrix_start(void)
{
    for (int c = 0; c < KEYMAP_COLS; c++) {
        funPinMode(s_cols[c], GPIO_CFGLR_OUT_10Mhz_OD);
        funDigitalWrite(s_cols[c], FUN_HIGH); /* high-Z */
    }
    for (int r = 0; r < KEYMAP_ROWS; r++) {
        funPinMode(s_rows[r], GPIO_CNF_IN_PUPD);
        funDigitalWrite(s_rows[r], FUN_HIGH); /* pull-up */
    }
}

/* One pass: bit k set for each key down (k = row * 8 + column). */
static uint64_t matrix_read(void)
{
    uint64_t down = 0;
    for (int c = 0; c < KEYMAP_COLS; c++) {
        funDigitalWrite(s_cols[c], FUN_LOW);
        Delay_Us(SETTLE_US);
        for (int r = 0; r < KEYMAP_ROWS; r++) {
            if (!funDigitalRead(s_rows[r])) {
                down |= (uint64_t)1 << (r * KEYMAP_COLS + c);
            }
        }
        funDigitalWrite(s_cols[c], FUN_HIGH);
    }
    return down;
}

/* ---- Standby ------------------------------------------------------------------------- */

#define WAKE_ROWS 0x1Fu /* EXTI lines 0..4: PC0..PC4 */
#define WAKE_RX   0x40u /* EXTI line 6: PD6 */

/* Sleeps until a key goes down or the PDA sends a byte. Returns true if RX woke it. */
static bool standby(void)
{
    for (int c = 0; c < KEYMAP_COLS; c++) {
        funDigitalWrite(s_cols[c], FUN_LOW); /* any key pulls its row low */
    }
    uart_drain();
    /* EXTI lines 0..4 from port C (0b10), line 6 from port D (0b11). */
    AFIO->EXTICR = (AFIO->EXTICR & ~0x3FFFu) | 0x02AAu | (0x3u << 12);
    EXTI->INTFR = WAKE_ROWS | WAKE_RX;
    EXTI->FTENR |= WAKE_ROWS | WAKE_RX;
    EXTI->EVENR |= WAKE_ROWS | WAKE_RX;
    SysTick->CTLR = 0;
    RCC->APB1PCENR |= RCC_APB1Periph_PWR;
    PWR->CTLR |= PWR_CTLR_PDDS;
    PFIC->SCTLR |= 1u << 2; /* SLEEPDEEP */
    __WFE();
    PFIC->SCTLR &= ~(1u << 2);
    uint32_t why = EXTI->INTFR;
    EXTI->EVENR &= ~(WAKE_ROWS | WAKE_RX);
    EXTI->FTENR &= ~(WAKE_ROWS | WAKE_RX);
    EXTI->INTFR = WAKE_ROWS | WAKE_RX;
    SystemInit(); /* the clock is back on the HSI defaults after standby */
    tick_start();
    uart_start();
    for (int c = 0; c < KEYMAP_COLS; c++) {
        funDigitalWrite(s_cols[c], FUN_HIGH);
    }
    return (why & WAKE_RX) != 0;
}

/* ---- Main loop ----------------------------------------------------------------------- */

int main(void)
{
    SystemInit();
    funGpioInitAll();
    RCC->APB2PCENR |= RCC_APB2Periph_AFIO;
    funPinMode(PIN_INT, GPIO_CFGLR_OUT_10Mhz_OD);
    funDigitalWrite(PIN_INT, FUN_HIGH);
#if SLED_CAPS_LED
    funPinMode(PIN_LED, GPIO_CFGLR_OUT_2Mhz_PP);
    funDigitalWrite(PIN_LED, FUN_LOW);
#endif
    matrix_start();
    uart_start();
    tick_start();

    sled_hw_t hw = {hw_send, hw_wake, hw_leds, 0};
    sled_init(&s_sled, &hw);

    uint64_t stable = 0, seen = 0;
    int same = 0;
    uint32_t next_scan = 0;
    for (;;) {
        uint32_t now = s_ms;
        /* The PDA's bytes. */
        while (s_rx_tail != s_rx_head) {
            uint8_t b = s_rx[s_rx_tail];
            s_rx_tail = (uint8_t)((s_rx_tail + 1) % RXBUF);
            sled_rx(&s_sled, &b, 1, now);
        }
        /* The keys, debounced. */
        if ((int32_t)(now - next_scan) >= 0) {
            next_scan = now + SCAN_MS;
            uint64_t d = matrix_read();
            same = d == seen ? same + 1 : 0;
            seen = d;
            if (same >= DEBOUNCE - 1 && d != stable) {
                stable = d;
                sled_keys(&s_sled, stable, now);
            }
        }
        sled_tick(&s_sled, now);
        /* The PDA is off, nothing is held and nothing is queued: standby. */
        if (s_sled.asleep && !stable && !seen && s_rx_tail == s_rx_head) {
            if (standby()) {
                sled_pda_talks(&s_sled); /* the PDA woke by itself (a tap) */
            }
            next_scan = s_ms; /* scan at once: the key that woke it */
            continue;
        }
        __WFI(); /* until the next 1 ms tick or a byte */
    }
}
