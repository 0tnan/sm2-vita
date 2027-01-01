#!/bin/zsh
# caps.sh <gen dir> [env...]: all captures, 9 at once
G=$1; shift; L=${CAPS:-$HOME/Documents/Projects/sm2-vita/ps2/eerecomp/caps/allcaps.txt}
T=$(mktemp -d)
cat $L | env "$@" xargs -P 9 -n 5 sh -c '"$0" "$@" > '$T'/$$.txt 2>&1' $G/eecheck
cat $T/*.txt > ${OUT:-$G/caps.txt}; rm -r $T
grep -c '    ok' ${OUT:-$G/caps.txt}; grep -c MISMATCH ${OUT:-$G/caps.txt}
