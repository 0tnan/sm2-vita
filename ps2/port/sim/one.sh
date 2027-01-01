#!/bin/zsh
# ./one.sh <out> <scene city|story|tuto> [vblanks a,b] [seconds] : profile with the cache model, later than the first picture
cd "$(dirname "$0")"; export OPT='ombres=0\nhorloge=8\nvif1_fil=2\ncoeurs=4\n'
rm -f $1/prof*.bin; SM2_CACHE=1 SM2_PROF=${3:-30,35} STATE=../maccheck/st-$2/$2.zip ./run.sh prof.txt $1 ${4:-100} > /dev/null
Y=sym${ELF:+-$ELF}.txt; ../../../.venv/bin/python -I prof.py $1/prof1.bin $Y 70 > $1/prof.txt; echo "== $1"; grep -A1 "^thread" $1/prof.txt | grep -v "^--" | cut -c1-175
