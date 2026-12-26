# Almanac concept renders

How the design would look in a case (not the final enclosure): 86 x 136 x 17.5 mm, the screen and buttons
where `hardware/rev0/place.py` puts them, the infrared window and card slot on the top edge, and the final board's
edges (user, 2026-12-25): **USB-C centred on the bottom between two speaker grilles**, **the headphone jack near the bottom-left corner**, **vol +, vol - and power on
the right side** (no power key on the front), the brightness wheel on the left, the battery door with the tap mark over the combined NFC + Qi coil, and the module
bay at the top of the back (10 mm deep behind the board, user 2026-12-25). The screen is the simulator's launcher
(`tests/ui/ref/ls044_launcher.png`).

- `img/sheet-views.png`: front, back (a flush module), both sides, top and bottom edges.
- `img/sheet-34.png`: three-quarter views, and the empty bay (the case's lip covers its lower half).
- `img/sheet-long.png`: a longer module that stands up past the top edge (an antenna).
- `img/sheet-lip.png`: a module pulled out: the case's lip over the bay's lower half (user, 2026-12-25), the
  cartridge thinner under it, a click-detent notch in each side, the plug below the shell.

Rebuild: `npm install three three-bvh-csg three-mesh-bvh` in a scratch folder with these files and `screen.png`,
serve it (`python3 -m http.server 8765`), then `node shoot.cjs '[["front","view=front&module=flush",700,1000]]'`
(views: front, back, left, right, top, bottom, front34, back34; module: flush, long, none; lift: mm pulled out). Uses Playwright with
the system Chromium.
