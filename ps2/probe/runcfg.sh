#!/bin/sh
# ./runcfg.sh <name> [KEY=VALUE ...] : boot the story3 disc with extra GAME.INI
# settings (Flags: NAME=1, Ints: I:NAME=value), reach the rooftop over the
# street, then measure: two block-count dumps 10 s apart (EE, VU1), a GS draw
# sequence (gsseq) and screenshots. Results in runs/cfg-<name>/. Several can
# run at once (own disc image and playdata copy each).
cd "$(dirname "$0")"
N=$1; shift
R=runs/cfg-$N
ISO=../disc-mod/cfg-$N.iso
INI=$(mktemp)
{
	printf '[Strings]\nSKU=SLES-52372\n\n[Ints]\nSTORY_MISSION=3\n'
	for kv in "$@"; do case $kv in I:*) echo "${kv#I:}";; esac; done
	printf '\n[Flags]\nFORCE_PAL=1\n'
	for kv in "$@"; do case $kv in I:*) ;; *) echo "$kv";; esac; done
} > "$INI"
python3 -I ../tools/patch_gameini.py ../disc-mod/sm2-story3.iso "$ISO" "$INI" > /dev/null || exit 1
rm -f "$INI"
rm -rf playdata-$N && cp -R playdata playdata-$N
SM2_ISO=$ISO SM2_PLAYDATA=$PWD/playdata-$N SM2_SHOT_MS=0 SM2_GSSEQ_FRAMES=20 ./run.sh 900 $R > /dev/null 2>&1 &
sleep 3
./waittitle.sh $R > /dev/null || exit 1
printf 'start:600\nwait:3000\ncircle:300\nwait:3000\ncross:300\nwait:6000\nstart:300\nwait:4000\ncross:300\nwait:3000\ncross:300\nwait:3000\ncross:300\nwait:25000\nshot\nwait:5000\nbb\nwait:10000\nbb\ngsseq\nwait:3000\nshot\n' >> $R/pad.txt
# done when the sequence is written and the last screenshot taken
while ! grep -q 'GSSEQ\] .* entries' $R/err.txt 2>/dev/null || [ "$(ls $R/fb | wc -l)" -lt 2 ]; do
	kill -0 "$(cat $R/pid)" 2>/dev/null || { echo "$N: probe exited"; exit 1; }
	sleep 2
done
kill "$(cat $R/pid)" 2>/dev/null
rm -rf playdata-$N "$ISO"
echo "$N: done"
