#!/bin/zsh
# ./revue.sh <number>... : each story mission started from the name screen (STORY_MISSION poked), 4 at a time: does it load?
cd "$(dirname "$0")"
export SM2_EE_NATIVE=$PWD/st-docteur/libcheck.dylib SM2_SPLIT=1 SM2_VIF1=3 SM2_CLOCK=8
one() { n=$1
	printf 'poke:187D328=%X\nstart:300\nwait:4000\ncross:300\nwait:3000\ncross:300\nwait:3000\ncross:300\nwait:5000\ncross:300\nwait:5000\nshot\ncross:300\nwait:8000\nshot\nget:g_mission_status\nget:gv_num_current_story\ncity:1\nsave:e.zip\n' $n > st-boss-r$n.txt
	STATE=st-docteur/nom.zip ./check.sh st-boss-r$n.txt re-$n 70 0 > re-$n.out 2>&1
	echo "$n $(grep -a 'g_mission_status =\|gv_num_current_story =' re-$n/log.txt | sed 's/.*\] //' | tr '\n' ' ') $(grep -a '\[CITY\]' re-$n/log.txt | tail -1 | cut -c1-110)"; }
i=0; for n in $@; do one $n & i=$((i+1)); [ $((i % 4)) = 0 ] && wait; done; wait; echo END
