#!/bin/zsh
# Host (src/) + translated EE code (obj-ee-O2/) + Play! core (build-core/)
# (obj-ee-pgo/ and build-core-pgo/ when there is a profile, see eeprof.sh)
# -> sm2vita.vpk.   ./vpk.sh [link|prof]   (link: stop after the ELF; prof: sm2vita-prof.elf, the EE code with its counters, for the bench)
set -e; [ -d ${0:h}/pgo/ee -a -z "$NOPGO" ] && G=-pgo; EE=${EE:-obj-ee${G:--O2}}; PF=(${=HOSTF}); [ "$1" = prof ] && { EE=obj-ee-prof; ELF=sm2vita-prof.elf; PF=(-DEE_PROFILE); GCOV=-lgcov; }
setopt null_glob
P=$(cd "$(dirname "$0")" && pwd); cd $P
R=$P/../..; U=$R/upstream/Play-vita; V=$(cd $R/tools/vitasdk/bin && pwd)
A9=(-O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -ffixed-r9 -ffp-contract=off -fno-strict-aliasing -DNDEBUG -g1 ${=HOSTX})
W=(-Wall -Wno-psabi -Wno-unused -Wno-sign-compare -Wno-deprecated-enum-float-conversion)
I=(-Isrc -I$U/Source -I$U/Source/app_shared -I$U/deps/Framework/include -I$U/deps/CodeGen/include -I$U/deps/Dependencies/xxHash -I$U/deps/Dependencies/ghc_filesystem/include)
mkdir -p obj-host
$V/arm-vita-eabi-gcc $A9 -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r6 -ffixed-r8 -Igen -I../eerecomp -Wall $PF -c ../eerecomp/ee_host.c -o obj-host/ee_host.o
$V/arm-vita-eabi-gcc $A9 -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r6 -ffixed-r8 -I../eerecomp -w $PF -c ../eerecomp/vu0.c -o obj-host/vu0.o
pids=()
UH=($U/Source/**/*.h(om[1]) $U/deps/*/include/**/*.h(om[1])) # Play!'s newest headers: a class that changes size changes our objects too
for f in src/*.cpp; do
	o=obj-host/$(basename $f .cpp).o
	new=0; for h in $f src/*.h vu1/table.h $UH; do [ $h -nt $o ] && new=1; done
	[ -f $o -a $new = 0 ] && continue
	$V/arm-vita-eabi-g++ -std=c++20 $A9 $W $I -c $f -o $o & pids+=($!)
done
# the IOP's blocks, translated ahead of time (iop/iop2c.py, checked by iop/test.sh)
o=obj-host/iop_blocks.o; new=0; [ -f $o ] || new=1; for h in iop/iop_blocks.cpp iop/*.h $UH; do [ $h -nt $o ] && new=1; done
[ $new = 0 ] || { $V/arm-vita-eabi-g++ -std=c++20 ${A9:#-O2} -Os $W $I -Iiop -c iop/iop_blocks.cpp -o $o & pids+=($!); }
# native VU1 programs (vu1gen.py), flags as measured on the console (../vu/vita)
H=(-O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -ffixed-r9 -fno-math-errno -fno-strict-aliasing -w -Ivu1 -DHAND_FAST_RCP=1 -DVU_HOST_KICK=vu_kick)
S=-fno-schedule-insns; M=-funsafe-math-optimizations
for x in "0000a hand0000a.c $M -UVU_HOST_KICK -DVU_HOST_KICK=vu_quad_kick" "0000b hand0000b_all.c $S -UVU_HOST_KICK -DVU_HOST_KICK=vu_volume_kick" "0298 hand0298.c $S" "0338 hand0338.c -DVU_HOST_MESH" "0268 hand0268.c" "0de8 hand0de8.c $S -DVU_HOST_MESH" "02a8 hand02a8.c $S" \
	"0f58 hand0f58.c $S $M" "10f8 hand10f8.c $S $M" "13b0 hand13b0_all.c $S" \
	"skel0288 skel0288.c $S" "skel03a0 skel03a0.c $S" "skel0328 skel0328.c $S" "skel0290 skel0290.c $S" "skel0308 skel0308.c $S" "skel1420 skel1420.c $S" "skel0380 skel0380.c $S" "skel0300 skel0300.c $S" "skel13b0 skel13b0.c $S"; do
	x=(${=x}); o=obj-host/vu_$x[1].o; [[ $x[1] = skel* ]] && x+=(-UVU_HOST_KICK -DVU_HOST_KICK=vu_skel_kick) # vu1_scene.cpp
	new=0; for h in $x[2] vu_rt.h $(sed -n 's/^#include "\(.*\)".*/\1/p' vu1/$x[2]); do [ $o -nt vu1/$h ] || new=1; done # also the files it includes
	case $x[1] in 0000b|13b0) [ -f obj-host/vu_$x[1]_2.o ] || new=1;; esac
	[ "$(cat ${o%.o}.flags 2>/dev/null)" = "$H ${x:2}" ] || new=1 # or its options
	[ $new = 0 ] && continue
	print -r -- "$H ${x:2}" > ${o%.o}.flags
	$V/arm-vita-eabi-gcc $H ${x:2} -Dvu_prog=vu_hand$x[1] -Dclip10f8=c10f8_$x[1] -Dclip0f58=c0f58_$x[1] -c vu1/$x[2] -o $o & pids+=($!)
	# these two have static data: a copy for the second VU1
	case $x[1] in 0000b|13b0) $V/arm-vita-eabi-gcc $H ${x:2} -Dvu_prog=vu_hand$x[1]_2 -Dvu_slow2941=vu_slow2941_2 -Dvu_slow3589=vu_slow3589_2 -c vu1/$x[2] -o obj-host/vu_$x[1]_2.o & pids+=($!);; esac
done
for p in $pids; do wait $p; done
# the other VU1 programs, translated automatically (../vu/vuauto.py), 8 at a time
mkdir -p obj-vu
for o in obj-vu/*.o; do [ -f vu1/auto/$(basename $o .o).c ] || rm $o; done # programs that are gone
for f in vu1/auto/*.c; do o=obj-vu/$(basename $f .c).o; [ $o -nt $f -a $o -nt vu1/vu_rt.h ] && { ! grep -q loop1b48.h $f || [ $o -nt vu1/loop1b48.h ] } || echo $f; done > obj-vu/todo
print -r -- "$V/arm-vita-eabi-gcc $H $M $S -DVU_AUTO -c \$1 -o obj-vu/\$(basename \$1 .c).o" > obj-vu/cc.sh
[ ! -s obj-vu/todo ] || xargs -P 8 -n 1 sh obj-vu/cc.sh < obj-vu/todo # with nothing to do, the xargs of Linux would still run it once
B=${CORE:-build-core$G}; [ "$1" = prof ] && B=build-core-prof
# libpthread whole: libstdc++ only refers to it weakly, and without it std::mutex
# does nothing and std::call_once fails
# build number for the JIT cache: it holds addresses of this very executable
rm -f obj-host/build_id.o
ID=$(cat obj-host/*.o $EE/*.o obj-vu/*.o $B/**/*.a | shasum | cut -c1-32)
echo "const char g_buildId[] = \"$ID\";" > obj-host/build_id.c
$V/arm-vita-eabi-gcc $A9 -c obj-host/build_id.c -o obj-host/build_id.o
# vita-elf-create puts the import tables after the code: leave room there
$V/arm-vita-eabi-ld --verbose | sed '1,/^=====/d; /^=====/,$d' | sed 's/^  \. = DATA_SEGMENT_ALIGN/  . = . + 0x8000;\n&/' > obj-host/vita.ld
grep -q '0x8000' obj-host/vita.ld
# the order of the files decides where each function goes: the same one everywhere, whatever the system and its language (the order of 1.0)
OH=($(print -l obj-host/*.o | python3 -I -c 'import sys; print(*sorted(sys.stdin.read().split(), key=lambda n: n.lower().replace("_", "!")))'))
AR=(); for a in FrameworkHttp/libFramework_Http app_shared/libapp_shared Framework/libFramework Framework/zstd_zlibwrapper/liblibzstd_zlibwrapper_static Framework/zstd_zlibwrapper/zlib/libzlibstatic Framework/zstd_zlibwrapper/zstd/lib/libzstd libchdr/libchdr-static \
	libchdr/deps/lzma-24.05/liblzma CodeGen/libCodeGen bzip2-1.0.6/libbz2 xxHash/libxxhash libPlayCore; do [ ! -f $B/$a.a ] || AR+=($B/$a.a); done
for a in $B/**/*.a; do [ $AR[(Ie)$a] != 0 ] || AR+=($a); done
E=${ELF:-sm2vita.elf} # ELF=x.elf BASE=0x81400000: same program elsewhere, to test the relocation of jit.bin
[ -n "$BASE" ] && sed -i "" "s/0x81000000/$BASE/g" obj-host/vita.ld
$V/arm-vita-eabi-g++ -Wl,-q -Wl,--gc-sections -Wl,--wrap=pte_osSemaphoreCancellablePend -Wl,--wrap=sceKernelCreateThread -Wl,--wrap=sceKernelLibcGettimeofday -Wl,--wrap=_ZNSt6chrono3_V212steady_clock3nowEv -Wl,--wrap=_ZNSt6chrono3_V212system_clock3nowEv -Wl,-T,obj-host/vita.ld $A9 $OH $EE/*.o obj-vu/*.o -o $E \
	-Wl,--start-group $AR -Wl,--end-group \
	-lSceGxm_stub -lSceShaccCg_stub -lSceDisplay_stub -lScePower_stub -lSceCtrl_stub -lSceTouch_stub -lSceAudio_stub -lSceAppMgr_stub \
	-lSceLibKernel_stub -lSceKernelThreadMgr_stub -lSceKernelModulemgr_stub -lSceSysmem_stub -lSceProcessmgr_stub \
	-lSceIofilemgr_stub -lSceNet_stub -lSceNetCtl_stub -lSceSysmodule_stub -lSceRtc_stub -Wl,--whole-archive -lpthread -Wl,--no-whole-archive -lm $GCOV 2> link.log || { grep -E "undefined|error|cannot" link.log | sed 's/.*: //' | sort | uniq -c | sort -rn | head -40; exit 1; }
$V/arm-vita-eabi-size $E
[ "$1" = prof ] && { rm obj-host/ee_host.o; exit; } # not to be left with the counters
[ "$1" = link ] && exit
$V/vita-elf-create sm2vita.elf sm2vita.velf
$V/vita-make-fself -c sm2vita.velf eboot.bin
$V/vita-mksfoex -s TITLE_ID=PSTV00002 -s APP_VER=01.00 -d ATTRIBUTE2=12 "Spider-Man 2" param.sfo
rm -f sm2vita.vpk
L=(); for f in $(cd sce_sys && find . -type f | sed 's|^\./||'); do L+=(-a sce_sys/$f=sce_sys/$f); done
if [ -f jit.bin ] && grep -qa "$ID" jit.bin; then L+=(-a jit.bin=jit.bin); else echo "WARNING: no jit.bin of this build (sim/cache.sh makes it): the first run will be slow"; fi
python3 -I shacc/pack.py shaders shaders.bin && L+=(-a shaders.bin=shaders.bin) # shacc/build.sh makes them
$V/vita-pack-vpk -s param.sfo -b eboot.bin $L sm2vita.vpk
ls -la eboot.bin sm2vita.vpk
