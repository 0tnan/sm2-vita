#!/bin/zsh
# ./fabrique.sh <jeu.iso> [<jeu américain.iso>] : du disque de Spider-Man 2 (Europe, SLES-52372) au VPK pour la Vita, en une commande.
# Avec le disque américain (SLUS-20776) en plus : voix-anglaises.bin, pour avoir les voix anglaises.
# Mac : il faut les outils de développement d'Apple (xcode-select --install) et CMake (brew install cmake).
# Linux (Ubuntu, Debian) : sudo apt install zsh clang cmake make git curl python3-venv bzip2 xz-utils binutils
# Windows : fabrique.cmd, qui lance cette commande dans le Linux de Windows (WSL).
# Le reste se télécharge une fois : VitaSDK dans tools/, Play! dans upstream/, le simulateur dans .venv/.
# Une étape déjà faite est sautée : relancer la commande après une erreur reprend où elle s'est arrêtée.
# JOBS=n : nombre de compilations en même temps. Le détail de chaque étape est dans fabrique-journal/.
setopt null_glob pipe_fail
R=$(cd "$(dirname "$0")" && pwd); Q=$R/ps2/port; L=$R/fabrique-journal
[ -f "$1" ] || { echo "Usage : ./fabrique.sh <jeu.iso> [<jeu américain.iso>]"; exit 1 }
[ -z "$2" -o -f "$2" ] || { echo "Fichier introuvable : $2"; exit 1 }
[ -z "$2" ] || US="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
export ISO="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
cd $R; mkdir -p $L; OS=$(uname)
[ $OS = Darwin ] && N=$(sysctl -n hw.ncpu) || N=$(nproc)
if [ $OS = Linux ]; then # a compiler at work takes up to 1 GB: with little memory, fewer at a time
	G=$(awk '/MemAvailable/{print int($2 / 1048576)}' /proc/meminfo); [ $G -ge $N ] || N=$((G > 1 ? G : 2))
fi
J=${JOBS:-$((N > 2 ? N - 1 : 1))}; export JOBS=$J
case $R in *" "*) echo "Le chemin du projet contient une espace ($R) : le déplacer, le compilateur ne le supporte pas."; exit 1;; esac
for x in cmake make python3 clang++ git curl perl shasum tar bzip2 xz; do command -v $x > /dev/null || { echo "Il manque $x."; exit 1 } done
T0=$SECONDS
etape() { # name, log, command...
	local n=$1 l=$L/$2.txt t=$SECONDS; shift 2; printf "%-52s" "$n"
	"$@" > $l 2>&1 || { echo "ÉCHEC"; tail -15 $l; echo "Tout le détail : $l"; exit 1 }
	echo "$((SECONDS - t)) s"
}

# ---- once: the compiler for the Vita, at the version used for 1.0
sdk() {
	local u=https://github.com/vitasdk/autobuilds/releases/download/sdk-vita_softfp-snapshot-20261123.969.1 f=tools/dl/vitasdk.tar.bz2 n h
	case $OS-$(uname -m) in # the same version everywhere, built the same day
	Darwin-arm64) n=arm64-apple-darwin-2026-11-23_22-03-29 h=f75e211523ba24e06faec02cd4b5b32be8a6bea1758dbc162cd94feee41fb218;;
	Darwin-x86_64) n=x86_64-apple-darwin-2026-11-23_22-26-38 h=1478a99a28b4aee1a6de360b52b502b659efa79916410d624db7a2e8689d763e;;
	Linux-x86_64) n=x86_64-linux-gnu-2026-11-23_22-03-46 h=634c0db811d8fe88b5beb06c0a69f4c3f2fc2f102e3b0cd25d3166f4bea555b1;;
	Linux-aarch64) n=aarch64-linux-gnu-2026-11-23_22-03-32 h=cf3399f2e1b26c513d3d0b3852d4da0e62f1fe797f2e8c55b9129ff1c6be0b2d;;
	*) echo "Pas de compilateur Vita connu pour $OS $(uname -m)."; return 1;;
	esac
	u=$u/vitasdk-$n.tar.bz2
	mkdir -p tools/dl; [ -f $f ] || { curl -fL --retry 3 -o $f.part $u && mv $f.part $f } || return 1
	echo "$h  $f" | shasum -a 256 -c || { echo "Le téléchargement est abîmé : supprimer $f et recommencer."; return 1 }
	rm -rf tools/vitasdk.new; mkdir tools/vitasdk.new && tar -xjf $f -C tools/vitasdk.new && mv tools/vitasdk.new/vitasdk tools/vitasdk && rmdir tools/vitasdk.new
}
# ---- once: Play! at the commits of ps2/patches/play-vita/BASE.txt, with the changes of the port
play() {
	local d=upstream/Play-vita n=upstream/Play-vita.new p c
	rm -rf $n; git clone -q --filter=blob:none --no-checkout https://github.com/jpd002/Play-.git $n || return 1
	while read p c; do
		[ "$p" = . ] && { git -C $n checkout -q $c && git -C $n submodule update -q --init --filter=blob:none deps/CodeGen deps/Framework deps/libchdr deps/Dependencies \
			&& git -C $n/deps/Dependencies submodule update -q --init --filter=blob:none ghc_filesystem xxHash zlib zstd || return 1; continue }
		[ "$(git -C $n/$p rev-parse HEAD)" = $c ] || { echo "$p: not at $c"; return 1 }
	done < ps2/patches/play-vita/BASE.txt
	ps2/patches/exporte.sh applique $R/$n && mv $n $d
}
# ---- once: what the simulator runs on
unicorn() { python3 -m venv .venv && .venv/bin/pip install -q --disable-pip-version-check unicorn==2.1.4 capstone==5.0.9 }

disque() { python3 -I ps2/port/recette/applique.py "$ISO" $R }
disque > $L/disque.txt 2>&1 || { tail -3 $L/disque.txt; exit 1 } # the first thing to know: is it the right disc
[ -z "$US" ] || { etape "Voix anglaises (disque américain)" voix python3 -I ps2/port/recette/voix.py "$ISO" "$US" $R/voix-anglaises.bin; echo "  $R/voix-anglaises.bin : à copier dans ux0:data/sm2vita/" }
[ -d tools/vitasdk/bin ] || etape "Téléchargement du compilateur Vita" vitasdk sdk
[ -d upstream/Play-vita ] || etape "Téléchargement de l'émulateur Play!" play play
[ -d .venv ] || etape "Installation du simulateur" venv unicorn
[ -d $Q/pgo ] || tar -xJf $Q/recette/profil.tar.xz -C $Q || exit 1

prepare() { # the code of the sound processor and the VU1 programs, translated; the images of the bubble
	(cd $Q/iop && python3 -I iop2c.py iop_blocks.new blocks/*.blk && { cmp -s iop_blocks.new iop_blocks.cpp && rm iop_blocks.new || mv iop_blocks.new iop_blocks.cpp }) || return 1
	python3 -I $Q/vu1gen.py || return 1
	[ -f $Q/images/jaquette.jpg -a -f $Q/images/titre.png ] || python3 -I $Q/images/simples.py $Q/sce_sys
}
etape "Traduction des programmes graphiques et du son" prepare prepare
etape "Traduction du code du jeu, puis compilation" jeu $Q/eebuild.sh
etape "Compilation de l'émulateur" emulateur $Q/corebuild.sh $J
[ -x $Q/sim/sim -a $Q/sim/sim -nt $Q/sim/sim.cpp ] || etape "Compilation du simulateur" simulateur $Q/sim/build.sh
etape "Assemblage du VPK" vpk $Q/construis.sh ${NOM:-fabrique}
grep -q WARNING $L/vpk.txt && grep WARNING $L/vpk.txt
echo "\nPrêt en $(((SECONDS - T0) / 60)) min $(((SECONDS - T0) % 60)) s : $Q/sm2vita.vpk"
