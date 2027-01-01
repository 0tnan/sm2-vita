#!/bin/zsh
# ./groups.sh <prefix> <seconds> <from-to>... : story scene with only these entries of vu1/table.h native; end pictures
cd "$(dirname "$0")"; P=$1; T=$2; shift 2
for g in $*; do OPT="ombres=0\nvu1_natif=$(( (${g%-*} + 1) * 1000 + ${g#*-} ))\n" STATE=../maccheck/st-${SCENE:-story}/${SCENE:-story}.zip ./run.sh ${SCRIPT:-prof.txt} $P-$g $T > /dev/null & done; wait
