#!/bin/zsh
# ./profv.sh <prefix> <seconds> <a-b>... : logo video (v780), profile of vblanks a to b -> <prefix>-<a-b>/prof.txt
cd "$(dirname "$0")"; setopt null_glob; P=$1; T=$2; shift 2
for w in $*; do (mkdir -p $P-$w; rm -f $P-$w/prof*.bin $P-$w/prof.txt; SM2_PROF=${w%-*},${w#*-} STATE=${VSTATE:-../maccheck/st-logos2/v780.zip} ./run.sh prof.txt $P-$w $T > /dev/null; [ -f $P-$w/prof1.bin ] && ../../../.venv/bin/python -I prof.py $P-$w/prof1.bin sym.txt 60 > $P-$w/prof.txt) & done; wait
for w in $*; do echo "== $w: $(grep STAT $P-$w/log.txt | tail -1 | cut -c1-75)"; [ -f $P-$w/prof.txt ] && grep "^thread" $P-$w/prof.txt; done
