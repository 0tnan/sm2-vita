#!/bin/zsh
# Scenes for the profile of the EE code: ./train.sh <seconds> <scene.zip>... , all at once -> train-<scene>/root/ux0/data/sm2vita/gcda.bin
cd "$(dirname "$0")"; export OPT='ombres=0\nhorloge=8\nvif1_fil=2\ncoeurs=4\n' ELF=sm2vita-prof.elf; T=$1; shift
[ sym-$ELF.txt -nt ../$ELF ] || ../../../tools/vitasdk/bin/arm-vita-eabi-nm -C ../$ELF > sym-$ELF.txt
for z in $@; do n=$(basename $z .zip); STATE=$z ./run.sh ${SCRIPT:-train.txt} train-$n $T > /dev/null & done; wait
for z in $@; do n=$(basename $z .zip); echo "$n: $(ls -la train-$n/root/ux0/data/sm2vita/gcda.bin | awk '{print $5}') $(grep -h 'vblank' train-$n/log.txt | tail -1)"; done
