#!/bin/zsh
# ./build.sh : small checks of the port's fast paths against Play!'s own code, on the Mac
set -e
cd "$(dirname "$0")"
U=../../../upstream/Play
F=(-std=c++20 -O2 -w -I$U/Source -I$U/deps/Framework/include -I$U/deps/CodeGen/include)
clang++ $F swizzlecheck.cpp $U/Source/gs/GsPixelFormats.cpp -o swizzlecheck
./swizzlecheck
