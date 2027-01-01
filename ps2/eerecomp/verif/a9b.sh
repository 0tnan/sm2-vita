#!/bin/zsh
# Build the A9-model ELF (Cortex-A9, Thumb-2, page table base in r9) from the
# generated sources in $1: ./a9build.sh <gendir>, then a9ee.py <gendir>/ee.elf caps...
E=${E:-$HOME/Documents/Projects/sm2-vita/ps2/eerecomp}
V=$(cd "$E/../../tools/vitasdk/bin" && pwd)
setopt null_glob
cd $1
F=(-O2 -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -fno-math-errno -fno-strict-aliasing -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r9 -ffixed-r6 -ffixed-r8 -Wno-unused-variable -Wno-unused-label -I $E -I.)
cp $E/a9rt.c .
rm -f *.o ee.elf
ls ee_code*.c ee_table.c | xargs -P 10 -I{} $V/arm-vita-eabi-gcc $F -c {} -o {}.o
$V/arm-vita-eabi-gcc $F -fno-tree-loop-distribute-patterns -c a9rt.c -o a9rt.c.o
$V/arm-vita-eabi-gcc -nostdlib -Wl,-Ttext=0x10000 -Wl,-e,a9_run -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb *.o -lgcc -o ee.elf
$V/arm-vita-eabi-size ee.elf
