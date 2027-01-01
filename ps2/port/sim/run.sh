#!/bin/zsh
# ./run.sh <script> <out dir> [seconds] : simulate ../sm2vita.elf; screens as PNG
cd "$(dirname "$0")"; setopt null_glob
R=$(cd ../../.. && pwd); O=$2
mkdir -p $O/root/ux0/data/sm2vita/shaders $O/root/ur0/data
: > $O/root/ur0/data/libshacccg.suprx
mkdir -p $O/root/app0; ln -sf $PWD/../jit.bin $O/root/app0/jit.bin # as in the package
ln -sf $PWD/../shaders.bin $O/root/app0/shaders.bin
I="${ISO:-$R/iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso}"; ln -sf "$(cd "$(dirname "$I")" && pwd)/$(basename "$I")" $O/root/ux0/data/sm2vita/jeu.iso
printf "${OPT:-ombres=0\\n}" > $O/root/ux0/data/sm2vita/options.txt # OPT="vu1_natif=0\\n"
S=$O/root/ux0/data/sm2vita/depart.zip
if [ -n "$STATE" ]; then ln -sf "$(cd "$(dirname "$STATE")" && pwd)/$(basename "$STATE")" $S; elif [ -L $S ]; then unlink $S; fi # STATE=file: start there
E=${ELF:-sm2vita.elf}; Y=sym${ELF:+-$ELF}.txt
[ $Y -nt ../$E ] || { $R/tools/vitasdk/bin/arm-vita-eabi-nm -C ../$E > $Y.$$ && mv $Y.$$ $Y; } # several at a time
./sim ../$E $Y $O/root $O $1 ${3:-60} > $O/log.txt 2>&1; echo "exit $?"
for f in $O/*.bmp; do sips -s format png $f --out ${f%.bmp}.png >/dev/null; done
