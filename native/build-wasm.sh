#!/bin/sh
# Builds ../dsp.wasm from the C sources: freestanding, no libc, no imports.
# Usage: native/build-wasm.sh [output]   (CLANG and WASM_LD may override the tools)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-"$here/../dsp.wasm"}
CLANG=${CLANG:-clang-18}
command -v "$CLANG" >/dev/null 2>&1 || CLANG=clang
"$CLANG" --target=wasm32 -std=c11 -O3 -ffreestanding -nostdlib \
  -ffp-contract=off -fno-exceptions -Wall -Wextra -Werror \
  -I"$here/include" \
  -Wl,--no-entry -Wl,--strip-all -Wl,-z,stack-size=65536 \
  -Wl,--initial-memory=1048576 \
  -o "$out" \
  "$here/src/msc_math.c" "$here/src/msc_arena.c" "$here/src/msc_fft.c" \
  "$here/src/msc_fingerprint.c" "$here/src/msc_wasm_api.c"
echo "wrote $out ($(wc -c <"$out") bytes)"
