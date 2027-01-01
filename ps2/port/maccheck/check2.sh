#!/bin/zsh
# ./check.sh <script> <out dir> [seconds] [shadows 0|1] : one maccheck run, screens as PNG
cd "$(dirname "$0")"; setopt null_glob
mkdir -p $2; rm -f $2/*.bmp $2/*.png
PD=$PWD/playdata-$2; [ -d $PD ] || cp -R ../../probe/playdata $PD
PLAY_DATA_PATH=$PD ./${PROG:-maccheck} "${ISO:-../../../iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso}" $2 $1 ${4:-1} > $2/log.txt 2>&1 & p=$!
for i in {1..${3:-100}}; do sleep 1; kill -0 $p 2>/dev/null || break; done; kill $p 2>/dev/null
for f in $2/*.bmp; do sips -s format png $f --out ${f%.bmp}.png >/dev/null; done
grep "CHECK\] [0-9]" $2/log.txt; echo "targets created: $(grep -c 'new target' $2/log.txt)"
echo "graphics errors: $(grep -c "805B" $2/log.txt)"
