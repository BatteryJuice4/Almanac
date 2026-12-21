/* pins.h — the test device (tests/port): Rev 0's wiring, and what Rev 0 doesn't have. */
#include "../../../firmware/devices/rev0/pins.h"

#define PIN_TORCH_PWM   56 /* the flashlight (torch_pwm), which Rev 0 doesn't have */
#define PIN_TORCH_FLASH 57
#define TORCH_PWM_HZ    20000

#define KEYS_GPIO(X) X(50, KEY_UP) X(51, KEY_DOWN)
