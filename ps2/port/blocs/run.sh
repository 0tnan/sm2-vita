#!/bin/zsh
# ./run.sh <name> <script> [seconds] [shadows 0|1] : blocks met in a game -> <name>.raw  (ISO=, STATE= as for maccheck)
cd "$(dirname "$0")"
PD=$PWD/pd-$1; [ -d $PD ] || cp -R ../../probe/playdata $PD
mkdir -p o-$1
BLOCS=$1.raw PLAY_DATA_PATH=$PD ./blocs "${ISO:-../../../iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso}" o-$1 $2 ${4:-0} > o-$1/log.txt 2>&1 & p=$!
for i in {1..${3:-60}}; do sleep 1; kill -0 $p 2>/dev/null || break; done; kill $p 2>/dev/null
ls -la $1.raw | awk '{print $5, $9}'
