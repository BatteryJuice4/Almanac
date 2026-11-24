/*
 * tusb_config.h — TinyUSB for the PDA: a composite device with
 *   CDC     the serial console and log (board/usb_pico.c is its stdio driver)
 *   vendor  the Raspberry Pi reset interface (picotool -f), from pico_usb_reset
 *   MSC     the microSD card as a USB drive for sync
 * TinyUSB runs in its own FreeRTOS task (usb_pico.c); nothing else calls tud_task().
 */
#ifndef PDA_TUSB_CONFIG_H
#define PDA_TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE OPT_MODE_DEVICE
#undef CFG_TUSB_OS /* pico-sdk sets OPT_OS_PICO on the command line */
#define CFG_TUSB_OS OPT_OS_FREERTOS

#define CFG_TUD_ENDPOINT0_SIZE 64

#define CFG_TUD_CDC    1
#define CFG_TUD_MSC    1
#define CFG_TUD_HID    0
#define CFG_TUD_MIDI   0
#define CFG_TUD_VENDOR 0 /* the reset interface has its own driver */

#define CFG_TUD_CDC_RX_BUFSIZE 256
#define CFG_TUD_CDC_TX_BUFSIZE 1024 /* log lines queue here while the host reads */
#define CFG_TUD_CDC_EP_BUFSIZE 64

/* 16 KB per read/write callback: one multi-block SD transfer (usb_pico.c, speed). */
#define CFG_TUD_MSC_EP_BUFSIZE 16384

/* PSRAM boards: the MSC buffer lives in PSRAM. CMake defines PDA_TUSB_MSC_IN_PSRAM for
 * msc_device.c only, so no other TinyUSB buffer moves. TinyUSB's RP2 driver copies it to
 * the USB controller's own RAM with the CPU, so PSRAM is fine here. Without working
 * PSRAM, usb_pico.c leaves the drive out of the descriptors so this is never touched. */
#if defined(PDA_TUSB_MSC_IN_PSRAM) && PDA_TUSB_MSC_IN_PSRAM
#define CFG_TUD_MEM_SECTION __attribute__((section(".psram_uninitialised.usb_msc")))
#endif

#endif
