#!/bin/zsh
# ./build.sh : maccheck, against the Mac build of the patched Play!
set -e
cd "$(dirname "$0")"
U=../../../upstream/Play; B=$U/build-retro/Source/ui_libretro
F=(-std=c++20 -O3 -ffast-math -fno-finite-math-only -w -DBLENDSTAT -Iinc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include)
mkdir -p obj-bs
clang++ $F -c ../src/GSH_Gxm.cpp -o obj-bs/GSH_Gxm.o & clang++ $F -c fakegxm.cpp -o obj-bs/fakegxm.o & clang++ $F -c maccheck.cpp -o obj-bs/maccheck.o & wait
clang++ obj-bs/*.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o maccheck-bs
