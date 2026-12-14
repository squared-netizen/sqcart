#!/usr/bin/env bash
# tools/vendor_squared_data.sh SQUARED: copy squared's data module (sq.data,
# its JSON facade) into third_party/squared-data/, and squared's errors
# module (sq.errors, the error shape sq.data's results carry) into
# third_party/squared-errors/, and record where from.
#
#   tools/vendor_squared_data.sh ../squared/packages/package.squared-core/tree/squared
#
# sqcart 3.0 (v3/) reads and writes JSON only through sq.data, never yyjson
# directly, so that what squared does with JSON (YAML later, perhaps) is
# done once. Only sq.data's JSON is copied: its msgpack and zstd parts are
# left out, and the copied module.cppm exports only what was copied, so a
# reader carries no msgpack code and links no zstd compressor through it.
# The copies are committed, so a checkout builds offline and without
# squared beside it; run this again when squared's data or errors module
# changes, then build, test and commit both folders with their PINNED.
set -euo pipefail
SRC=${1:?"squared's tree (the folder holding data/ and errors/)"}
[ -f "$SRC/data/module.cppm" ] || { echo "no data/module.cppm under $SRC" >&2; exit 1; }
[ -f "$SRC/errors/module.cppm" ] || { echo "no errors/module.cppm under $SRC" >&2; exit 1; }
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
commit=$(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo unknown)

pin() {  # pin OUT WHAT: write OUT/PINNED
  {
    echo "# squared's $2, copied by tools/vendor_squared_data.sh."
    echo "# Do not edit: change it in squared, then copy it again."
    echo "from: squared $commit"
    echo "copied: $(date -u +%Y-%m-%d)"
    (cd "$1" && find . -type f \( -name '*.cppm' -o -name '*.cpp' \) | LC_ALL=C sort | xargs sha256sum)
  } > "$1/PINNED"
  cp "$SRC/../../../../LICENSE" "$1/LICENSE" 2>/dev/null || true
}

# sq.data: its JSON only.
OUT=$ROOT/third_party/squared-data
mkdir -p "$OUT/src"
find "$OUT" -type f \( -name '*.cppm' -o -name '*.cpp' \) -delete
for f in "$SRC"/data/*.cppm; do
  case $(basename "$f") in msgpack*|zstd*) ;; *) cp "$f" "$OUT/" ;; esac
done
for f in "$SRC"/data/src/*.cppm "$SRC"/data/src/*.cpp; do
  case $(basename "$f") in msgpack*|zstd*) ;; *) cp "$f" "$OUT/src/" ;; esac
done
grep -vE '^export import :(msgpack|msgpack_rpc|zstd);$' "$SRC/data/module.cppm" > "$OUT/module.cppm"
pin "$OUT" "data module (sq.data), its JSON only"

# sq.errors: all of it.
OUT=$ROOT/third_party/squared-errors
mkdir -p "$OUT/src"
find "$OUT" -type f \( -name '*.cppm' -o -name '*.cpp' \) -delete
cp "$SRC"/errors/*.cppm "$OUT/"
cp "$SRC"/errors/src/*.cpp "$OUT/src/"
pin "$OUT" "errors module (sq.errors)"

echo "sq.data and sq.errors copied into third_party/squared-data and squared-errors ($commit)"
