#!/bin/zsh
# queuecheck.sh: the GS queue with real threads, plain and under the thread sanitizer
set -e
cd ${0:a:h}; S=../../../upstream/Play-vita; T=$(mktemp -d)
I=(-I$S/Source -I$S/deps/Framework/include -std=c++20)
clang++ -O2 $I queuecheck.cpp -o $T/q & clang++ -O1 -g -fsanitize=thread $I queuecheck.cpp -o $T/qt & wait
$T/q 2000 & $T/qt 100 & wait
rm -r $T
