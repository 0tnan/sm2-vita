#!/bin/zsh
# ./exporte.sh : my changes to the Vita tree of Play! (../../upstream/Play-vita, tracked nowhere else) -> play-vita/*.patch
# ./exporte.sh applique <folder> : puts them in a fresh clone of Play! (git clone --recursive), at the commits of play-vita/BASE.txt
# Some files of Play! have Windows line endings: the patches are made without them, and "applique" takes them off first.
set -e; P=$(cd "$(dirname "$0")" && pwd)/play-vita; mkdir -p $P
D=(Play:. CodeGen:deps/CodeGen Framework:deps/Framework libchdr:deps/libchdr zstd:deps/Dependencies/zstd)
if [ "$1" = applique ]; then
	for x in $D; do f=$P/${x%%:*}.patch; R=$2/${x#*:}
		grep '^--- a/' $f | cut -c7- | while read n; do perl -pi -e 's/\r$//' $R/$n; done
		(cd $R; git apply --whitespace=nowarn $f); echo "$x: done"; done; exit
fi
U=$P/../../../upstream/Play-vita; : > $P/BASE.txt
for x in $D; do
	n=${x%%:*}; R=$U/${x#*:}; echo "${x#*:} $(git -C $R rev-parse HEAD)" >> $P/BASE.txt
	case $n in Play) W=(Source);; libchdr) W=(CMakeLists.txt deps/lzma-24.05 deps/zstd-1.5.6);; *) W=(.);; esac
	T=$(mktemp -d); mkdir $T/a $T/b
	{ git -C $R diff --name-only --ignore-submodules -- $W; git -C $R ls-files -o --exclude-standard -- $W } | sort -u | grep -v DS_Store | while read f; do
		mkdir -p $T/a/${f:h} $T/b/${f:h}
		git -C $R cat-file -e HEAD:$f 2>/dev/null && git -C $R show HEAD:$f | perl -pe 's/\r$//' > $T/a/$f
		[ -f $R/$f ] && perl -pe 's/\r$//' $R/$f > $T/b/$f
	done
	(cd $T; git diff --no-index --no-prefix a b > $P/$n.patch) || true
done
wc -l $P/*.patch
