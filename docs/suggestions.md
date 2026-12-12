# Suggestions waiting for a decision

Ideas that came up while working, which need the user's yes first: they touch the public API, a
file format, the hardware, or are big. **Nothing here is built.** When one is decided, move it to
`docs/decisions.md`.

## 1. The buzzer and the vibration motor have no code (2026-12-12)

Both are in the hardware plan (`PIN_BUZZER_PWM`, `PIN_VIBRATE`), but nothing drives them: an
alarm only shows a window today, and a reminder in a pocket goes unnoticed. Mail's settings
already keep a choice that does nothing.

**Suggested:** two parts (`buzzer_pwm`, `vibrate_pin`), one small OS service with a few patterns
(alarm, message, key), Settings ▸ Sounds (Off / Vibrate / Sound / Both, and quiet hours), used by
Clock, Date Book, Messages and Mail; the simulator shows and logs it. For apps, a new `pda.h`
revision: `pda_alert(pattern)`, and the features `sound` and `vibrate`.
**Needs your yes for:** the new `pda.h` revision, the settings.
**My advice:** yes, and first of this list.

## 2. A display part for common color screens (2026-12-12)

The only display part is for Sharp's memory LCDs, which cost a lot. Most people who would try
Almanac own a cheap 320 x 240 or 320 x 480 color screen (ILI9341, ST7789, ILI9488) with a
capacitive touch chip (FT6236 and relatives).

**Suggested:** two parts, `lcd_mipi_spi` and `touch_ft6x36`, with their chip drivers in public MIT
repositories like the others. They use far more power than our panel (the light is always on), so
they are for trying Almanac, not for weeks on a battery.
**Needs your yes for:** two new public repositories, and that I spend the time on parts our own
device doesn't use.
**My advice:** yes, if you want other people to port it. It is the biggest step for them.

## 3. Native apps on chips that aren't Arm (2026-12-12)

C and Rust apps are Arm Cortex-M33 code, so on an ESP32 (Xtensa or RISC-V) they can't run; Lua
apps run everywhere. Our own Browser, Feeds, Maps and the others in Rust would be missing.

**Suggested, only if the final chip isn't an Arm:** a package may hold one `app.bin` for each kind
of processor (`app.riscv.bin`), the store builds and checks them all, and the loader learns
RISC-V's relocations.
**Needs your yes for:** the package format. **My advice:** wait until the chip is chosen, but let
this count in the choice: an Arm chip needs none of it.

## 4. Waking on either level (2026-12-12)

Some chips (the ESP32-S3) can watch many wake lines only if they all wake at the same level. All
our lines are low when they wake, but the NFC chip's, which is high. One exception is fine; two
would not be.

**Suggested:** a rule for the Rev 1 schematic: wake lines are active low; invert what isn't (the
2N7002 decided 2026-12-08 already does it for the NFC chip on Rev 0).
**Needs your yes for:** hardware. **My advice:** yes, it costs nothing now.

## 5. The text about module I2C addresses in `pda.h` (2026-12-12)

`pda.h` and the guide name the addresses a module app can't use (0x34, 0x48, 0x50, 0x51). They are
Rev 0's; another device has its own. The code already asks the device.

**Suggested:** say "the device's own chips (on Rev 0: ...)". Words only, no new revision.
**Needs your yes for:** touching `pda.h`.

## 6. A list of devices in the store's website (2026-12-12)

When others make devices, people will look for "what runs Almanac". A page with each device's
picture, parts and folder, made from its `device.cmake`.
**Needs your yes for:** a page on the store's site. **My advice:** later, when there is a second device.
