# Decisions

Record of resolved questions. Newest first. Earlier decisions are listed in CLAUDE.md §8.

## 2026-11-18 — Phase 3 UI toolkit

- **Fonts.** Two hand-drawn originals (`std`: cap height 10, line 16; `small`: cap 7,
  line 11). `bold` is std with strokes doubled to the right; `large` is small scaled 2x
  with EPX smoothing (cap 14, line 22). ASCII only for now.
- **Color theme** stays mostly black on white: blue titles/frames, cyan selection, red
  insertion point and warning icons, blue silkscreen ink. Launcher icons gain a few
  accent colors. Mono uses only black and white.
- **Insertion point does not blink**, so an idle text field never wakes the CPU.
- **Modal UI** (menus, alerts, popup lists) runs nested event loops, as the classic
  devices did, and restores the screen from one 28.8 KB save-behind buffer (app area
  rows). A nested modal that cannot get the buffer makes the app repaint instead.
- **Silkscreen layout** (y 240-399): a row of soft buttons Home / Menu / Calc / Find,
  then the writing area split letters | numbers with "abc" / "123" corners. Drawn by the
  OS; apps flagged `OS_APP_FULLSCREEN` (the test pattern) own it instead.
- **App buttons** 1-4 launch Date Book, Address, To Do, Memo Pad; the Calc soft button
  launches the calculator. Unwritten apps are stubs that say which phase brings them.
- **Launcher** shows the time in the title tab, refreshed once a minute. Short names
  (`label`) are used where a title does not fit ("Calc", "To Do"). No categories or
  battery gauge yet.
- Settings are not saved yet (storage arrives in Phase 4).

## 2026-11-18 — Phase 0 foundations

- **HAL location.** The HAL interface lives in `firmware/hal/hal.h` (a directory not listed
  in the original layout). Shared code (`os/`, `ui/`, `apps/`) includes only `hal.h`.
  Implementations: `firmware/board/hal_pico.c` and `sim/hal_sdl.c`.
- **Third-party code is pinned as git submodules** under `third_party/`: pico-sdk **2.3.1**
  (only the tinyusb and cyw43-driver sub-submodules are fetched) and
  `raspberrypi/FreeRTOS-Kernel` (RP2350 SMP port) at commit `4f7299d`. `tools/bootstrap.sh`
  fetches them. Environment variables `PICO_SDK_PATH` / `FREERTOS_KERNEL_PATH` still override.
- **Pstate sleep uses the SDK's `pico_low_power` library** (new in SDK 2.3) rather than raw
  powman register code. Retained data uses the SDK's `__persistent_data` section; the
  firmware refuses to sleep unless that section is entirely inside SRAM bank 0, and it
  requests a Pstate with only SRAM bank 0 powered.
- **Color indices are the panel's 3-bit RGB value** (R = bit 2, G = bit 1, B = bit 0;
  black = 0, white = 7), stored one per nibble. The driver can pack them directly.
- **Mono mapping:** in mono mode every color except white shows as black (rather than a
  luminance threshold), so text and lines drawn in any raw color stay visible on a white
  form. Theme roles (Phase 3) will handle the intended mono look; this rule only covers
  raw colors.
- **Simulator screenshots** are written and compared with libpng (system library,
  libpng license). Screenshots capture the simulated panel, not the framebuffer.
- **Headless simulator time is virtual** and the wall clock starts at 2026-01-01 00:00:00,
  so screenshot tests are deterministic.
- **The display is reported "not detectable"** at boot: the JDI panel is write-only SPI.
  The firmware treats it as absent until the Phase 1 driver exists.
- **Provisional pins:** I2C0 on GP4 (SDA) / GP5 (SCL), used only for boot-time probing.
  Not final; the full map is set with the Rev 0 schematic.
- **Provisional button set:** power, app1–app4, up, down, left, right (9 buttons).
