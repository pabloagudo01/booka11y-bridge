#!/bin/sh
# Regenerate the example reports under examples/ from the bundled inputs and the built CLI.
# Usage: sh tools/export_examples.sh   (run from mvp_n_booka11y_bridge/)
set -e
cd "$(dirname "$0")/.."
BIN="${BOOKA11Y_BIN:-dist/booka11y}"
SCHEMAS="schemas"
IN="examples/inputs"
run() {  # run <name> <onix> <epub> [expect_rc]
  name="$1"; onix="$2"; epub="$3"; want="${4:-0}"
  for fmt in json csv sarif html; do
    set +e
    "$BIN" audit --onix "$onix" --epub "$epub" --schemas "$SCHEMAS" --format "$fmt" > "examples/$name.$fmt"
    rc=$?
    set -e
    if [ "$fmt" = "json" ] && [ "$rc" -ne "$want" ]; then echo "unexpected exit $rc for $name (wanted $want)" >&2; exit 1; fi
  done
  echo "exported examples/$name.{json,csv,sarif,html}"
}
run demo_overclaim_1342 "$IN/demo_onix_overclaim.xml" "$IN/1342.epub3.images.epub" 1
run clean_pair "$IN/clean_ref_30.xml" "$IN/clean.epub" 0
"$BIN" rules > examples/rules.json
"$BIN" version > examples/version.txt
