#!/bin/zsh
# ./build.sh : the images of the bubble (../sce_sys), from the cover of the game (jaquette.jpg, SLES-52372, github xlenore/ps2-covers)
# and its title screen without "APPUYER SUR START" (titre.png, made by sans-texte.py from two moments of its fading).
# The user's choice (2026-12-27): the cover for the bubble, the title screen for the page and the start. The Vita only takes PNG with a palette.
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); f() { ffmpeg -v error -y $@ }; L=../sce_sys/livearea/contents
f -i jaquette.jpg -vf "delogo=x=420:y=104:w=76:h=18" $T/j.png # (the PAL label)
f -i $T/j.png -vf "crop=510:510:0:109,scale=128:128:flags=lanczos,unsharp=3:3:0.4" $T/icon0.png
f -i $T/j.png -vf "crop=400:226:112:150,scale=280:158:flags=lanczos" $T/startup.png # the gate, in the middle of the page
f -i titre.png -vf "crop=914:544:23:0,scale=840:500:flags=lanczos" $T/bg.png
cp titre.png $T/pic0.png
for n in bg:$L pic0:../sce_sys startup:$L icon0:../sce_sys; do i=${n%%:*}; f -i $T/$i.png -filter_complex "format=rgb24,split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=sierra2_4a" -pix_fmt pal8 ${n#*:}/$i.png; done
