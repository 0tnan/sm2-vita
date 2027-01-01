#!/bin/zsh
# ./test.sh [rounds per block] [seed] : every recorded block, translated against the JIT (test.cpp)
set -e; cd "$(dirname "$0")"
U=../../../upstream/Play; B=$U/build-retro/Source/ui_libretro
F=(-std=c++20 -O2 -w -fno-strict-aliasing -DIOP_ALIGN_DOWN -I. -I$U/Source -I$U/Source/app_shared -I$U/deps/Dependencies/ghc_filesystem/include -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash)
python3 -I iop2c.py iop_blocks.cpp blocks/*.blk
mkdir -p obj; for f in iop_blocks test; do [ obj/$f.o -nt $f.cpp -a obj/$f.o -nt iop_blocks.h -a obj/$f.o -nt $U/Source/BasicBlock.h ] || clang++ $F -c $f.cpp -o obj/$f.o & done; wait
clang++ obj/iop_blocks.o obj/test.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o obj/test
cat blocks/*.blk > obj/all.blk
r=0; pids=(); for k in 1 2 3 4 5 6; do obj/test obj/all.blk ${1:-60} $((${2:-1} * 10 + k)) > obj/out$k.txt & pids+=($!); done
for p in $pids; do wait $p || r=1; done; for k in 1 2 3 4 5 6; do tail -1 obj/out$k.txt; done; [ $r = 0 ] || head -${LINES_:-30} obj/out1.txt; exit $r
