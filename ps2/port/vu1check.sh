#!/bin/zsh
# ./vu1check.sh    Mac check of the native VU1 programs (see vu1check.c)
cd "$(dirname "$0")"; mkdir -p obj-vu1mac
F=(-O2 -ffp-contract=off -w -Ivu1 -DVU_HOST_KICK=vu_kick)
one() { # hand source, entry
	x=obj-vu1mac/$2; h=$1; e=$2
	clang $F -Dvu_prog=vu_auto -c vu1/prog$e.c -o $x.a.o && clang $F -Dvu_prog=vu_hand -Dclip0f58=c1 -Dclip10f8=c2 -c vu1/$h.c -o $x.h.o &&
		clang $F vu1check.c $x.a.o $x.h.o -o $x.bin && $x.bin ../vu/caps-$e.bin > $x.txt 2>&1
}
for p in "hand0000a 0000a" "hand0000b_all 0000b" "hand0298 0298" "hand0338 0338" "hand0338 0288" "hand0338 0308" "hand0de8 0de8" "hand0de8 1260" "hand02a8 02a8" \
	"hand0f58 0f58" "hand0f58 0f88" "hand0f58 0ed8" "hand10f8 10f8" "hand10f8 1128" "hand10f8 0f40" "hand13b0_all 13b0" "hand13b0_all 03e8" "hand13b0_all 0418" "hand13b0_all 2138"; do
	one ${=p} &
done
wait
for f in obj-vu1mac/*.txt; do head -3 $f | grep "run " ; tail -1 $f; done
