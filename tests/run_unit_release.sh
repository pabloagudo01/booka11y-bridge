#!/bin/sh
# Build and run the engine unit tests (release) inside the release repository layout.
set -e
cd "$(dirname "$0")/.."
ROOT="$PWD"; ENG="$ROOT/engine"
CXX="${CXX:-clang++}"; CC="${CC:-clang}"
mkdir -p "$ROOT/tests/bin" "$ROOT/tests/build"
SRC="$ROOT/tests/unit_tests.cpp $ENG/audit.cpp $ENG/onix.cpp $ENG/epub.cpp $ENG/zip.cpp $ENG/xml.cpp"
FLAGS="-std=c++17 -DMINIZ_NO_TIME -I$ENG -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter"
"$CC" -O2 -DMINIZ_NO_TIME -c "$ENG/miniz.c" -o "$ROOT/tests/build/miniz_unit.o"
"$CXX" $FLAGS -O2 $SRC "$ROOT/tests/build/miniz_unit.o" -o "$ROOT/tests/bin/unit_tests_release"
"$ROOT/tests/bin/unit_tests_release" "$ROOT/corpus"
