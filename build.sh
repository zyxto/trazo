#!/bin/sh
# Needs clang and wasm-ld. Builds: trazo (native, x86-64 Linux) and trazo.wasm
set -e
# Debian and Ubuntu may install only clang-19, wasm-ld-19...: then use the newest complete LLVM in /usr/lib
if ! command -v clang >/dev/null || ! command -v wasm-ld >/dev/null; then
  for d in $(ls -d /usr/lib/llvm-*/bin 2>/dev/null | sort -V); do if [ -x "$d/clang" ] && [ -x "$d/wasm-ld" ]; then L=$d; fi; done
  [ -n "$L" ] || { echo "ERROR: clang and wasm-ld not found (on Ubuntu: sudo apt install clang lld)"; exit 1; }
  PATH="$L:$PATH"
fi
cd "$(dirname "$0")"; mkdir -p out; rm -f out/*.o out/trazo out/trazo.wasm
F="-ffreestanding -fwrapv -fno-strict-float-cast-overflow -fno-math-errno -fno-trapping-math -ffp-contract=off -Wall -Wno-unused-function -Wno-psabi $EXTRA"
C="clang $F -fno-pic -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables"
HOT=${HOT:--O2 -fno-vectorize -fno-unroll-loops -falign-loops=32} # aligned: else their speed depends on what comes before them
# engine.c once, mostly for size; kern.c (the hot loops) twice: for AVX2 and for SSE2
$C ${COLD:--Os} -c src/engine.c -o out/e.o & $C $HOT -DSUF=_sse2 -c src/kern.c -o out/k0.o & $C $HOT -march=x86-64-v3 -mpclmul -DSUF=_avx2 -c src/kern.c -o out/k1.o &
$C -O2 -fno-vectorize -fno-unroll-loops -c src/type.c -o out/t.o & $C -Os -c src/fonts.c -o out/f.o & $C -O2 -fno-vectorize -fno-unroll-loops -DBOOT -c src/unpack.c -o out/u.o & $C -O2 -c src/pack.c -o out/p.o & $C ${COLD:--Os} -c src/img.c -o out/i.o & $C -Oz -c src/main.c -o out/m.o & wait
L="clang -nostdlib -static -Wl,-z,noseparate-code,-z,norelro,--build-id=none -s"
$L -Wl,--gc-sections,-T,src/link.ld -o out/trazo.plain out/m.o out/e.o out/k0.o out/k1.o out/i.o out/u.o out/t.o out/f.o; $L -o out/pack out/p.o
# The program unpacks itself when it starts. PACK=0 leaves it as it was linked: bigger, for systems that forbid that
if [ "$PACK" = 0 ]; then mv out/trazo.plain out/trazo; else out/pack elf out/trazo.plain out/trazo & fi
# In WASM the browser compiles again, so asking for size costs no speed
W="clang --target=wasm32 -msimd128 -mbulk-memory -mnontrapping-fptoint $F"
mkdir -p out/w; $W ${COLD:--Oz} -c src/engine.c -o out/w/e.o & $W $HOT -c src/kern.c -o out/w/k.o & $W -Os -c src/type.c -o out/w/t.o & $W -Os -c src/fonts.c -o out/w/f.o & $W ${COLD:--Oz} -c src/img.c -o out/w/i.o & $W -O2 -fno-vectorize -fno-unroll-loops -c src/unpack.c -o out/w/u.o & wait
clang --target=wasm32 -nostdlib -Wl,--no-entry,--strip-all,-z,stack-size=524288 -o out/trazo.wasm out/w/*.o; rm -rf out/w
ls -l out/trazo out/trazo.wasm
# The promise: half a megabyte, fonts included.
[ $(wc -c < out/trazo) -le 524288 ] || { echo "ERROR: out/trazo is over 512 KB"; exit 1; }
