#!/bin/sh
# Needs clang and wasm-ld. Builds: trazo (native, x86-64 Linux) and trazo.wasm
set -e
# Debian and Ubuntu may install only clang-19, wasm-ld-19...: then use the newest complete LLVM in /usr/lib
if ! command -v clang >/dev/null || ! command -v wasm-ld >/dev/null; then
  for d in $(ls -d /usr/lib/llvm-*/bin 2>/dev/null | sort -V); do if [ -x "$d/clang" ] && [ -x "$d/wasm-ld" ]; then L=$d; fi; done
  [ -n "$L" ] || { echo "ERROR: clang and wasm-ld not found (on Ubuntu: sudo apt install clang lld)"; exit 1; }
  PATH="$L:$PATH"
fi
cd "$(dirname "$0")"; mkdir -p out; rm -f out/*.o
F="-ffreestanding -fwrapv -fno-strict-float-cast-overflow -fno-math-errno -fno-trapping-math -ffp-contract=off -Wall -Wno-unused-function -Wno-psabi $EXTRA"
C="clang $F -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables"
COLD=${COLD:--Os} HOT=${HOT:--O2 -fno-vectorize -fno-unroll-loops}
# engine.c once, mostly for size; kern.c (the hot loops) twice: for AVX2 and for SSE2
$C $COLD -c src/engine.c -o out/e.o & $C $HOT -DSUF=_sse2 -c src/kern.c -o out/k0.o & $C $HOT -march=x86-64-v3 -mpclmul -DSUF=_avx2 -c src/kern.c -o out/k1.o &
$C -Os -c src/fonts.c -o out/f.o & $C $COLD -c src/img.c -o out/i.o & $C -Oz -c src/main.c -o out/m.o & wait
clang -nostdlib -static -Wl,--gc-sections,-z,noseparate-code,-z,norelro,--build-id=none -s -o out/trazo out/m.o out/e.o out/k0.o out/k1.o out/f.o out/i.o
W="clang --target=wasm32 -msimd128 -mbulk-memory -mnontrapping-fptoint $F"
mkdir -p out/w; $W $COLD -c src/engine.c -o out/w/e.o & $W $HOT -c src/kern.c -o out/w/k.o & $W -Os -c src/fonts.c -o out/w/f.o & $W $COLD -c src/img.c -o out/w/i.o & wait
clang --target=wasm32 -nostdlib -Wl,--no-entry,--strip-all,-z,stack-size=524288 -o out/trazo.wasm out/w/*.o; rm -rf out/w
ls -l out/trazo out/trazo.wasm
# The promise: half a megabyte, fonts included.
[ $(wc -c < out/trazo) -le 524288 ] || { echo "ERROR: out/trazo is over 512 KB"; exit 1; }
