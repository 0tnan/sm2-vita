#!/bin/zsh
# ./build.sh : ../shaders/*.gxp, the programs of keys.txt compiled with the console's own
# compiler (libshacccg.suprx, copied from the user's Vita: never to be redistributed).
# Their names have a hash of the source: those that are there already stay, the others go. -a: all again
set -e; setopt null_glob
cd "$(dirname "$0")"
T=$(mktemp -d); mkdir $T/src
c++ -std=c++17 -o $T/dump dump.cpp && $T/dump $T/src $(cat keys.txt)
mkdir -p ../shaders; [ "$1" = -a ] && rm -f ../shaders/*.gxp
for g in ../shaders/*.gxp; do s=($T/src/${g:t:r}.*); [ ${#s} = 1 ] || rm $g; done
touch $T/list; for s in $T/src/*; do [ -s ../shaders/${s:t:r}.gxp ] || echo $s; done > $T/list
for i in {0..7}; do awk "NR%8==$i" $T/list > $T/l$i; [ -s $T/l$i ] && { xargs ../../../.venv/bin/python shacc.py libshacccg.suprx ../shaders < $T/l$i > $T/log$i 2>&1 & }; done; wait
cat $T/log* < /dev/null | grep -v "^ok\|^module_start\|^compiler\| of " || true
echo "$(ls ../shaders | wc -l) of $(ls $T/src | wc -l) programs, $(wc -l < $T/list) compiled"
