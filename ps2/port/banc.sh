#!/bin/zsh
# Test runs on the console itself, alone, through vitacompanion (FTP 1337, commands 1338). src/bench.h
#   ./banc.sh push                               the program just built (eboot.bin, jit.bin, shaders) into the installed application
#   ./banc.sh run <tag> <state.zip|- (from the start of the game)> <pad file|-> <seconds> [option=n ...]    results in vita-bench/<tag>/
#   ./banc.sh cmd <command>
# FIXED="a b": measured from one vertical blank of the PS2 to another, always the same work: two builds can be compared (with avance=0 bonus=0 limite=0, put here).
# PROFILE=1: where each thread is (profil.bin); PHOTOS="70 72": the screen at these seconds, after the measure. IMAGES="300 600": these images since the start of the state (photo-i300.png): with FIXED and reserve=0, the same ones in two builds. Everything on the console goes to ux0:data/sm2vita/banc/.
setopt null_glob; cd "$(dirname "$0")"; V=${VITA:-192.168.1.85}; F=ftp://$V:1337/ux0:; ID=PSTV00002; ST=vita-bench/.on-console; mkdir -p $ST
cmd() { (echo "$1"; sleep 0.4) | nc -w 3 $V 1338 }
put() { # put <file> <place>: only if it is not already there
	local h=$(shasum $1 | cut -d' ' -f1) k=$ST/${2//\//_}
	[ "$(cat $k 2>/dev/null)" = $h ] && return 0
	rm -f $k; curl -s --connect-timeout 8 -m 110 --ftp-create-dirs -T $1 $F$2 || { echo "upload of $1 failed"; exit 1 }
	echo $h > $k }
case $1 in
cmd) cmd "$2";;
push) cmd "kill $ID"; sleep 1
	put ${EBOOT:-eboot.bin} /app/$ID/eboot.bin; put ${JIT:-jit.bin} /app/$ID/jit.bin
	put ${SHADERS:-shaders.bin} /app/$ID/shaders.bin; echo pushed;;
run) shift; T=$1; Z=$2; P=$3; N=$4; shift 4; O=vita-bench/$T; mkdir -p $O; rm -f $O/log.txt $O/photo-*
	cmd "kill $ID" > /dev/null; sleep 1.5
	if [ "$Z" = - ]; then curl -s -m 15 -Q "DELE /ux0:/data/sm2vita/banc/depart.zip" $F/ > /dev/null; rm -f $ST/_data_sm2vita_banc_depart.zip; else put $Z /data/sm2vita/banc/depart.zip; fi
	printf 'ombres=0\ndistance=0\nlimite=1\nmelange=0\nhorloge=8\ncoeurs=4\nson_etire=1\nvitesse=100\n' > $O/options.txt; [ -z "$FIXED" ] || printf 'avance=0\nbonus=0\npas=0\nhorloge=5\nliste=3000000\n' >> $O/options.txt; [ -z "$FIXED" ] || sed -i '' 's/limite=1/limite=0/' $O/options.txt; for o in $@; do echo $o >> $O/options.txt; done
	{ echo "secondes=$N"; [ -z "$FIXED" ] || echo "vblanks=$FIXED"; for p in ${=PHOTOS}; do echo "photo=$p"; done; for p in ${=IMAGES}; do echo "image=$p"; done; [ -z "$PROFILE" ] || echo profil=$PROFILE; [ "$P" = - ] || cat $P } > $O/go.txt
	put $O/options.txt /data/sm2vita/banc/options.txt; rm -f $ST/_data_sm2vita_banc_go.txt; put $O/go.txt /data/sm2vita/banc/go.txt
	for p in ${=PHOTOS} i${=^IMAGES}; do [ $p = i ] || curl -s -m 15 -Q "DELE /ux0:/data/sm2vita/banc/photo-$p.raw" $F/ > /dev/null 2>&1; done # or a run that stops before its picture would give back an older one
	cmd "launch $ID" > /dev/null; L=0; for p in ${=PHOTOS}; do L=$p; done; [ $L -gt $((N+5)) ] || L=$((N+5)); [ -z "$FIXED" ] && sleep $((L+14)) || sleep ${FIRST_LOOK:-40}
	for k in {1..24}; do # nothing is asked of the console while it measures
		curl -s --connect-timeout 5 -m 30 -o $O/log.txt $F/data/sm2vita/banc/log.txt; grep -aq 'BENCH\] end' $O/log.txt && break; sleep 5; done
	grep -aq 'BENCH\] end' $O/log.txt || echo "$T: NO END"
	cmd "kill $ID" > /dev/null
	grep -q "^listes=1" $O/options.txt && curl -s -m 60 -o $O/listes.bin $F/data/sm2vita/banc/listes.bin
	[ -n "$PACE" ] && curl -s -m 60 -o $O/pas.bin $F/data/sm2vita/banc/pas.bin # PACE=1: when each image was asked, given and seen (py/pace119.py)
	[ -n "$BLOCKS" ] && curl -s -m 60 -o $O/blocs-neufs.bin $F/data/sm2vita/banc/blocs-neufs.bin # BLOCKS=1: the blocks of code that the package lacks
	grep -q "^son_fichier=1" $O/options.txt && curl -s -m 110 -o $O/son.raw $F/data/sm2vita/banc/son.raw # what was heard: 44100 Hz, stereo, 16 bits
	[ -n "$PROFILE" ] && for f in profil chaines marques; do curl -s -m 60 -o $O/$f.bin $F/data/sm2vita/banc/$f.bin; done
	for p in ${=PHOTOS} i${=^IMAGES}; do [ $p = i ] || curl -s -m 30 -o $O/photo-$p.raw $F/data/sm2vita/banc/photo-$p.raw; done
	python3 -I - $O <<'P'
import sys,glob,zlib,struct,os
for f in glob.glob(sys.argv[1]+'/photo-*.raw'):
    d=open(f,'rb').read()
    if len(d)!=960*544*4: print('bad picture',f,len(d)); continue
    rows=b''.join(b'\0'+bytes(b for i in range(y*3840,y*3840+3840,4) for b in d[i:i+3]) for y in range(544))
    c=lambda t,x: struct.pack('>I',len(x))+t+x+struct.pack('>I',zlib.crc32(t+x))
    open(f[:-3]+'png','wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',960,544,8,2,0,0,0))+c(b'IDAT',zlib.compress(rows,1))+c(b'IEND',b'')); os.remove(f)
P
	grep -a '\[FIXED\]' $O/log.txt | cut -c1-330
	grep -a 'BENCH\] measured' $O/log.txt | cut -c1-200; grep -a '\[IMAGES\]' $O/log.txt | tail -${LINES_OF:-2} | cut -c1-330
	echo "errors: $(grep -acE '805B|GXM error|crash|ABORT|is wrong|NOT IN THE PACKAGE|is not in the package|were lost|FAILED' $O/log.txt)";;
esac
