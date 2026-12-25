# Expansion module ideas (plan, 2026-12-01)

> **Adopted by the user 2026-12-01** (`docs/decisions.md`). Built in the simulator so
> far: the Environment Sensor (Air), the camera + QR, GPS, the keyboard sled, the audio
> module (Voice Memo) and the Maker module (Meter, with the module API for apps,
> 2026-12-06).

A list of modules that could be made for the expansion connector (`docs/expansion.md`),
with the parts each needs, the apps and OS work it needs to be useful, and the decisions
to make first. Nothing here is decided yet: it is a menu to choose from. The Meshtastic
radio (`docs/meshtastic.md`) is the model: a module with its own small computer, our own
protocol over the UART, and an app on the PDA.

Prices are rough, single-unit figures from memory, to compare ideas; check them when a
module is chosen. Part details marked *(check)* need the datasheet read before they are
relied on (CLAUDE.md §6 rule 7).

## What the connector gives a module

I2C (shared with the PDA's own chips, 100 kHz today), SPI (shared with the microSD card),
a UART, one interrupt line that can wake the PDA (EXP_INT), one spare GPIO (on the
TCA8418, so slow: fine for an enable line, not for timing), switched 3.3 V (EXP_3V3) and
the raw battery (VBAT). Two consequences shape every design below:

- **No camera, audio or display bus.** Anything that moves a lot of data, or needs exact
  timing, is easiest with its **own microcontroller** on the module, talking to the PDA
  over the UART (or SPI) in our own framed protocol. That also keeps any GPL code on the
  module, as with Meshtastic.
- **I2C addresses already taken:** 0x34 (TCA8418 keypad, Rev 0), 0x48 (TSC2007 touch),
  0x50 (the module's ID EEPROM), 0x51 (RV-3032 RTC). A module's I2C chips must avoid
  these: for example a second TCA8418 can't be used (fixed 0x34), and an ADS1115 ADC
  must be strapped to 0x49–0x4B.

## Summary

| # | Module | Main parts | Link | Apps needed | Parts, approx. | Effort |
|---|---|---|---|---|---|---|
| 1 | **Camera + QR scanner** | Seeed XIAO ESP32S3 Sense (camera, mic) | UART, fast | Camera, Photos; a QR service used by Wi-Fi, Address, Date Book, To Do, Memo, app install | $15–20 | Large |
| 2 | GPS | u-blox MAX-M10S or Quectel L76K | UART (NMEA) | GPS (position, track log); set the clock; a location call for apps | $8–20 | Medium |
| 3 | Environment sensors | Sensirion SHT40, Bosch BME280, optional Sensirion SCD41 (CO₂) | I2C | Air (readings, graphs, CSV log) | $5 (+$25 with CO₂) | Small |
| 4 | Keyboard sled | Small key matrix + a tiny MCU (e.g. WCH CH32V003) | UART or I2C | None: keys go to every app, like the Bluetooth keyboard | $10–20 + case | Medium (mechanical) |
| 5 | Voice recorder / audio | The camera module's mic, or an ESP32-S3 + I²S mic + MAX98357A amp | UART | Voice Memo (WAV on the card); later a Music player | $0 extra / $10–15 | Medium |
| 6 | Thermal camera | Melexis MLX90640 (32 × 24) or MLX90641 (16 × 12) + small MCU | UART | Thermal (live picture, hottest spot, save) | $35–70 | Medium |
| 7 | Fingerprint reader | UART fingerprint module with on-board matching (e.g. R503 type) | UART | Security: unlock with a finger | $15–25 | Small–medium |
| 8 | Maker / lab module | ADS1115 ADC, level-shifted UART, a GPIO header | I2C, UART | Serial Terminal, Meter; Lua apps that drive the pins | $10 | Small, but needs the module API (below) |
| 9 | Cellular (SMS) | LTE-M / NB-IoT module (e.g. SIMCom SIM7080G, Nordic nRF9151) + SIM | UART (AT) | Messages | $20–40 + plan | Large (certification, carriers) |

Not recommended for now: a **battery sled** (paralleling a second cell through VBAT
needs its own charger, an ideal diode and heavy contacts; risky for a first module) and a
**thermal printer** (peaks of ~2 A: needs its own battery).

## Work several modules share

These are OS changes, so each one is decided before it is built. Items marked **ask**
touch `pda.h`, a file format or the card layout (CLAUDE.md §6 rule 6).

1. **A general module link.** Generalise the Meshtastic frame format (sync byte, length,
   type, seq, CRC-16) into a shared `os/modlink.c`, with bigger payloads for bulk data
   and UART speeds up to a few Mbaud (the RP2350's UART reaches several Mbaud; check the
   module MCU's limit and the connector's signal quality). The camera, thermal camera and
   audio modules would all use it.
2. **Power only while the app is open.** Today EXP_3V3 stays on while a module is in, so
   a radio can keep listening. A camera or a GPS shouldn't draw current while nobody
   uses it. Proposal: a new ID EEPROM flag bit, "power only while its app runs". **Ask**
   (a change to the EEPROM layout, `docs/expansion.md`).
3. **A module API for apps.** Today only built-in apps talk to modules. To let anyone
   make a module and ship its app as a Lua or native package (the EEPROM already names an
   installed app's id), `pda.h` would gain calls such as `pda_exp_info()`,
   `pda_exp_uart_write/read`, `pda_exp_i2c_read/write` limited to the module's own
   addresses, and an `exp` event. **Ask** (`pda.h` revision). **Done 2026-12-06** (user:
   for any module): `pda.h` revision 7, `pda_module_*` and `PDA_EVT_MODULE`
   (`docs/maker.md`).
4. **Product ids** (vendor 0x0001): Meshtastic 0x0001; proposed camera 0x0002, GPS
   0x0003, environment 0x0004, keyboard 0x0005, audio 0x0006, thermal 0x0007,
   fingerprint 0x0008, maker 0x0009 (in use since 2026-12-05: the Terminal's Serial), cellular 0x000A, radio 0x000B (2026-12-25, `docs/radio.md`). Recorded in `docs/expansion.md`
   when each is built.
5. **Simulator fakes** for each module, as `sim/mesh_fake.c` does, so the apps are built
   and screenshot-tested before the hardware exists (CLAUDE.md §6 rule 1).

---

## 1. Camera module, with QR codes

Plug it in and the Camera app opens. It takes photos onto the card, and it scans QR codes
to join Wi-Fi, add contacts, events, to-dos and memos, and install apps.

### Hardware: two designs

**A. Recommended: Seeed XIAO ESP32S3 Sense** on a small carrier board with the ID
EEPROM. One small board has an ESP32-S3 (two cores at 240 MHz, 8 MB PSRAM), a camera
(OV2640 on older boards, OV3660 on newer ones *(check)*), a digital (PDM) microphone and
a microSD slot. It costs about $14, the same family of board as the Meshtastic module's
XIAO, and it can do the heavy work itself: run the camera, compress JPEG, shrink and
greyscale the viewfinder picture, and **decode QR codes on the module**, sending the PDA
only the text. The PDA needs no camera or JPEG-encoding code at all.

| Part | Notes |
|---|---|
| Seeed XIAO ESP32S3 Sense | Camera + mic + SD slot (the PDA's own card is used; the module's slot can stay empty) |
| 24AA02 ID EEPROM | As every module |
| Load switch or the XIAO's enable | So the module is truly off between uses (shared item 2) |
| Carrier PCB, connector, case with a lens window | |

Power: an ESP32-S3 with the camera running draws roughly 150–300 mA *(check)*, about ten
times the PDA itself, so the module must be powered only while the Camera app is open,
and EXP_3V3's load switch must allow that current. The ESP32-S3's own Wi-Fi stays off
(it isn't needed, and an unused radio keeps certification simple).

**B. Simpler but limited: a ready-made 2D barcode scanner engine** (several sellers make
small UART modules that read QR and barcodes themselves, roughly $20–35). It needs no
module firmware at all, but it can't take photos, and its viewfinder can't be shown on
the PDA. A good fallback if only QR scanning matters.

A third option, an SPI camera with its own controller (Arducam's "Mega" type), would put
the JPEG files on the shared SD bus and the QR decoding on the PDA; it is more work on the
PDA side for no gain over design A.

### Module firmware (design A)

On the XIAO, built with ESP-IDF (Apache-2.0) and Espressif's `esp32-camera` driver
(Apache-2.0), in `modules/camera/`. QR decoding with **quirc** (ISC licence) or
**ZXing-cpp** (Apache-2.0, also reads barcodes). Both licences suit the project
(`docs/third-party.md`). Messages over the module link (shared item 1), roughly:

| PDA → module | Module → PDA |
|---|---|
| `HELLO` | `HELLO_REPLY`: firmware version, sensor, resolutions |
| `PREVIEW_START` / `PREVIEW_STOP` | `FRAME`: a 240 × 240 picture, 4-bit grey (~29 KB) or already dithered to 1 bit (~7 KB) |
| `CAPTURE` (size, quality) | `PHOTO_BEGIN` / `PHOTO_DATA` (chunks) / `PHOTO_END` (CRC) |
| `SCAN_START` / `SCAN_STOP` | `CODE`: the decoded text and its kind (QR, EAN-13...) |
| `SET` (light level, mirror, flash) | `ERROR` |

At 2 Mbaud a 1-bit viewfinder frame takes ~35 ms, so ~10 frames a second, and a 100 KB
JPEG under a second. The Sharp panel can show that rate *(check: its SPI clock and line
update time, `docs/display.md`)*.

### Apps

**Camera** (built-in, `apps/camera`; opened when the module is plugged in):
- A viewfinder in the app area, dithered for the black-and-white screen (color panels:
  grey). Shutter on the screen and on a hardware button.
- Photos saved as JPEG in a new card folder, `PDA/photos/` (**ask**: card layout,
  `os/fs.h`), named by date and time.
- A **Scan** mode that reads codes continuously and hands each to the QR service below.

**Photos** (built-in or a card app): a thumbnail grid and a single-photo view, decoding
JPEG on the PDA with ChaN's **TJpgDec** (permissive licence, small) into PSRAM and
dithering it. Delete, rename, beam (a photo is too big for an NFC beam but fine for
Bluetooth), and use one as a contact's picture later.

**The QR service** (`os/qr.c`): one place that reads a scanned text, works out what it
is, shows the user what it found and asks before doing anything. Other apps use it too:
with the camera module in, Address, Date Book, Wi-Fi settings and others get a
**Scan...** menu item.

### What a QR code can hold, and which app opens it

Standard formats first, so codes made by phones, routers and websites work as they are.
The kind is recognised from the content, so most codes need no extra routing.

| The code starts with | It is | Opens | What happens |
|---|---|---|---|
| `WIFI:` (e.g. `WIFI:T:WPA;S:HomeNet;P:secret;;`) | A Wi-Fi network: the standard format phones and routers use | Settings ▸ Wi-Fi | Shows the network name (not the password) and asks "Join HomeNet?"; joining remembers it with the others (up to 8) |
| `BEGIN:VCARD` or `MECARD:` | A contact | Address | Shows the card, "Add to Address?"; stored with the existing `.vcf` code |
| `BEGIN:VCALENDAR` with a `VEVENT` | An event | Date Book | "Add to Date Book?" |
| `BEGIN:VCALENDAR` with a `VTODO` | A to-do | To Do | "Add to To Do?" |
| `http://` / `https://` | A link | (none: no browser) | Shows it; Save as Memo; if it is an Almanac app link (below), offers to install |
| `tel:`, `mailto:`, `geo:`, `SMSTO:` | Contact details, a place | Memo or Address | Shows it; Save as Memo, or Add to Address for a number or address |
| `ALMANAC:` | Our own format (below) | The app it names | |
| anything else | Text | Memo | Shows it; "Save as Memo?" |

**Our own format, for what the standards don't cover.** A short header names the target
app and the kind, then the data, for example:

```
ALMANAC:1;OPEN=memo;TITLE=Packing list
Socks
Charger
```

- `OPEN=` takes a built-in app's short name (`memo`, `todo`, `address`, `datebook`,
  `expense`...) or an installed app's id, so **third-party apps can receive codes too**:
  an app would declare in its manifest which `ALMANAC` kinds it accepts (**ask**:
  manifest and `pda.h`, revision 5).
- `PART=2/5` joins several codes into one (a phone or PC shows them in turn), for data
  bigger than one code reads reliably with a small camera (a few hundred bytes to ~1 KB
  per code in practice, though a code can hold ~2.9 KB).
- A record in this format uses the same text the files use (`.md` for a memo, `.vcf`,
  `.ics`, a to-do's JSON), so no new record format is needed. The header itself is a new
  format: **ask** before it is fixed; it would be written down in a `docs/qr.md`.
- Almanac Desktop and the Web Bluetooth page could **show** these codes ("Send to
  Almanac" on a memo or a contact), so the camera becomes another way to sync one record.

### Installing apps from a QR code

A whole app rarely fits in a code, so the code carries a **link and a fingerprint**
instead:

```
ALMANAC:1;APP=com.example.tally;VER=1.2;SHA256=9f2c...;URL=https://example.com/tally.pda.zip
```

1. The PDA shows the app's name, version and where it comes from, and asks to install.
2. It downloads the file over Wi-Fi (needs HTTPS on the device: mbedTLS through lwIP,
   both already in the Pico SDK; flash and RAM cost to measure).
3. It checks the SHA-256 from the code, so a changed file is refused, then installs it as
   USB sync does (`os/pkg.c`). Lua apps run in the sandbox either way.

This needs a **single-file package** (today a `.pda` is a folder): for example an
uncompressed zip with the same files. **Ask**: a new file format, which Almanac Desktop
and Studio would share. Small Lua apps could also come as several `PART` codes with no
Wi-Fi, but a link is the better default.

### Safety

A QR code is untrusted input, often from a stranger's poster. The QR service never acts
without a confirmation that shows what will happen: no joining Wi-Fi, adding records,
saving or installing on its own. Text is length-limited and checked before any parser
sees it, and the parsers get the same tests (`tests/unit/`) as the files they share.

### Decisions to make (camera)

**Decided 2026-12-05** (`docs/decisions.md`): design A; JPEG in `PDA/photos/`; the
`ALMANAC:` header for built-in and installed apps (`docs/qr.md`); app installs by QR
later; the EEPROM power flag; up to 8 Wi-Fi networks. The questions were:

- Design A (XIAO ESP32S3 Sense) or B (scanner engine)?
- The `PDA/photos/` folder; JPEG as the photo format (`docs/decisions.md`).
- The `ALMANAC:` QR header, and whether apps can receive codes (manifest, `pda.h`).
- A single-file app package for QR and web installs.
- Power-only-while-open flag in the EEPROM (shared item 2).
- Remembering more than one Wi-Fi network (today one: `os/net.h`), since scanning makes
  adding networks easy.

---

## 2. GPS module

| Part | Notes |
|---|---|
| u-blox MAX-M10S (~$15–20) or Quectel L76K (~$5–8) | Multi-constellation, UART NMEA at 9600/115200, ~10–25 mA tracking *(check)* |
| Small patch antenna | Placed away from the PDA's NFC loop and Qi coil |
| Backup supply for fast fixes | A small supercap on the module (VBAT must stay unused while EXP_3V3 is off) |

No module MCU needed: the PDA reads NMEA over the UART. Apps: **GPS** (position, speed,
satellites, a track log saved as GPX in `PDA/tracks/`), **set the clock** from GPS time
(with the time zone left to the user), and a `pda_location()` call for apps (`pda.h`
revision 6). **Done in the simulator 2026-12-06** with the MAX-M10S (user's choices):
`docs/gps.md`. Later: a waypoint list, a sunrise/sunset view for the Date Book.

## 3. Environment sensors

| Part | I2C address | |
|---|---|---|
| Sensirion SHT40 | 0x44 | Temperature, humidity (~$2) |
| Bosch BME280 | 0x76 | Pressure (and temperature/humidity) (~$3–5) |
| Sensirion SCD41 (optional) | 0x62 | True CO₂ (~$25–30; peaks of ~200 mA while measuring *(check)*) |

All on I2C with no MCU, addresses clear of the PDA's. App: **Air** (named so the name Weather stays free for a forecast app
that reads a web service, planned): the
readings, a pressure trend (rain coming?), graphs over a day or a week, and a CSV log in
`PDA/` as Expenses does. A good **first new module**: small, cheap, and it exercises the
module API with no protocol to write.

## 4. Keyboard sled

**Built in the simulator 2026-12-06** (CH32V003, HID boot reports over the UART, a 4-row
thumb QWERTY; the sled's firmware written too): `docs/keyboard.md`. The plan as written:

A thumb keyboard that clips on. The PDA already accepts a Bluetooth keyboard
(`os/hidkey.c`), so a wired one just needs to deliver the same key codes: a tiny MCU on
the module (WCH CH32V003, ~$0.20, or an RP2040) scans the matrix and sends key
presses over the UART, and it uses EXP_INT to wake the PDA on a key. A TCA8418 can't be
used here (address 0x34 is taken). No app: typing works everywhere. The hard part is the
mechanical design: keys, a case that holds the PDA, the connector's strength.

## 5. Voice recorder / audio

**Built in the simulator 2026-12-06: `docs/audio.md`.** The user chose both sources: an
audio module of our own (XIAO ESP32S3, ICS-43434 I2S microphone, MAX98357A amplifier,
speaker and headphone jack; product 0x0006) and the camera module's microphone (record
only), over one audio link. **Voice Memo** records WAV files (IMA ADPCM, 16 kHz) into
`PDA/voice/`, plays them, renames and deletes them, and links them into memos (Memo Pad's
Record Voice Note and Play Voice Note). A **Music** player stays for later.

## 6. Thermal camera

Melexis **MLX90640** (32 × 24 pixels, ~$50–70) or **MLX90641** (16 × 12, ~$30–40), with
a small MCU on the module that reads it (it needs I2C at up to 1 MHz and a lot of
arithmetic per frame; the PDA's shared bus runs at 100 kHz) and sends temperatures over
the UART. Melexis's driver code is Apache-2.0 *(check)*. App: **Thermal**: a live
picture scaled up and dithered, the hottest and coldest spots, a crosshair reading, save
a picture with its temperatures. Uses: finding draughts, warm wiring, a sick animal.

**Done in the simulator 2026-12-06** (user: the MLX90640's 55° version, an RP2350 on the
module; `docs/thermal.md`): the link `os/therm_proto.c` (frames in two parts, each
acknowledged), the session `os/thermal.c`, the module's logic `modules/thermal/src/` shared
with the fake `sim/thermal_fake.c`, its firmware `modules/thermal/rp2350/` (XIAO RP2350 +
Melexis's library, compiles), the **Thermal** app (`apps/thermal`, PNG + CSV in
`PDA/thermal/`, `os/png_write.c`); tests `tests/unit/test_thermal.c`,
`tests/ui/thermal.txt`. Untested on hardware.

## 7. Fingerprint reader

A UART fingerprint module that stores and matches prints itself (the R503 kind, ~$15–25),
so prints never leave the module. App: the **Security** app gains "unlock with a
finger" next to the password, for showing private records. Needs care: the password must
always work as well, and a lost or broken module must never lock anyone out.

**Done in the simulator 2026-12-06** (user: also a new device lock; `docs/fingerprint.md`):
the R503's protocol `os/fp_proto.c`, the service `os/fprint.c` (no MCU on the module), the
lock screen `os/lock.c` (Security ▸ Lock at power-on), Security's Fingerprints page, a
finger answering any password question (`priv_unlock`); the fake reader
`sim/fprint_fake.c`; tests `tests/unit/test_fprint.c`, `tests/ui/fingerprint.txt`. The
password always works. Untested on hardware.

## 8. Maker / lab module

**Built in the simulator 2026-12-06: `docs/maker.md`.** The user chose I2C chips with no
MCU (an ADS1115 at 0x49, a TCA9534 at 0x20, the UART through level shifters), the module
API for any module (`pda.h` revision 7), and Meter as a Lua package
(`sdk/examples/meter.pda`).

For tinkerers: an **ADS1115** 4-channel ADC (strapped to 0x49), the UART brought out
through a level shifter (3.3 V / 5 V selectable) to a header, and a few GPIOs from a
small I/O expander (at a free address). Apps: **Serial Terminal** (talk to another
board's console), **Meter** (voltages, a simple chart, CSV log), and above all Lua apps
that drive the pins. It only makes sense once the module API (shared item 3) exists, and
then it shows that API off.

## 9. Cellular (SMS)

An LTE-M / NB-IoT module (SIMCom SIM7080G, Nordic nRF9151) with a SIM holder and an
antenna, driven by AT commands over the UART. App: **Messages** (SMS conversations,
contacts from Address), perhaps clock setting from the network. The hardest module by
far: carrier approval, radio certification, SMS support differs by network and country,
and a modem's transmit peaks need its own power design from VBAT. Track it in
`docs/licensing.md` before starting.

**Done in the simulator 2026-12-07** (SMS only, a SIMCom A7670 LTE Cat-1 modem instead of
LTE-M, no MCU on the module): `docs/cellular.md`. Names and recipients from Address Book
added the same day.

---

## Suggested order

1. **Environment sensors**: smallest, no protocol, tests the module API and the
   power-while-open flag.
2. **Camera + QR**: the most useful to users, and its QR service also benefits Wi-Fi
   setup, Address and Date Book. Start with the simulator: a fake camera that "sees"
   QR codes from a script command (`camera code WIFI:...`), so the QR service and the
   apps are built and tested before the XIAO arrives.
3. **GPS**, then the **keyboard sled** (once the enclosure exists).
4. The rest as interest allows.

This list is a plan only. Each chosen module gets its own protocol document (like
`docs/meshtastic.md`), an entry in `docs/expansion.md`'s known modules, its decisions in
`docs/decisions.md`, its parts in the parts list, and its licences in
`docs/third-party.md` and `docs/licensing.md`.
