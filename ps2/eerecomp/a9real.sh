#!/bin/zsh
# The objects that go into the package (../port/obj-ee-pgo), run in Unicorn on the captures:
#   ./a9real.sh <out.elf> [obj dir]    then a9ee.py <out.elf> caps...
E=$(cd "$(dirname "$0")" && pwd); O=${2:-$E/../port/obj-ee-pgo}
V=$(cd "$E/../../tools/vitasdk/bin" && pwd)
F=(-O2 -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -fno-math-errno -fno-strict-aliasing -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r9 -ffixed-r6 -ffixed-r8 -w -I $E -I $E/../port/gen)
$V/arm-vita-eabi-gcc $F -fno-tree-loop-distribute-patterns -c $E/a9rt.c -o $1.rt.o && \
$V/arm-vita-eabi-gcc -nostdlib -Wl,-Ttext=0x10000 -Wl,-e,a9_run -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb $1.rt.o $O/*.o -lgcc -o $1 && rm $1.rt.o && $V/arm-vita-eabi-size $1
