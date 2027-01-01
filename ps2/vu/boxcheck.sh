#!/bin/zsh
# see boxcheck.cpp
cd ${0:h}
O=${TMPDIR:-/tmp}/boxcheck; mkdir -p $O; U=../../upstream/Play
clang -O1 -w -DVU_HOST_KICK=vu_kick -DHAND_FAST_RCP=1 -Dvu_prog=vu_hand0298 -I../port/vu1 -c ../port/vu1/hand0298.c -o $O/hand.o || exit 1
clang++ -std=c++20 -O2 -w -I../port/src -I$U/Source -I$U/deps/Framework/include boxcheck.cpp ../port/src/vu1_box.cpp $O/hand.o -o $O/boxcheck && $O/boxcheck "$@"
