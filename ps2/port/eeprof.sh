#!/bin/zsh
# Profile of the program, for the compiler: eebuild.sh and corebuild.sh use pgo/ when it is there.
#   ./eeprof.sh build            obj-ee-prof/: the EE code with counters, only stale objects (17 minutes from nothing)
#   PROF=1 ./corebuild.sh        build-core-prof/: the emulator with counters
#   ./vpk.sh prof                sm2vita-prof.elf, for the bench only
#   sim/train.sh <s> <scenes>    plays them on the bench
#   ./eeprof.sh merge <dirs>     pgo/ee/*.gcda, pgo/core/*.gcda from those sim/train-*
setopt null_glob
P=$(cd "$(dirname "$0")" && pwd); cd $P; E=$P/../eerecomp; V=$(cd $P/../../tools/vitasdk/bin && pwd)
O=obj-ee-prof
if [ "$1" = build ]; then
	mkdir -p $O
	# the passes that come after the counters only cost time here
	F=(-O2 -fno-schedule-insns -fno-schedule-insns2 -fno-gcse -fno-tree-pre -fno-tree-slp-vectorize -fno-rerun-cse-after-loop -fno-tree-dominator-opts
	   -fprofile-arcs -fprofile-info-section=gcov_infos -fprofile-update=single
	   -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -fno-math-errno -fno-strict-aliasing
	   -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r9 -ffixed-r6 -ffixed-r8 -w -I $E -I gen)
	ls gen/ee_coder*.c | xargs -P ${JOBS:-6} -I{} sh -c 'o='$O'/$(basename "$0" .c).o; [ "$o" -nt "$0" ] || '$V'/arm-vita-eabi-gcc "$@" -Os -fno-profile-arcs -c "$0" -o $o' {} $F || exit 1
	ls -S gen/*.c | grep -v ee_coder | xargs -P ${JOBS:-6} -I{} sh -c 'o='$O'/$(basename "$0" .c).o; [ "$o" -nt "$0" ] || '$V'/arm-vita-eabi-gcc "$@" -c "$0" -o $o || '$V'/arm-vita-eabi-gcc "$@" -fno-reorder-blocks -c "$0" -o $o' {} $F || exit 1 # (a function so long with the counters that a branch does not reach its end)
	ls $O/*.o | wc -l
fi
if [ "$1" = merge ]; then
	shift
	for f in $P/$O/*.gcda $P/build-core-prof/**/*.gcda; do rm $f; done
	for d in $@; do $V/arm-vita-eabi-gcov-tool merge-stream $d/root/ux0/data/sm2vita/gcda.bin || exit 1; done
	rm -rf pgo.new; mkdir -p pgo.new/ee pgo.new/core
	cp $O/*.gcda pgo.new/ee/
	(cd build-core-prof; for f in CMakeFiles/**/*.gcda; do cp $f ../pgo.new/core/${f//\//#}; done)
	mkdir -p pgo/ee pgo/core
	for f in pgo.new/*/*; do cmp -s $f "pgo/${f#pgo.new/}" || cp $f "pgo/${f#pgo.new/}"; done; rm -rf pgo.new
	ls pgo/ee | wc -l; ls pgo/core | wc -l
fi
