#!/bin/zsh
# ./spucheck.sh <old Iop_SpuBase.cpp> <old Iop_SpuBase.h> : the new sound mixer against an old one
cd "$(dirname "$0")"; U=$PWD/../../../upstream/Play; T=$(mktemp -d); B=$U/build-retro/Source/ui_libretro
mkdir -p $T/old/iop $T/new/iop; cp $1 $T/old/iop/Iop_SpuBase.cpp; cp $2 $T/old/iop/Iop_SpuBase.h; cp ../../../upstream/Play-vita/Source/iop/Iop_SpuBase.{cpp,h} $T/new/iop/
for v in old new; do
	sed -i '' "s#\"../states/#\"states/#" $T/$v/iop/Iop_SpuBase.cpp
	(clang++ -std=c++20 -O2 -w -DNDEBUG -I$T/$v -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/ghc_filesystem/include spucheck.cpp $T/$v/iop/Iop_SpuBase.cpp \
		$(find $B -name libPlayCore.a) $(find $B -name libFramework.a) $(find $B -name "liblibzstd_zlibwrapper_static.a" -o -name libzstd.a) -lz -lbz2 -framework CoreFoundation -framework Foundation -o $T/$v.x && $T/$v.x > $T/$v.txt) &
done; wait
cat $T/new.txt; cmp $T/old.txt $T/new.txt && echo "same as the old one"
