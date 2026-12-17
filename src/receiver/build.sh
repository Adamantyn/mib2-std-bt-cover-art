#!/bin/sh
# build.sh : src/cover.c -> out/cover.elf -> the adapter program with the cover receiver inside, one output per base:
#   out/wirelessadapter.stock_cover   from the stock file          (community: unit without our Wi-Fi changes)
#   out/wirelessadapter.wifi1_cover   from a unit with the Wi-Fi stand-in   (stock + starts /tsd/wm)
#   out/wladapter_emu.cover           from the emulator copy       (DESK ONLY, never on a card or the unit)
# Desk only: nothing here writes anywhere but out/. Warnings are errors.
set -e
cd "$(dirname "$0")"
R=../../..
CC=/opt/homebrew/opt/llvm/bin/clang
LD=/opt/homebrew/opt/lld@22/bin/ld.lld
CF="--target=armv7a-unknown-linux-gnueabi -march=armv7-a -mfloat-abi=soft -marm -fno-pic -O2 -ffreestanding
 -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-exceptions -fno-common
 -ffunction-sections -fdata-sections -mno-unaligned-access
 -Wall -Wextra -Werror -nostdinc -isystem /opt/homebrew/opt/llvm/lib/clang/23/include -Isrc"
STOCK=$R/dump/extracted/p1/tsd/bin/wirelessadapter/tsd.mibstd2.system.wirelessadapter.main
[ -f wa_imports.ld ] || /usr/bin/python3 -I mk_wa.py --gen-imports $STOCK wa_imports.ld
mkdir -p out
$CC $CF -c src/cover.c -o out/cover.o
$LD --fatal-warnings -static -nostdlib --no-undefined -z max-page-size=0x1000 -z norelro --build-id=none -T wablob.ld -e 0 -o out/cover.elf out/cover.o
/usr/bin/python3 -I mk_wa.py --imports wa_imports.ld $STOCK out/cover.elf out/wirelessadapter.stock_cover
/usr/bin/python3 -I mk_wa.py --imports wa_imports.ld $R/patch/wifi_oem/adapter/tsd.mibstd2.system.wirelessadapter.main.wifi1 out/cover.elf out/wirelessadapter.wifi1_cover | tail -1
/usr/bin/python3 -I mk_wa.py --imports wa_imports.ld $R/patch/wifi_oem/adapter/wladapter_emu.wifi1 out/cover.elf out/wladapter_emu.cover | tail -1
# US PQ 0478 (3G0919360JP) stock adapter: own addresses (wablob_us0478.ld) and own import list
[ -f wa_imports_us0478.ld ] || /usr/bin/python3 -I mk_wa.py --gen-imports base/wirelessadapter.us0478.stock wa_imports_us0478.ld
$CC $CF -DWA_PARSE=0x17fa34 -c src/cover.c -o out/cover_us0478.o
$LD --fatal-warnings -static -nostdlib --no-undefined -z max-page-size=0x1000 -z norelro --build-id=none -T wablob_us0478.ld -e 0 -o out/cover_us0478.elf out/cover_us0478.o
/usr/bin/python3 -I mk_wa.py --imports wa_imports_us0478.ld base/wirelessadapter.us0478.stock out/cover_us0478.elf out/wirelessadapter.us0478_cover
