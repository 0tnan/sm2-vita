#!/bin/zsh
# ./compare.sh <prefix> [seconds] [script] : the three reference scenes at once, against good-*
cd "$(dirname "$0")"; T=${2:-50}
STATE=st-city/city.zip ./check.sh ${3:-ref.txt} $1-city $T 0 > /dev/null &
STATE=st-story/story.zip ./check.sh ${3:-ref.txt} $1-story $T 0 > /dev/null &
./check.sh logos2.txt $1-logos $T 0 > /dev/null & wait
for d in city story logos; do for f in $1-$d/*.bmp; do cmp -s $f good-$d/${f:t} && echo -n "= " || python3 -I ../sim/pixdiff.py $1-$d good-$d | grep ${f:t}; done; echo $d; done
