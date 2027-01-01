#!/bin/zsh
# ./build.sh : maccheck, against the Mac build of the patched Play!
set -e
cd "$(dirname "$0")"
U=../../../upstream/Play; B=$U/build-retro/Source/ui_libretro
# X="-DDRAWLOG": the script command "log:<ms>" writes every draw
F=(${=X} -std=c++20 -O3 -ffast-math -fno-finite-math-only -w -Iinc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include)
mkdir -p obj
clang++ $F -c ../src/GSH_Gxm.cpp -o obj/GSH_Gxm.o & clang++ $F -c fakegxm.cpp -o obj/fakegxm.o & clang++ $F -c maccheck.cpp -o obj/maccheck.o & clang++ $F -c ../src/scene.cpp -o obj/scene.o & clang++ $F -c ../src/languages.cpp -o obj/languages.o & clang++ $F -fno-strict-aliasing -I../iop -c ../iop/iop_blocks.cpp -o obj/iop_blocks.o & wait
clang++ obj/*.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o maccheck.new && mv maccheck.new maccheck
