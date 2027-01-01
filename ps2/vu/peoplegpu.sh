#!/bin/zsh
# see peoplegpu.cpp
cd ${0:h}
U=../../upstream/Play; O=${TMPDIR:-/tmp}/peoplegpu; mkdir -p $O
clang++ -std=c++17 -O2 -w -ffp-contract=off -I../port/vu1 -I../port/src -I$U/Source -I$U/deps/Framework/include peoplegpu.cpp -o $O/peoplegpu && $O/peoplegpu "$@"
