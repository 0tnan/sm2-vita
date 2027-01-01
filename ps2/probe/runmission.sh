#!/bin/sh
# ./runmission.sh <n> : boot disc-mod/sm2-story<n>.iso, reach gameplay, save a
# state, then try to swing; captures in runs/s<n>/fb
cd "$(dirname "$0")"
N=$1; R=runs/s$N
rm -rf playdata-s$N && cp -R playdata playdata-s$N
SM2_ISO=../disc-mod/sm2-story$N.iso SM2_PLAYDATA=$PWD/playdata-s$N SM2_SHOT_MS=0 ./run.sh 1800 $R &
sleep 3
./waittitle.sh $R >/dev/null
printf 'start:600\nwait:3000\ncircle:300\nwait:3000\ncross:300\nwait:6000\nstart:300\nwait:4000\ncross:300\nwait:3000\ncross:300\nwait:3000\ncross:300\nwait:25000\nshot\ncross:300\nwait:6000\ncross:300\nwait:6000\nshot\nsave\nbb\nwait:15000\nbb\nshot\n' >> $R/pad.txt
for d in lup lright ldown lleft; do printf "load\nwait:1500\n$d:1000\ncross:250\nr1+$d:2000\nshot\ncross:200\nr1+$d:2000\nshot\n" >> $R/pad.txt; done
wait
