#!/bin/zsh
# see scenecheck.cpp
cd ${0:h}
P=../port; U=../../upstream/Play
O=${TMPDIR:-/tmp}/scenecheck; mkdir -p $O
F=(-O2 -w -ffp-contract=off -I$P/vu1 -I$U/Source -I$U/deps/Framework/include)
for f in $P/vu1/skel*.c; do o=$O/${f:t:r}.o; [ $o -nt $f ] || clang ${=F} -DVU_HOST_KICK=vu_skel_kick -c $f -o $o || exit 1; done
grep -oE "^void vu_(auto|hand)[0-9a-f_]*" $P/src/vu1_scene.cpp | awk '{print "void " $2 "(void) {}"}' > $O/none.c
clang -c $O/none.c -o $O/none.o && clang++ -std=c++17 $F scenecheck.cpp $O/skel*.o $O/none.o -o $O/scenecheck || exit 1
$O/scenecheck "$@"
