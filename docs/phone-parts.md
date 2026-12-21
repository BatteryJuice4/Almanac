# The flip phone's parts, on paper

A first look at the phone's parts (`docs/phone.md`) and whether **two weeks of standby with cellular on and
VoLTE** (user, 2026-12-20) is realistic. Written 2026-12-21 (the overnight plan, item 2) from datasheets,
vendor pages and forum reports found on the web; **nothing here has been measured**, and figures marked
*(check)* still need the part's current datasheet. Prices are left out until the parts list is made.

## The short answer
- **Standby alone: yes, with about 1,000 mAh**, if the modem sleeps at about 2 mA or less at the network's own
  paging cycle. The modem is two-thirds or more of the standby current, so it decides the battery.
- **Two weeks of light use** (a few calls a day, some screen time) needs **about 1,500 mAh**. That is the size of
  today's larger flip-phone batteries; the enclosure must allow for it.
- **The bigger risk is not current but VoLTE acceptance:** carriers decide which devices may make VoLTE calls
  (IMS profiles in the modem's firmware, and in some countries a list of approved devices). A modem that idles
  well but has no profile for the user's carrier **cannot make calls at all** where 2G/3G are gone. This has to
  be tested with the user's own SIM before the modem is chosen.

## The modem

| Kind | Examples | Sleep (paging, DRX 1.28 s) | Voice | For |
|---|---|---|---|---|
| **LTE Cat-1bis** (one antenna) | SIMCom A7670 / A7672 family; Quectel EG915U, EG915Q, EG800K; Neoway N706; u-blox LENA-R8 | **1.1-3 mA** by part: LENA-R8 1.1 mA averaged with its low-power mode; EG915Q family 1.1-2.2 mA; EG800K-EU and N706 about 3 mA | VoLTE on most *(check each variant)* | **Now**: small, cheap, low current, ordinary phone SIMs |
| **5G RedCap** (NR-Light, 3GPP Rel. 17) | Quectel RG255C; SIMCom SIM8230 | RG255C about 2 mA sleep (a distributor's figure), 21-28 mA idle; SIM8230 not found | **VoNR/VoLTE optional** on the RG255C; SIM8230 not found | **Later**, when an area is 5G-only (stand-alone 5G without LTE) |

Notes:
- Datasheet "idle" (13-28 mA) is the modem awake doing nothing; **"sleep" with DRX is what standby sees**. The
  network sets the paging cycle (1.28 s or 2.56 s are usual); 2.56 s roughly halves the paging part. PSM and long
  eDRX stay unused: they delay incoming calls by minutes (`docs/phone.md`).
- Poor signal raises every figure; measure at good and poor signal (`docs/bringup.md` can hold the states).
- **5G-only:** a RedCap module also does LTE, so it works everywhere a Cat-1bis does, at higher idle current, size
  and cost, and with voice still optional. **Recommendation: Cat-1bis with VoLTE for the first phone**, with the
  modem's power, UART, audio and antenna kept in one corner of the board so a RedCap module can replace it in a later
  revision. Whether any operator near the user plans to turn LTE off is *(check)*: none is known to us.
- The modem's audio (PCM or analog) must reach the earpiece, speaker and microphone (`docs/phone.md` "Calls"), and
  its **RI** and **DTR** need lines to the main chip (RI to wake it; DTR for `AT+CSCLK=1` modem sleep).

## The main chip
Open for every device (CLAUDE.md §8 item 4). What the phone needs from it: a sleep that keeps RAM and PSRAM
(self-refresh) and wakes in well under a second on the modem's RI, a key, the lid or the clock.
- **RP2350B:** `hal_power_nap()` (system clock stopped, SRAM kept) is written into the plan but unmeasured; the
  budget below assumes 0.3-0.5 mA with PSRAM, as `BATTUSE_MA_NAP` does.
- **ESP32-S31:** light sleep keeps the CPU's state; its current is in datasheet section 4.1.4.6 *(check: the
  pre-release datasheet's snippets found did not give it)*, plus the PSRAM's standby.
Either way the chip is the second-largest part of standby, so its measured sleep (with PSRAM) is the second number
to get.

## The screens
- **Main screen (2.8", 240 × 320, color, chosen 2026-12-19):** off while closed, so it adds nothing to standby;
  it sets the time open. Two kinds:
  - a **TFT with a backlight** (ST7789-class): cheap and common, readable indoors; the backlight is most of the
    awake current (about 15-30 mA *(check)*);
  - a **color memory LCD**: readable in sun, tiny current, duller colors. The firmware already drives the JDI
    LPM027M128C (2.7", **240 × 400**: one size off the chosen 240 × 320, which the OS handles since it reads the
    size at run time; the phone's layout would need a look at 400 rows).
- **Lid screen (1.3"-1.5", black and white):** front-lit e-paper (1.54", 200 × 200, SSD1681; no current while it
  holds a picture, a little for each change) or a memory LCD (Sharp 1.28", 128 × 128: microwatts while still, plus
  its EXTCOMIN toggle). Updating the time once a minute, either averages **tens of µA** *(check with the chosen
  part)*: small next to the modem.

## Standby estimates (closed, cellular on, lid showing the time)

| | A: low | B: typical | C: RedCap |
|---|---|---|---|
| Modem asleep, DRX 1.28 s | 1.1 mA | 2.2 mA | 2.0-3.0 mA |
| Main chip asleep, with PSRAM | 0.3 mA | 0.5 mA | 0.5 mA |
| Lid screen, a change a minute | 0.02 mA | 0.05 mA | 0.05 mA |
| Everything else (regulator, lid sensor, keypad, wake logic) | 0.05 mA | 0.1 mA | 0.1 mA |
| **In all** | **1.5 mA** | **2.9 mA** | **2.7-3.7 mA** |
| **Two weeks of standby needs** | **500 mAh** | **960 mAh** | **900-1,230 mAh** |

**With use:** 10 minutes of calls a day (about 250 mA, `BATTUSE_MA_CALL`) adds about 40 mAh a day, and 30 minutes
of open use (screen lit, about 40 mA *(check)*) about 20 mAh a day: about **850 mAh over two weeks** on top of
standby. So set B with light use needs about **1,800 mAh**, set A about **1,350 mAh**; **about 1,500 mAh** is the
sensible target, and it is worth trying to reach set A's modem figure.

## What to do next (before any schematic)
1. **Choose the user's country and carrier** (a question for the user): it picks the modem's regional variant
   and decides VoLTE.
2. **Buy two Cat-1bis evaluation boards** (for example an A7672 and an EG915U/EG800 variant for that region) and
   wire one at a time to the PDA's expansion connector as the cellular module (`docs/cellular.md`): the OS already
   speaks to it. Check **VoLTE registration** (`AT+CIREG`, `cell_volte()`) and a real call with the user's SIM.
3. **Measure their sleep** with the PPK2 at the network's real paging cycle, good and poor signal, and a call
   (`docs/bringup.md`, `docs/power-log.md`). Choose the modem by these two results.
4. Measure the chip's nap with PSRAM on the Pico Plus 2 W (Phase 2), then size the battery from the measured
   total and the enclosure.

## Sources
- Quectel, *Why LTE Cat 1 and Cat 1 bis continue to drive cellular IoT connection growth* (EG915Q-family figures):
  https://www.dataweek.co.za/ex/Quectel_LTE_Cat1.pdf
- u-blox LENA-R8 data sheet (1.1 mA averaged idle with low power on):
  https://cdn.prod.website-files.com/66db0a16ec359c496fe320da/684c3f1aa1220c28148d13fb_LENA-R8%20data%20sheet.pdf
- Olimex's EG800K-EU board (3 mA sleep, 22 mA idle): https://linuxgizmos.com/olimex-brings-lte-cat-1-bis-connectivity-to-embedded-linux-systems/
- Neoway N706: https://www.conectronica.com/en/wireless/rf-components/neoway-n706-4g-lte-cat-1bis-module-for-iot-and-m2m
- Blues, LTE Cat-1 bis (VoLTE): https://dev.blues.io/blog/bridging-the-gap-lte-cat-1-bis-future-5g/
- Quectel RG255C series (VoNR/VoLTE optional, idle current): https://www.quectel.com/blog/document/5g-redcap-rg255c-series/
  and the preliminary specification https://quectel.com/content/uploads/2024/03/Quectel_RG255C_Series_5G_Module_Specification_V1.0.0_Preliminary_20240411.pdf?wpId=114147
- Satronel, RG255C LGA (26 mA idle, 2 mA sleep): https://satronel.com/products/wireless-modules/5g-modules-en/5g-quectel-modules-en/5g-redcap-sub-6-ghz-lga-module-quectel-rg255c-series.html
- SIMCom SIM8230: https://timestech.in/new-redcap-wireless-communications-modules-from-simcom-balance-5g-speed/
- GTI RedCap module specification (voice terminals: VoNR and VoLTE): https://www.gtigroup.org/Uploads/File/2023/06/25/u6497f1597499e.pdf
- VoLTE acceptance: Pine64 forum https://forum.pine64.org/showthread.php?tid=12560&pid=121481 ; Quectel forums
  https://forums.quectel.com/t/quectel-eg25-g-fails-to-make-gsm-and-volte-calls/28692 and
  https://forums.quectel.com/t/volte-on-eg25-g/13512 ; Fairphone support
  https://support.fairphone.com/hc/en-us/articles/31316888339730-Having-trouble-making-or-receiving-calls-VoLTE-4G-calling-diagnostics
- ESP32-S31 datasheet (sleep currents in section 4.1.4.6): https://documentation.espressif.com/esp32-s31_datasheet_en.pdf
