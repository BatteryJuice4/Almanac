#!/bin/sh
# Rev 1's first placement, from scratch (overwrites rev1.kicad_pcb): place, move decoupling parts to their pins,
# tidy the labels. Once the board is edited by hand it is the source: don't run this again.
set -e
cd "$(dirname "$0")"
python3 place.py --force
L=$(python3 ../tools/far.py rev1.kicad_pcb 3 | tail -1)
python3 ../tools/near.py rev1.kicad_pcb $L > /dev/null
L=$(python3 ../tools/far.py rev1.kicad_pcb 3 | tail -1)
python3 ../tools/near.py rev1.kicad_pcb $L --radius 10 > /dev/null
python3 ../tools/far.py rev1.kicad_pcb 3 | tail -2 | head -1
python3 ../tools/silk.py rev1.kicad_pcb | tail -1
