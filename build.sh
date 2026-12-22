#!/bin/sh
# BookA11y Bridge build: native CLI (macOS arm64 host, libxml2 XSD) and WASM (WASI CLI + browser reactor).
set -e
cd "$(dirname "$0")"
ROOT="$PWD"
CXX="${CXX:-/opt/homebrew/opt/llvm/bin/clang++}"
CC="${CC:-/usr/bin/clang}"
LIBXML_PREFIX="${LIBXML_PREFIX:-/opt/homebrew/opt/libxml2}"
WASI="${WASI_SDK:-$ROOT/../../discovery_track_k/downloads/wasi/wasi-sdk-35.0-arm64-macos}"
mkdir -p build dist
CORE="engine/audit.cpp engine/onix.cpp engine/epub.cpp engine/zip.cpp engine/xml.cpp"
FLAGS="-std=c++17 -O2 -Wall -Wextra -Wno-unused-function -Wno-unused-variable"

echo "[1/4] native engine objects (C++17, -O2)"
nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$CC" -O2 -DMINIZ_NO_TIME -c engine/miniz.c -o build/miniz.o
for f in $CORE engine/xsd_native.cpp; do
  o="build/$(basename "$f" .cpp).o"
  nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$CXX" $FLAGS -I"$LIBXML_PREFIX/include/libxml2" -c "$f" -o "$o"
done
nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$CXX" $FLAGS -c engine/main.cpp -o build/main.o
nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$CXX" build/main.o build/audit.o build/onix.o build/epub.o build/zip.o build/xml.o build/xsd_native.o build/miniz.o \
  -L"$LIBXML_PREFIX/lib" -lxml2 -Wl,-rpath,"$LIBXML_PREFIX/lib" -o build/booka11y
cp build/booka11y dist/booka11y

if [ -d "$WASI/share/wasi-sysroot" ]; then
  S="$WASI/share/wasi-sysroot"
  WFLAGS="--target=wasm32-wasip1 --sysroot=$S -isystem $S/include/wasm32-wasip1 -fno-exceptions -L$S/lib/wasm32-wasip1/noeh -O3 -std=c++17 -DNDEBUG -Wall -Wextra -Wno-unused-function -Wno-unused-variable"
  echo "[2/4] WASI miniz object"
  nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$WASI/bin/clang" --target=wasm32-wasip1 --sysroot="$S" -isystem "$S/include/wasm32-wasip1" -O3 -DNDEBUG -DMINIZ_NO_TIME -c engine/miniz.c -o build/miniz.wasm.o
  echo "[3/4] WASI CLI wasm"
  WSRC="engine/main.cpp engine/xsd_stub.cpp $CORE"
  nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$WASI/bin/clang++" $WFLAGS -Wl,-z,stack-size=8388608 -Wl,--strip-debug \
    -o build/booka11y.wasm $WSRC build/miniz.wasm.o
  cp build/booka11y.wasm dist/booka11y.wasm
  echo "[4/4] WASI reactor wasm (browser ABI)"
  nice -n 15 env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$WASI/bin/clang++" $WFLAGS -mexec-model=reactor -Wl,-z,stack-size=8388608 -Wl,--strip-debug \
    -Wl,--export=bn_abi_version -Wl,--export=bn_engine_version -Wl,--export=bn_alloc -Wl,--export=bn_free -Wl,--export=bn_out_ptr \
    -Wl,--export=bn_out_len -Wl,--export=bn_audit -Wl,--export=bn_rules -Wl,--export-memory \
    -o build/booka11y_reactor.wasm engine/wasm_api.cpp $CORE build/miniz.wasm.o
  cp build/booka11y_reactor.wasm dist/booka11y_reactor.wasm
else
  echo "wasi-sdk not found at $WASI (set WASI_SDK); skipping WASM builds" >&2
fi
ls -lh build/booka11y dist/booka11y dist/booka11y.wasm dist/booka11y_reactor.wasm 2>/dev/null || true
