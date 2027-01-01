#!/bin/sh
# Headless session driven through a pad file, with a frame dump every
# RECOMP_PB_REPORT_MS (default 2 s). Append presses to runs/live/pad.txt:
#   echo start >> runs/live/pad.txt      echo "a:300" >> runs/live/pad.txt
# Frames land in runs/live/fb/fNNNNN.bmp, logs in runs/live/err.txt.
# Usage: ./live.sh [seconds] [build-dir]   (default 900 s, build-rel)
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$HERE"
SECS=${1:-900}
BUILD=${2:-build-rel}
rm -rf runs/live && mkdir -p runs/live/fb && : > runs/live/pad.txt
RECOMP_USB=1 RECOMP_PAD_LIVE=runs/live/pad.txt \
RECOMP_FB_DUMP=runs/live/fb/f RECOMP_PB_REPORT_MS=${RECOMP_PB_REPORT_MS:-2000} \
RECOMP_AC97_READY=1 RECOMP_PB_EXEC=1 RECOMP_VBLANK=paced \
    "./$BUILD/sm2recomp" > runs/live/out.txt 2> runs/live/err.txt &
pid=$!
echo $pid > runs/live/pid
i=0
while [ $i -lt "$SECS" ] && kill -0 $pid 2>/dev/null; do sleep 1; i=$((i+1)); done
kill -9 $pid 2>/dev/null
wait $pid
echo "exit=$? after ${i}s"
