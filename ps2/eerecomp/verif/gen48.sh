#!/bin/zsh
# gen48.sh <dir> [ee2c options] -- [clang options]: generate, build eecheck
cd ${E:-$HOME/Documents/Projects/sm2-vita/ps2/eerecomp}; G=$1; shift; o=(); while [ $# -gt 0 -a "$1" != -- ]; do o+=$1; shift; done; shift
mkdir -p $G; rm -rf $G.n; python3 -I ee2c.py $HOME/Documents/Projects/sm2-vita/ps2/disc/SLES_523.72 $G.n --files 128 $o | tail -1
for f in $G.n/*; do cmp -s $f $G/$(basename $f) || cp $f $G/; done; rm -rf $G.n
./macbuild.sh $G "$@" 2>&1 | grep -i 'error' | head
