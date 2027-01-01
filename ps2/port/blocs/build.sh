#!/bin/zsh
# ./build.sh : maccheck, noting the blocks met
set -e
cd "$(dirname "$0")"; mkdir -p obj; python3 -I gen.py
U=../../../upstream/Play; B=$U/build-retro/Source/ui_libretro
clang++ -std=c++20 -O2 -w -I$U/Source -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include -c gen_BasicBlock.cpp -o obj/BasicBlock.o
clang++ obj/BasicBlock.o ../maccheck/obj/*.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o blocs
