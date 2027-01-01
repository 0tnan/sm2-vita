#!/bin/zsh
# ./meshcheck.sh : builds and runs meshcheck on the captures of 0338, 0268 and 0de8
set -e
cd "$(dirname "$0")"; T=$(mktemp -d)
python3 -I - $T <<'P'
import re,sys
t=open('../port/src/gs_shaders.h').read()
s=t[t.index('GS_MESH_VS[] = R"(')+len('GS_MESH_VS[] = R"('):]; s=s[:s.index(')";')]
head,body=s.split('\n{\n',1)
body=re.sub(r'\bfloat([234])\(',r'mk\1(',body)
head=re.sub(r'(float4) out (\w+) : \w+',r'\1& \2',head).replace('uniform ','').replace('uMesh[22]','* uMesh')
open(sys.argv[1]+'/mesh_vs.inc','w').write(head.replace('void main(','static void shader(')+'\n{\n'+body)
P
clang -O1 -w -DVU_HOST_MESH -DVU_HOST_KICK=vu_kick -DHAND_FAST_RCP=1 -I../port/vu1 -c ../port/vu1/hand0338.c -o $T/hand.o
clang -O1 -w -I../port/vu1 -c ../port/vu1/hand0268.c -o $T/hand2.o
clang -O1 -w -DVU_HOST_MESH -Dvu_prog=vu_hand0de8 -I../port/vu1 -c ../port/vu1/hand0de8.c -o $T/hand3.o
clang++ -std=c++20 -O1 -w -I$T meshcheck.cpp $T/hand.o $T/hand2.o $T/hand3.o -o $T/meshcheck
$T/meshcheck ../vu/caps-0288.bin ../vu/caps-0308.bin ../vu/caps-0338.bin
echo 0268:; $T/meshcheck ../vu/auto/{0268_6ba3c0d1,02e8_60030e1e,0318_60030e1e}.caps
echo ground:; $T/meshcheck ../vu/auto/{0cd0_70c9a208,0de8_dfa0166b,1260_dfa0166b}.caps ../vu/caps-{0de8,1260}.bin
