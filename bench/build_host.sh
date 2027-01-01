#!/bin/sh
# Build the native-vs-lifted benchmark for the host (Apple Silicon).
#   ./build_host.sh [tls|notls]   (default tls = XboxRecomp as shipped)
set -e
cd "$(dirname "$0")"
RT=../upstream/XboxRecomp/templates/runtime
MODE=${1:-tls}
OUT=out/host-$MODE
mkdir -p "$OUT/rt"
cp "$RT"/*.h "$OUT/rt/"
if [ "$MODE" = notls ]; then
    # Plain globals instead of thread-locals: what a single-guest-thread port could use.
    sed -i '' 's/#  define RECOMP_TLS __thread/#  define RECOMP_TLS/' "$OUT/rt/recomp_types.h"
fi
CC="clang -O2 -w -I$OUT/rt"
GEN="-DRECOMP_GENERATED_CODE=1 -include stdint.h -include stddef.h -include string.h -include math.h -include recomp_types.h"
$CC -fno-vectorize -fno-slp-vectorize -c kernels.c -o "$OUT/kernels.o"
$CC $GEN -c lifted_x87.c -o "$OUT/lifted_x87.o"
$CC $GEN -c lifted_sse.c -o "$OUT/lifted_sse.o"
$CC -c rt_globals.c -o "$OUT/rt_globals.o"
$CC -c bench.c -o "$OUT/bench.o"
clang "$OUT"/*.o -o "$OUT/bench"
echo "$OUT/bench"
