#!/bin/sh
# Builds the SDK documentation site (sdk/docs, mdBook) into build-docs/.
# Needs mdBook (https://rust-lang.github.io/mdBook/; Arch: pacman -S mdbook) and Pillow.
# The screenshots come from tests/ui/ref/: run the screenshot tests first if they changed.
#   tools/docs.sh          build
#   tools/docs.sh serve    build, serve on http://localhost:3000 and rebuild on changes
set -e
cd "$(dirname "$0")/.."
python3 tools/docimages.py
if [ "$1" = "serve" ]; then
    exec mdbook serve sdk/docs
fi
mdbook build sdk/docs
echo "docs: build-docs/index.html"
