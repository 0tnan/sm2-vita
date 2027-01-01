#!/bin/zsh
# ./same.sh <dir> <ref dir>...: is each image of dir in the ref dirs?
cd "$(dirname "$0")"; setopt null_glob
typeset -A h; for r in ${@:2}; do for f in $r/s*.bmp; do h[$(md5 -q $f)]=${f:t:r}; done; done
echo -n "$1:"; for f in $1/s*.bmp; do echo -n " ${h[$(md5 -q $f)]:-DIFFERENT}"; done; echo; grep -a "done by two" $1/log.txt | tail -1 | cut -c9-
