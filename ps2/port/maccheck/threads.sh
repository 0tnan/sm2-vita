#!/bin/zsh
# ./threads.sh [seconds] [window] : VIF1 on its own thread (2) must give the images of the same timing in place (1),
# in the three reference scenes
cd "$(dirname "$0")"; T=${1:-45}; export SM2_VIF1_WINDOW=${2:-65536}
for m in 1 2; do
	SM2_VIF1=$m STATE=st-city/city.zip ./check.sh ref.txt th$m-city $T 0 > /dev/null &
	SM2_VIF1=$m STATE=st-story/story.zip ./check.sh ref.txt th$m-story $T 0 > /dev/null &
	SM2_VIF1=$m ./check.sh logos2.txt th$m-logos $T 0 > /dev/null &
done; wait
for d in city story logos; do
	n=0; same=0; for f in th1-$d/*.bmp; do n=$((n + 1)); cmp -s $f th2-$d/${f:t} && same=$((same + 1)); done
	echo "$d: $same of $n images identical ($(ls th2-$d/*.bmp | wc -l | tr -d ' ') with the thread); $(grep 'CHECK\] [0-9]' th1-$d/log.txt | tail -1 | cut -c1-60) | $(grep 'CHECK\] [0-9]' th2-$d/log.txt | tail -1 | cut -c1-60)"
done
