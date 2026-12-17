/* pins.h — Rev 0's wiring plus a TLV320DAC3100 codec (tests/port/test_aout.c). The codec's
 * pins here are for the test only: Rev 1's are chosen with its schematic. */
#include "../../../firmware/devices/rev0/pins.h"

#define I2C_ADDR_DAC3100 0x18
#define PIN_AOUT_EN      35
#define PIN_AOUT_RST     36
#define PIN_AOUT_INT     43
#define PIN_I2S_BCLK     47
#define PIN_I2S_LRCLK    48
#define PIN_I2S_DATA     49
