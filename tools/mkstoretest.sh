#!/bin/sh
# mkstoretest.sh — makes tests/ui/store/: two versions of an app store source for
# tests/ui/store.txt, signed with a TEST key (its seed is below: never use it for a real
# source). Needs ../Almanac-Store built (cargo build) and tools/mkpda.py.
set -e
cd "$(dirname "$0")/.."
STORE=${ALMANAC_STORE:-../Almanac-Store/target/debug/almanac-store}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
echo 4242424242424242424242424242424242424242424242424242424242424242 >"$T/test.key"
mkdir -p "$T/v1" "$T/v2"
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
# v2: Tiles 1.1
cp "$T"/v1/units.pda "$T"/v1/tally.pda "$T"/v1/*.md "$T/v2/"
cp -r sdk/examples/tiles.pda "$T/tiles.pda"
sed -i 's/"version": "1.0"/"version": "1.1"/' "$T/tiles.pda/manifest.json"
python3 tools/mkpda.py "$T/tiles.pda" "$T/v2/tiles.pda" >/dev/null
rm -rf tests/ui/store
"$STORE" build "$T/v1" tests/ui/store/v1 --key "$T/test.key" --name "Test Apps" --date 2026-12-10
"$STORE" build "$T/v2" tests/ui/store/v2 --key "$T/test.key" --name "Test Apps" --date 2026-12-11
