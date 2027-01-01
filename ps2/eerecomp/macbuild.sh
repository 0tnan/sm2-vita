#!/bin/zsh
# Build the Mac checker for the generated sources in $1:
#   ./macbuild.sh <gendir> [-DEE_TRACE '-DEE_BLK(a)=ee_blk(a)']
#   then <gendir>/eecheck cap_*.in.gz (EE_CALLS=file logs indirect targets)
setopt null_glob
E=$(cd "$(dirname "$0")" && pwd)
G=$(cd "$1" && pwd); shift
O=$G/mac; mkdir -p $O; rm -f $O/*.o
F=(-O1 -ffp-contract=off -Wno-unused-variable -Wno-unused-label "$@" -I $E -I $G)
ls $G/ee_code*.c $G/ee_table.c | xargs -P 8 -I{} sh -c 'clang "$@" -c "$0" -o '$O'/$(basename "$0").o' {} $F
clang $F $E/eecheck.c $O/*.o -lz -o $G/eecheck
