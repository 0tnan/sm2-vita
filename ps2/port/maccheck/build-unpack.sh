#!/bin/zsh
# ./build.sh : maccheck, against the Mac build of the patched Play!
set -e
cd "$(dirname "$0")"
U=../../../upstream/Play; B=$U/build-check/Source/ui_libretro
F=(-std=c++20 -DSM2_CHECK_UNPACK -O3 -ffast-math -fno-finite-math-only -w -Iinc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include)
mkdir -p obj-check
clang++ $F -c ../src/GSH_Gxm.cpp -o obj-check/GSH_Gxm.o & clang++ $F -c fakegxm.cpp -o obj-check/fakegxm.o & clang++ $F -c maccheck.cpp -o obj-check/maccheck.o & wait
clang++ obj-check/*.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o maccheck.unpack
