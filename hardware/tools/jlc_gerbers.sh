#!/bin/sh
# Gerber and drill files for JLCPCB from a 2- or 4-layer board, zipped for upload.
#   hardware/tools/jlc_gerbers.sh hardware/rev0/rev0.kicad_pcb hardware/rev0/fab
# Writes OUT/gerbers/ (Protel extensions, no X2 or netlist attributes, silkscreen off the mask openings; Excellon
# drill in mm, decimal, PTH and NPTH apart, drill maps) and OUT/gerbers.zip. --check-zones refills the zones in
# memory if they are stale; the board file is never written.
set -e
board=$1 out=${2:-.}
inner=; grep -q '"In1.Cu"' "$board" && inner=In1.Cu,In2.Cu,
rm -rf "$out/gerbers" "$out/gerbers.zip"
mkdir -p "$out/gerbers"
kicad-cli pcb export gerbers "$board" -o "$out/gerbers" --check-zones --subtract-soldermask --no-x2 --no-netlist \
    --layers F.Cu,${inner}B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts >/dev/null
kicad-cli pcb export drill "$board" -o "$out/gerbers/" --format excellon --excellon-units mm \
    --excellon-zeros-format decimal --excellon-separate-th --generate-map --map-format gerberx2 >/dev/null
(cd "$out/gerbers" && zip -q -X ../gerbers.zip *)
echo "$(ls "$out/gerbers" | wc -l) files in $out/gerbers, zipped to $out/gerbers.zip"
