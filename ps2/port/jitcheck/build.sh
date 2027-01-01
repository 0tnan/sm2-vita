#!/bin/zsh
# ./build.sh : maccheck with the port's JIT sources, original and rewritten passes compared
set -e
cd "$(dirname "$0")"; mkdir -p inc obj; python3 -I gen.py
U=../../../upstream/Play; C=../../../upstream/Play-vita/deps/CodeGen; B=$U/build-retro/Source/ui_libretro
F=(-std=c++20 -O2 -w -Iinc -I$C/include -I$U/deps/Framework/include)
for f in $C/src/*.cpp gen_Optimize.cpp; do
	n=$(basename $f .cpp); [ $n = Jitter_Optimize ] && continue
	case $n in *x86*|*AArch32*|*Wasm*|VitaCodeArena|ObjectFile|CoffObjectFile|ElfObjectFile|MachoObjectFile|JitExternalLinks|Jitter_CodeGenFactory) [ $n = Jitter_CodeGenFactory ] || continue;; esac
	clang++ $F -c $f -o obj/$n.o & done; wait
sed 's/fprintf(stderr, "\[CHECK\] end\\n");/extern "C" void JitCheckReport(); &/; ' ../maccheck/maccheck.cpp | sed 's/extern "C" void JitCheckReport(); //; s/^int main(/extern "C" void JitCheckReport();\nint main(/; s/fprintf(stderr, "\[CHECK\] end\\n");/JitCheckReport(); &/' > gen_maccheck.cpp
clang++ -std=c++20 -O2 -w -I../maccheck/inc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$C/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include -I../src -c gen_maccheck.cpp -o obj/maccheck.o
clang++ obj/*.o ../maccheck/obj/GSH_Gxm.o ../maccheck/obj/fakegxm.o $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o jitcheck
