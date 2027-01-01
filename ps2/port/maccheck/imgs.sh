#!/bin/zsh
# ./imgs.sh : images of the four reference scenes (thread mode 0) against the good ones, at once
cd "$(dirname "$0")"; setopt null_glob
for d in city story; do SM2_VIF1=0 STATE=st-$d/$d.zip ./check.sh ref.txt c1-$d 44 0 > /dev/null & done
SM2_VIF1=0 ./check.sh logos2.txt c1-logos 44 0 > /dev/null & SM2_VIF1=0 STATE=st-logos2/v780.zip ./check.sh vids.txt c1-vids 44 0 > /dev/null & wait
for d in city story logos; do n=0; s=0; for f in c1-$d/*.bmp; do g=good-$d/${f:t}; [ -f $g ] && { n=$((n+1)); cmp -s $f $g && s=$((s+1)); }; done; echo "$d: $s of $n"; grep "CHECK\] [0-9]" c1-$d/log.txt | tail -1 | cut -c1-330; done
for f in c1-vids/*.bmp; do cmp -s $f st-vids/${f:t} && echo -n "= " || echo -n "DIFF "; done; echo vids
