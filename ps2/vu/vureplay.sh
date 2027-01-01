#!/bin/zsh
# ./vureplay.sh <dir of the Vita's vu1-*.bin> <out dir> : records with their outcome, for vuauto.py
set -e; setopt null_glob
cd "$(dirname "$0")"
U=../../upstream/Play; B=$U/build-check/Source/ui_libretro
clang++ -std=gnu++17 -DSM2_CHECK_UNPACK -DNDEBUG -g -O1 -w -I../port/maccheck/inc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include vureplay.cpp $(find $B -name "libPlayCore.a" -o -name "libFramework.a" -o -name "libapp_shared.a" -o -name "libchdr-static.a" -o -name "libCodeGen.a" -o -name "libxxhash.a" -o -name "liblibzstd_zlibwrapper_static.a" -o -name "libzstd.a" -o -name "liblzma.a" -o -name "libFramework_Http.a") \
	-lz -lbz2 -lcurl -framework Foundation -framework CoreFoundation -framework SystemConfiguration -o vureplay.x
mkdir -p $2; rm -f $2/*.bin; D=$(mktemp -d)
for k in {0..9}; do PLAY_DATA_PATH=$D SM2_VU_DUMP=$2 ./vureplay.x $k $1/vu1-*.bin; done
rm -rf $D vureplay.x.dSYM; unlink vureplay.x; ls -la $2
