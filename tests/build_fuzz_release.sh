#!/bin/sh
# Build the release fuzz driver inside the release repository layout (no libxml2 dependency).
set -e
cd "$(dirname "$0")/.."
ROOT="$PWD"; ENG="$ROOT/engine"
CXX="${CXX:-clang++}"; CC="${CC:-clang}"
mkdir -p "$ROOT/tests/bin" "$ROOT/tests/build"
SRC="$ROOT/tests/fuzz_driver.cpp $ENG/audit.cpp $ENG/onix.cpp $ENG/epub.cpp $ENG/zip.cpp $ENG/xml.cpp"
COMMON="-std=c++17 -DMINIZ_NO_TIME -I$ENG -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter"
"$CC" -O2 -DMINIZ_NO_TIME -c "$ENG/miniz.c" -o "$ROOT/tests/build/miniz_rel.o"
"$CXX" $COMMON -O2 $SRC "$ROOT/tests/build/miniz_rel.o" -o "$ROOT/tests/bin/fuzz_driver"
echo "built $ROOT/tests/bin/fuzz_driver — run: tests/bin/fuzz_driver 12000 <seed> corpus <out.json>"
