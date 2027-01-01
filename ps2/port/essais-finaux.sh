#!/bin/zsh
# ./essais-finaux.sh <tag> [court|long|tout] : what a version has to go through before it is given, on the console (banc.sh), about 25 min, then 43.
# court: the reference scenes (their check words: the same as the version before, or a reason is known), the closed places, a start from
# nothing, and the clocks of a game that lasts. long: one game of 42 min 30 across the city (0.48 froze after 18 min 13 s).
# The console is shared: nothing is started if the player's own log moves.
cd "$(dirname "$0")"; export LC_ALL=C; T=${1:?a name for this version}; W=${2:-tout}; V=${VITA:-192.168.1.85}; F=ftp://$V:1337; BAD='805B|GXM error|crash|ABORT|is wrong|NOT IN THE PACKAGE|is not in the package|were lost|FAILED|HANG'
mine() { curl -s --connect-timeout 6 -m 15 $F/ux0:/data/sm2vita/ | awk '/ log.txt/{print $5,$6,$7,$8}' }
free() { local a=$(mine); sleep 8; [ -n "$a" -a "$a" = "$(mine)" ] || { echo "the player is playing, or the console is asleep: stopped before $1"; exit 2 } }
errors() { local n=$(grep -acE $BAD vita-bench/$1/log.txt); [ $n = 0 ] || grep -aE $BAD vita-bench/$1/log.txt | head -3 | cut -c1-160; echo "   $1: errors $n$(grep -a 'MOVES\]' vita-bench/$1/log.txt | awk '{o+=$8; for(i=1;i<=NF;i++) if($i=="copied:") c+=$(i+1)} END {print ", movements opened "o+0", copied "c+0}')" }
EBOOT=versions/eboot-$T.bin; JIT=versions/jit-$T.bin; SHADERS=versions/shaders-$T.bin; export EBOOT JIT SHADERS
free push; ./banc.sh push | tail -1
if [ $W != long ]; then
	for x in "nanto-d 5B36BECC 0" "livraison-b 5C331B79 0" "nanto-b 5C8A57E6 0" "nanto-a 5B8B3972 0" "nanto-a 5CAAFFC9 1" "devant-c 59A2433D 1"; do
		x=(${=x}); free $x[1]; l=$(SC=$x[1] vita-bench/fix.sh ref-$T-$x[3] reserve=0 ombres=$x[3] | tail -1); [[ $l = *$x[2]* ]] && echo "same   $l" || echo "OTHER (was $x[2]) $l"; done
	for p in theatre rhino shocker miroirs octobanque octofinal2 beck-scene-4; do free $p; PHOTOS="80" ./banc.sh run lieu-$T-$p maccheck/st-boss/$p.zip vita-bench/pad-balance.txt 90 ombres=1 lieux=1 | grep -E "IMAGES|NO END" | tail -1 | cut -c1-150; errors lieu-$T-$p; done
	free "the start from nothing"; PHOTOS=32 ./banc.sh run froid-$T - - 40 | grep "NO END"; errors froid-$T
	for c in 1060 2110 4262; do free "clock $c"; ./banc.sh run horloge-$T-$c maccheck/st-move/mv-nanto-b.zip vita-bench/tour-ville.txt 45 compteurs=$c | grep "NO END"; errors horloge-$T-$c; done
fi
if [ $W != court ]; then
	free "the long run"; PHOTOS="300 700 1100 1500 1900 2300" ./banc.sh run long-$T maccheck/st-move/mv-nanto-b.zip vita-bench/tour-ville.txt 2550 lent=100 ombres=1 bascule=200 lieux=1 | tail -3; errors long-$T
fi
