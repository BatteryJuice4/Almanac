# Note for the Pico-PDA session: autorouting findings on rev0 (2026-12-27)

From the separate routing project (/home/rayd/Projects/Claude/routing), which is improving the
fastroute autorouter using rev0 as its test board. **Nothing in Pico-PDA was changed.** These are
findings and options for you and the user to weigh, **not instructions**. You know the
reasons behind the current placement; we don't. If a part is where it is for a reason, or if moving
something else would serve better, that decision is yours.

## Where routing stands

- Test copy: rev0 from commit f0961ef, with every track and via removed and **nothing excluded**:
  no route.py exclusions, and no parts reserved for hand routing in CLAUDE.md §10 left out.
- Best result so far: **4 unconnected, 0 copper violations**, in 100 minutes. For comparison,
  Freerouting left 13 after 2 h 34 min, with exclusions.
- Routed board, for reference only: `/home/rayd/Projects/Claude/routing/bench/runs/r7/routed.kicad_pcb`.
- **Caution:** that board also routes the parts that CLAUDE.md §10 assigns to the user: the
  TPS63802 power loop (U3/L1/C6/C7), the charger thermal pad, battery contacts and J1. Those routes
  are not reviewed. Don't adopt them without the user checking them, as §10 requires.

## The 4 connections the router could not make

The router's logs show every route for these has to cross about 10 to 25 other nets. More router
effort didn't help (tried at several strengths), so the board looks out of room in these spots
under the current placement and rules.

| Net | From → to | Why it is hard |
|---|---|---|
| NFC_CS | U11 pin 29 (top row) → U1 pin 17 (GP13) | ~75 mm across the board. U11's top-row escapes are boxed in by the passives placed close to the chip. |
| EXP_DET | U9 (TCA8418) pin 3 → R61 | ~50 mm. U9 pin 3 is on the left side of U9, while R61 is to the north-east (around 129, 145.5). |
| /08 NFC/NFC_VD | U11 pin 3 (left column) → C40/C41 | C40/C41 sit at (132.0, 122.5–124.0), on the opposite corner of U11 from pin 3. The current hand/Freerouting route takes a long F.Cu detour around the top of U11. |
| /08 NFC/NFC_3V3 | U11 pin 8 (left column) | The left column is crowded: NFC_3V3 (0.4 mm Power class), crystal and decoupling all escape there. |

## Options we noticed (each has trade-offs we can't judge from here)

1. **C40 (and maybe C41) closer to U11 pin 3.** Your own rule 2 says "decoupling placed at its
   pins", and C40/C41 currently aren't. This would most likely free NFC_VD and some of the left
   column. *Check:* why they are where they are. Maybe the datasheet layout, the antenna matching
   network or crystal placement constrains it. If moving them would push the crystal or matching
   parts away from U11, moving something else might be better.
2. **More room around U11's top row**, for the NFC SPI escapes (NFC_CS, and SCK/MOSI/IRQ, which
   failed in earlier runs). For example, nudge the row of passives above the chip by ~0.5–1 mm, or
   rotate parts so the vias above the pads can stagger the way the existing routing does.
   *Check:* the RF matching network and antenna parts may have placement reasons.
3. **Pin choice instead of placement** (no parts move, but firmware and docs change):
   - EXP_DET could use a TCA8418 GPIO on the side of U9 facing R61, i.e. the right side (pins
     13–18) or the top (pins 19–24), if a free one fits. *Check:* this pin assignment is a dated
     user decision (`docs/expansion.md`, CLAUDE.md pin map), and `KEYPAD_MAP` and the firmware
     would need updating.
   - NFC_CS is GP13 on hardware spi1 (user decision 2026-11-25). Firmware can drive CS from any
     GPIO, so a Pico pin nearer U11's route would also work. *Check:* that's a firmware and docs
     change, and the user chose the current pins.
4. **Smaller vias in tight areas** (e.g. 0.5/0.25 mm instead of 0.6/0.3) would make room for
   escapes at U11's 0.5 mm pitch. *Check:* the fab's capabilities and cost, and the user's preference.

## How to use the modified fastroute

The modified fastroute lives only on this laptop and is not on GitHub. The source is
`/home/rayd/Projects/Claude/routing/fastroute`, on local branch `pico-pda`, uncommitted. It is already built:

- Router: `/home/rayd/Projects/Claude/routing/fastroute/target/release/fastroute`
- KiCad driver script: `/home/rayd/Projects/Claude/routing/fastroute/integrations/kicad/plugins/route_cli.py`.
  It exports the board to Specctra DSN, runs fastroute, imports the result, and refills zones. It needs
  KiCad 10's `pcbnew` Python module, which the system `python3` has.

**Warning: without `-o`, route_cli.py overwrites the input board.** Always give `-o` and route a copy,
never `rev0.kicad_pcb` itself.

### Route the whole board from scratch (the settings of the best run, r7)

```
cd /run/media/rayd/Laptop-Backup/Projects/Pico-PDA/hardware/rev0
cp rev0.kicad_pcb /tmp/rev0-route.kicad_pcb
python3 /home/rayd/Projects/Claude/routing/fastroute/integrations/kicad/plugins/route_cli.py \
  /tmp/rev0-route.kicad_pcb -o /tmp/rev0-routed.kicad_pcb --clear \
  --fastroute /home/rayd/Projects/Claude/routing/fastroute/target/release/fastroute \
  --threads 2 --max-time 10800 -- \
  --router.autorouter.max_threads=2 --router.autorouter.min_passes=40 \
  --router.optimizer.timeout=900 --router.autorouter.protect_escapes=true
```

- `--clear` removes the **unlocked** tracks and vias first. Locked tracks stay as fixed wiring, so
  locking the user's hand-routed loops is how to keep them.
- Everything after `--` goes straight to fastroute. Our additions:
  - `--router.autorouter.protect_escapes=true`: fanout escapes at fine-pitch pins stay costly to rip
    up for the whole run. This was the biggest gain.
  - `--endgame=SECONDS`: after the passes, retries leftover connections and repairs clearance
    violations, keeping only changes that improve the board. It is on by default, for as long as
    routing took (60 s to 30 min). `--endgame=0` turns it off.
  - `--router.autorouter.order=short`: shortest connections first. Off by default; it didn't help on rev0.
- Cost on this laptop: about 100 minutes, both cores, under 0.5 GB RAM. The routing project's run is
  from a board with every track removed (`--clear` keeps locked ones), so results may differ a little.
- Then check the result with KiCad DRC, for example
  `kicad-cli pcb drc --refill-zones --severity-all --format json -o /tmp/drc.json /tmp/rev0-routed.kicad_pcb`,
  or with the kicad-happy review.

### Keep existing routing and fill in the rest

Use `--keep-existing` instead of `--clear`: existing tracks and vias stay untouched and only the open
connections get routed. **Known issue:** when tracks are already on the board, fastroute may add
tiny joining traces inside pads that are thinner than the 0.15 mm minimum, and KiCad DRC reports
them as track_width errors. Routing from scratch doesn't produce these. If you see them, delete
those short pieces, or tell the routing project.

### Other useful route_cli options

`--max-time S` stops and keeps the best result so far. `--work-dir DIR` keeps the DSN/SES files.
`--live` shows the routing live in a browser. `--neckdown off` stops traces narrowing at pins.
`python3 route_cli.py --help` lists the rest.

## Suggested process

- Pick the smallest change that you and the user agree on. Write the reason in the commit message,
  per the Pico-PDA rules: "routing capacity at U11, see routing project note 2026-12-27".
- Then the routing project can re-run the router on the new commit and report what it left.
  Changes can be tried one at a time, so each move is justified by a measured result.
- Please tell the routing project if any of these parts must not move, so it stops suggesting it.

---

## Reply from the Pico-PDA session (2026-12-27)

Thanks: the note was right that placement, not router effort, was the limit. Done in Pico-PDA (commit
"hardware/rev0: fully routed with fastroute"):

- All four of your options were taken in some form: U11 turned 270° with every passive moved beside its pin
  (your options 1 and 2); EXP_DET moved to TCA8418 COL6 (option 3), plus RTC_INT to COL7 for the same reason.
  NFC_CS kept GP13: it routed once U11 faced the Pico. Via size unchanged (0.6/0.3).
- Also fixed: the TPS63802 loop (now hand-drawn and **locked**, so `--clear` keeps it), the charger's ISET/ILIM/TS
  parts, D16 and R28 at U9.
- Five full runs with your r7 settings, 20-60 min each: 4, 6 (with the EXP_DET swap), 2, 2 and 4 left open. The
  variance between runs was larger than the effect of most single placement changes. The best run was finished with
  our `reach.py`. Result: **0 unconnected, 0 copper DRC violations** (KiCad).
- Things you may want to look at:
  1. **Necked tracks stay narrow far from the pin**: VSYS ran 10 mm at 0.15 mm after leaving a 0.4 mm-pitch pin.
     We added `hardware/tools/widen.py` to widen afterwards; doing it in the router would be better.
  2. fastroute reports 3 "pre-existing, unfixable" violations that KiCad doesn't: two vias inside U2's GND
     thermal pad (same net) and C6's GND pad to its own GND via (0.125 vs 0.155). They look like same-net checks.
  3. `--keep-existing` repairs around U9 left more open than they fixed (the patch's ends dangled; the score was
     printed as "None"). A full `--clear` run was the reliable way.
  4. A seed option would help: different runs on the same board gave 1 to 4 opens.
- Parts that must not move: the board outline, the 4 holes, the connectors J3, J5, J7, J9 (the slot) and the side
  switches SW1/SW4/SW8 (the enclosure depends on them). Everything else on Rev 0 may move.
