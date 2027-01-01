#!/bin/sh
# VU1 microprograms of the city: automatic translations (vu2c.py) and hand
# rewrites (hand*.c), checked on the Mac against runs captured in Play!
# (caps-<tag>.bin), built for the Vita CPU and measured in Unicorn
# (Cortex-A9 cost model, see a9run.py). Notes: ../NOTES.md (step 4) and
# notes-<group>.md.
#
#   ./build.sh check   generate + Mac checks only (a few minutes)
#   ./build.sh         also Vita builds and A9 measurements (about an hour);
#                      output kept in a9-result.txt
#
# Mac checks run twice: round to nearest (what ARMv7 NEON does, so what the
# Vita computes) and round toward zero (VU_RTZ=1, what the VU and Play! do:
# there the code must give Play!'s bits).
set -e
cd "$(dirname "$0")"
MODE=${1:-all}
V=../../tools/vitasdk/bin
A9="-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -ffreestanding -fno-math-errno -fno-strict-aliasing -Wno-unused-variable"

# ---- generated sources (options go through env: a VAR=x prefix on a shell
# function would stay set for the following calls)
gen() { # gen <micro tag> <out.c> [env assignments --] <vu2c args...>
	m=$1 o=$2
	shift 2
	envs=""
	while [ $# -gt 0 ] && [ "$1" != "--" ] && echo "$1" | grep -q "^[A-Z0-9_]*="; do envs="$envs $1"; shift; done
	[ "$1" = "--" ] && shift
	env $envs python3 -I vu2c.py micro-$m.bin $o "$@" > /dev/null
}
for e in 0298 0338 0288 0308 0de8 1260 01d8 13b0 03e8 0418 2138; do gen $e prog$e.c ${e#0}; done
gen 0000a prog0000a.c 0 --hooks=1b58,1c08,19d8,11b8 # hand0000a.c takes over at these labels
gen 0000b prog0000b.c VU2C_PLAY_CLAMP=1 -- 0 # Play! clamps floats: run 4 needs it
gen 02a8 prog02a8.c VU2C_JR=03d0,0450,05f0,06b0,0828,0918,0a38 -- 2a8 # data-driven JR targets
for e in 0f58 0f88 0ed8 10f8 1128 0f40; do gen $e prog$e.c VU2C_PLAY_CLAMP=1 -- ${e#0}; done
# clippers and slow paths included by hand versions
gen 0f58 clip0f58.c VU2C_PLAY_CLAMP=1 -- 1938
gen 1128 clip10f8.c VU2C_PLAY_CLAMP=1 VU2C_END=1cd8 -- 1698
python3 -I vu2c_stops.py micro-13b0.bin slow13b0.c vu_slow3589 13b0,03e8,0418,2138,0f28,1f18,2b48,1408,0600,15f0,2268 0418,1408,2138 > /dev/null
env VU2C_PLAY_CLAMP=1 python3 -I vu2c_stops.py micro-0000b.bin slow0000b.c vu_slow2941 0000,0340,0aa0,0dc0,1298 0340,0c00,0e90,1430 > /dev/null

# ---- programs: label | Mac sources | Vita source | Vita flags | captures
AUTO_FLAGS=-funsafe-math-optimizations # without it gcc turns NEON float compares into scalar VFP ones
PROGS="
auto0298|prog0298.c|prog0298.c|$AUTO_FLAGS|0298
auto0338|prog0338.c|prog0338.c|$AUTO_FLAGS|0338
auto0288|prog0288.c|prog0288.c|$AUTO_FLAGS|0288
auto0308|prog0308.c|prog0308.c|$AUTO_FLAGS|0308
auto0000a|prog0000a.c|prog0000a.c|$AUTO_FLAGS|0000a
auto0de8|prog0de8.c|prog0de8.c|$AUTO_FLAGS|0de8
auto1260|prog1260.c|prog1260.c|$AUTO_FLAGS|1260
auto02a8|prog02a8.c|prog02a8.c|$AUTO_FLAGS|02a8
auto01d8|prog01d8.c|prog01d8.c|$AUTO_FLAGS|01d8
auto0f58|prog0f58.c|prog0f58.c|$AUTO_FLAGS|0f58
auto0f88|prog0f88.c|prog0f88.c|$AUTO_FLAGS|0f88
auto0ed8|prog0ed8.c|prog0ed8.c|$AUTO_FLAGS|0ed8
auto10f8|prog10f8.c|prog10f8.c|$AUTO_FLAGS|10f8
auto1128|prog1128.c|prog1128.c|$AUTO_FLAGS|1128
auto0f40|prog0f40.c|prog0f40.c|$AUTO_FLAGS|0f40
auto13b0|prog13b0.c|prog13b0.c|$AUTO_FLAGS|13b0
auto03e8|prog03e8.c|prog03e8.c|$AUTO_FLAGS|03e8
auto0418|prog0418.c|prog0418.c|$AUTO_FLAGS|0418
auto2138|prog2138.c|prog2138.c|$AUTO_FLAGS|2138
auto0000b|prog0000b.c|prog0000b.c|$AUTO_FLAGS|0000b
hand0298|hand0298.c|hand0298.c|-fno-schedule-insns|0298
hand0338|hand0338.c|hand0338.c|-fno-schedule-insns|0338,0288,0308
hand0000a|hand0000a.c|hand0000a.c|-funsafe-math-optimizations|0000a
hand0de8|hand0de8.c|hand0de8.c|-fno-schedule-insns|0de8,1260
hand02a8|hand02a8.c|hand02a8.c|-fno-schedule-insns|02a8
hand0f58|hand0f58.c|hand0f58.c|-fno-schedule-insns -funsafe-math-optimizations|0f58,0f88,0ed8
hand10f8|hand10f8.c|hand10f8.c|-fno-schedule-insns -funsafe-math-optimizations|10f8,1128,0f40
hand13b0|hand13b0.c slow13b0.c|hand13b0_all.c|-fno-schedule-insns|13b0,03e8,0418,2138
hand0000b|hand0000b.c slow0000b.c|hand0000b_all.c|-fno-schedule-insns|0000b
"

echo "### Mac checks: runs giving Play!'s results, round to nearest / toward zero"
echo "$PROGS" | while IFS='|' read -r l mac vita flags caps; do
	[ -n "$l" ] || continue
	# no contraction into fused multiply-adds: the VU and ARMv7 NEON round after each step
	clang -O2 -ffp-contract=off -w -I. -o check_$l check.c $mac
	for c in $(echo $caps | tr , ' '); do
		printf "%-10s %-6s nearest: %s\n%-10s %-6s zero:    %s\n" $l $c "$(./check_$l caps-$c.bin | tail -1)" \
			$l $c "$(VU_RTZ=1 ./check_$l caps-$c.bin | tail -1)"
	done
	rm -f check_$l
done
[ "$MODE" = check ] && exit 0

echo
echo "### Vita builds measured in the Cortex-A9 model"
echo "$PROGS" | while IFS='|' read -r l mac vita flags caps; do
	[ -n "$l" ] || continue
	case $l in hand*) rcps="1 0" ;; *) rcps="-" ;; esac
	for rcp in $rcps; do
		elf=$l.a9.elf
		d=""
		if [ "$rcp" != - ]; then
			# 1: NEON reciprocal estimate refined twice (default on the Vita); 0: exact division
			elf=$l.rcp$rcp.a9.elf
			d=-DHAND_FAST_RCP=$rcp
		fi
		$V/arm-vita-eabi-gcc -O2 $flags $d $A9 -c $vita -o $elf.o
		$V/arm-vita-eabi-ld -Ttext=0x10000 -e vu_prog $elf.o -o $elf
		rm -f $elf.o
		for c in $(echo $caps | tr , ' '); do
			echo "-- $l $c ${d:-}"
			../../.venv/bin/python -I a9run.py $elf caps-$c.bin | sed -n '/runs give/,$p'
		done
	done
done
