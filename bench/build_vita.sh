#!/bin/sh
# Build the kernels (native + lifted) with the Vita toolchain for Cortex-A9.
#   ./build_vita.sh [tls|notls]
# Produces out/vita-<mode>/bench.elf (freestanding, fixed addresses, for
# emu_count.py) and per-object disassembly for static inspection.
set -e
cd "$(dirname "$0")"
VITASDK=${VITASDK:-$(cd ../tools/vitasdk && pwd)}
RT=../upstream/XboxRecomp/templates/runtime
MODE=${1:-notls}
OUT=out/vita-$MODE
mkdir -p "$OUT/rt"
cp "$RT"/*.h "$OUT/rt/"
if [ "$MODE" = notls ]; then
    sed -i '' 's/#  define RECOMP_TLS __thread/#  define RECOMP_TLS/' "$OUT/rt/recomp_types.h"
fi
G="$VITASDK/bin/arm-vita-eabi-gcc"
CFLAGS="-O2 -mcpu=cortex-a9 -mthumb -mfpu=neon -mfloat-abi=softfp -w -I$OUT/rt"
GEN="-DRECOMP_GENERATED_CODE=1 -include stdint.h -include stddef.h -include string.h -include math.h -include recomp_types.h"
$G $CFLAGS -fno-tree-vectorize -c kernels.c -o "$OUT/kernels.o"
$G $CFLAGS $GEN -c lifted_x87.c -o "$OUT/lifted_x87.o"
$G $CFLAGS $GEN -c lifted_sse.c -o "$OUT/lifted_sse.o"
$G $CFLAGS -c rt_globals.c -o "$OUT/rt_globals.o"
$G $CFLAGS -c vita_driver.c -o "$OUT/vita_driver.o"
[ "$MODE" = notls ] && $G -nostdlib -nostartfiles -static -Wl,-Ttext=0x81000000 -Wl,-e,bench_init \
   "$OUT"/kernels.o "$OUT"/lifted_x87.o "$OUT"/lifted_sse.o "$OUT"/rt_globals.o "$OUT"/vita_driver.o \
   -lgcc -o "$OUT/bench.elf"
"$VITASDK/bin/arm-vita-eabi-size" "$OUT"/*.o
echo "$OUT/bench.elf"
