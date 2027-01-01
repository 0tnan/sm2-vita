#!/bin/zsh
# fix.sh <tag> [option=n ...] : the same work each time (banc.sh, FIXED), one line for each scene, ms for an image; about 45 s each.
# SC="a b": scenes; N=2: times each; WARM=1: once more before, not shown (after a push: the code cache fills up)
cd "$(dirname "$0")/.."; T=$1; shift
one() { FIXED="${RANGE:-250 1750}" ./banc.sh run $2 maccheck/$( [[ $1 == */* ]] && echo $1 || echo st-move/mv-$1 ).zip ${PADF:-vita-bench/pad-balance.txt} 90 ${ARGS_} > /dev/null }
line() { # <scene> <tag>
	python3 -I - vita-bench/$2/log.txt $1 <<'P'
import sys,re
t=open(sys.argv[1],errors='replace').read()
f=re.search(r'\[FIXED\].*?: (\d+) images.*?check (\w+)\) in ([\d.]+) s: ([\d.]+) ms.*?image: (.*)',t)
e=len(re.findall(r'805B|GXM error|crash|ABORT|is wrong|NOT IN THE PACKAGE|were lost|FAILED',t))
if not f: print(f'{sys.argv[2]:12s} NO RESULT, errors {e}'); sys.exit()
d=dict(zip(f[5].split()[::2],map(float,f[5].split()[1::2])))
low=re.search(r'slowest 1 %: ([\d.]+)',t); gpu=re.search(r'work for an image.*? gpu ([\d.]+)',t)
print(f"{sys.argv[2]:12s} {f[1]:>4s} im {f[2]} total {float(f[4]):6.2f} | emu {d['emu']:5.1f} vif1 {d['vif1']:5.1f} vif2 {d['vif2']:5.1f} gs {d['gs']:5.1f} spu {d['spu']:4.1f} iop {d['iop']:4.1f} core1 {d['gs']+d['spu']+d['iop']:5.1f} gpu {gpu[1] if gpu else '?'} | 1% {low[1] if low else '?'}  errors {e}"+(" LOST SIGNS "+re.findall(r"lost signs (\d+)",t)[-1] if re.findall(r"lost signs ([1-9]\d*)",t) else ""))
P
}
ARGS_=($@); echo "== $T $@"
for s in ${=SC:-nanto-a livraison-a toit-d devant-c}; do k=${s:t}; [ -z "$WARM" ] || one $s $T-$k-warm; for n in {1..${N:-1}}; do one $s $T-$k-$n; line $k $T-$k-$n; done; done
