#!/bin/zsh
# ./theatre.sh <name:mode>... : the theatre's entrance (17 = story_14); mode 0: X never pressed after the start, N: X every N ms. 4 at a time
cd "$(dirname "$0")"
export SM2_EE_NATIVE=$PWD/st-docteur/libcheck.dylib SM2_SPLIT=1 SM2_VIF1=3 SM2_CLOCK=8
one() { t=${1%%:*}; x=${1#*:}; f=st-boss-th$t.txt
	{ printf 'poke:187D328=11\nstart:300\nwait:4000\ncross:300\nwait:3000\ncross:300\nwait:3000\ncross:300\n'
	for i in {1..14}; do printf 'set:story_checkpoint=2\nset:ll_current=2\npoke:5E3E34=C\ncity:1\n'; done
	k=0; for i in {1..5}; do if [ $x = 0 ]; then echo wait:9000; else for j in {1..$((9000 / x))}; do printf 'wait:%d\ncross:200\n' $((x - 400)); done; fi; printf 'shot\ncity:1\nget:g_movie_skipped\n'; done; echo save:e.zip; } > $f
	STATE=st-docteur/nom.zip ./check.sh $f th-$t 100 0 > th-$t.out 2>&1
	ffmpeg -v error -y -i th-$t/s%02d.png -vf "scale=320:-1,tile=5x1" -frames:v 1 th-$t/row.png
	echo "$t skipped $(grep -a 'g_movie_skipped =' th-$t/log.txt | sed 's/.*= //' | tr '\n' ' ') $(grep -a '\[CITY\]' th-$t/log.txt | tail -1 | cut -c1-70)"; }
i=0; for n in $@; do one $n & i=$((i+1)); [ $((i % 4)) = 0 ] && wait; done; wait
