/* board.h — the thermal module's pins (Seeed XIAO RP2350; docs/thermal.md "Module").
 * Provisional until the module's schematic is drawn. */
#ifndef THERMAL_BOARD_H
#define THERMAL_BOARD_H

#define LINK_UART   uart0
#define LINK_TX_PIN 0 /* D6: to the PDA's EXP RX */
#define LINK_RX_PIN 1 /* D7: from the PDA's EXP TX */
#define LINK_BAUD   921600

#define MLX_I2C     i2c1
#define MLX_SDA_PIN 6       /* D4 */
#define MLX_SCL_PIN 7       /* D5 */
#define MLX_I2C_HZ  1000000 /* Fast-mode Plus: the MLX90640 takes it (datasheet §8.1) */
#define MLX_ADDR    0x33

#endif
