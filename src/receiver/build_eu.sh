#!/bin/sh
# build_eu.sh : the cover receiver for the EU PQ adapters (2026-12-16). Same code as build.sh, own addresses per base.
#   eu0478nav  = EU PQ 0478 (3G0919360JL) and EU PQ 0480 (3G0919360QT), cpu (nav) - one identical adapter file
#   eu0478plus = the same two packages, cpuplus (unit without nav)
#   eu0604nav  = EU PQ 0604, cpu (nav).  (0604 cpuplus is the same file as our "stock" base in build.sh.)
set -e
cd "$(dirname "$0")"
CC=/opt/homebrew/opt/llvm/bin/clang
LD=/opt/homebrew/opt/lld@22/bin/ld.lld
CF="--target=armv7a-unknown-linux-gnueabi -march=armv7-a -mfloat-abi=soft -marm -fno-pic -O2 -ffreestanding
 -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-exceptions -fno-common
 -ffunction-sections -fdata-sections -mno-unaligned-access
 -Wall -Wextra -Werror -nostdinc -isystem /opt/homebrew/opt/llvm/lib/clang/23/include -Isrc"
for v in eu0478nav:0x152078 eu0478plus:0x152080 eu0604nav:0x15038c; do
  n=${v%%:*}; a=${v#*:}
  [ -f wa_imports_$n.ld ] || /usr/bin/python3 -I mk_wa.py --gen-imports base/wirelessadapter.$n.stock wa_imports_$n.ld
  $CC $CF -DWA_PARSE=$a -c src/cover.c -o out/cover_$n.o
  $LD --fatal-warnings -static -nostdlib --no-undefined -z max-page-size=0x1000 -z norelro --build-id=none -T wablob_$n.ld -e 0 -o out/cover_$n.elf out/cover_$n.o
  /usr/bin/python3 -I mk_wa.py --imports wa_imports_$n.ld base/wirelessadapter.$n.stock out/cover_$n.elf out/wirelessadapter.${n}_cover | tail -2
done
