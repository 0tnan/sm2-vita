#!/bin/zsh
# see buildinggpu.cpp
cd ${0:h}
U=../../upstream/Play; O=${TMPDIR:-/tmp}/buildinggpu; mkdir -p $O
clang -std=c11 -O2 -w -ffp-contract=off -DVU_HOST_KICK=record_kick -c ../port/vu1/hand0000a.c -Dvu_prog=vu_hand0000a -o $O/prog.o &&
clang++ -std=c++17 -O2 -w -ffp-contract=off -I../port/vu1 -I../port/src -I$U/Source -I$U/deps/Framework/include buildinggpu.cpp $O/prog.o -o $O/buildinggpu && $O/buildinggpu "$@"
