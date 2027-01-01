#!/bin/zsh
# ./filmcheck.sh [threads] [one picture out of] : the films of the disc by the old and the new decoder, eight films at a time
cd "$(dirname "$0")"; R=../../..; U=$R/upstream/Play-vita; B=$R/upstream/Play/build-retro
D="${ISO:-$R/iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso}"
L=($(find $B -name "libPlayCore*.a" -o -name "libFramework.a" -o -name "libCodeGen.a"))
clang++ -std=c++20 -O2 ${=SAN} -w -I$U/Source -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I../../../upstream/Play-vita/Source/app_shared -I$U/Source/app_shared -I$U/deps/Dependencies/ghc_filesystem/include filmcheck.cpp $U/Source/ee/IPU.cpp $U/Source/ee/IpuPicture.cpp $U/Source/ee/IPU_*.cpp $L -Wl,-undefined,dynamic_lookup -o filmcheck || exit 1
for i in {0..7}; do ./filmcheck "$D" $i ${1:-2} ${2:-1} & done; wait
