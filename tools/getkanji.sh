#!/bin/sh
# Fetches the open-source Mozc dictionary (about 95 MB) and makes ja.kanji of it, for the
# card's PDA/words/ (docs/kanji.md).   tools/getkanji.sh OUT.kanji [FOLDER TO KEEP IT IN]
set -e
out=${1:?usage: tools/getkanji.sh OUT.kanji [FOLDER]}
dir=${2:-$HOME/.cache/almanac-ja}
here=$(dirname "$0")
rev=777d74052f210f307ebab08d7ae052cdba36da19
base=https://raw.githubusercontent.com/google/mozc/$rev
mkdir -p "$dir"
get() { [ -s "$dir/$2" ] || { curl -fsSL -o "$dir/$2.part" "$base/$1" && mv "$dir/$2.part" "$dir/$2"; }; }
for i in 0 1 2 3 4 5 6 7 8 9; do
    get "src/data/dictionary_oss/dictionary0$i.txt" "dictionary0$i.txt"
done
get src/data/dictionary_oss/connection_single_column.txt connection_single_column.txt
get src/data/dictionary_oss/id.def id.def
get src/data/dictionary_oss/README.txt README-dictionary.txt
get LICENSE MOZC-LICENSE
[ -x "$dir/venv/bin/python" ] || { python3 -m venv "$dir/venv" && "$dir/venv/bin/pip" -q install numpy; }
"$dir/venv/bin/python" "$here/mkkanji.py" "$dir" "$out"
