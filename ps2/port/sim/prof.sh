#!/bin/zsh
# ./prof.sh <prefix> [seconds] [scenes] : profiles of the four reference scenes at once
# -> <prefix>-<scene>/prof.txt, and a summary: cycles per vblank and thread
cd "$(dirname "$0")"; L=../maccheck; T=${2:-55}
setopt null_glob; one() { rm -f $1/prof*.bin; SM2_PROF=$3 STATE=$2 ./run.sh prof.txt $1 $T > /dev/null; [ -f $1/prof1.bin ] && ../../../.venv/bin/python -I prof.py $1/prof1.bin sym.txt 60 > $1/prof.txt; }
S=(${=3:-legal video city story})
for s in $S; do
	case $s in
	legal) one $1-legal $L/st-logos/legal.zip 20,40 & ;;
	video) one $1-video $L/st-logos2/v780.zip 34,44 & ;;
	city) one $1-city $L/st-city/city.zip 5,8 & ;;
	story) one $1-story $L/st-story/story.zip 5,8 & ;;
	esac
done; wait
for s in $S; do echo "== $s"; grep "^thread" $1-$s/prof.txt | awk '$4 > 0.3 || $7 > 0.3' | sed 's/ instructions, / instr, /'; grep -c "CRASH\|STALE" $1-$s/log.txt; done
