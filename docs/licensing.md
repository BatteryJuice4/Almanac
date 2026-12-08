# Selling the device: licensing and certification checklist

Things that could stop the Almanac from being **sold commercially**, and what each one
needs. Keep this up to date: when a library, radio, file format, logo or name is added,
check it here as well as in `docs/third-party.md` (which lists the licenses one by one).

This is an engineering checklist, not legal advice. Items marked **verify** rest on
facts that may have changed or that I could not confirm from the repository. Before
selling, check them against the current source (the license text, the organisation's
website) or with a lawyer.

Status key: ✅ fine as planned · ⚠️ action needed before sale · ❌ blocks sale if ignored

## 1. Software licenses

| Item | Status | What it means | Action |
|---|---|---|---|
| **BTstack** (Bluetooth stack) | ⚠️ / ❌ | BlueKitchen's own license is non-commercial. The Pico SDK's `src/rp2_common/pico_btstack/LICENSE.RP` allows any use, including commercial, "with or integrated into" Pico W, Pico 2 W and **RM2** and the products that customers make from them. A board with a **bare CYW43439 chip is not covered**. | **Rev 1 keeps the RM2 module** (decided 2026-11-20, `docs/decisions.md`). Rev 0 and the test board are a Pimoroni Pico Plus 2 W, which should be covered through its RM2 (confirm the module on Pimoroni's spec sheet, 2026-11-24). If the RM2 is ever dropped: buy a BlueKitchen commercial license, or change the Bluetooth stack. |
| **cyw43-driver** + the CYW43439 Wi-Fi/Bluetooth firmware blobs | ⚠️ | `lib/cyw43-driver/LICENSE.RP`: may only be used with Raspberry Pi chips (the RP2350 qualifies). Binary redistribution must reproduce its copyright notice and disclaimer in the documentation. | Put the notice in the product's license document (see "Notices" below). |
| **Permissive libraries:** Pico SDK, lwIP, littlefs (BSD-3-Clause), FreeRTOS, TinyUSB, Lua (MIT), FatFs (1-clause BSD-style), TJpgDec (ChaN's terms: free, keep the notice) | ⚠️ | These all allow commercial use. BSD and MIT require their copyright notices and license text to ship with binaries. | Same notices document. |
| **Native apps' toolchain libraries** (2026-11-26): newlib-nano in C apps, Rust's `core` / `alloc` / `compiler_builtins` in Rust apps | ✅ | Linked into each app's `app.bin` by the SDK's build, not into the firmware. BSD-style and MIT/Apache-2.0: commercial and closed-source apps are fine; whoever ships an app carries the notices. | Say so in the SDK docs' packaging chapter when apps are sold. |
| **Meshtastic** (Phase 8) | ❌ if done wrong | The Meshtastic protobuf definitions and firmware are **GPL-3.0** (**verify** the license of the `meshtastic/protobufs` repository when Phase 8 starts). Compiling code generated from them into the PDA firmware would probably make the whole firmware GPL-3.0. That would allow sale, but the source would have to be published. It would also **clash with BTstack's license**, whose restrictions GPL-3.0 does not allow, so that firmware could not be legally distributed at all. | Keep GPL code **out of the PDA firmware**. Options: (a) ask the Meshtastic project for a permission or exception; (b) write our own encoder/decoder for the serial API from its documented wire format, without copying the `.proto` files (**verify** with a lawyer that this is enough); (c) put the GPL code only on the module's own MCU and use a simple protocol of our own on the UART. **Chosen: (c)** (user, 2026-11-21; docs/decisions.md). Done on the PDA side: `os/mesh_proto.c` speaks our own protocol (`docs/meshtastic.md`), written from scratch, with no Meshtastic code, `.proto` files or generated code. |
| **Meshtastic firmware on the expansion module** | ⚠️ | Selling a module preloaded with GPL-3.0 firmware is allowed if its source is provided (or a written offer is made). | Ship the source link and license with the module. |
| **Our own code** | ⚠️ | The repository has no LICENSE file yet. | Choose one. For a commercial product, anything works as long as it is compatible with BTstack's terms, which rules out GPL for code linked with BTstack. Choose a permissive license for `sdk/include/pda.h` and the SDK examples so third parties can sell closed-source apps. |
| **exFAT** (FatFs `FF_FS_EXFAT 1`) | ⚠️ **verify** | In 2019 Microsoft published the exFAT specification and added exFAT to the Open Invention Network's Linux System Definition. That protects OIN members' Linux systems, but it is unclear whether it covers a FreeRTOS device. Commercial embedded products have usually licensed exFAT from Microsoft. FAT32 and long file names are not an issue (the relevant US patents have expired; **verify**). | Before selling, do one of these: confirm coverage, license exFAT, or build with `FF_FS_EXFAT 0` (cards over 32 GB would then need reformatting to FAT32 on a PC). |
| **Qt 6** (Almanac Desktop) | ⚠️ | LGPL-3.0. Allowed in a closed-source or sold app if Qt is linked dynamically (done), its license text ships with the app, users can swap in their own Qt build, and Qt itself is not modified (or its changes are published). It never touches the device's firmware. | Before the first desktop release: add the LGPL notice and Qt's third-party notices to the installers (`windeployqt` / `macdeployqt` bundles keep Qt as separate libraries, which is what the LGPL needs). |
| **NFC driver** (ST25R3916B, 2026-11-24) | ✅ | Our own driver, written from ST's datasheet. ST's RFAL library is **not** used: its packages come under ST's proprietary SLA licenses (**verify** the terms if it is ever adopted). No NFC code from other projects (several open NFC tools are GPL). | Keep it that way; record any NFC library in `docs/third-party.md` first. |
| **Audio module and Voice Memo** (2026-12-06, `docs/audio.md`) | ✅ | WAV and IMA ADPCM are open formats; the ADPCM coder is our own code from the IMA's public 1992 recommendation (no patents known; the algorithm is over 30 years old). The module's firmware uses Espressif's ESP-IDF (Apache-2.0) on the module only, never in the PDA firmware; the XIAO ESP32S3 is a pre-certified radio module (Wi-Fi/BT off and unused in this firmware: **verify** whether its certification still has to be cited). | Ship ESP-IDF's Apache-2.0 notice (and its NOTICE file) with the module. |
| **Fingerprint reader** (R503-type module, 2026-12-06, `docs/fingerprint.md`) | ✅ / **verify** | Our own code for the module's serial protocol, written from its user manual (a published interface; no vendor SDK or code used). The prints are kept and matched inside the module and never reach the PDA or the card. Fingerprint matching is a patented field in general: the matching is the module maker's, sold with the module; **verify** that a product built around a bought module needs nothing more. Selling to the EU: a fingerprint used only on the user's own device for their own unlocking is generally outside the GDPR's scope (no controller processing it), but **verify** if the device or an app ever sends anything about prints elsewhere. No radio. | Name the module's maker only in the documentation. |
| **Thermal camera module firmware** (RP2350, 2026-12-06, `docs/thermal.md`) | ✅ | Our own code plus the pico-sdk (BSD-3) and Melexis's MLX90640 library (Apache-2.0, unmodified) on the module only, never in the PDA firmware. No radio (the XIAO RP2350 has none). Saved pictures are PNG (open, no patents) and CSV. "Melexis" appears in the documentation only, never in the UI. | Ship the Apache-2.0 licence and the pico-sdk's BSD notice with the module. |
| **Keyboard sled firmware** (CH32V003, 2026-12-06, `docs/keyboard.md`) | ✅ | Our own code plus ch32fun (MIT) for the chip's startup and registers; WCH's own SDK (its EVT examples) is not used. The link is our own protocol carrying USB HID boot reports: the HID usage tables are a public USB-IF document, used without the USB logo or a USB connection. | Ship ch32fun's MIT notice with the sled. |
| **Sensor drivers** (SHT4x, BME280, SCD41; Environment Sensor module, 2026-12-01) | ✅ | Our own MIT drivers written from the datasheets (`third_party/{sht4x,bme280,scd4x}-driver`). Bosch's BME280 API and Sensirion's drivers (both BSD-3) are not used. | Nothing to do. |
| **MIFARE Classic support** (read with known keys) | ⚠️ **verify** | Its cipher (Crypto-1) is implemented from the published academic description, not from GPL code such as crapto1. The cipher dates from the 1990s; **verify** that no patents still apply. "MIFARE" is an NXP trademark: describe compatibility in plain terms ("reads MIFARE Classic® cards") per NXP's guidelines, never in the product name. No key cracking is included. | Check NXP trademark guidelines; patent check before sale. |
| **mbedTLS** (Mail, 2026-12-05; later Weather) | ⚠️ | Apache-2.0 (the Pico SDK's copy; mbedTLS is dual Apache-2.0 / GPL-2.0-or-later: we use it under **Apache-2.0**, never GPL). Notice needed. | Add to the notices document. |
| **libssh2** (Terminal's SSH, 2026-12-05) | ⚠️ | BSD-3-Clause, unmodified submodule. Its copyright notice and disclaimer must be reproduced in the documentation. Its crypto is our mbedTLS (Apache-2.0); no OpenSSL or GPL code. SSH as a protocol has no licensing or patent issues known to us. | Add to the notices document. |
| **Mozilla CA certificate list** (Mail's trusted roots, `docs/mail.md`) | ⚠️ | MPL-2.0 data file (Mozilla NSS 3.133's TLS server roots, 2026-12-05, in `assets/gen/ca_roots.c`). MPL is file-level: shipping it unchanged in the firmware is fine with a notice and a pointer to its source. | Notice + source link; update the list with firmware releases. |
| **OpenSSL** (simulator only, Mail) | ✅ | Apache-2.0; linked only into `pda-sim`, never into the firmware. | Nothing for the device. |
| **Third-party Lua apps** | ✅ | Apps are separate works installed by the user. | Nothing; the app author is responsible for their own app's license. |

### Notices

Before the first sale, add a license document to the box or download page, and
ideally an "About ▸ Licenses" screen on the device. It must contain the copyright
notice and license text of every library in `docs/third-party.md` that ships in the
firmware, and the cyw43-driver `LICENSE.RP` notice.

## 2. Radio and product certification (needed to sell legally, separate from licenses)

| Item | Status | Notes |
|---|---|---|
| **FCC / ISED (US, Canada), CE-RED (EU), UKCA, …** for Wi-Fi/Bluetooth | ⚠️ | The **RM2 is a pre-certified module** with modular approvals (**verify** the regions on Raspberry Pi's RM2 product page). Using it per its integration rules (antenna keep-out, unchanged RF section) means the radio does not need full intentional-radiator testing again. A bare CYW43439 would require full certification for each region, which is expensive. That is a second reason to keep the RM2. The device still needs **unintentional-emissions testing** (FCC Part 15B, CE EMC), and its label must name the module ("Contains FCC ID: …"). |
| **Meshtastic LoRa module** | ⚠️ **verify** | It is an intentional radiator in its own right. Check whether the XIAO nRF52840 and the Wio-SX1262 carry modular approvals for each sale region, and the LoRa band rules (US 915 MHz, EU 868 MHz duty cycle). |
| **Bluetooth SIG qualification** | ⚠️ **verify** | Selling any product that uses Bluetooth, or using the "Bluetooth" name or logo, requires Bluetooth SIG membership (Adopter level is free) and a product declaration, which carries a fee (several thousand US dollars; check the current fee schedule and small-company options). The RM2's existing qualification (**verify** its QDID) can be referenced, which keeps testing to a minimum, but the declaration fee is still due. List the profiles the firmware uses in the declaration: GATT, and since 2026-11-21 HID over GATT (host role) for keyboards (**verify** whether that adds testing). The phone link (2026-11-21) is our own GATT service (`docs/link.md`) with no SIG profile. |
| **NFC (13.56 MHz reader)** | ❌ if ignored | The ST25R3916B is a chip, not a pre-certified module: the device is an intentional radiator at 13.56 MHz and needs its own testing (FCC Part 15.225, ETSI EN 300 330 for CE-RED, and the others per region; **verify**). The "N-Mark" logo and "NFC Forum certified" need NFC Forum membership and certification; plain "NFC" in the UI is common practice (**verify**). | Budget for 13.56 MHz testing with the device's EMC tests. |
| **Wireless charging (Qi)** | ⚠️ **verify** | Calling it "Qi" or showing the Qi logo needs Wireless Power Consortium certification of the device (and usually membership). Without it, say "wireless charging" only. The receiver also falls under the region's EMC and safety rules (and FCC Part 18 or 15 depending on the design; **verify**). | Decide before marketing: certify, or avoid the name. In the UI, say "wireless". |
| **GPS module (GNSS receiver)** | ✅ / **verify** | Receive-only (u-blox MAX-M10S, 2026-12-06, `docs/gps.md`): no transmitter, so no radio licence; the module and the device still need the EMC tests above. The NMEA 0183 sentence format is read by our own code (`os/nmea.c`); the standard's document is NMEA's copyright and was not copied. "u-blox" appears only in the documentation, never in the UI. | **Verify** the receive-only status per region with the module's EMC tests. |
| **Cellular module** (SIMCom A7670, 2026-12-07, `docs/cellular.md`) | ❌ if ignored / **verify** | The A7670 is a pre-certified modem module (check its FCC/CE/regional approvals for the variant chosen), but a product with a cellular radio usually also needs **carrier / network approval** (e.g. PTCRB or GCF, and some carriers' own) and, in the US, FCC labelling for the module plus SAR testing if worn against the body (**verify**: a handheld used at arm's length may still need SAR). The SIM holder and antenna must follow the modem's integration rules. Our own code only (AT commands and SMS coding from the public 3GPP specs TS 23.040 / 23.038 and SIMCom's AT manual); no vendor code. Plan: sell the module separately and later than the PDA. |
| **Wi-Fi Alliance** | ✅ / **verify** | Using the Wi-Fi CERTIFIED logo needs certification. Calling the feature "Wi-Fi" in the UI is common practice without the logo; **verify** their trademark guidelines. |
| **USB VID/PID** | ⚠️ | The firmware currently uses Raspberry Pi's VID with the Pico SDK's own CDC PID (`board/usb_pico.c`). A product needs its own PID. Raspberry Pi gives out PIDs under its VID for RP-based products (**verify** how to apply). Showing the USB logo would need USB-IF membership; it is not needed to use USB. |
| **microSD** | ⚠️ **verify** | The SD Association requires a license for the SD/microSD logos, and may require a host license for commercial products that use the SD interface (the project uses SPI mode). Check the current SDA policy. |
| **Safety, environment, battery** | ⚠️ | Li-ion battery shipping (UN38.3 test summary from the cell supplier), RoHS, WEEE (EU take-back), and battery/charger safety (IEC 62368-1 is the usual standard). These are not licenses but are needed to sell. |

## 3. Names and trademarks

| Item | Status | Notes |
|---|---|---|
| Palm, Palm OS, Graffiti, HotSync, Springboard | ✅ | Not used in the name, UI or code (CLAUDE.md §9). Keep it that way: "Beam" is a generic word, but avoid "HotSync" and "Springboard" in the UI. |
| **Product name** | ⚠️ **verify** | The working name was "Pico PDA"; "Raspberry Pi" and very probably "Pico" (for its boards) are Raspberry Pi Ltd trademarks, so it was dropped (2026-11-22). The placeholder is now **"Almanac"**, which has **not been checked**: it is a common word and other products use it, so search trademarks in each sale region (software, electronics classes) before release. Saying the device is built on the RP2350 is fine factually; Raspberry Pi's "Powered by Raspberry Pi" program and trademark rules cover how that may be shown on packaging. The repository folder (`Pico-PDA`), some code identifiers (`EXP_VENDOR_PICO_PDA`) and file names still say Pico; users do not see them. |
| "Meshtastic" | ⚠️ **verify** | A trademark of the Meshtastic project. Saying "works with Meshtastic" or "Meshtastic-compatible" on a product needs their guidelines checked. |
| "IrDA" | ⚠️ **verify** | The Infrared Data Association's name and logo (2026-11-26). Beaming uses IrDA SIR's physical layer with our own protocol on top; the UI never says "IrDA". Do not claim IrDA compliance or show the logo without checking the association's rules (it is largely inactive; check who holds the marks now). |
| "QR Code" | ⚠️ **verify** | A registered trademark of DENSO WAVE (2026-12-05: the Camera app's Scan, `docs/qr.md`). DENSO WAVE does not exercise its QR code patents (the symbology is ISO/IEC 18004), but asks that the word mark be acknowledged. The Camera's About text says "QR codes"; elsewhere the UI says "code". | Add "QR Code is a registered trademark of DENSO WAVE INCORPORATED" to the notices document and the manual; **verify** their current guidance. |
| Fonts, icons, sounds | ✅ | All original (`assets/`), drawn natively. Never import Palm or other proprietary assets. |

## 4. Network services

| Item | Status | Notes |
|---|---|---|
| `pool.ntp.org` (Set Clock over Wi-Fi) | ⚠️ | The NTP Pool asks makers of commercial devices to get a **vendor zone** (e.g. `almanac.pool.ntp.org`) rather than hard-coding `pool.ntp.org`. Request one before release and change `SNTP_SERVER` in `board/wifi_pico.c`. |
| **Mail providers** (Mail app, 2026-12-05) | ⚠️ **verify** | The device signs in to the user's own mail servers with standard IMAP/SMTP; no provider SDK, key or terms of service apply to the device maker. Preset names (Gmail, iCloud, Fastmail, Yahoo) are trademarks used only to label settings: **verify** that nominative use in a menu is fine. Outlook.com needs OAuth (a registered app, Microsoft's terms): not done on the device. |

## Before the first sale

- [ ] Rev 1 uses the RM2 module (BTstack license, radio certification).
- [ ] License notices document (and About ▸ Licenses screen) complete.
- [ ] Our own LICENSE chosen; SDK headers permissive.
- [ ] Meshtastic client contains no GPL code (or the plan is cleared with a lawyer).
- [ ] exFAT covered or disabled.
- [ ] Own USB PID.
- [ ] Bluetooth SIG declaration filed.
- [ ] FCC/CE and other regional testing done for the device (including NFC at 13.56 MHz), and for the LoRa module if sold.
- [ ] Wireless charging: WPC (Qi) certification, or no "Qi" name or logo.
- [ ] MIFARE trademark wording and Crypto-1 patent check.
- [ ] Product name and trademark use checked ("Almanac", "Meshtastic", "Bluetooth", "Wi-Fi", microSD logo).
- [ ] NTP vendor zone.
- [ ] Battery, RoHS, WEEE and safety paperwork.
