#!/bin/sh
# Builds the test programs: sh bench/check.sh fuzz|img_fuzz|so [output]
cd "$(dirname "$0")/.."; command -v clang >/dev/null || for d in $(ls -d /usr/lib/llvm-*/bin 2>/dev/null | sort -V); do [ ! -x "$d/clang" ] || PATH="$d:$PATH"; done
F="-g -O1 -fwrapv -ffp-contract=off -fno-math-errno -Wno-everything"; [ "$1" = so ] && F="$F -fPIC -shared" || F="$F -fsanitize=address,undefined -fno-sanitize=alignment,shift-base -fno-sanitize-recover=all"
T=$(mktemp -d); K=${F% -shared*}; clang $K -c -DSUF=_sse2 src/kern.c -o $T/0.o; clang $K -c -march=x86-64-v3 -mpclmul -DSUF=_avx2 src/kern.c -o $T/1.o
case $1 in so) M=src/engine.c;; img_fuzz) M="src/engine.c bench/img_fuzz.c";; *) M=bench/$1.c;; esac
clang $F $M src/img.c src/fonts.c src/type.c src/unpack.c $T/0.o $T/1.o -o "${2:-/tmp/$1}" -lm; rm -r $T
