/* funconfig.h — ch32fun settings for the keyboard sled (main.c). */
#ifndef _FUNCONFIG_H
#define _FUNCONFIG_H

#define CH32V003                  1
#define FUNCONF_USE_HSI           1 /* the internal 24 MHz oscillator; no crystal on the sled */
#define FUNCONF_USE_PLL           0 /* 24 MHz is plenty, and draws less than 48 */
#define FUNCONF_SYSTICK_USE_HCLK  1
#define FUNCONF_SYSTEM_CORE_CLOCK 24000000

#endif
