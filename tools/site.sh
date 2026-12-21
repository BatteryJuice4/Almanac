#!/bin/sh
# site.sh — the project page's pictures (site/img/) from the simulator, then the page is ready to publish as it is
# (site/index.html: one file, no scripts, nothing fetched from elsewhere). docs/releasing.md.
#   tools/site.sh [BUILD_DIR]     (default build-sim)
set -e
cd "$(dirname "$0")/.."
SIM=${1:-build-sim}/pda-sim
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
"$SIM" --headless --script site/shots.txt --data-dir "$TMP/a" --clean-data
"$SIM" --headless --device phone --script site/shots-phone.txt --data-dir "$TMP/b" --clean-data
echo "site.sh: site/img/ made; open site/index.html"
