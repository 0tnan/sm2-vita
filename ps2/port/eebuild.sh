#!/bin/zsh
# Whole EE .text translated to C and built for the Vita (softfp, Thumb-2,
# address of the RAM in r9): gen/ + obj-ee/. Only stale objects are rebuilt.
#   ./eebuild.sh [-Os|-O2]
setopt null_glob
P=$(cd "$(dirname "$0")" && pwd); cd $P
E=$P/../eerecomp
V=$(cd $P/../../tools/vitasdk/bin && pwd)
OPT=${1:--O2}
if [ ! -f gen/ee_table.c -o $E/ee2c.py -nt gen/ee_table.c ]; then
	rm -rf gen.new
	python3 -I $E/ee2c.py $P/../disc/SLES_523.72 gen.new --files 128 || exit 1
	mkdir -p gen; n=0
	for f in gen.new/*; do cmp -s $f gen/$(basename $f) || { cp $f gen/; n=$((n + 1)); }; done
	echo "$n files changed"; rm -rf gen.new; touch gen/ee_table.c
fi
O=obj-ee$OPT; PGOF=
[ -d pgo/ee -a -z "$NOPGO" ] && { O=${OBJ:-obj-ee-pgo}; export PGOF="${UF:--fno-unroll-loops -fno-peel-loops -fno-tracer} -Wno-missing-profile -Wno-coverage-mismatch -fprofile-correction"; }
mkdir -p $O
F=($OPT ${=XF} -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -fno-math-errno -fno-strict-aliasing
   -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r9 -ffixed-r6 -ffixed-r8 -Wno-unused-variable -Wno-unused-label -Wno-unused-function -I $E -I gen)
# With the profile of eeprof.sh, what never runs goes away from what does: less code to bring into the caches.
# The compiler looks for the profile under the name of the object, with its whole path.
cat > $O/cc.sh <<'X'
c=$1; n=$(basename $c .c); d=$2; o=$d/$n.c.o; g=pgo/ee/$n.gcda; shift 2
# what goes on from the middle (ee2c.py, split): small, and without a profile
case $n in ee_coder*) [ $o -nt $c ] || "$@" -Os -c $c -o $o; exit;; esac
[ -n "$PGOF" -a -f $g ] && { mkdir -p $d/p; ln -sf "$PWD/$g" "$d/p/$(echo "$PWD/$d/$n.c.gcda" | tr / '#')"; u="-fprofile-use=$PWD/$d/p $PGOF"; } || g=$c
[ $o -nt $c -a $o -nt $g ] || "$@" $u -c $c -o $o
X
ls -S gen/*.c | xargs -P ${JOBS:-9} -I{} sh $O/cc.sh {} $O $V/arm-vita-eabi-gcc $F || exit 1
$V/arm-vita-eabi-size -t $O/*.o | tail -1
