/* port_cfg.h — the new port's own settings (hal/port.h says what each one is). */
#ifndef PDA_PORT_CFG_H
#define PDA_PORT_CFG_H

#define PORT_HAL_VERSION 6
#define PORT_NAME        "template"

/* TODO: the section your linker script puts in the big memory (PSRAM), and the one it keeps
 * powered while the chip is off. Both must be left alone by the start-up code (NOLOAD). */
#define PORT_BIG(name) __attribute__((aligned(8)))
#define PORT_KEEP(var) var

#define PORT_UI_STACK_BYTES (56 * 1024) /* Cortex-M33; a little more on RISC-V or Xtensa */

#endif
