# Camera module firmware

The camera module's own firmware: a Seeed XIAO ESP32S3 Sense runs the camera, dithers the
viewfinder for the PDA's screen, takes JPEG photos, decodes QR codes, and lends its PDM
microphone to Voice Memo, all over the expansion UART. Design, link and the PDA side:
[`docs/camera.md`](../../docs/camera.md); the microphone's link:
[`docs/audio.md`](../../docs/audio.md).

| Folder | What |
|---|---|
| `src/` | What the module says (`cammod.c`): answers the PDA, one message unanswered at a time (the same again after 500 ms), the viewfinder shrunk and dithered into strips, a photo in pieces with its CRC, codes in pieces, errors in turn. Pure C, no hardware. The simulator's camera module (`sim/camera_fake.c`) and `tests/unit/test_cammod.c` run this same code |
| `esp32s3/` | The chip (`main/main.c`, an ESP-IDF 5.5 project): the UART at 2 Mbaud, the camera through Espressif's `esp32-camera` (grey VGA frames for the viewfinder and Scan; started again in JPEG mode for a photo), quirc on the second core, the PDM microphone with the audio module's `audmod.c` (record only) |

The frames, the CRC-32 and the link's payloads are the PDA's own (`firmware/os/cam_proto.c`,
`crc32.c`, `aud_proto.c`, `adpcm.c`), so both ends always agree. quirc (ISC) is the submodule
`third_party/quirc`; `esp32-camera` (Apache-2.0) is fetched by ESP-IDF's component manager,
pinned by `esp32s3/dependencies.lock`.

## Building

Compiled 2026-12-08 with ESP-IDF v5.5.6 (no warnings; a 374 KB image, 140 KB of the
ESP32-S3's 342 KB internal RAM, frames and quirc's image in the 8 MB PSRAM):

```bash
cd modules/camera/esp32s3
idf.py set-target esp32s3      # once; fetches esp32-camera into managed_components/
idf.py build
idf.py -p /dev/ttyACM0 flash monitor     # the XIAO's own USB port (logs go there too)
```

The build folder can be put elsewhere with `idf.py -B <folder>` (the project drive is
small; the development PC builds into `~/esp/build/camera`).

Then write the module's ID EEPROM (a 24AA02 on the carrier board):

```bash
tools/mkmodid.py --vendor 1 --product 2 --ma 300 --baud 2000000 \
    --flags uart,open,apppower --app camera --name "Camera Module" -o camera-id.bin
```

## How it runs

- **Two tasks.** The link task (core 0) reads the UART and runs `cammod` and `audmod`; it
  is the only one that sends. The camera task (core 1) takes grey 640 × 480 frames only
  while the viewfinder or Scan is on, copies the newest for the viewfinder and runs quirc
  on it while scanning (one code a frame; a mirrored code is tried flipped).
- **The viewfinder** is dithered from the newest frame each time the PDA has taken the
  last one (the link task waits up to 150 ms for a frame it has not sent), so it runs as
  fast as the slower of the camera and the PDA.
- **A photo** stops the camera task, starts the camera again in JPEG mode at the 4:3 size
  nearest the one asked for (640 × 480 up to 1600 × 1200 on an OV2640, 2048 × 1536 on an
  OV3660), drops 3 frames for the exposure, sends the file and goes back to grey.
- **Codes**: the same code is not sent again while it stays in view (seen within 3 s).
  Only QR codes: quirc reads no barcodes (EAN-13, Code 128), though the link has room for
  them.
- **When it starts** it sends INFO unasked (the link's rule): the PDA powers the module
  only while the Camera app (or Voice Memo) is open. If the camera does not start, INFO
  names the sensor "none" and the viewfinder and photos answer ERROR "No camera".
- The ROM's boot message goes out on GPIO43 at 115,200 baud before the firmware runs; the
  PDA's decoder drops it (no sync byte and a good CRC). The second-stage bootloader is
  silent and the logs go to the USB port.

## Pins (XIAO ESP32S3 Sense)

| XIAO | GPIO | Use |
|---|---|---|
| D6 | 43 | UART TX to the PDA |
| D7 | 44 | UART RX from the PDA |
| (Sense board) | 10, 40, 39 | Camera XCLK, SCCB SDA, SCCB SCL |
| (Sense board) | 48 11 12 14 16 18 17 15 | Camera D7..D0 |
| (Sense board) | 38, 47, 13 | Camera VSYNC, HREF, PCLK |
| (Sense board) | 42, 41 | Microphone PDM clock, data |

From Seeed's pin list for the Sense board: **check against the board in hand.**

## Bring-up checklist (when the parts are in hand)

- [ ] Flash it on a bare XIAO ESP32S3 Sense; the USB log names the sensor (OV2640 or
      OV3660) and its largest photo.
- [ ] Write the ID EEPROM; plug in: Camera opens and its status names the module.
- [ ] UART at 2,000,000 baud through the connector: viewfinder frames with no CRC
      failures (the PDA counts them). If they fail, try 921,600 (the EEPROM and `PDA_BAUD`).
- [ ] Viewfinder: the frame rate, the picture the right way round (mirror/flip are
      sensor settings), the dithering's look on the Sharp panel.
- [ ] Photos at each size: the time from Take to saved, file sizes at quality 80, the
      exposure after the mode change (3 dropped frames enough?).
- [ ] Scan: Wi-Fi, contact and a 3-part `ALMANAC:` code at arm's length and close; how
      small a code still reads at 640 × 480.
- [ ] Voice Memo with the camera module: recording level from the PDM microphone (gain,
      the first block's click).
- [ ] Current: idle with Camera open, viewfinder, scanning, a photo; boot time to INFO.
      Log in `docs/power-log.md`. The EXP_3V3 load switch must carry the peaks.

**Untested on hardware.**
