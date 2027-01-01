#!/bin/sh
# Compile the lifted C (not link) with the Vita toolchain for the Cortex-A9,
# as a Vita port would build it: Thumb-2, -O2, NEON/VFP, and RECOMP_TLS empty
# (vitasdk emulates __thread through __emutls calls; a port uses plain
# globals). Then disassemble, for tools/vita_ratio.py.
#   tools/build_vita_arm.sh [gen dir] [jobs]
set -eu
HERE=$(cd "$(dirname "$0")/.." && pwd)
cd "$HERE"
if [ "${1:-}" = --one ]; then GEN=src/recomp/gen; JOBS=1; else GEN=${1:-src/recomp/gen}; JOBS=${2:-10}; fi
OUT=build-vita-arm
VITASDK=${VITASDK:-$(cd ../tools/vitasdk && pwd)}
if [ "${1:-}" != --one ]; then
    mkdir -p "$OUT/inc" "$OUT/obj" "$OUT/dis"
    cp "$GEN"/*.h "$OUT/inc/"
    sed -i '' 's/#  define RECOMP_TLS __thread/#  define RECOMP_TLS/' "$OUT/inc/recomp_types.h"
fi
export G="$VITASDK/bin/arm-vita-eabi-gcc" OD="$VITASDK/bin/arm-vita-eabi-objdump" OUT GEN
one() {
  b=$(basename "$1" .c)
  "$G" -O2 -mcpu=cortex-a9 -mthumb -mfpu=neon -mfloat-abi=softfp -w \
      -I"$OUT/inc" -DRECOMP_GENERATED_CODE=1 -include stdint.h -include stddef.h \
      -include string.h -include math.h -include recomp_types.h \
      -c "$1" -o "$OUT/obj/$b.o" &&
  "$OD" -d --no-show-raw-insn "$OUT/obj/$b.o" > "$OUT/dis/$b.txt" || echo "FAILED $b"
}
if [ "${1:-}" = --one ]; then one "$2"; exit; fi
ls "$GEN"/recomp_0*.c | xargs -P "$JOBS" -n 1 "$0" --one
ls "$OUT"/dis | wc -l
