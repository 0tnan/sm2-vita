#!/bin/zsh
# tas/build.sh : eboot-tas.bin, the same program with tas/tas.cpp (who holds the memory). After ./vpk.sh; not for a package
set -e; cd "$(dirname "$0")/.."; V=$(cd ../../tools/vitasdk/bin && pwd)
$V/arm-vita-eabi-g++ -std=c++20 -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -ffixed-r9 -g1 -c tas/tas.cpp -o tas/tas.o
X=(tas/tas.o); for f in malloc free calloc realloc memalign _Znwj _Znaj _ZnwjSt11align_val_t _ZnajSt11align_val_t _ZdlPv _ZdaPv _ZdlPvj _ZdaPvj _ZdlPvSt11align_val_t _ZdlPvjSt11align_val_t _ZdaPvSt11align_val_t; do X+=(-Wl,--wrap=$f); done
sed -e "s#\$A9 obj-host/\*.o#$X &#" -e 's#^\(ID=.*\)$#\1; ID=tas${ID:3}#' vpk.sh > vpk-tas.sh; chmod +x vpk-tas.sh
grep -q "tas/tas.o" vpk-tas.sh; ELF=sm2vita-tas.elf ./vpk-tas.sh link; rm vpk-tas.sh
$V/vita-elf-create sm2vita-tas.elf tas/tas.velf; $V/vita-make-fself -c tas/tas.velf eboot-tas.bin; ls -la eboot-tas.bin
