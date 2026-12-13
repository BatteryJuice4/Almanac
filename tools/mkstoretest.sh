#!/bin/sh
# mkstoretest.sh — makes tests/ui/store/: two versions of an app store source (v1, v2)
# and a second source (other) for tests/ui/store.txt, signed with TEST keys (their seeds
# are below: never use them for a real source). Needs ../Almanac-Store built (cargo build) and tools/mkpda.py.
set -e
cd "$(dirname "$0")/.."
STORE=${ALMANAC_STORE:-../Almanac-Store/target/debug/almanac-store}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
echo 4242424242424242424242424242424242424242424242424242424242424242 >"$T/test.key"
echo 4343434343434343434343434343434343434343434343434343434343434343 >"$T/other.key"
mkdir -p "$T/v1" "$T/v2" "$T/other"
for a in tiles units tally; do python3 tools/mkpda.py "sdk/examples/$a.pda" "$T/v1/$a.pda" >/dev/null; done
cat >"$T/v1/tiles.md" <<'MD'
Slide the tiles into order.

The traditional fifteen puzzle: tap a tile next to the gap to slide it. Counts your
moves.
MD
cat >"$T/v1/units.md" <<'MD'
Convert lengths, weights, temperatures and more.
MD
cat >"$T/v1/tally.md" <<'MD'
Count things with a tap.

The first app of the guide's tutorial.
MD
# v2: Tiles 1.1, with 1.0 still offered, and what's new in each
cp "$T"/v1/units.pda "$T"/v1/tally.pda "$T"/v1/*.md "$T/v2/"
cp "$T/v1/tiles.pda" "$T/v2/tiles.1.0.pda"
touch -d 2026-12-10 "$T/v2/tiles.1.0.pda"
cp -r sdk/examples/tiles.pda "$T/tiles.pda"
sed -i 's/"version": "1.0"/"version": "1.1"/' "$T/tiles.pda/manifest.json"
python3 tools/mkpda.py "$T/tiles.pda" "$T/v2/tiles.pda" >/dev/null
cat >"$T/v2/tiles.changes.md" <<'MD'
- A **Shuffle** button for a new game.
- Moves are counted from the first tap.
MD
cat >"$T/v2/tiles.1.0.changes.md" <<'MD'
The first version.
MD
# other: a second source with Tiles 1.2 (and nothing else)
cp -r sdk/examples/tiles.pda "$T/tiles2.pda"
sed -i 's/"version": "1.0"/"version": "1.2"/' "$T/tiles2.pda/manifest.json"
python3 tools/mkpda.py "$T/tiles2.pda" "$T/other/tiles.pda" >/dev/null
cat >"$T/other/tiles.md" <<'MD'
Slide the tiles into order (another build).

The same puzzle, from a second source.
MD
echo "Built by someone else." >"$T/other/tiles.changes.md"
# parts: a source with Where, which needs GPS (tests/ui/storeparts.txt)
mkdir -p "$T/parts"
cp -r sdk/examples/where.pda "$T/where.pda"
sed -i 's/{"location": "needed"}/{"location": "needed", "camera": "optional"}/' "$T/where.pda/manifest.json"
python3 tools/mkpda.py "$T/where.pda" "$T/parts/where.pda" >/dev/null
echo "Where you are." >"$T/parts/where.md"
# cpu: Probe for RISC-V only, which an Arm device can't run (tests/ui/storecpu.txt)
mkdir -p "$T/cpu" "$T/probe.pda"
cp tests/native/probe.pda/manifest.json "$T/probe.pda/"
cp tests/native/probe.riscv32.bin "$T/probe.pda/app.riscv32.bin"
python3 tools/mkpda.py "$T/probe.pda" "$T/cpu/probe.pda" >/dev/null
echo "Checks a native app's loader." >"$T/cpu/probe.md"
rm -rf tests/ui/store
"$STORE" build "$T/v1" tests/ui/store/v1 --key "$T/test.key" --name "Test Apps" --date 2026-12-10
"$STORE" build "$T/v2" tests/ui/store/v2 --key "$T/test.key" --name "Test Apps" --date 2026-12-11
"$STORE" build "$T/other" tests/ui/store/other --key "$T/other.key" --name "More Apps" --date 2026-12-12
"$STORE" build "$T/parts" tests/ui/store/parts --key "$T/test.key" --name "Test Apps" --date 2026-12-12
"$STORE" build "$T/cpu" tests/ui/store/cpu --key "$T/test.key" --name "Test Apps" --date 2026-12-13
