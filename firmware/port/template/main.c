/* main.c — starting up: the chip, then the firmware (port/common/boot.h). */
#include "boot.h"

int main(void)
{
    /* TODO: clocks, the console (printf), the PSRAM. */
    boot_start();
    /* TODO: start the kernel: vTaskStartScheduler(). */
    return 0;
}
