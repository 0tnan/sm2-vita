#!/bin/zsh
# the shadow volumes of the microprogram 2941249395 against plain geometry (random points, boxes and sun of the game)
cd "$(dirname "$0")"; T=$(mktemp -d "${TMPDIR:-/tmp}/geo.XXXXXX")
clang -O2 -ffp-contract=off -w -DVU_HOST_KICK=kicked -I../port/vu1 -c ../port/vu1/hand0000b_all.c -o $T/h.o &&
clang++ -std=c++20 -O2 -w -I../port/vu1 geo-ombres.cpp $T/h.o -o $T/geo && $T/geo ${1:-caps-0000b.bin}
