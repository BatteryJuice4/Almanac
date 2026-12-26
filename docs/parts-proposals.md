# Parts proposals: front light, Qi receiver, NFC near the coil

**All three accepted by the user, 2026-12-25** (`docs/decisions.md`); the NFC clamp's voltage is still to choose.

Written 2026-12-25 (the no-hardware plan, item 2) for the user to choose from: CLAUDE.md §8's open items 1 and 3.
**Nothing here is decided**; prices are from web searches on 2026-12-25 and change often. Each part says
what has to be checked on a board.

## 1. The front light (§8 item 1)

### A ready-made front-lit panel
The only one found for the LS044Q7DH01 is still **Azumo's 12561-06**: Azumo's light film bonded to the
Sharp panel under a cover glass, **one LED**, 3.0 V, 6-180 mW, about 20 nits at 180 mW, -20 to +70 °C
(Azumo's data sheet and product specification 15743-01, 2024-04-10). It was set aside on 2026-11-26 for its
price (about $200-300 a unit, more than the whole device), and nothing found today changes that. If it were
ever used, its single 3 V LED could not run from the TPS61160 (a boost cannot drive one LED below the
battery's voltage): it would need a current sink or a small linear LED driver instead.

**Proposal:** keep our own corner LEDs (the 2026-11-26 decision, option A) and ask Azumo for a quote only if
a batch of 100+ is planned.

### The LEDs
They sit off the board, at the screen's corners, on the 2-pin cable to J4, so they are fitted by hand
anyway: an LCSC part number is not needed.

| | QT Brightek QBLP617-IW (G2) | Lite-On LTW-C193DS5 |
|---|---|---|
| Shape | right-angle **side view**, white, 0602 | 0603 chip LED (LCSC C161619); check whether it is top or side view |
| Current | sorted at 5 mA or 20 mA (made for edge lighting) | 5 mA test point |
| Forward voltage | about 2.9-3.1 V (datasheet to check) | 2.70-3.15 V at 5 mA (sibling LTW-C193TS5's bins) |
| Where | DigiKey | LCSC |

**Proposal: QBLP617-IW**, the 5 mA sort. A side-view LED shines *across* the screen's face, which is what
corner lighting needs; a top-view one would shine at the viewer. Four in series: about 12 V, well inside the
TPS61160's range.

**Current:** the Rev 0 schematic has a 22 Ω sense resistor, **9.1 mA** at full duty (0.2 V / 22 Ω). With
the 5 mA sort that is above its sorting point but inside the part's rating (to check in its datasheet); for
the 5 mA sort exactly, 39 Ω. Estimate at 9.1 mA: 12 V × 9.1 mA ≈ 110 mW at the LEDs, about 135 mW from
the battery at 80 % efficiency, **about 37 mA at 3.7 V** with the light full on (PWM lowers it; at 5 mA
about 20 mA). The resistor is the one value to tune on the board: 10 Ω for 20 mA if it is too dim. To check on the board: how even the light is across 4.4", whether 5 mA is bright enough,
the LEDs' glare at the bezel, and the TPS61160's CTRL start-up timing (PWM mode, not its one-wire mode).

## 2. The Qi receiver for the final board (§8 item 3)

Rev 0 uses a ready-made 5 V receiver module on a connector (2026-12-21). For the final board:

| | TI **BQ51013C** | Renesas P9222-R | ST STWLC38 |
|---|---|---|---|
| Status | active; TI: "a drop-in replacement" for the BQ51013B, Qi (WPC) 1.3 | **obsolete**, end-of-life notice 2025-07-02 | active |
| Power | 5 W, 5 V out (an LDO after the rectifier) | 5 W | 15 W receive, 5 W transmit |
| Package | VQFN-20 (4.5 × 3.5 mm) or DSBGA | WLCSP-40 | WLCSP-40, 2.1 × 3.3 mm, 0.4 mm pitch |
| Firmware | none: works on its own | I2C | I2C, firmware patches from ST |
| Price | to check (the B was about $2.50-3.10 at 10) | - | about $4.6-4.9 at 10 |

**Proposal: BQ51013C.** It needs no firmware (the OS already only reads a "power present" line), gives the 5 V
the BQ25185's input wants, comes in a package JLCPCB can place without a fine-pitch wafer, and it is the
active successor of the part already in the parts list. The STWLC38's 15 W and transmit mode are more than a
PDA charging at 500 mA needs, and it brings ST's firmware with it. The P9222-R is out (end of life).
Whichever chip is chosen for the board (§8 item 4) does not change this: the receiver only feeds the
charger. To check: the C's datasheet (package options, foreign-object detection settings) and its price.

## 3. The NFC antenna near the Qi coil (§8 item 3)

### What the chip can take
ST25R3916B datasheet (DS13541 Rev 8, table 122, absolute maximum ratings, referenced to VSS):
- **RFO1 / RFO2** (the antenna drivers, pins 13 and 15): **-0.3 to 6 V**.
- **RFI1 / RFI2** (the receiver, pins 22 and 23) and **AAT_A / AAT_B** (pins 18 and 19): **-0.3 to 5 V**.
The **-0.3 V** floor matters most: a coil-induced swing below ground reaches the pins' protection
diodes, even when the chip is powered down.

### What ST says
- ST's application note **AN5364** protects ST25 *tags* from Qi chargers with a capacitor in series between
  the antenna and the chip: it keeps the charger's 100-200 kHz off the pins while barely detuning 13.56 MHz.
- On ST's forum, one ST engineer says NFC *readers* are generally not affected by Qi chargers (tags are);
  another, answering a reader (ST25R3920B) that failed after an hour beside a charger, asks for every supply,
  antenna and AAT pin to be measured in each state: powered down, NFC on, Qi pinging, Qi charging.
- **AN5592** (single-ended antenna matching for the ST25R3916) covers the matching and AAT network.

### Proposal
1. **The matching network already helps:** its series capacitors (tens to hundreds of pF) are a high
   impedance at 100-200 kHz. Keep the EMC filter's and matching network's values as ST's reference design
   gives them, and make sure nothing gives the charger's frequency a low-impedance path to the pins.
2. **Add clamps on Rev 0's NFC flex connector side:** a low-capacitance ESD/TVS pair on the antenna lines
   (under 1 pF each, so 13.56 MHz is not detuned), to catch both polarities. One small part, about $0.10.
3. **Keep the firmware rule** (done 2026-11-26): NFC listening and Wake on NFC tap stay off while on a
   pad (`HAL_PWR_WIRELESS`).
4. **Measure at Rev 0 bring-up**, as ST's engineer lists: RFO1/2, RFI1/2, AAT_A/B and VDD against VSS with a
   scope, in all four states, on two or three different chargers (a 15 W one too, since the device cannot
   choose its pad), with the NFC loop at its planned ≥ 10 mm from the coil. **Pass:** every pin stays inside
   -0.3 to 5 V (RFO: 6 V) with margin. If not: AN5364's series capacitor adapted to the reader, more distance,
   or a ferrite between the two.
5. **The charger's foreign-object detection** must not see the NFC loop as a foreign object: check on the
   same chargers that charging starts and stays on.

## Sources
- Azumo: [12561-06 product page](https://www.azumotech.com/products/4-4-monochrome-display-12561-06/),
  [data sheet](https://www.azumotech.com/uploads/2020/08/12371-01_T3_Sharp-4.4_12561-06_FLP-Data-Sheet.pdf).
- LEDs: [QT Brightek QBLP617 R/A G2](https://www.digikey.com/en/product-highlight/q/qt-brightek/qblp617-r-a-g2-series-leds),
  [Lite-On LTW-C193DS5 at LCSC](https://www.lcsc.com/product-detail/C161619.html).
- Qi: [TI BQ51013B / C](https://www.ti.com/product/BQ51013B), [Renesas P9222-R](https://www.renesas.com/en/products/p9222-r),
  [ST STWLC38](https://www.st.com/en/power-management/stwlc38jrm.html), [ST eStore price](https://estore.st.com/en/stwlc38jrm-cpn.html).
- NFC: [ST AN5364](https://www.st.com/resource/zh/application_note/an5364-how-to-protect-st25-tags-from-wireless-power-charging-stmicroelectronics.pdf),
  [ST community thread](https://community.st.com/t5/st25-nfc-rfid-tags-and-readers/how-to-protect-nfc-readers-chip-st25r3920b-when-co-working-with/m-p/66918),
  [ST AN5592](https://www.st.com/resource/en/application_note/dm00755008-st25r-single-ended-antenna-matching-stmicroelectronics.pdf),
  the ST25R3916B datasheet DS13541 Rev 8 (saved locally, not in the repository).
