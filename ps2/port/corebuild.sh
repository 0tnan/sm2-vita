#!/bin/zsh
# Play! core as static libraries for the Vita (build-core/).
#   ./corebuild.sh [jobs]     errors are summed up at the end
#   NOPGO=1 ./corebuild.sh    without the profile even if there is one
#   PROF=1 ./corebuild.sh     build-core-prof/: with counters, for the profile (eeprof.sh)
# The compiler is called by profil_cc.py: the same result in any folder.
# TARGET_PLATFORM_UNIX_ARM: on Linux, Play! would take the Vita for a PC (-msse2).
P=$(cd "$(dirname "$0")" && pwd)
export VITASDK=$P/../../tools/vitasdk
B=$P/build-core
F="-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -ffp-contract=off -fno-strict-aliasing -ffixed-r9 -DHAVE_UNISTD_H -D__unix_like__"
if [ -n "$PROF" ]; then
	# not the JIT's compiler nor the libraries: only what runs all the time
	B=$P/build-core-prof; F="$F -fprofile-arcs -fprofile-info-section=gcov_infos -fprofile-update=single '-fprofile-filter-files=Play-vita/Source/(ee|gs|iop|[A-Z][A-Za-z0-9_]*[.])'"
fi
if [ -z "$PROF" -a -z "$NOPGO" -a -d $P/pgo/core ]; then
	# with the profile (eeprof.sh); the compiler looks for it under the name of the object, with its whole path.
	# -fprofile-correction: two threads count in the same places
	B=$P/build-core-pgo; F="$F -fprofile-use=$B/p -fprofile-correction -fno-unroll-loops -fno-peel-loops -fno-tracer -Wno-missing-profile -Wno-coverage-mismatch"
	mkdir -p $B/p; N=$(echo "$B/" | tr / '#')
	for g in $P/pgo/core/*.gcda; do
		n=${g:t:r}; ln -sf $g "$B/p/$N$n.gcda"; o=$B/${n//\#//}.obj
		[ -f $o -a $g -nt $o ] && rm $o # the makefiles know nothing of the profile
	done
fi
if [ ! -f $B/.configured -o $0 -nt $B/.configured ]; then
	cmake -S $P/../../upstream/Play-vita/Source -B $B -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
		-DTARGET_PLATFORM_UNIX_ARM=ON -DCMAKE_BUILD_TYPE=Release -DENABLE_AMAZON_S3=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		-DCMAKE_CXX_COMPILER_LAUNCHER=$P/profil_cc.py \
		"-DCMAKE_C_FLAGS=$F -Wl,-q" "-DCMAKE_CXX_FLAGS=$F -Wl,-q -Wno-psabi" \
		-DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" > $B.cmake.log 2>&1 || { tail -20 $B.cmake.log; exit 1; }
	touch $B/.configured
fi
make -C $B -k -j${1:-5} PlayCore > $B/build.log 2>&1; r=$?
grep -E "error:|undefined reference" $B/build.log | sed 's/.*Play-vita\///' | sort | uniq -c | sort -rn | head -50
echo "exit $r"
exit $r
