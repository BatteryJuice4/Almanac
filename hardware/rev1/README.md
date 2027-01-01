# Almanac Rev 1: the full main board (plan and drawing state)

Rev 1 is the board the device is sold on, with every part on it. **Its processor is not settled**: the ESP32-S31
is the provisional choice, confirmed only once a development board has run the OS's port (`docs/decisions.md`
2026-12-25); until then CLAUDE.md §10's RP2350B plan stands. **So Rev 1 is drawn in two steps** (user,
2026-12-28):

1. **Now: every block that doesn't depend on the processor** (below), copied from Rev 0 where it is the same, each
   ending in named signals at a processor sheet that is still empty.
2. **Once the chip is chosen:** the processor block (chip, flash, PSRAM, crystal, its regulator, the radio), the
   pin map (`firmware/devices/rev1/pins.h`), placement and routing.

Rev 0 tests the circuits meanwhile; anything its bring-up finds goes into Rev 1 before step 2.

## What Rev 1 takes from Rev 0 (reviewed 2026-12-28)

Every Rev 0 change since 2026-12-21 (`hardware/rev0/README.md`, `docs/history.md` 37-53), sorted.

### Needed on Rev 1
- **4 layers**, In1.Cu a solid ground plane, In2.Cu signals; every ground pin with its own via to the plane.
  Clearance 0.15 mm (the BQ25185's 0.4 mm-pitch pins need it); 0.3 / 0.6 mm vias; 0.15 mm tracks.
- **Net classes:** VSYS, VCHG_IN, BAT_CONN and the boost outputs in the Power class (0.4 mm); Rev 0 found BAT_CONN
  left at 0.2 mm.
- **Placement before routing:** every decoupling and power part within 3 mm of its pin, on the side of the pin it
  serves (Rev 0's second pass moved 29 parts); `hardware/tools/near.py` checks it.
- **TPS63802 loop as TI's layout example** (SLVSEU9 section 10): L1 across SW1/SW2, Cin at VIN, Cout at VOUT, drawn
  by hand and locked before the router runs. The charger's ISET / ILIM / TS parts on their pins' side, in pin order.
- **Parts whose tape or origin caught us out:** the IrDA part is the **TFDU4101-TR3** (side view; the TT3 is taped
  for top view); the side keys are **B3U-3000P** (C963349); the Samtec socket's footprint origin is its mouth, so
  the pick-and-place file uses body centres (`hardware/tools/jlc_cpl.py`).
- **The slot board** (`hardware/slot`, 1.0 mm, castellated) and Rev 0's land pattern for it, with the case lip over
  the bay's lower 10 mm and the click detent (`docs/expansion.md`). The final board takes the **-S** socket (30 µ"
  gold).
- **Silkscreen:** name and revision, the Source Location `github.com/BatteryJuice4/Almanac` (CERN-OHL-S), three
  fiducials; the logo only on the sellable board (`hardware/NOTICE.md`).
- **The antenna keep-out on all four layers** for the radio, as Rev 0 has for the module's.
- **Fab files from the same scripts:** `jlc_bom.py`, `jlc_cpl.py`, `jlc_gerbers.sh`; the pre-order checks of
  `hardware/FAB-REVIEW.md`; the order steps of `hardware/rev0/ORDERING.md`.
- **JLCPCB basic or preferred parts first**; each part's LCSC number looked up for stock before ordering. Final
  board: Standard assembly (both sides and the through-hole IR receiver), $1.53 per kind, so fewer kinds matter.

### Changes Rev 1 makes (already decided)
- **No TCA8418, no TCA6408:** the buttons on their own GPIOs, diode-ORed to one wake pin; every enable and status
  line on its own pin (Rev 0 needed the expanders for the module's 26 pins). The 74LVC125 buffers stay on sheet 11:
  they keep the cartridge's lines off the bus while its 3.3 V is switched off.
- **USB-C on the board, centred on the bottom edge**, with ESD protection and 5.1 kΩ CC pull-downs, device only.
- **Two 8 Ω speakers either side of the USB-C, the TLV320DAC3101 stereo codec, the 3.5 mm jack** near the bottom
  left, 10 mm in, with jack detection (`docs/audio-out.md`).
- **FM / AM radio: Si4732-A10** (the Si4735-D60 is not stocked by JLCPCB; user, 2026-12-28; I2C 0x11), the headphone cable as FM antenna, a ferrite loopstick for AM, audio
  into the codec, power-gated (`docs/radio.md`).
- **Qi: the BQ51013C on the board** (user, 2026-12-28: Rev 1 is the last test before the final board and the unit
  shown to backers) with the stacked NFC + Qi coil; NFC stays the ST25R3916B as Rev 0. Still to add: NFC clamps
  sized from the antenna's swing, once measured on Rev 0 (`docs/parts-proposals.md`).
- **Display boost: the fixed 5.0 V TPS610997** (WCSP) instead of the adjustable TPS61099.
- **Front light: QBLP617-IW**, four in series on the TPS61160, 22 Ω sense.
- **16 MB PSRAM** (in the processor block).

### Suggested, then decided (user, 2026-12-30)
- **The bring-up row** (done 2026-12-31): TP20-TP30 on sheet 2, eleven pads at 2.54 mm in one line on the back by
  the right edge (x 74.5, y 96-121.4), for a pogo-pin jig: GND, 3V3, VSYS, VBAT, VBUS, 5V_LCD, I2C SDA and SCL,
  DEBUG_TX / DEBUG_RX (two new pins of the processor's stand-in: its console UART), GND. The net names on the
  silkscreen beside them. On the board with `place.py --add` (adds the schematic's new parts, hand changes kept).
- **Two boards on a panel** (done 2026-12-31): `panel.py`, with KiKit (install line at its top). Side by side 8 mm
  apart, 5 mm rails top and bottom 3 mm off the boards (the parts that hang over those edges fit the gap), tooling
  holes and fiducials on the rails, 3 mm mouse-bite tabs at places clear of everything at an edge. 168 x 146 mm.
  Picture: `img/rev1-panel.png`. Run it on the routed board before the fab outputs.
- **One footprint for side and front keys: not possible.** No part is pressed both from the top and from the
  side; the side keys keep the right-angle B3U-3000P (no basic part does it). Instead (user, 2026-12-31) **the front
  keys are the TS-1088-AR02016** (C720477, a JLCPCB basic part, 3.9 x 3.0 mm, 2.0 mm tall, $0.05 against the
  PTS810's $0.58): no extended-part fee for that kind and about $4 less a board. The switch is 0.5 mm lower, so the
  test case's front buttons are 0.5 mm longer (`mech.py` SWITCH_H). Rev 0 keeps the PTS810.

### Rev 0 only
- The Pico Plus 2 W, its power option A and its 26-pin plan; the module's USB port; `routing-notes.md`.

## Drawing state
- **Step 1 started 2026-12-28** (`gen.py`, ERC 0): sheet 1 the processor's stand-in (U100, not a part: one pin per
  signal the other sheets need, collected from their labels) with the I2C pull-ups; **sheet 2 power with USB-C on
  the board** (HRO TYPE-C-31-M-12, 5.1k CC, SRV05-4 ESD; the enables' pull-downs that Rev 0's expander had);
  **sheet 6 buttons on their own pins**, diode-ORed to WAKE_INT; sheets 4, 5, 7, 8, 9, 10, 11 built by Rev 0's
  functions; sheets 3 and 12 as Rev 0's for now.
- Sheet 3 (2026-12-28): the fixed 5.0 V TPS610997YFFR (C2072359, DSBGA-6: our footprint from TI's YFF0006 land
  pattern in ../rev0/almanac.pretty) in place of the adjustable one and its divider; front light as Rev 0.
- Sheet 13, sound (2026-12-28): TLV320DAC3101 (C2651664) on a TPS22917-switched AOUT_3V3 with a TLV73318 for its
  1.8 V DVDD; speakers on SPLVDD/SPRVDD from VSYS, two JST SH plugs; a 4-pole PJ-320D-4A jack with headset
  detection (MICBIAS through 2.2k), 100 uF coupling, ferrite beads so the cable's ground is the FM antenna
  (FM_ANT), bidirectional ESD; the radio's audio into AIN1/AIN2 (RADIO_L/R: ERC warns until the radio sheet).
- Sheet 14, radio (2026-12-28): Si4732-A10 (C2155558) on its own TPS22917 rail (RADIO_EN), its I2C through two
  BSS138 pass gates so the bus never reaches it unpowered, RST pulled down, SEN low (0x11), 32.768 kHz crystal,
  FMI from FM_ANT through 100 pF and AMI from a loopstick on J120 through 470 nF (AN383). Sheet 13 changed to
  AN383's headphone antenna: LMATCH 270 nH on the cable's ground, 2.5 kOhm beads on L, R and mic, ESD over 1 pF
  behind the beads, 0.6 pF on the antenna. ERC clean.
- Sheets 13 and 11, a microphone (user, 2026-12-31): U101 is now the **TLV320AIC3110** (C544363, SLAS647C), the
  DAC3101 with a mono ADC on the same footprint: pin 4 DOUT (I2S_DOUT to the processor), 13/14 MIC1LP/MIC1RP take the
  radio as AIN1/AIN2 did, 15 MIC1LM takes the headset's mic through C145 (1 uF). **U104, a TDK T3902** PDM microphone
  (C3171752, DS-000357; KiCad's Knowles LGA-5 land pattern is the same), on AOUT_3V3 with C146, SELECT low, MIC_CLK and
  MIC_DATA to the processor; on the board's front at the bottom edge (`mech.py` MIC) over a 0.5 mm hole, a duct in the
  back shell to a pinhole. No earpiece. Sheet 11 gets the call audio: slot pins 25-28 (PCM CLK, SYNC, IN from the
  module, OUT to it) through **U105** (74LVC125A on EXP_3V3), R107-R109 pull-downs, D105 ESD (Rev 0's `block11(pcm=True)`;
  Rev 0 itself unchanged). ERC clean.
- Sheet 12, Qi (2026-12-28): BQ51013C (TI SLUSFU9A Figure 9-1) with the coil on J121 (TDK WR222230-26M8-G,
  27 uH, 22 mm round, 500 mA; stacked with the NFC loop), C1 47 + 39 nF C0G with a spare place, C2 1 nF; BOOT,
  COMM and CLAMP capacitors per section 9.2.1.2.4; ROS 20k and RFOD 200 Ohm with a second place each for the FOD
  calibration; current limit 0.49 A; TS 10k; QI_OFF (new processor pin) on EN1 + EN2 ends power transfer;
  QI_STAT divider as Rev 0. C1 and C2 are starting values: measure the coil in the case and recompute.
  ERC clean.
- Mechanical layout (2026-12-28): `mech.py`, every place the case touches (`python3 mech.py` checks it against
  Rev 0's board). Rev 0's outline and places, the fourth hole back in its corner (76.5, 126.5), USB-C centred with its
  front 1.6 mm past the edge, the speakers either side, the jack 13 mm from the case's left side. Keep free for the
  case: 5.6 mm round each hole on both faces, the board's centre under the d-pad (40, 116), under 5.2 mm on the
  front at the top edge. The test case: `../case/case.py`.
- Mechanical parts chosen (decisions 2026-12-28): the coil in the battery door, J7 and J121 gold pads for its
  spring contacts; speakers on PicoBlade J102/J103; the thumbwheel RV1 (Alps RK10J) on the board at y 30, J11 not
  fitted; the receiver U14 is the side-view TSOP75238TR. Rev 0 parts on reused sheets change through `kisch.PARTS`
  (`_footprint`, `_value`, `_on_board`, `_in_bom`, `_dnp`).
- The coil tab (the door's small board with the spring blocks): `../coiltab`. J121 and J7 on the back, pad 1 on the
  left seen from the front.
- **What to test on Rev 1** beyond the usual bring-up: `TESTING.md` (the spring pins first).
- **Layout started 2026-12-28 (user): placement draft, not routed** (`place.py`, run by `layout.sh`; picture
  `img/rev1-placement.png`). Outline, holes and every part the case touches come from `mech.py`: USB-C, jack,
  speaker plugs, side keys, wheel, cartridge land, contact pads, front keys, card socket, infrared parts, the
  panel's FPC (J3 at x 70.4, with the glass 1.4 mm right). 4 layers with Rev 0's rules and net classes
  (`rev1.kicad_pro`). Chips: the top edge as Rev 0; NFC and Qi beside their contact pads under the battery; power
  above the buttons by the battery plug; touch by its tail; sound and radio on the back below the battery door,
  between the jack and the loopstick. **Kept free for the processor block:** the front at x 48-78, y 60-98, and the
  radio antenna's keep-out on all four layers at the right edge (x 56-80, y 70-87). Six fiducials. Decoupling moved
  to its pins (`../tools/far.py` lists, `near.py` moves): 84 parts over 3 mm before, 20 after (bulk and Qi tank
  capacitors in crowded spots). DRC with schematic parity: nothing but unrouted nets and the items below.
- Settled 2026-12-28 (user): a **1.0 mm tab on the bottom edge under the USB-C** (x 34-46, corners 0.5 round;
  `mech.py` USB_TAB): the socket keeps its place and its front legs get 1.25 mm of board (rule 0.5); the case's
  inside wall is 1.4 mm beyond the main edge. **TI's thermal-via land patterns kept** for the BQ51013C (U130, 8 x
  0.2 mm) and the TLV320DAC3101 (U101, 9 x 0.2 mm): heat out of the thermal pad is what keeps the Qi chip's
  thermal limit away at full charge, and in-pad vias of 0.3 mm would wick more solder from it. `rev1.kicad_dru`
  allows 0.2 mm only in those two parts, 0.3 everywhere else (JLCPCB makes 0.2 mm; under 0.3 may cost extra: check
  the quote). **No buzzer** (it only beeps, it does not shake): BZ1, Q5, R50, R51 and D22 gone, sheet 10 built
  with `buzzer=False`; the coin vibration motor on J8 stays, and alerts are to sound through the speakers
  (firmware still to do: `docs/audio-out.md`).
- Next: the processor block once the chip is chosen, then routing.
- The case: a test case is modelled around Rev 0 first (`hardware/case`); Rev 1 keeps the same outside shape, with
  the bottom edge's ports moved.
