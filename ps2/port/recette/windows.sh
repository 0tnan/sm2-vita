#!/bin/sh
# windows.sh : the part of fabrique.cmd that runs in the Linux of Windows (WSL), from the folder of the project
#   windows.sh outils     as root: the packages that are missing
#   windows.sh fabrique   SM2_ISO=<disc>: the project goes to ~/sm2-vita (the disk of Windows is slow, and has no links), fabrique.sh, and the VPK comes back
case $1 in
outils)
	command -v apt-get > /dev/null || { echo "Ce Linux n'est pas Ubuntu ni Debian. Dans un terminal Windows : wsl --install -d Ubuntu"; exit 1; }
	for p in zsh clang cmake make git curl python3-venv bzip2 xz-utils binutils perl; do dpkg -s $p > /dev/null 2>&1 || L="$L $p"; done
	[ -n "$L" ] || exit 0
	echo "Installation dans Linux :$L (quelques minutes)"
	export DEBIAN_FRONTEND=noninteractive
	{ apt-get update -q && apt-get install -y -q --no-install-recommends $L; } > /tmp/sm2-outils.txt 2>&1 || { tail -5 /tmp/sm2-outils.txt; exit 1; };;
fabrique)
	S=$PWD; D=$HOME/sm2-vita; mkdir -p "$D" || exit 1
	[ -f "$SM2_ISO" ] || { echo "Linux ne voit pas le disque : $SM2_ISO"; exit 1; }
	python3 -I - "$D" <<'PY' || exit 1
# only what has changed, with the time of now: what is made from it is made again
import os, sys
to, n = sys.argv[1], 0
for d, subs, files in os.walk("."):
    if d == ".": subs[:] = [s for s in subs if s not in (".git", "iso", "tools", "upstream", ".venv", "fabrique-journal")]
    os.makedirs(os.path.join(to, d), exist_ok=True)
    for f in files:
        if f.startswith("._") or f.lower().endswith((".vpk", ".iso")): continue
        new, t = open(os.path.join(d, f), "rb").read(), os.path.join(to, d, f)
        if os.path.exists(t) and open(t, "rb").read() == new: continue
        open(t, "wb").write(new); n += 1
        if f.endswith((".sh", ".py")): os.chmod(t, 0o755)
print("%d fichiers copiés dans Linux" % n)
PY
	cd "$D" && ./fabrique.sh "$SM2_ISO" && cp ps2/port/sm2vita.vpk "$S/sm2vita.vpk" && echo "Copié : $S/sm2vita.vpk";;
*) echo "windows.sh outils | fabrique"; exit 1;;
esac
