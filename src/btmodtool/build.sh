#!/bin/sh
# Builds btmodtool for the unit: QNX 6.5 ARMv7 soft-float, ET_EXEC at 0x100000, interpreter /usr/lib/ldqnx.so.2.
# Same method as patch/wifi_oem/standin/build.sh: Homebrew clang + ld.lld, link against stand-ins made from the
# unit's REAL libc.so.3 and libtsd.common.so, then every import is checked against the real files.
# Desk only: output stays in build/. Nothing is copied anywhere.
set -e
cd "$(dirname "$0")"
ROOT=../../..
CC=/opt/homebrew/opt/llvm/bin/clang
LD=/opt/homebrew/opt/lld@22/bin/ld.lld
UNIT=$ROOT/emu/imx6/extract/cpu_main
TSD=$ROOT/emu/imx6/extract/system/tsd/lib/common/libtsd.common.so
TOOLS=../../wifi_usb/run/tools
O=build; mkdir -p $O
CF="--target=armv7a-unknown-linux-gnueabi -march=armv7-a -mfloat-abi=soft -marm -fno-pic -O2 -ffreestanding
 -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-common -Wall -Werror
 -nostdinc -isystem /opt/homebrew/opt/llvm/lib/clang/23/include"
$CC $CF -c src/btmodtool.c -o $O/btmodtool.o
$CC --target=armv7a-unknown-linux-gnueabi -march=armv7-a -c src/start.S -o $O/start.o
S=$O/linkstub; mkdir -p $S        # link-time stand-ins for the unit libraries (NEVER copy these to the unit)
/usr/bin/python3 -I $TOOLS/mkstub.py $UNIT/lib/libc.so.3 $S/libc.so.3.S >/dev/null
$CC --target=armv7a-unknown-linux-gnueabi -march=armv7-a -c $S/libc.so.3.S -o $S/libc.so.3.o
$LD -shared -soname=libc.so.3 -o $S/libc.so.3 $S/libc.so.3.o
/usr/bin/python3 -I $TOOLS/mkstub.py $TSD $S/libtsd.common.so.S >/dev/null
$CC --target=armv7a-unknown-linux-gnueabi -march=armv7-a -c $S/libtsd.common.so.S -o $S/libtsd.common.so.o
$LD -shared -soname=libtsd.common.so -o $S/libtsd.common.so $S/libtsd.common.so.o
$LD --hash-style=sysv --no-rosegment -z max-page-size=0x1000 -z norelro -no-pie --image-base=0x100000 \
    -dynamic-linker /usr/lib/ldqnx.so.2 -e _start -o $O/btmodtool $O/start.o $O/btmodtool.o -L$S -l:libtsd.common.so -l:libc.so.3
/usr/bin/python3 -I $TOOLS/check_imports.py --exe $O/btmodtool $UNIT/lib/libc.so.3 $TSD
shasum -a 256 $O/btmodtool
