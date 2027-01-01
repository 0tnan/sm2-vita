#!/bin/zsh
# SM2 EE bench for the PS Vita: the functions needed by the 131 captures
# (../caps/capfuncs.txt, the indirect call targets seen in them,
# ../caps/calls.txt, and everything they call), translated by ee2c.py and
# built like ../a9build.sh (Thumb-2, -O2, page table base in r9), with the
# Vita ABI (softfp: no function here passes floats, same code).
#   ./build.sh        gen/ + eebench.vpk (and sm2ee.pak if missing)
#   ./build.sh mac    eebench-mac, run on sm2ee.pak (expect 130/131)
set -e
setopt null_glob
cd "$(dirname "$0")"
E=..
V=$(cd ../../../tools/vitasdk/bin && pwd)
if [ ! -f gen/ee_table.c -o ../ee2c.py -nt gen/ee_table.c ]; then
	rm -rf gen
	python3 -I ../ee2c.py ../../disc/SLES_523.72 gen --only $(cat ../caps/capfuncs.txt ../caps/calls.txt | sort -u | paste -sd, -) --files 16
fi
[ -f font.h ] || swift mkfont.swift > font.h
[ -f sm2ee.pak ] || python3 -I vitapack.py ../caps/allcaps.txt sm2ee.pak ../caps/cityprof.txt
W=(-Wno-unused-variable -Wno-unused-label -Wno-unused-function -I $E -I gen -I .)
if [ "$1" = mac ]; then
	mkdir -p obj-mac
	ls gen/*.c | xargs -P 10 -I{} sh -c 'o=obj-mac/$(basename "$0").o; [ "$o" -nt "$0" ] || clang -O2 -ffp-contract=off -fno-strict-aliasing "$@" -c "$0" -o $o' {} $W
	clang -O2 -ffp-contract=off -fno-strict-aliasing -Wall $W eebench.c obj-mac/*.o -o eebench-mac
	./eebench-mac sm2ee.pak result-mac.txt
	exit
fi
F=(-O2 -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -fno-math-errno -fno-strict-aliasing
   -DEE_TAB_BEFORE_STATE -DEE_TAB_REG -ffixed-r9)
mkdir -p obj
ls gen/*.c | xargs -P 10 -I{} sh -c 'o=obj/$(basename "$0").o; [ "$o" -nt "$0" ] || "'$V'"/arm-vita-eabi-gcc "$@" -c "$0" -o $o' {} $F $W
$V/arm-vita-eabi-gcc $F -Wall $W -c eebench.c -o obj/eebench.o
$V/arm-vita-eabi-gcc -Wl,-q $F obj/*.o -lSceDisplay_stub -lScePower_stub -lSceCtrl_stub -lSceLibKernel_stub \
	-lSceKernelThreadMgr_stub -lSceSysmem_stub -lSceProcessmgr_stub -lm -o eebench.elf
$V/arm-vita-eabi-size eebench.elf
$V/vita-elf-create eebench.elf eebench.velf
$V/vita-make-fself -s eebench.velf eboot.bin
$V/vita-mksfoex -s TITLE_ID=SM2E00001 "SM2 EE bench" param.sfo
rm -f eebench.vpk
$V/vita-pack-vpk -s param.sfo -b eboot.bin eebench.vpk
ls -la eebench.vpk sm2ee.pak
