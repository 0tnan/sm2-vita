#!/bin/zsh
# scenes.sh <tag> [option=n ...] : the reference scenes, one after the other (about 70 s each); SC="a b" for some of them
cd "$(dirname "$0")/.."; T=$1; shift
for s in ${=SC:-nanto-a livraison-a toit-d devant-c}; do echo "== $T-$s"; ./banc.sh run $T-$s maccheck/st-move/mv-$s.zip vita-bench/pad-balance.txt ${SECS:-40} $@; done
