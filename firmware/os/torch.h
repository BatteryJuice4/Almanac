/*
 * torch.h — the flashlight (hal_torch_*; docs/phone.md "Flashlight"): the white LED beside the
 * camera as a steady light, turned on and off from the launcher's quick button, a side key held
 * while the phone is closed, or the Flashlight app (apps/flashlight); and Camera's photo flash.
 *
 * Three brightnesses (setting torch.level, 1-3: Low, Medium, High). While it is on the device
 * dozes instead of turning off (the pin must stay driven), and an empty battery turns it off.
 */
#ifndef PDA_OS_TORCH_H
#define PDA_OS_TORCH_H

#include <stdbool.h>

#define TORCH_LEVELS 3

bool torch_present(void);
bool torch_on(void);
void torch_set(bool on);
void torch_toggle(void);
int torch_level(void); /* 1..TORCH_LEVELS */
void torch_set_level(int level);
int torch_pct(void); /* the light now, 0-100 (Battery Use) */
/* Camera's flash: on just before a picture is taken, off when it has been. */
void torch_flash(bool on);

#endif
