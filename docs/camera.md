# Camera module

Plug it in and the **Camera** app opens: a viewfinder, photos onto the card, and a Scan
mode for QR codes (`docs/qr.md`). Plan and hardware: `docs/modules.md` §1 (design A,
Seeed XIAO ESP32S3 Sense, decided 2026-12-05 in `docs/decisions.md`).

The module does the heavy work: it runs the camera, dithers the viewfinder picture to
the PDA's screen, compresses photos to JPEG and decodes QR codes. The PDA only draws,
saves files and acts on decoded text.

## Built in

The flip phone (`docs/phone.md`) has the camera inside, on the **outside of its lid** (user,
2026-12-20): with the phone open it faces away from the user, like a phone's back camera. It is
the same small ESP32-S3 board and sensor running this module's firmware (`modules/camera/`),
on a UART of its own with a power switch, so the link below is unchanged (decided 2026-12-20,
`docs/decisions.md`: option A). `os/part.c` finds it as a built-in part (`PDA_FEAT_CAMERA`),
so Camera, Photos, QR codes and `pda.h` need nothing new; it is powered only while Camera runs,
as the module is, and costs nothing in standby.

With the keys (`apps/camera`'s `phone_key`): OK or Up takes the photo (the middle soft key
says Take), Right and Left choose Scan and Photo, and Options ▸ Photos opens the viewer. Texts
say "Camera", not "the Camera module", where both kinds could be meant. The simulator's phone
has it built in (`pda-sim --device phone`, the same `camera picture` and `camera code`
commands); test `tests/ui/flipcamera.txt`. Untested on hardware: no phone board or camera
pins yet.

## ID EEPROM

| Field | Value |
|---|---|
| vendor / product | 0x0001 / **0x0002** |
| flags | UART, open its app, power only while its app runs (bit 4, `docs/expansion.md`) |
| UART | 2,000,000 baud *(to check on hardware: the connector's signal quality; 921,600 is the fallback)* |
| app | `camera` |
| name | "Camera Module" |
| most current | 300 mA *(to measure)* |

## Link

Frames as the Meshtastic bridge's (`docs/meshtastic.md`), with a larger payload:

| Byte | Field |
|---|---|
| 0 | sync `0xAA` |
| 1–2 | length of the type, sequence and payload (payload + 2), little-endian; payload ≤ **1000** bytes |
| 3 | message type |
| 4 | sequence number |
| 5… | payload |
| last 2 | CRC-16/CCITT-FALSE of bytes 1 to the end of the payload |

**Flow control.** The PDA's UART buffers only 1 KB between reads (`HAL_EXP_UART_RX`), so
the module **never has more than one message unanswered**: after each message it waits
for `ACK` with the same sequence number before sending the next. With no `ACK` within
500 ms it sends the same message again (same sequence number; the PDA acknowledges a
repeat without using it twice). The PDA's own messages are small and need no `ACK`.
At 2 Mbaud this still moves about 150 KB/s: a 240 × 180 viewfinder frame (5.4 KB) in about
40 ms, a 100 KB photo in under a second.

Numbers are little-endian. Strings are UTF-8, length-prefixed by a byte.

### PDA → module

| Type | Name | Payload |
|---|---|---|
| 0x01 | `HELLO` | protocol version (1) |
| 0x02 | `PREVIEW` | width u16, height u16, format u8 (1 = 1 bit per pixel, dithered; 0 = stop) |
| 0x03 | `CAPTURE` | width u16, height u16, JPEG quality u8 (1–100) |
| 0x04 | `SCAN` | 1 = decode codes in the viewfinder picture, 0 = stop |
| 0x05 | `ACK` | the sequence number answered |

### Module → PDA

| Type | Name | Payload |
|---|---|---|
| 0x81 | `INFO` | protocol version u8, sensor (string), firmware (string), largest photo width u16, height u16. Sent in answer to `HELLO` **and unasked whenever the module has started** (it is powered only while the Camera app runs, so a `HELLO` sent while it boots may be missed); the PDA then starts the session again |
| 0x82 | `FRAME` | frame number u16, first row u16, rows u16, width u16, height u16, then the rows: 1 bit per pixel, MSB first, 1 = black, rows padded to whole bytes |
| 0x83 | `PHOTO_BEGIN` | size u32, width u16, height u16 |
| 0x84 | `PHOTO_DATA` | offset u32, then up to 990 bytes of the JPEG file |
| 0x85 | `PHOTO_END` | CRC-32 (as zlib) of the whole file |
| 0x86 | `CODE` | symbology u8 (1 = QR, 2 = EAN-13 (and UPC-A, as 13 digits with a leading 0), 3 = Code 128 (not sent yet), 4 = EAN-8), flags u8 (bit 0: more follows), then a piece of the text; pieces join until one without "more" (≤ 4,096 bytes) |
| 0xFF | `ERROR` | code u8 (1 camera failed, 2 photo failed, 3 bad request), message (string) |

A frame is split over as many `FRAME` messages as it needs; it is complete when
`first row + rows = height`. While `PREVIEW` is on the module sends frames one after
another, paced by the `ACK`s, so the viewfinder runs as fast as the PDA draws.
`CAPTURE` pauses the viewfinder until `PHOTO_END` (or `ERROR`).

## The PDA side

- `os/cam_proto.c`: frames and payloads (shared with the simulated module;
  `tests/unit/test_cam_proto.c`).
- `os/camera.c`: the session: `HELLO`, the viewfinder buffer, a photo streamed straight
  into its file (power-safe writer, CRC checked before the file is kept), joined codes.
- `apps/camera`: the app (Utilities; opened when the module is plugged in). A viewfinder
  as wide as the app area and 4:3 (240 × 180 here, larger on bigger panels), **Photo** /
  **Scan** push buttons, **Take** (or the up button), **Photos**, and a status line.
  Photos go to `PDA/photos/YYYY-MM-DD_HHMMSS.jpg` (decided 2026-12-05); Options ▸ Photo
  Size picks Large 1600 × 1200 (the default), Medium or Small 640 × 480 (`cam.size`).
  A failed photo says why and leaves no file. Scan mode shows aiming corners and hands
  each code to `os/qr_act.c` (`docs/qr.md`): parts of a multi-part code are collected
  ("2 of 3 read"), and the same code is not offered twice in a row. Memory is all on the
  app heap; data that arrived while a dialog was open is read when it closes. Taking the
  module out says so and stops the session.
- `apps/photos`: the Photos viewer (also usable without the module: pictures of the screen, and any JPEG or PNG copied to
  `PDA/photos/`). A list, newest first, with sizes; tap one to view it fitted to the app
  area and dithered (`os/jpeg.c`: TJpgDec R0.03 decodes at 1/1 to 1/8 scale, then an
  average shrink and Floyd–Steinberg dithering, all on the app heap). `<` / `>` and the
  up/down buttons step through them; Photo ▸ Details... and Delete Photo...
  Progressive JPEGs (which TJpgDec cannot decode) and damaged files show a message
  instead of a picture. Photos are viewed on the device, not edited.
- The module's firmware: `modules/camera/` (README there). What it says is
  `modules/camera/src/cammod.c`, pure C shared with the simulator; the chip code is an
  ESP-IDF 5.5 project, `modules/camera/esp32s3/` (esp32-camera for the OV2640/OV3660, quirc
  for QR codes on the second core, the PDM microphone for Voice Memo). Compiled 2026-12-08;
  untested on hardware.
- The simulator's module (`sim/camera_fake.c`, running the module's own `cammod.c`):
  `exp insert camera`, then `camera picture
  NAME` shows `tests/ui/camera/NAME.png` in the viewfinder and sends `NAME.jpg` as the
  photo; `camera code TEXT` is decoded the next time Scan looks; `camera fail` and
  `camera garbage` test the failures (`sim/README.md`). The pictures and the code on the
  poster are made by `tests/ui/camera/make_pictures.py`.
- Tests: `tests/unit/test_cam_proto.c` (the link, with the fake UART),
  `tests/unit/test_cammod.c` (the module's side: resending, strips, a streaming
  viewfinder, photos, codes, errors in turn),
  `tests/unit/test_jpeg.c` (decoding, fitting, dithering, truncated and changed files;
  also run under ASan/UBSan), `tests/ui/camera.txt`, `tests/ui/photos.txt`.
- Power: the module is on only while the Camera app runs (EEPROM flag bit 4,
  2026-12-05): leaving the app turns it off, opening it powers it up with a fresh session.
  Test: `tests/ui/camera.txt` (`exp power on|off`, `camera reboot`).
- **Product barcodes** (2026-12-21): EAN-13, UPC-A (as EAN-13 with a leading 0) and EAN-8 are
  read on the module by our own `modules/camera/src/ean.c` (pure C, no allocation; quirc reads
  QR codes only), on the same grey frames after quirc finds no QR code: lines across the picture
  both ways and down it (a code held upright), edges at the peaks of the grey's slope, digits by
  their edge-to-similar-edge distances, a close second choice settled by the check digit, and a
  code counted only when two lines agree. `tests/unit/test_ean.c` draws codes at odd sizes with
  blur, ink spread, uneven light and noise, and checks over a sweep that none is ever read wrong
  (95 % of sharp pictures, a module of 2 pixels or more, are read). The simulator runs the same
  reader on its pictures while Scan is on (`camera picture parcel`). Camera's Scan mode shows a
  barcode's number with Copy; any app asks for one with `pda_scan_code` (revision 68,
  `os/scan_dlg.c`: a dialog with the viewfinder, the camera kept on only while it is open).
  Test: `tests/ui/scancode.txt`. Code 128 is not read yet.
- Not yet: Code 128, the module's boot time and current
  measured, and everything on hardware (`modules/camera/README.md` has the bring-up
  checklist).
