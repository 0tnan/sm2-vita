#!/bin/zsh
# tour.sh <tag> [option=n ...] : all the moving scenes, one line each (fix.sh); about 18 min. The first one is run once before, for the code cache.
cd "$(dirname "$0")"; T=$1; shift; WARM=1 SC=toit-a ./fix.sh $T $@; L=(); for f in ../maccheck/st-move/mv-*.zip; do s=${${f:t:r}#mv-}; [ $s = toit-a ] || L+=($s); done; SC="$L" ./fix.sh $T $@ | sed 1d; echo TOUR END
