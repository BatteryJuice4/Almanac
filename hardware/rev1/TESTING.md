# Rev 1: what to test

Checks that Rev 1 and its test case need beyond the usual bring-up (`docs/bringup.md`, CLAUDE.md §10). Each
section says why the check is there and what counts as passing. Write the results under the section (date,
board, numbers) and change the design where one fails.

## The battery door's spring pins (coil tab)

**Why:** the NFC + Qi coil lives in the battery door (user, 2026-12-28). Its connection to the board is four
spring pins on the coil tab (`../coiltab`, two YZ188815093P-02025-03 blocks) pressing on gold pads J121 (Qi) and
J7 (NFC) on the board's back. Nothing about it has been tried: the heights come from a drawing and a printed
door, and the pins push hard. Numbers to test against (the blocks' drawing; `mech.py` SPRING):
free height 8.5 mm above the tab, working height 7.0, limit 6.5; 120 g per pin at working height (about 4.7 N
for the four); 50 mΩ per pin at most; 10,000 cycles.

Can start before Rev 1, with a printed door, a coil tab and any board or plate standing in for the main board's
back:

1. **The gap.** Door closed, measure from the tab's top to the board's back (or the pins' compression). It must be
   between **6.5 and 8.0 mm**: 7.0 is the aim; over 8.0 the pins barely touch (under 0.5 mm of travel), under 6.5
   they bottom out. The printed pedestal sets it: shim or trim it, then put the right height into `case.py`.
2. **The latch holds.** With the pins pressing, the door stays shut and flat: no gap at the latch end, no bulge
   in the middle (check with a straight edge). Then leave it closed for a week, somewhere warm (a car in summer
   is the hard case: PETG creeps), and check again. If it fails, first stiffen the latch, else use lighter pins
   (about 50 g each).
3. **Where the tips land.** Close and open the door on clean pads, then look at the marks the tips leave: each
   must be inside its pad, within 0.55 mm of the centre along the row and 0.85 mm across it.
4. **Pin 1 on pad 1.** Before any power: continuity from each coil lead's pad on the tab (J3) to the matching
   pad on the main board (Qi lead 1 to J121 pad 1, NFC lead 1 to J7 pad 1), door closed.

On Rev 1:

5. **Contact resistance.** Door closed, through each pin from the tab's lead pad to the board's net: **50 mΩ or
   less** per pin (a milliohm meter or 4 wires; a plain meter can't read it). Press and twist the door a little
   while watching: it must not jump.
6. **The coil through the pins.** Measure the Qi coil's inductance at the board's side of J121 with the door
   closed: it must match the coil's own (about 27 µH for the WR222230-26M8-G; measured in the case it is the Ls'
   that sets C1, sheet 12). Same for the NFC loop at J7.
7. **Qi works.** On a charging pad: power transfer starts, QI_STAT reports it, the battery charges. Then tap and
   shake the device on the pad: transfer must not drop out (watch QI_STAT and the charger's status for blips).
8. **NFC works.** Read a tag at the usual distance and compare with the same coil soldered straight to the
   board, if a board is spare: the pins must not cost range (their resistance and the pads add to the loop).
   Check the antenna's tuning through the pins (the ST25R3916B's antenna measurement).
9. **Battery swaps.** Open and close the door 50 times, swapping the battery now and then, and repeat 5 and 7:
   resistance still under 50 mΩ, no worn gold on the pads or the pins' tips.

Fallbacks if a check fails: pins too weak or tips off the pads, change the pedestal or the tab's holes; latch
won't hold, a stiffer latch or lighter pins; contact noisy, more compression (still above 6.5 mm) or new pins.
The plan B from 2026-12-28 stays possible: the coil on the cell with a plug.

Results: none yet.

## The bring-up row and the panel

**Why:** the bring-up row (TP20-TP30, user 2026-12-30) is for a pogo-pin jig on the bare board, and the boards
come as a panel of two (`panel.py`). Both were drawn without a jig or a panel in hand.

1. **The row.** Eleven pads at 2.54 mm on the back by the right edge (x 74.5, y 96-121.4): GND, 3V3, VSYS, VBAT,
   VBUS, 5V_LCD, SDA, SCL, DBG_TX, DBG_RX, GND. With a meter, each pad reads its net (to the part named in
   sheet 2), and the two GNDs read 0 Ω to the USB-C shell. A strip of 2.54 mm pogo pins (or a header held at an
   angle) touches all eleven at once.
2. **The console on DBG_TX/RX.** A 3.3 V USB-serial adapter on DBG_TX/DBG_RX/GND shows the boot log (the pins are
   the processor's console UART, chosen with the chip).
3. **The panel.** The boards snap out at the mouse bites without bending the parts at the edges (the wheel in the
   gap, the USB-C and jack over the bottom rail's gap). Sand the tabs' nubs flush: the board must still drop into
   the test case with no rubbing at the tab places (top x 28, 70; bottom x 25, 56, 69; sides y 12, 95, 114).
4. **The front keys** (TS-1088-AR02016 since 2026-12-31, 2.0 mm, in place of the 2.5 mm PTS810): each printed
   button clicks its switch with a light press, has no dead travel before the click, and doesn't hold the switch
   down at rest. If it does either, change the button's stem length in `case.py` (it follows `mech.py` SWITCH_H).

Results: none yet.

## The microphone and call audio

**Why:** Rev 1 records (user, 2026-12-31): the TLV320AIC3110 in place of the DAC3101 (same footprint, pins 4 and
13-15 changed), a T3902 PDM microphone on the front at the bottom edge with a duct to a pinhole, and the slot's PCM
lines (pins 25-28) for a cellular module's calls. None of it has been tried, and the duct is printed.

1. **The codec still plays.** The speakers, headphones and the radio sound as on the DAC3101 (same registers); the
   radio in stereo through MIC1LP/MIC1RP.
2. **The board's microphone.** Record 10 s of speech at arm's length and at 30 cm with the case closed; open the WAV
   on a PC. The level should peak well above the noise (the T3902 is -26 dBFS at 94 dB SPL); a muffled or very quiet
   recording means the duct leaks or the hole is off its port (check the foam round the hole, then the pinhole).
3. **Echo.** Play a tone on the speakers while recording: note how loud it comes back (it is 3.5 mm from the right
   grille). That is what speakerphone's echo canceller has to remove; if it clips, lower the speaker level during
   calls or add foam between the duct and the speaker's box.
4. **A headset's microphone.** A 4-pole headset: detection says "headset" (not "headphones"), and recording from
   MIC1LM works; its button is seen (page 0 / register 46).
5. **Sleep.** With the codec's rail off, MIC_CLK low: the microphone and its rail add nothing to the sleep current
   (`docs/power-log.md`).
6. **PCM.** With a cellular module (or a logic analyser and a signal generator standing in): CLK and SYNC from the
   module reach the processor through U105, OUT leaves; with the module off none of the four lines carries current.

Results: none yet.
