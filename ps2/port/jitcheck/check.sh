#!/bin/zsh
# ./check.sh : build, then compare on every block of two saved scenes, in parallel
cd "$(dirname "$0")"; ./build.sh || exit 1
I=$PWD/../../..
one() { # out, playdata, state, iso
	mkdir -p $1; [ -d $2 ] || cp -R ../../probe/playdata $2
	PLAY_DATA_PATH=$PWD/$2 STATE=$3 ./jitcheck $4 $1 ../sim/few.txt 0 > $1/log.txt 2>&1 & p=$!
	for i in {1..80}; do sleep 1; kill -0 $p 2>/dev/null || return; done; kill $p; echo "$1: too long"
}
one o1 pd1 ../maccheck/st-city/city.zip "$I/iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso" &
one o2 pd2 ../maccheck/st-story/story.zip $I/ps2/disc-mod/sm2-story3.iso &
wait
grep -h "JITCHECK\] [A-Z][a-zA-Z]*:\|JITCHECK\] DIFF" o1/log.txt o2/log.txt
for i in 00 01 02 03 04; do cmp o1/s$i.bmp ../maccheck/ld-city/s$i.bmp; cmp o2/s$i.bmp ../maccheck/ld-story/s$i.bmp; done && echo "pictures compared"
