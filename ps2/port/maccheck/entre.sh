#!/bin/zsh
# ./entre.sh <checkpoint> <number>... : a story mission entered at a checkpoint from the name screen, 4 at a time (number = script + 3 from story_06 on)
cd "$(dirname "$0")"; K=$1; shift
export SM2_EE_NATIVE=$PWD/st-docteur/libcheck.dylib SM2_SPLIT=1 SM2_VIF1=3 SM2_CLOCK=8
one() { n=$1; f=st-boss-k$n-$K.txt
	{ printf 'poke:187D328=%X\nstart:300\nwait:4000\ncross:300\nwait:3000\ncross:300\nwait:3000\ncross:300\n' $n
	for i in {1..14}; do printf 'set:story_checkpoint=%d\nset:ll_current=2\npoke:5E3E34=C\ncity:1\n' $K; done
	for i in {1..6}; do printf 'wait:7000\nshot\ncity:1\nget:g_mission_status\ncross:200\n'; done; echo save:e.zip; } > $f
	STATE=st-docteur/nom.zip ./check.sh $f en-$n-$K 100 0 > en-$n-$K.out 2>&1
	ffmpeg -v error -y -i en-$n-$K/s%02d.png -vf "scale=320:-1,tile=6x1" -frames:v 1 en-$n-$K/row.png
	echo "$n $(grep -a 'g_mission_status =' en-$n-$K/log.txt | sed 's/.*= //' | tr '\n' ' ') $(grep -a '\[CITY\]' en-$n-$K/log.txt | tail -1 | cut -c1-150)"; }
i=0; for n in $@; do one $n & i=$((i+1)); [ $((i % 4)) = 0 ] && wait; done; wait
