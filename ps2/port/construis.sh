#!/bin/zsh
# ./construis.sh <tag> : the whole package from what eebuild.sh and corebuild.sh made: link, cache of blocks (sim/cache.sh), sm2vita.vpk;
# then a copy of each part under the name <tag>, for the bench (banc.sh: EBOOT=, JIT=, SHADERS=)
set -e; cd "$(dirname "$0")"; T=${1:?a name for this build}
mkdir -p obj-host; ./vpk.sh link > obj-host/vpk.log 2>&1 || { tail -30 obj-host/vpk.log; exit 1 }
./sim/cache.sh 2>&1 | tail -3
./vpk.sh 2>&1 | grep -E "WARNING|error|eboot.bin|sm2vita.vpk"
mkdir -p versions; cp eboot.bin versions/eboot-$T.bin; cp jit.bin versions/jit-$T.bin; cp shaders.bin versions/shaders-$T.bin; cp sm2vita.vpk versions/sm2vita-$T.vpk; cp sm2vita.elf versions/sm2vita-$T.elf
shasum sm2vita.vpk
