#!/bin/zsh
# ./vita-bench/langues.sh <tag> : the languages on the console (the English voices must be there: voix-anglaises.bin or us/). Each run keeps its sound (son.raw):
# from nothing to the narrator in English; then states made with English voices just before he speaks (maccheck/langues-etat.txt), English and French texts.
cd "$(dirname "$0")/.."; T=${1:?a name}; X=maccheck/st-langues
PHOTOS="${DEBUT:-60 100 140 170 195}" ./banc.sh run langue-$T-debut - vita-bench/pad-debut.txt 200 textes=0 voix=0 son_fichier=1
for t in "en 0" "fr 2"; do t=(${=t}); PHOTOS="20 40" ./banc.sh run langue-$T-$t[1] $X/$t[1].zip - 45 textes=$t[2] voix=0 son_fichier=1; done
